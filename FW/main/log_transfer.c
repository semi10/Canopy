/* Sending the flash log over BLE (see log_transfer.h). */
#include "log_transfer.h"

#include <string.h>

#include "ble_log.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "flashlog.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "log_transfer";

#define REQUESTS_WAITING 4
#define STACK 4096
#define PRIO 2       /* below everything that waters or answers */
#define RETRY_MS 10  /* the BLE buffers are full: wait for some to go out */

_Static_assert(BLE_LOG_REC_SIZE == FLASHLOG_REC_SIZE, "a record goes out as it is in flash");

typedef struct {
    canopy_ble_client_t from;
    uint8_t len;
    uint8_t data[BLE_LOG_REQUEST_LEN];
} request_t;

typedef struct {
    bool active;
    canopy_ble_client_t to;
    uint8_t number;
    uint32_t next; /* the next sequence number wanted */
    uint32_t left; /* records still to send at most; UINT32_MAX: all */
    uint32_t sent;
    bool ending;   /* only the end message is left */
    ble_code_t code;
    int64_t start_us;
} transfer_t;

static QueueHandle_t s_requests;
static transfer_t s_t[CANOPY_BLE_MAX_CONNS]; /* the task's own */

static void finish(transfer_t *t, ble_code_t code)
{
    t->ending = true;
    t->code = code;
}

/* Send what is next. False: the buffers are full, nothing was sent. */
static bool step(transfer_t *t)
{
    static flashlog_rec_t rec[BLE_LOG_BATCH_MAX];
    static uint8_t msg[BLE_LOG_BATCH_HEADER + BLE_LOG_BATCH_MAX * BLE_LOG_REC_SIZE];
    int n = 0;
    size_t len;

    if (!t->ending) {
        uint32_t max = (uint32_t)ble_log_batch_size(canopy_ble_mtu(t->to));
        n = flashlog_read(t->next, rec, (int)(t->left < max ? t->left : max));
        if (n < 0) {
            finish(t, flashlog_available() ? BLE_CODE_FLASH : BLE_CODE_LOG_UNAVAILABLE);
        } else if (n == 0) {
            finish(t, BLE_CODE_OK); /* past the newest */
        }
    }
    if (t->ending) {
        uint32_t oldest, newest, capacity;
        flashlog_range(&oldest, &newest, &capacity);
        ble_log_end_encode(t->number, t->code, t->sent, newest, msg);
        len = BLE_LOG_END_LEN;
    } else {
        ble_log_batch_header(t->number, (uint8_t)n, msg);
        for (int i = 0; i < n; i++) {
            flashlog_rec_encode(&rec[i], msg + BLE_LOG_BATCH_HEADER + i * BLE_LOG_REC_SIZE);
        }
        len = BLE_LOG_BATCH_HEADER + (size_t)n * BLE_LOG_REC_SIZE;
    }

    switch (canopy_ble_send_log(t->to, msg, len)) {
    case CANOPY_BLE_FULL:
        return false;
    case CANOPY_BLE_GONE:
        ESP_LOGI(TAG, "The client left after %lu records", (unsigned long)t->sent);
        t->active = false;
        return true;
    case CANOPY_BLE_SENT:
        break;
    }
    if (t->ending) {
        ESP_LOGI(TAG, "%lu records sent in %lld ms, code %d", (unsigned long)t->sent,
                 (long long)((esp_timer_get_time() - t->start_us) / 1000), t->code);
        t->active = false;
        return true;
    }
    t->sent += (uint32_t)n;
    t->next = rec[n - 1].seq + 1;
    if (t->left != UINT32_MAX) {
        t->left -= (uint32_t)n;
    }
    if (t->left == 0) {
        finish(t, BLE_CODE_OK);
    }
    return true;
}

/* Send only the end message; waits for room, but not for long. */
static void send_end(transfer_t *t, ble_code_t code)
{
    finish(t, code);
    for (int i = 0; i < 100 && !step(t); i++) {
        vTaskDelay(pdMS_TO_TICKS(RETRY_MS));
    }
    t->active = false;
}

static void handle(const request_t *q)
{
    ble_log_request_t r;
    ble_code_t code = ble_log_request_decode(q->data, q->len, &r);
    transfer_t *mine = NULL, *free_slot = NULL;
    for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
        if (s_t[i].active && s_t[i].to == q->from) {
            mine = &s_t[i];
        } else if (!s_t[i].active) {
            free_slot = &s_t[i];
        }
    }
    transfer_t t = {.active = true, .to = q->from, .number = r.number, .next = r.from,
                    .left = r.count ? r.count : UINT32_MAX, .start_us = esp_timer_get_time()};
    if (code != BLE_CODE_OK) {
        send_end(&t, code); /* a running transfer goes on */
        return;
    }
    if (mine) {
        send_end(mine, BLE_CODE_LOG_REPLACED);
        free_slot = mine;
    }
    if (r.op == BLE_LOG_CANCEL) {
        return;
    }
    if (!free_slot) { /* a client that has just left still holds it */
        send_end(&t, BLE_CODE_BUSY);
        return;
    }
    *free_slot = t;
}

static void task(void *arg)
{
    (void)arg;
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        request_t q;
        if (xQueueReceive(s_requests, &q, wait) == pdTRUE) {
            handle(&q);
        }
        bool any = false, moved = false;
        for (int i = 0; i < CANOPY_BLE_MAX_CONNS; i++) {
            if (s_t[i].active) {
                moved |= step(&s_t[i]);
                any |= s_t[i].active;
            }
        }
        wait = !any ? portMAX_DELAY : moved ? 0 : pdMS_TO_TICKS(RETRY_MS);
    }
}

void log_transfer_request(canopy_ble_client_t from, const uint8_t *data, size_t len)
{
    request_t q = {.from = from, .len = (uint8_t)(len < sizeof q.data ? len : sizeof q.data)};
    memcpy(q.data, data, q.len);
    if (xQueueSend(s_requests, &q, 0) != pdTRUE) {
        uint8_t end[BLE_LOG_END_LEN];
        ble_log_end_encode(data[1], BLE_CODE_BUSY, 0, 0, end);
        canopy_ble_send_log(from, end, sizeof end); /* if there is room for it */
    }
}

esp_err_t log_transfer_start(void)
{
    s_requests = xQueueCreate(REQUESTS_WAITING, sizeof(request_t));
    ESP_RETURN_ON_FALSE(s_requests, ESP_ERR_NO_MEM, TAG, "queue");
    ESP_RETURN_ON_FALSE(xTaskCreate(task, "ble_log", STACK, NULL, PRIO, NULL) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "task");
    return ESP_OK;
}
