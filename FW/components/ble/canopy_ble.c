/* Bluetooth LE link to the Host (see canopy_ble.h). All state belongs to the NimBLE
 * host task; other tasks post events to it, and read the copy in s_info. */
#include "canopy_ble.h"

#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "ble";

_Static_assert(CONFIG_BT_NIMBLE_MAX_BONDS == BOND_SLOTS, "sdkconfig.defaults and bond_list.h differ");
_Static_assert(CONFIG_BT_NIMBLE_MAX_CONNECTIONS == CANOPY_BLE_MAX_CONNS, "connections");

#define NVS_NAMESPACE "ble_bonds"
#define KEY_RECENT "recent"
#define KEY_LAYOUT "layout"

/* Raise it whenever a characteristic is added, removed or moved. Bonded clients may keep
 * the old layout; they are told once that it changed. */
#define GATT_LAYOUT 4

#define SUB_STATUS (1u << 0)
#define SUB_SETTINGS (1u << 1)
#define SUB_COMMAND (1u << 2)
#define SUB_LOG (1u << 3)

/* Buffers a log transfer leaves for everything else. */
#define LOG_KEEP_FREE ((CONFIG_BT_NIMBLE_MSYS_1_BLOCK_COUNT + CONFIG_BT_NIMBLE_MSYS_2_BLOCK_COUNT) / 2)

#define RESULT_QUEUE_LEN 8
/* The ATT error for a command from a client that did not subscribe to the answers:
 * "Client Characteristic Configuration Descriptor Improperly Configured". */
#define ATT_ERR_NOT_SUBSCRIBED 0xfd

/* NimBLE's security level 1 refuses every pairing request; 0 sets no limit. Encryption
 * with a stored bond is not a pairing request, so it works at both. */
#define SM_LVL_REFUSE_PAIRING 1
#define SM_LVL_ALLOW_PAIRING 0

/* d382xxxx-79f4-4e49-aca7-f674ed03fcdc, little-endian (PROTOCOL.md, Service) */
#define CANOPY_UUID(n) \
    BLE_UUID128_INIT(0xdc, 0xfc, 0x03, 0xed, 0x74, 0xf6, 0xa7, 0xac, 0x49, 0x4e, 0xf4, 0x79, (n), 0x00, 0x82, 0xd3)
static const ble_uuid128_t SVC_UUID = CANOPY_UUID(0x01);
static const ble_uuid128_t STATUS_UUID = CANOPY_UUID(0x02);
static const ble_uuid128_t SETTINGS_UUID = CANOPY_UUID(0x03);
static const ble_uuid128_t COMMAND_UUID = CANOPY_UUID(0x04);
static const ble_uuid128_t LOG_UUID = CANOPY_UUID(0x05);
static const ble_uuid128_t END_UUID = CANOPY_UUID(0xff);
static uint16_t s_h_status, s_h_settings, s_h_command, s_h_log; /* value handles */

typedef struct {
    bool used;
    bool secured; /* encrypted with a stored bond */
    uint16_t handle;
    canopy_ble_client_t id;
    uint8_t subs; /* SUB_*: what the client subscribed to in this connection */
    uint8_t owed; /* subscribed, but not sent its first message yet */
    struct ble_npl_callout deadline;
} link_t;

static canopy_ble_cfg_t s_cfg;
static uint8_t s_own_addr_type;
static link_t s_link[CANOPY_BLE_MAX_CONNS];
static bond_list_t s_bonds;
static bool s_window;
static int64_t s_window_end_us;
static struct ble_npl_callout s_window_timer;
static struct ble_npl_event s_ev_open, s_ev_clear, s_ev_changed, s_ev_update, s_ev_results;
static canopy_ble_client_t s_next_id;

typedef struct {
    canopy_ble_client_t to;
    uint8_t data[BLE_RESULT_LEN];
} result_t;
static QueueHandle_t s_results;

/* What subscribers were last told. */
static bool s_told_status, s_told_settings;
static ble_status_t s_last_status;
static uint8_t s_last_settings[BLE_SETTINGS_LEN];
static bool s_started;

