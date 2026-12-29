/* Log commands (FW task 4.1, FW ADR-010): read the flash log; reformat it when it is
 * unavailable (task 4.6); fill, erase and fail it for tests. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "esp_timer.h"
#include "flashlog.h"
#include "settings.h"

static const char *TAG = "cmd_log";

#define CHUNK 16          /* records read at once */
#define SHOW_DEFAULT 20
#define SHOW_MAX 500
#define FILL_MAX 40000

static void print_time(const flashlog_rec_t *r)
{
    if (r->flags & FLASHLOG_FLAG_UNSYNCED) {
        printf("%10lu s since boot ", (unsigned long)r->time);
        return;
    }
    time_t t = (time_t)r->time;
    struct tm tm;
    gmtime_r(&t, &tm);
    printf("%04d-%02d-%02d %02d:%02d:%02dZ ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
           tm.tm_hour, tm.tm_min, tm.tm_sec);
}

static void print_rec(const flashlog_rec_t *r)
{
    printf("#%-7lu ", (unsigned long)r->seq);
    print_time(r);
    printf("%s", flashlog_type_name(r->type));
    uint16_t value = (uint16_t)(r->data >> 16); /* bytes 2-3 */
    switch ((flashlog_type_t)r->type) {
    case FLASHLOG_SAMPLE:
        if (flashlog_sample_pct(r->data) >= 0) {
            printf(": %d %% (%u mV), %s", flashlog_sample_pct(r->data), flashlog_sample_mv(r->data),
                   flashlog_status_name(flashlog_status(r)));
        } else if (flashlog_sample_mv(r->data)) {
            printf(": no %% (%u mV), %s", flashlog_sample_mv(r->data),
                   flashlog_status_name(flashlog_status(r)));
        } else {
            printf(": read failed, %s", flashlog_status_name(flashlog_status(r)));
        }
        break;
    case FLASHLOG_BOOT:
        printf(": %s reset", flashlog_reset_name(r->data));
        break;
    case FLASHLOG_TIME_SET:
        printf(": at %lu s since boot", (unsigned long)r->data);
        break;
    case FLASHLOG_TIME_JUMP:
        printf(": %+ld s", (long)(int32_t)r->data);
        break;
    case FLASHLOG_SETTING: {
        uint8_t id = (uint8_t)r->data;
        printf(": %s = %u", id < SETTING_COUNT ? setting_info((setting_id_t)id)->key : "?", value);
        break;
    }
    case FLASHLOG_CALIBRATION:
        printf(": %s point ", (r->data & 0xFF) ? "wet" : "dry");
        if (value) {
            printf("%u mV", value);
        } else {
            printf("cleared");
        }
        break;
    case FLASHLOG_MANUAL_START:
    case FLASHLOG_MANUAL_STOP:
    case FLASHLOG_AUTO_STOPPED:
    case FLASHLOG_FAULT_ACK:
        printf(" (by %s)", flashlog_by_name(r->data));
        break;
    case FLASHLOG_SETTINGS_RESET:
        printf(r->data ? " (NVS erased)" : " (settings missing: a new C6, or NVS lost them)");
        break;
    case FLASHLOG_TEST:
        printf(" %lu", (unsigned long)r->data);
        break;
    default:
        break;
    }
    printf("\n");
}

static void show_from(uint32_t from, uint32_t n)
{
    static flashlog_rec_t buf[CHUNK]; /* the console task's stack is small */
    while (n > 0) {
        int got = flashlog_read(from, buf, n < CHUNK ? (int)n : CHUNK);
        if (got < 0) {
            printf("Reading the log failed\n");
        }
        if (got <= 0) {
            break;
        }
        for (int i = 0; i < got; i++) {
            print_rec(&buf[i]);
        }
        from = buf[got - 1].seq + 1;
        n -= (uint32_t)got;
    }
}

