/* The C6's clock (see clock.h). */
#include "clock.h"

#include <sys/time.h>
#include <time.h>

#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_rtc_time.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "clock";

#define REFRESH_US (60 * 1000000LL)

/* Survives every reset but a power-on (FW ADR-010). */
static RTC_NOINIT_ATTR clock_anchor_t s_anchor;

static SemaphoreHandle_t s_lock;   /* orders sets and anchor refreshes */
static volatile bool s_set;        /* the system clock holds real time */
static bool s_kept;
static esp_timer_handle_t s_refresh;

static uint64_t system_us(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000000u + (uint64_t)tv.tv_usec;
}

static void system_set_us(uint64_t unix_us)
{
    struct timeval tv = {.tv_sec = (time_t)(unix_us / 1000000u), .tv_usec = (suseconds_t)(unix_us % 1000000u)};
    settimeofday(&tv, NULL);
}

/* Under s_lock. */
static void refresh_anchor(void)
{
    if (s_set) {
        uint64_t rtc = esp_rtc_get_time_us();
        clock_anchor_make(&s_anchor, system_us(), rtc);
    } else {
        clock_anchor_clear(&s_anchor);
    }
}

static void on_refresh(void *arg)
{
    (void)arg;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    refresh_anchor();
    xSemaphoreGive(s_lock);
}

static void log_time(const char *what, uint64_t unix_us)
{
    time_t t = (time_t)(unix_us / 1000000u);
    struct tm tm;
    gmtime_r(&t, &tm);
    ESP_LOGI(TAG, "%s %04d-%02d-%02d %02d:%02d:%02dZ", what, tm.tm_year + 1900, tm.tm_mon + 1,
             tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
}

esp_err_t clock_init(void)
{
    ESP_RETURN_ON_FALSE(s_lock == NULL, ESP_ERR_INVALID_STATE, TAG, "already started");
    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "mutex");

    esp_reset_reason_t why = esp_reset_reason();
    uint64_t unix_us;
    if (why != ESP_RST_POWERON && clock_anchor_restore(&s_anchor, esp_rtc_get_time_us(), &unix_us)) {
        system_set_us(unix_us);
        s_set = true;
        s_kept = true;
        log_time("Clock kept across the reset:", unix_us);
    } else {
        ESP_LOGI(TAG, "Clock not set (%s)", why == ESP_RST_POWERON ? "power-on" : "no valid anchor");
    }
    refresh_anchor();

    const esp_timer_create_args_t a = {.callback = on_refresh, .name = "clock_anchor"};
    ESP_RETURN_ON_ERROR(esp_timer_create(&a, &s_refresh), TAG, "timer");
    return esp_timer_start_periodic(s_refresh, REFRESH_US);
}

bool clock_now_us(uint64_t *unix_us)
{
    if (!s_set) {
        return false;
    }
    *unix_us = system_us();
    return true;
}

bool clock_now(uint32_t *unix_s)
{
    uint64_t us;
    if (!clock_now_us(&us)) {
        return false;
    }
    *unix_s = (uint32_t)(us / 1000000u);
    return true;
}

clock_set_result_t clock_set(uint32_t unix_s)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    clock_set_result_t r = clock_rule(s_set, s_set ? (int64_t)system_us() : 0, unix_s);
    if (r.kind != CLOCK_SET_REFUSED) {
        system_set_us((uint64_t)unix_s * 1000000u);
        s_set = true; /* after the system clock, so a reader never sees 1970 as set */
        refresh_anchor();
    }
    xSemaphoreGive(s_lock);
    return r;
}

bool clock_kept_at_boot(void)
{
    return s_kept;
}

uint32_t clock_uptime_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

void clock_log_time(uint32_t *time, bool *synced)
{
    *synced = clock_now(time);
    if (!*synced) {
        *time = clock_uptime_s();
    }
}