static portMUX_TYPE s_info_mux = portMUX_INITIALIZER_UNLOCKED;
static canopy_ble_info_t s_info; /* window_left_s is worked out when read */
static int64_t s_info_window_end_us;
static struct {
    canopy_ble_client_t id; /* 0: none */
    uint16_t handle;
} s_log_to[CANOPY_BLE_MAX_CONNS]; /* the clients that may be sent the log, under s_info_mux */

static int on_gap(struct ble_gap_event *ev, void *arg);
static void advertise(void);

/* ---- helpers ---- */

static const char *addr_str(const uint8_t *a, char buf[18])
{
    snprintf(buf, 18, "%02X:%02X:%02X:%02X:%02X:%02X", a[5], a[4], a[3], a[2], a[1], a[0]);
    return buf;
}

static bond_id_t to_bond(const ble_addr_t *a)
{
    bond_id_t b = {.type = a->type};
    memcpy(b.addr, a->val, sizeof b.addr);
    return b;
}

static ble_addr_t to_addr(const bond_id_t *b)
{
    ble_addr_t a = {.type = b->type};
    memcpy(a.val, b->addr, sizeof a.val);
    return a;
}

static link_t *find_link(uint16_t handle)
{
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        if (s_link[i].used && s_link[i].handle == handle) {
            return &s_link[i];
        }
    }
    return NULL;
}

/* Publish the state for other tasks, and tell the app (the blue LED). */
static void publish(void)
{
    int links = 0, secured = 0;
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        links += s_link[i].used;
        secured += s_link[i].used && s_link[i].secured;
    }
    portENTER_CRITICAL(&s_info_mux);
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        const link_t *l = &s_link[i];
        s_log_to[i].id = l->used && l->secured && (l->subs & SUB_LOG) ? l->id : 0;
        s_log_to[i].handle = l->handle;
    }
    s_info.links = links;
    s_info.connected = secured;
    s_info.bonds = s_bonds;
    s_info_window_end_us = s_window ? s_window_end_us : 0;
    portEXIT_CRITICAL(&s_info_mux);
    if (s_cfg.on_link) {
        s_cfg.on_link(s_window, secured);
    }
}

static void drop(uint16_t handle, const char *why)
{
    ESP_LOGW(TAG, "Dropping connection %u: %s", handle, why);
    int rc = ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
    if (rc != 0 && rc != BLE_HS_ENOTCONN && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "Dropping it failed: %d", rc);
    }
}

/* ---- bonds ---- */

static void save_bonds(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, KEY_RECENT, &s_bonds, sizeof s_bonds);
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err != ESP_OK) {
        /* Only the order is lost: the bonds themselves are in NimBLE's store. */
        ESP_LOGE(TAG, "Saving the order of the bonds failed: %s", esp_err_to_name(err));
    }
}

/* The saved order, matched to the bonds NimBLE really holds. */
static void load_bonds(void)
{
    memset(&s_bonds, 0, sizeof s_bonds);
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof s_bonds;
        if (nvs_get_blob(h, KEY_RECENT, &s_bonds, &len) != ESP_OK || len != sizeof s_bonds ||
            s_bonds.n > BOND_SLOTS) {
            memset(&s_bonds, 0, sizeof s_bonds);
        }
        nvs_close(h);
    }
    ble_addr_t peers[BOND_SLOTS];
    bond_id_t stored[BOND_SLOTS];
    int n = 0;
    int rc = ble_store_util_bonded_peers(peers, &n, BOND_SLOTS);
    if (rc != 0) {
        ESP_LOGE(TAG, "Reading the bonds failed: %d", rc);
        return;
    }
    for (int i = 0; i < n; i++) {
        stored[i] = to_bond(&peers[i]);
    }
    if (bond_list_sync(&s_bonds, stored, n)) {
        save_bonds();
    }
    ESP_LOGI(TAG, "%d bonded device(s)", s_bonds.n);
}

static bool bond_connected(const bond_id_t *id, void *arg)
{
    (void)arg;
    ble_addr_t a = to_addr(id);
    struct ble_gap_conn_desc d;
    return ble_gap_conn_find_by_addr(&a, &d) == 0;
}