static bool parse_u32(const char *s, uint32_t lo, uint32_t hi, uint32_t *out)
{
    char *end;
    unsigned long v = strtoul(s, &end, 10);
    if (*s == '\0' || *end != '\0' || v < lo || v > hi) {
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

/* Walk the whole log: holes in the sequence numbers, and test records out of step. */
static int check_log(void)
{
    static flashlog_rec_t buf[CHUNK];
    uint32_t oldest, newest, cap;
    flashlog_range(&oldest, &newest, &cap);
    uint32_t n = 0, holes = 0, steps = 0, types[8] = {0};
    flashlog_rec_t prev = {0};
    uint32_t from = oldest;
    int64_t t0 = esp_timer_get_time();
    bool failed = false;
    for (;;) {
        int got = flashlog_read(from, buf, CHUNK);
        if (got < 0) {
            printf("Reading the log failed after %lu records\n", (unsigned long)n);
            failed = true;
        }
        if (got <= 0) {
            break;
        }
        for (int i = 0; i < got; i++) {
            const flashlog_rec_t *r = &buf[i];
            if (n > 0 && r->seq != prev.seq + 1) {
                printf("Hole: #%lu then #%lu\n", (unsigned long)prev.seq, (unsigned long)r->seq);
                holes++;
            }
            /* A `log fill` numbers its records 1, 2, 3...: each next one is +1. */
            if (n > 0 && r->type == FLASHLOG_TEST && prev.type == FLASHLOG_TEST && r->data != 1 &&
                r->data != prev.data + 1) {
                printf("Test records out of step: #%lu is %lu, #%lu is %lu\n", (unsigned long)prev.seq,
                       (unsigned long)prev.data, (unsigned long)r->seq, (unsigned long)r->data);
                steps++;
            }
            types[r->type == FLASHLOG_TEST ? 1 : r->type == FLASHLOG_BOOT ? 2 : 0]++;
            prev = *r;
            n++;
        }
        from = buf[got - 1].seq + 1;
    }
    printf("Checked %lu records (%lu-%lu) in %lld ms: %lu test, %lu boot, %lu other; "
           "%lu holes, %lu test records out of step\n",
           (unsigned long)n, (unsigned long)oldest, (unsigned long)newest,
           (long long)((esp_timer_get_time() - t0) / 1000), (unsigned long)types[1],
           (unsigned long)types[2], (unsigned long)types[0], (unsigned long)holes,
           (unsigned long)steps);
    return failed || holes || steps || (n && n != newest - oldest + 1) ? 1 : 0;
}

static int usage(void)
{
    printf("usage:\n"
           "  log                 the newest %d records\n"
           "  log <n>             the newest n records (1-%d)\n"
           "  log from <seq> [n]  n records from seq on (default %d)\n"
           "  log check           walk the whole log: holes, test records out of step\n"
           "  log fill <n>        tests only: append n test records (1-%d)\n"
           "  log erase           tests only: erase the log (the sequence numbers go on)\n"
           "  log reinit          only while the log is unavailable: reformat it (from record 1)\n"
           "  log fail            tests only: make the log unavailable, as if it could not be opened\n",
           SHOW_DEFAULT, SHOW_MAX, SHOW_DEFAULT, FILL_MAX);
    return 1;
}

static int cmd_log(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "reinit") == 0) {
        esp_err_t err = flashlog_reinit();
        app_refresh();
        if (err == ESP_OK) {
            printf("Log reformatted: it starts again from record 1\n");
        } else if (err == ESP_ERR_INVALID_STATE && flashlog_available()) {
            printf("Refused: the log is available (reinit is only for a log that cannot be opened)\n");
        } else {
            printf("Reinit failed: %s\n", esp_err_to_name(err));
        }
        return err == ESP_OK ? 0 : 1;
    }
    if (argc == 2 && strcmp(argv[1], "fail") == 0) {
        flashlog_test_fail();
        app_refresh();
        printf("Log unavailable (test): `log reinit` reformats it, a reboot opens it again\n");
        return 0;
    }
    if (!flashlog_available()) {
        printf("Log unavailable: it could not be opened at boot. `log reinit` reformats it "
               "(its records are lost)\n");
        return 1;
    }

    uint32_t oldest, newest, cap;
    flashlog_range(&oldest, &newest, &cap);
    uint32_t n = SHOW_DEFAULT;

    if (argc >= 2 && strcmp(argv[1], "fill") == 0) {
        if (argc != 3 || !parse_u32(argv[2], 1, FILL_MAX, &n)) {
            return usage();
        }
        int64_t t0 = esp_timer_get_time();
        for (uint32_t i = 0; i < n; i++) {
            if (flashlog_append(FLASHLOG_TEST, 0, i + 1, NULL) != ESP_OK) {
                printf("Stopped after %lu records: a write failed\n", (unsigned long)i);
                return 1;
            }
        }
        flashlog_range(&oldest, &newest, &cap);
        printf("Appended %lu test records in %lld ms; the log holds %lu-%lu\n", (unsigned long)n,
               (long long)((esp_timer_get_time() - t0) / 1000), (unsigned long)oldest,
               (unsigned long)newest);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "check") == 0) {
        return check_log();
    }
    if (argc == 2 && strcmp(argv[1], "erase") == 0) {
        esp_err_t err = flashlog_erase();
        printf(err == ESP_OK ? "Log erased\n" : "Erase failed\n");
        return err == ESP_OK ? 0 : 1;
    }

    uint32_t from;
    if (argc >= 3 && strcmp(argv[1], "from") == 0) {
        if (argc > 4 || !parse_u32(argv[2], 1, UINT32_MAX, &from) ||
            (argc == 4 && !parse_u32(argv[3], 1, SHOW_MAX, &n))) {
            return usage();
        }
    } else if (argc == 2) {
        if (!parse_u32(argv[1], 1, SHOW_MAX, &n)) {
            return usage();
        }
        from = newest >= n ? newest - n + 1 : 1;
    } else if (argc == 1) {
        from = newest >= n ? newest - n + 1 : 1;
    } else {
        return usage();
    }
    if (newest == 0) {
        printf("Log empty (holds up to %lu records)\n", (unsigned long)cap);
        return 0;
    }
    printf("Log holds records %lu-%lu (%lu of up to %lu)\n", (unsigned long)oldest,
           (unsigned long)newest, (unsigned long)(newest - oldest + 1), (unsigned long)cap);
    show_from(from, n);
    return 0;
}

esp_err_t cmd_log_register(void)
{
    static const esp_console_cmd_t cmd = {
        .command = "log", .help = "Read the flash log; reformat it if unavailable; fill, erase or fail it for tests",
        .hint = "[<n> | from <seq> [n] | check | fill <n> | erase]", .func = cmd_log,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmd), TAG, "register log");
    return ESP_OK;
}
