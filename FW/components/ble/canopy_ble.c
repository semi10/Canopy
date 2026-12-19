#include "canopy_ble.h"

#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"

static const char *TAG = "ble";
static uint8_t s_own_addr_type;

static void start_advertising(void)
{
    struct ble_hs_adv_fields fields = {
        .flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP,
        .name = (const uint8_t *)CANOPY_BLE_DEVICE_NAME,
        .name_len = sizeof(CANOPY_BLE_DEVICE_NAME) - 1,
        .name_is_complete = 1,
    };
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "set advertising data failed: %d", rc);
        return;
    }

    /* Non-connectable until Phase 5 adds bonding and the pairing window. */
    const struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_NON,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
    };
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params, NULL, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "start advertising failed: %d", rc);
        return;
    }
    ESP_LOGI(TAG, "Advertising as \"%s\"", CANOPY_BLE_DEVICE_NAME);
}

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
    ble_hs_id_copy_addr(s_own_addr_type, a, NULL);
    ESP_LOGI(TAG, "Address %02X:%02X:%02X:%02X:%02X:%02X (%s)", a[5], a[4], a[3], a[2], a[1], a[0],
             s_own_addr_type == BLE_OWN_ADDR_PUBLIC ? "public" : "random");

    start_advertising();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE stack reset, reason %d", reason);
}

static void host_task(void *arg)
{
    nimble_port_run(); /* returns only after nimble_port_stop() */
    nimble_port_freertos_deinit();
}

esp_err_t canopy_ble_start(void)
{
    ESP_RETURN_ON_ERROR(nimble_port_init(), TAG, "nimble_port_init");

    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;

    ble_svc_gap_init();
    ESP_RETURN_ON_FALSE(ble_svc_gap_device_name_set(CANOPY_BLE_DEVICE_NAME) == 0, ESP_FAIL, TAG, "device name");

    nimble_port_freertos_init(host_task);
    return ESP_OK;
}