static void trim_bonds(int keep)
{
    int i;
    while ((i = bond_list_victim(&s_bonds, keep, bond_connected, NULL)) >= 0) {
        bond_id_t old = s_bonds.id[i];
        ble_addr_t a = to_addr(&old);
        char s[18];
        ESP_LOGW(TAG, "More than %d bonds: dropping %s, the least recently connected", keep,
                 addr_str(old.addr, s));
        int rc = ble_store_util_delete_peer(&a);
        if (rc != 0) {
            ESP_LOGE(TAG, "Dropping the bond failed: %d", rc);
            return;
        }
        bond_list_remove(&s_bonds, &old);
        save_bonds();
    }
}

/* NimBLE needs room in its store. With the spare slot this should not happen. */
static int on_store_status(struct ble_store_status_event *ev, void *arg)
{
    (void)arg;
    if (ev->event_code == BLE_STORE_EVENT_OVERFLOW || ev->event_code == BLE_STORE_EVENT_FULL) {
        int before = s_bonds.n;
        trim_bonds(before > 0 ? before - 1 : 0);
        return s_bonds.n < before ? 0 : BLE_HS_ENOMEM;
    }
    return BLE_HS_EUNKNOWN;
}

/* NimBLE stores what a bonded client subscribed to and restores it at the next connection.
 * A client subscribes on every connect (PROTOCOL.md), which then changes nothing, so
 * NimBLE would not report it and the first Status would never go out. So the stored
 * subscriptions to our characteristics are deleted before NimBLE restores them, which it
 * does right after reporting the encryption. The standard Service Changed one stays.
 * (Filtering them in ble_hs_cfg.store_write_cb doesn't work: NimBLE sets that callback
 * again while it starts.) */
static void forget_subscriptions(const ble_addr_t *peer)
{
    const uint16_t ours[] = {s_h_status, s_h_settings, s_h_command, s_h_log};
    for (size_t i = 0; i < sizeof ours / sizeof ours[0]; i++) {
        struct ble_store_key_cccd key = {.peer_addr = *peer, .chr_val_handle = ours[i]};
        int rc = ble_store_delete_cccd(&key);
        if (rc != 0 && rc != BLE_HS_ENOENT) {
            ESP_LOGW(TAG, "Deleting a stored subscription failed: %d", rc);
        }
    }
}

/* After an update that changed the characteristics: tell every bonded client, at its next
 * connection, to look at them again. */
static void announce_layout(void)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_get_u8(h, KEY_LAYOUT, &v) != ESP_OK || v != GATT_LAYOUT) {
        ble_svc_gatt_changed(0x0001, 0xffff);
        if (nvs_set_u8(h, KEY_LAYOUT, GATT_LAYOUT) != ESP_OK || nvs_commit(h) != ESP_OK) {
            ESP_LOGE(TAG, "Saving the layout number failed: clients are told again at the next boot");
        }
        ESP_LOGI(TAG, "The characteristics changed: bonded clients will be told");
    }
    nvs_close(h);
}

/* ---- notifications ---- */

static void settings_message(uint8_t b[BLE_SETTINGS_LEN])
{
    uint16_t v[BLE_SETTINGS_COUNT];
    s_cfg.get_settings(v);
    ble_settings_encode(v, b);
}

static bool notify(const link_t *l, uint16_t attr, const uint8_t *b, uint16_t len)
{
    struct os_mbuf *om = ble_hs_mbuf_from_flat(b, len);
    int rc = om ? ble_gatts_notify_custom(l->handle, attr, om) : BLE_HS_ENOMEM; /* it frees om */
    if (rc != 0 && rc != BLE_HS_ENOTCONN) {
        ESP_LOGW(TAG, "Notifying connection %u failed: %d", l->handle, rc);
    }
    return rc == 0;
}

