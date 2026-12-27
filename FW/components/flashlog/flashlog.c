/* The flash log on the `log` partition (see flashlog.h). */
#include "flashlog.h"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "flashlog_ring.h"

static const char *TAG = "flashlog";

#define PARTITION_SUBTYPE 0x40 /* partitions.csv, FW ADR-003 */

static const esp_partition_t *s_part;
static SemaphoreHandle_t s_lock;
static flashlog_ring_t s_ring;
static flashlog_time_fn_t s_time_fn;

static int part_read(void *ctx, uint32_t off, void *buf, uint32_t len)
{
    return esp_partition_read(ctx, off, buf, len) == ESP_OK ? 0 : -1;
}

static int part_write(void *ctx, uint32_t off, const void *buf, uint32_t len)
{
    return esp_partition_write(ctx, off, buf, len) == ESP_OK ? 0 : -1;
}

static int part_erase(void *ctx, uint32_t sector)
{
    return esp_partition_erase_range(ctx, sector * FLASHLOG_SECTOR_SIZE, FLASHLOG_SECTOR_SIZE) ==
                   ESP_OK
               ? 0
               : -1;
}

static void uptime_time(uint32_t *time, bool *synced)
{
    *time = (uint32_t)(esp_timer_get_time() / 1000000);
    *synced = false;
}

esp_err_t flashlog_init(void)
{
    ESP_RETURN_ON_FALSE(s_lock == NULL, ESP_ERR_INVALID_STATE, TAG, "already started");
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, PARTITION_SUBTYPE, "log");
    ESP_RETURN_ON_FALSE(s_part, ESP_ERR_NOT_FOUND, TAG, "no `log` partition");
    uint32_t sectors = s_part->size / FLASHLOG_SECTOR_SIZE;
    ESP_RETURN_ON_FALSE(sectors >= 2 && sectors <= FLASHLOG_MAX_SECTORS, ESP_ERR_INVALID_SIZE, TAG,
                        "`log` partition is %lu bytes", (unsigned long)s_part->size);
    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "mutex");
    if (!s_time_fn) {
        s_time_fn = uptime_time;
    }

    flashlog_flash_t f = {.ctx = (void *)s_part, .read = part_read, .write = part_write,
                          .erase_sector = part_erase, .sectors = sectors};
    int64_t t0 = esp_timer_get_time();
    int err = flashlog_ring_open(&s_ring, &f);
    ESP_RETURN_ON_FALSE(err == 0, ESP_FAIL, TAG, "reading the log failed");
    ESP_LOGI(TAG, "Log ready: records %lu-%lu (of %lu), opened in %lld ms",
             (unsigned long)s_ring.oldest_seq, (unsigned long)s_ring.newest_seq,
             (unsigned long)flashlog_ring_capacity(&s_ring),
             (long long)((esp_timer_get_time() - t0) / 1000));
    return ESP_OK;
}

void flashlog_set_time_source(flashlog_time_fn_t fn)
{
    s_time_fn = fn ? fn : uptime_time;
}

esp_err_t flashlog_append(uint8_t type, uint8_t flags, uint32_t data, uint32_t *seq)
{
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_INVALID_STATE, TAG, "not started");
    uint32_t t;
    bool synced;
    s_time_fn(&t, &synced);
    flashlog_rec_t rec = {.time = t, .data = data, .type = type,
                          .flags = (uint8_t)((flags & ~FLASHLOG_FLAG_UNSYNCED) |
                                             (synced ? 0 : FLASHLOG_FLAG_UNSYNCED))};
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int err = flashlog_ring_append(&s_ring, &rec);
    xSemaphoreGive(s_lock);
    if (err) {
        ESP_LOGE(TAG, "Writing a %s record failed", flashlog_type_name(type));
        return ESP_FAIL;
    }
    if (seq) {
        *seq = rec.seq;
    }
    return ESP_OK;
}

int flashlog_read(uint32_t from, flashlog_rec_t *out, int max)
{
    if (!s_lock) {
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = flashlog_ring_read(&s_ring, from, out, max);
    xSemaphoreGive(s_lock);
    return n < 0 ? 0 : n;
}

void flashlog_range(uint32_t *oldest, uint32_t *newest, uint32_t *capacity)
{
    if (!s_lock) {
        *oldest = *newest = *capacity = 0;
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *oldest = s_ring.oldest_seq;
    *newest = s_ring.newest_seq;
    *capacity = flashlog_ring_capacity(&s_ring);
    xSemaphoreGive(s_lock);
}

esp_err_t flashlog_erase(void)
{
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_INVALID_STATE, TAG, "not started");
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int err = flashlog_ring_erase_all(&s_ring);
    xSemaphoreGive(s_lock);
    ESP_RETURN_ON_FALSE(err == 0, ESP_FAIL, TAG, "erase failed");
    ESP_LOGW(TAG, "Log erased");
    return flashlog_append(FLASHLOG_LOG_ERASED, 0, 0, NULL);
}
