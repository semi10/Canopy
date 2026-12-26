/* IR commands (FW task 1.9): test frames to check the IR LED with a receiver. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "ir.h"
#include "ir_codec.h"

static const char *TAG = "cmd_ir";

#define BURST_MAX_MS 1000

static bool parse_long(const char *s, long min, long max, long *out)
{
    char *end;
    long v = strtol(s, &end, 0);
    if (*s == '\0' || *end != '\0' || v < min || v > max) {
        return false;
    }
    *out = v;
    return true;
}

static int usage(void)
{
    printf("usage:\n"
           "  ir nec <addr> <cmd>   NEC frame, 0-255 each (0x.. accepted)\n"
           "  ir burst <ms>         continuous carrier, 1-%d ms\n", BURST_MAX_MS);
    return 1;
}

static int cmd_ir(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "nec") == 0) {
        long addr, cmd;
        if (!parse_long(argv[2], 0, 255, &addr) || !parse_long(argv[3], 0, 255, &cmd)) {
            return usage();
        }
        uint32_t raw[IR_NEC_RAW_LEN];
        size_t n = ir_nec_encode((uint8_t)addr, (uint8_t)cmd, raw);
        uint32_t total = 0;
        for (size_t k = 0; k < n; k++) {
            total += raw[k];
        }
        if (ir_send_raw(raw, n) != ESP_OK) {
            return 1;
        }
        printf("Sent NEC addr 0x%02lx cmd 0x%02lx: %u durations, %lu us\n", addr, cmd,
               (unsigned)n, (unsigned long)total);
        return 0;
    }

    if (argc == 3 && strcmp(argv[1], "burst") == 0) {
        long ms;
        if (!parse_long(argv[2], 1, BURST_MAX_MS, &ms)) {
            return usage();
        }
        const uint32_t raw[1] = {(uint32_t)ms * 1000u};
        if (ir_send_raw(raw, 1) != ESP_OK) {
            return 1;
        }
        printf("Sent %ld ms of carrier\n", ms);
        return 0;
    }
    return usage();
}

esp_err_t cmd_ir_register(void)
{
    static const esp_console_cmd_t cmd = {
        .command = "ir", .help = "Send IR test frames (run `ir` for the options)",
        .hint = "nec <addr> <cmd> | burst <ms>", .func = cmd_ir,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmd), TAG, "register ir");
    return ESP_OK;
}