/* Send what a link has just subscribed to, once it is encrypted with a stored bond. */
static void send_owed(link_t *l)
{
    if (!l->secured) {
        return;
    }
    uint8_t owed = l->owed;
    if (owed & SUB_STATUS) {
        ble_status_t st = {0};
        uint8_t b[BLE_STATUS_LEN];
        s_cfg.get_status(&st);
        ble_status_encode(&st, b);
        if (notify(l, s_h_status, b, sizeof b)) {
            l->owed &= (uint8_t)~SUB_STATUS;
        }
    }
    if (owed & SUB_SETTINGS) {
        uint8_t b[BLE_SETTINGS_LEN];
        settings_message(b);
        if (notify(l, s_h_settings, b, sizeof b)) {
            l->owed &= (uint8_t)~SUB_SETTINGS;
        }
    }
}

/* To every subscriber. One that could not be sent it is owed it: tried at the next update,
 * at most a minute later. */
static void tell_all(uint8_t sub, uint16_t attr, const uint8_t *b, uint16_t len)
{
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        link_t *l = &s_link[i];
        if (l->used && l->secured && (l->subs & sub)) {
            if (notify(l, attr, b, len)) {
                l->owed &= (uint8_t)~sub;
            } else {
                l->owed |= sub;
            }
        }
    }
}

static void on_update(struct ble_npl_event *ev)
{
    (void)ev;
    ble_status_t st = {0};
    s_cfg.get_status(&st);
    if (!s_told_status || !ble_status_same(&st, &s_last_status)) {
        uint8_t b[BLE_STATUS_LEN];
        ble_status_encode(&st, b);
        s_last_status = st;
        s_told_status = true;
        tell_all(SUB_STATUS, s_h_status, b, sizeof b);
    }
    uint8_t set[BLE_SETTINGS_LEN];
    settings_message(set);
    if (!s_told_settings || memcmp(set, s_last_settings, sizeof set) != 0) {
        memcpy(s_last_settings, set, sizeof set);
        s_told_settings = true;
        tell_all(SUB_SETTINGS, s_h_settings, set, sizeof set);
    }
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        if (s_link[i].used && s_link[i].owed) {
            send_owed(&s_link[i]);
        }
    }
    /* Nothing else starts advertising again if a start failed, and the C6 would stay
     * out of reach until a restart. This runs at least once a minute. */
    advertise();
}

static void on_results(struct ble_npl_event *ev)
{
    (void)ev;
    result_t r;
    while (xQueueReceive(s_results, &r, 0) == pdTRUE) {
        for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
            link_t *l = &s_link[i];
            if (l->used && l->secured && l->id == r.to && (l->subs & SUB_COMMAND)) {
                notify(l, s_h_command, r.data, sizeof r.data);
            }
        }
    }
}

/* ---- the GATT service ---- */

static int on_status_read(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)attr;
    (void)arg;
    link_t *l = find_link(conn);
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (!l || !l->secured) { /* encrypted is not enough: it needs a stored bond */
        return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    }
    ble_status_t st = {0};
    uint8_t b[BLE_STATUS_LEN];
    s_cfg.get_status(&st);
    ble_status_encode(&st, b);
    return os_mbuf_append(ctxt->om, b, sizeof b) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int on_settings_read(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)attr;
    (void)arg;
    link_t *l = find_link(conn);
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (!l || !l->secured) {
        return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    }
    uint8_t b[BLE_SETTINGS_LEN];
    settings_message(b);
    return os_mbuf_append(ctxt->om, b, sizeof b) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

/* Commands and log requests. */
static int on_write(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)arg;
    bool log = attr == s_h_log;
    link_t *l = find_link(conn);
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (!l || !l->secured) {
        return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    }
    if (!(l->subs & (log ? SUB_LOG : SUB_COMMAND))) {
        return ATT_ERR_NOT_SUBSCRIBED; /* nobody would hear the answer */
    }
    uint8_t b[BLE_COMMAND_MAX_LEN];
    uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    _Static_assert(BLE_COMMAND_MIN_LEN == BLE_LOG_REQUEST_MIN_LEN, "one check for both");
    if (len < BLE_COMMAND_MIN_LEN) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN; /* no number to answer to */
    }
    len = len < sizeof b ? len : sizeof b; /* a newer client may send more */
    if (os_mbuf_copydata(ctxt->om, 0, len, b) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    (log ? s_cfg.on_log_request : s_cfg.on_command)(l->id, b, len);
    return 0;
}

static const struct ble_gatt_svc_def SERVICES[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &SVC_UUID.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &STATUS_UUID.u,
                .access_cb = on_status_read,
                .val_handle = &s_h_status,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_NOTIFY |
                         BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC,
            },
            {
                .uuid = &SETTINGS_UUID.u,
                .access_cb = on_settings_read,
                .val_handle = &s_h_settings,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_NOTIFY |
                         BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC,
            },
            {
                .uuid = &COMMAND_UUID.u,
                .access_cb = on_write,
                .val_handle = &s_h_command,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_NOTIFY |
                         BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC,
            },
            {
                .uuid = &LOG_UUID.u,
                .access_cb = on_write,
                .val_handle = &s_h_log,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_NOTIFY |
                         BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC,
            },
            {0},
        },
    },
    {
        /* Empty, and must stay last. NimBLE reports the last service as ending at 0xffff
         * whatever it holds, so ours would look unchanged after gaining a characteristic,
         * and BlueZ would keep its old list. */
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &END_UUID.u,
    },
    {0},
};

/* ---- advertising ---- */

static void advertise(void)
{
    if (!ble_hs_synced() || ble_gap_adv_active()) {
        return; /* on_sync starts it */
    }
    int free_links = 0;
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        free_links += !s_link[i].used;
    }
    if (free_links == 0) {
        return; /* starts again when one disconnects */
    }
    /* 3 + 8 + 18 = 29 of the 31 bytes */
    struct ble_hs_adv_fields fields = {
        .flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP,
        .name = (const uint8_t *)CANOPY_BLE_DEVICE_NAME,
        .name_len = sizeof(CANOPY_BLE_DEVICE_NAME) - 1,
        .name_is_complete = 1,
        .uuids128 = &SVC_UUID,
        .num_uuids128 = 1,
        .uuids128_is_complete = 1,
    };
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "set advertising data failed: %d", rc);
        return;
    }
    const struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
    };
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params, on_gap, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "start advertising failed: %d", rc);
    }
}

/* ---- the pairing window ---- */

static void on_open_window(struct ble_npl_event *ev)
{
    (void)ev;
    s_window = true;
    s_window_end_us = esp_timer_get_time() + CANOPY_BLE_WINDOW_S * 1000000LL;
    ble_hs_cfg.sm_sec_lvl = SM_LVL_ALLOW_PAIRING;
    ble_npl_callout_reset(&s_window_timer, ble_npl_time_ms_to_ticks32(CANOPY_BLE_WINDOW_S * 1000));
    ESP_LOGI(TAG, "Pairing window open for %d s", CANOPY_BLE_WINDOW_S);
    publish();
}

/* The minute is over, or a device has paired. */
static void on_close_window(struct ble_npl_event *ev)
{
    (void)ev;
    if (!s_window) {
        return;
    }
    ble_npl_callout_stop(&s_window_timer);
    s_window = false;
    ble_hs_cfg.sm_sec_lvl = SM_LVL_REFUSE_PAIRING;
    ESP_LOGI(TAG, "Pairing window closed");
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        if (s_link[i].used && !s_link[i].secured) {
            drop(s_link[i].handle, "not bonded when the pairing window closed");
        }
    }
    publish();
}

static void on_deadline(struct ble_npl_event *ev)
{
    link_t *l = ble_npl_event_get_arg(ev);
    if (l->used && !l->secured && !s_window) {
        drop(l->handle, "not encrypted with a stored bond in time");
    }
}

static void on_changed(struct ble_npl_event *ev)
{
    (void)ev;
    ble_svc_gatt_changed(0x0001, 0xffff);
}

static void on_clear(struct ble_npl_event *ev)
{
    (void)ev;
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        if (s_link[i].used) {
            s_link[i].secured = false;
            drop(s_link[i].handle, "the bonds are being cleared");
        }
    }
    int rc = ble_store_clear();
    if (rc != 0) {
        ESP_LOGE(TAG, "Clearing the bonds failed: %d", rc);
    }
    load_bonds();
    publish();
}

/* ---- connections ---- */

/* The entry of a connection, made at its first event: with a fast client, encryption can
 * be reported before the connection itself (sdkconfig.defaults). NULL if there is no room. */
static link_t *link_for(uint16_t handle)
{
    link_t *l = find_link(handle);
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS && !l; i++) {
        if (!s_link[i].used) {
            l = &s_link[i];
            l->used = true;
            l->secured = false;
            l->subs = l->owed = 0;
            l->id = ++s_next_id;
            l->handle = handle;
            ble_npl_callout_reset(&l->deadline,
                                  ble_npl_time_ms_to_ticks32(CANOPY_BLE_ENCRYPT_S * 1000));
        }
    }
    return l;
}

static void on_connect(uint16_t handle)
{
    link_t *l = link_for(handle);
    if (!l) {
        drop(handle, "no free connection");
        return;
    }

    struct ble_gap_conn_desc d;
    char s[18] = "?";
    if (ble_gap_conn_find(handle, &d) == 0) {
        addr_str(d.peer_id_addr.val, s);
        /* Ask a device we know to encrypt now, rather than at its first read. Not a device
         * we don't know: its system might show a pairing prompt. Not during the window: it
         * may be pairing again already, and the two requests would collide. */
        struct ble_store_key_sec key = {.peer_addr = d.peer_id_addr};
        struct ble_store_value_sec sec;
        if (!l->secured && !s_window && ble_store_read_peer_sec(&key, &sec) == 0) {
            int rc = ble_gap_security_initiate(handle);
            if (rc != 0 && rc != BLE_HS_EALREADY) {
                ESP_LOGW(TAG, "Asking to encrypt failed: %d", rc);
            }
        }
    }
    ESP_LOGI(TAG, "Connection %u from %s", handle, s);
}

static void on_encrypted(uint16_t handle, int status)
{
    link_t *l = link_for(handle);
    struct ble_gap_conn_desc d;
    if (!l || ble_gap_conn_find(handle, &d) != 0) {
        return;
    }
    if (status != 0) {
        ESP_LOGW(TAG, "Connection %u: encryption or pairing failed: %d", handle, status);
        return; /* the 5 s, or the end of the window, drop it */
    }
    if (!d.sec_state.encrypted || !d.sec_state.bonded) {
        drop(handle, "encrypted without a bond");
        return;
    }
    l->secured = true;
    ble_npl_callout_stop(&l->deadline);
    forget_subscriptions(&d.peer_id_addr);
    char s[18];
    ESP_LOGI(TAG, "Connection %u: %s is bonded and encrypted", handle, addr_str(d.peer_id_addr.val, s));
    bond_id_t id = to_bond(&d.peer_id_addr);
    /* Not on the list: it has just paired (one that pairs again was taken off it).
     * NimBLE's pairing-complete event also comes when a known device reconnects. */
    bool paired = !bond_list_has(&s_bonds, &id);
    if (bond_list_touch(&s_bonds, &id)) {
        save_bonds();
    }
    trim_bonds(BOND_KEEP);
    if (paired) {
        on_close_window(NULL); /* one pairing per triple press (System ADR-013) */
    }
    if (l->owed) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_update);
    }
}

static void on_subscribe(uint16_t handle, uint16_t attr, bool on, bool ended)
{
    uint8_t sub = attr == s_h_status     ? SUB_STATUS
                  : attr == s_h_settings ? SUB_SETTINGS
                  : attr == s_h_command  ? SUB_COMMAND
                  : attr == s_h_log      ? SUB_LOG
                                         : 0;
    link_t *l = !sub ? NULL : ended ? find_link(handle) : link_for(handle);
    if (!l) {
        return;
    }
    if (!on) {
        l->subs &= (uint8_t)~sub;
        l->owed &= (uint8_t)~sub;
        return;
    }
    l->subs |= sub;
    l->owed |= sub & (SUB_STATUS | SUB_SETTINGS); /* the state now, so nothing is missed */
    /* Not from here: NimBLE confirms the subscription after this returns, and a client
     * may drop what comes before that (BlueZ does). */
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_update);
}

static int on_gap(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status == 0) {
            on_connect(ev->connect.conn_handle);
        }
        advertise(); /* a connection stops it; go on while there is room */
        publish();
        break;
    case BLE_GAP_EVENT_DISCONNECT: {
        link_t *l = find_link(ev->disconnect.conn.conn_handle);
        ESP_LOGI(TAG, "Connection %u closed, reason 0x%x", ev->disconnect.conn.conn_handle,
                 ev->disconnect.reason);
        if (l) {
            ble_npl_callout_stop(&l->deadline);
            l->used = l->secured = false;
        }
        advertise();
        publish();
        break;
    }
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        on_encrypted(ev->enc_change.conn_handle, ev->enc_change.status);
        publish();
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        on_subscribe(ev->subscribe.conn_handle, ev->subscribe.attr_handle,
                     ev->subscribe.cur_notify, ev->subscribe.reason == BLE_GAP_SUBSCRIBE_REASON_TERM);
        publish();
        break;
    case BLE_GAP_EVENT_NOTIFY_TX:
        /* The only indication we send is "the characteristics changed" (announce_layout) */
        if (ev->notify_tx.indication && ev->notify_tx.status == BLE_HS_EDONE) {
            ESP_LOGI(TAG, "Connection %u confirmed that the characteristics changed",
                     ev->notify_tx.conn_handle);
        } else if (ev->notify_tx.indication && ev->notify_tx.status != 0) {
            ESP_LOGW(TAG, "Connection %u was not told that the characteristics changed: %d",
                     ev->notify_tx.conn_handle, ev->notify_tx.status);
        }
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* The device lost its side of the bond. Only inside the window: outside it the
         * pairing request is refused before this. */
        struct ble_gap_conn_desc d;
        if (!s_window || ble_gap_conn_find(ev->repeat_pairing.conn_handle, &d) != 0) {
            return BLE_GAP_REPEAT_PAIRING_IGNORE;
        }
        ble_store_util_delete_peer(&d.peer_id_addr);
        bond_id_t id = to_bond(&d.peer_id_addr);
        if (bond_list_remove(&s_bonds, &id)) {
            save_bonds(); /* back at the front once the pairing succeeds */
        }
        ESP_LOGI(TAG, "A bonded device pairs again: its old bond is replaced");
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    default:
        break;
    }
    return 0;
}

/* ---- the stack ---- */

/* Called by the host task once host and controller are in sync. */
static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) {
        rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "no usable BLE address: %d", rc);
        return;
    }
    uint8_t a[6] = {0};
    char s[18];
    ble_hs_id_copy_addr(s_own_addr_type, a, NULL);
    ESP_LOGI(TAG, "Address %s (%s)", addr_str(a, s),
             s_own_addr_type == BLE_OWN_ADDR_PUBLIC ? "public" : "random");
    load_bonds();
    announce_layout();
    advertise();
    publish();
    ESP_LOGI(TAG, "Advertising as \"%s\"", CANOPY_BLE_DEVICE_NAME);
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE stack reset, reason %d", reason);
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run(); /* returns only after nimble_port_stop() */
    nimble_port_freertos_deinit();
}

void ble_store_config_init(void); /* NimBLE has no header for it */

esp_err_t canopy_ble_start(const canopy_ble_cfg_t *cfg)
{
    ESP_RETURN_ON_FALSE(cfg && cfg->get_status && cfg->get_settings && cfg->on_command && cfg->on_log_request,
                        ESP_ERR_INVALID_ARG, TAG, "callbacks missing");
    s_cfg = *cfg;
    s_results = xQueueCreate(RESULT_QUEUE_LEN, sizeof(result_t));
    ESP_RETURN_ON_FALSE(s_results, ESP_ERR_NO_MEM, TAG, "result queue");
    ESP_RETURN_ON_ERROR(nimble_port_init(), TAG, "nimble_port_init");

    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = on_store_status;
    /* LE Secure Connections with bonding, no passkey (PROTOCOL.md, Security) */
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_sec_lvl = SM_LVL_REFUSE_PAIRING;

    struct ble_npl_eventq *q = nimble_port_get_dflt_eventq();
    ble_npl_event_init(&s_ev_open, on_open_window, NULL);
    ble_npl_event_init(&s_ev_clear, on_clear, NULL);
    ble_npl_event_init(&s_ev_changed, on_changed, NULL);
    ble_npl_event_init(&s_ev_update, on_update, NULL);
    ble_npl_event_init(&s_ev_results, on_results, NULL);
    ble_npl_callout_init(&s_window_timer, q, on_close_window, NULL);
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        ble_npl_callout_init(&s_link[i].deadline, q, on_deadline, &s_link[i]);
    }

    ble_svc_gap_init();
    ble_svc_gatt_init();
    /* The range sent with "the characteristics changed": all of them. NimBLE keeps in NVS
     * which clients are still to be told, but the range only in RAM, and after a restart it
     * told them 0-0: nothing changed (found with Windows, which then kept the old layout).
     * Here, before the characteristics are registered, this sets the range and marks nobody. */
    ble_svc_gatt_changed(0x0001, 0xffff);
    ESP_RETURN_ON_FALSE(ble_svc_gap_device_name_set(CANOPY_BLE_DEVICE_NAME) == 0, ESP_FAIL, TAG, "device name");
    ESP_RETURN_ON_FALSE(ble_gatts_count_cfg(SERVICES) == 0 && ble_gatts_add_svcs(SERVICES) == 0,
                        ESP_FAIL, TAG, "GATT service");
    ble_store_config_init(); /* bonds in NVS */

    nimble_port_freertos_init(host_task);
    s_started = true;
    return ESP_OK;
}

void canopy_ble_open_window(void)
{
    if (s_started) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_open);
    }
}

void canopy_ble_update(void)
{
    if (s_started) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_update); /* once, if already queued */
    }
}

void canopy_ble_send_result(canopy_ble_client_t to, const uint8_t result[BLE_RESULT_LEN])
{
    result_t r = {.to = to};
    memcpy(r.data, result, sizeof r.data);
    if (xQueueSend(s_results, &r, 0) != pdTRUE) {
        ESP_LOGE(TAG, "Too many results waiting: one was dropped");
        return;
    }
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_results);
}

/* The connection to send a client the log on; false if it has gone. NimBLE's calls below
 * may be made from any task. A handle is given out again only to a later connection, which
 * takes far longer to encrypt than the moment between this and the call. */
static bool log_handle(canopy_ble_client_t id, uint16_t *handle)
{
    bool found = false;
    portENTER_CRITICAL(&s_info_mux);
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        if (id != 0 && s_log_to[i].id == id) {
            *handle = s_log_to[i].handle;
            found = true;
        }
    }
    portEXIT_CRITICAL(&s_info_mux);
    return found;
}

canopy_ble_sent_t canopy_ble_send_log(canopy_ble_client_t to, const uint8_t *data, size_t len)
{
    uint16_t handle;
    if (!log_handle(to, &handle)) {
        return CANOPY_BLE_GONE;
    }
    if (os_msys_num_free() < LOG_KEEP_FREE) {
        return CANOPY_BLE_FULL;
    }
    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, (uint16_t)len);
    int rc = om ? ble_gatts_notify_custom(handle, s_h_log, om) : BLE_HS_ENOMEM;
    return rc == 0 ? CANOPY_BLE_SENT : rc == BLE_HS_ENOTCONN ? CANOPY_BLE_GONE : CANOPY_BLE_FULL;
}

uint16_t canopy_ble_mtu(canopy_ble_client_t client)
{
    uint16_t handle, mtu = 0;
    if (log_handle(client, &handle)) {
        mtu = ble_att_mtu(handle);
    }
    return mtu ? mtu : BLE_ATT_MTU_DFLT;
}

void canopy_ble_clear_bonds(void)
{
    if (s_started) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_clear);
    }
}

void canopy_ble_tell_changed(void)
{
    if (s_started) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_changed);
    }
}

void canopy_ble_info(canopy_ble_info_t *out)
{
    portENTER_CRITICAL(&s_info_mux);
    *out = s_info;
    int64_t end = s_info_window_end_us;
    portEXIT_CRITICAL(&s_info_mux);
    int64_t left = end - esp_timer_get_time();
    out->window_left_s = left > 0 ? (int)((left + 999999) / 1000000) : 0;
}
