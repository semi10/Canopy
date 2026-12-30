/* IR commands: test frames to check the IR LED with a receiver (FW task 1.9),
 * and Electra AC frames (FW Phase 6). */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "ir.h"
#include "ir_codec.h"
#include "ir_electra.h"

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
           "  ir burst <ms>         continuous carrier, 1-%d ms\n"
           "  ir ac <mode> <temp> <fan> [swing] [power]\n"
           "                        AC frame: cool|heat|auto|dry|fan|off, %d-%d C,\n"
           "                        low|med|high|auto; `power` switches the AC on or off\n"
           "  ir code <hex>         AC frame from its 34-bit code\n",
           BURST_MAX_MS, IR_ELECTRA_TEMP_MIN, IR_ELECTRA_TEMP_MAX);
    return 1;
}

typedef struct {
    const char *name;
    int value;
} name_t;

static bool find_name(const name_t *names, size_t n, const char *s, int *out)
{
    for (size_t i = 0; i < n; i++) {
        if (strcmp(names[i].name, s) == 0) {
            *out = names[i].value;
            return true;
        }
    }
    return false;
}

static bool parse_ac(int argc, char **argv, ir_electra_t *ac)
{
    static const name_t modes[] = {
        {"cool", IR_ELECTRA_COOL}, {"heat", IR_ELECTRA_HEAT}, {"auto", IR_ELECTRA_AUTO},
        {"dry", IR_ELECTRA_DRY},   {"fan", IR_ELECTRA_FAN},   {"off", IR_ELECTRA_OFF},
    };
    static const name_t fans[] = {
        {"low", IR_ELECTRA_FAN_LOW},   {"med", IR_ELECTRA_FAN_MED},
        {"high", IR_ELECTRA_FAN_HIGH}, {"auto", IR_ELECTRA_FAN_AUTO},
    };
    int mode, fan;
    long temp;
    if (argc < 5 || argc > 7 ||
        !find_name(modes, sizeof(modes) / sizeof(modes[0]), argv[2], &mode) ||
        !parse_long(argv[3], IR_ELECTRA_TEMP_MIN, IR_ELECTRA_TEMP_MAX, &temp) ||
        !find_name(fans, sizeof(fans) / sizeof(fans[0]), argv[4], &fan)) {
        return false;
    }
    *ac = (ir_electra_t){.mode = (ir_electra_mode_t)mode, .fan = (ir_electra_fan_t)fan,
                         .temp_c = (uint8_t)temp};
    for (int i = 5; i < argc; i++) {
        if (strcmp(argv[i], "swing") == 0) {
            ac->swing = true;
        } else if (strcmp(argv[i], "power") == 0) {
            ac->power_toggle = true;
        } else {
            return false;
        }
    }
    return true;
}

static int send_electra(uint64_t code)
{
    uint32_t raw[IR_ELECTRA_RAW_MAX];
    size_t n = ir_electra_encode(code, raw);
    if (n == 0 || ir_send_raw(raw, n) != ESP_OK) {
        return 1;
    }
    /* in two parts: the console's printf may not take 64-bit values */
    printf("Sent AC code 0x%lx%08lx\n", (unsigned long)(code >> 32),
           (unsigned long)(code & 0xFFFFFFFFu));
    return 0;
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

    if (argc >= 2 && strcmp(argv[1], "ac") == 0) {
        ir_electra_t ac;
        return parse_ac(argc, argv, &ac) ? send_electra(ir_electra_code(&ac)) : usage();
    }

    if (argc == 3 && strcmp(argv[1], "code") == 0) {
        char *end;
        unsigned long long code = strtoull(argv[2], &end, 16);
        if (argv[2][0] == '\0' || *end != '\0' || code >> IR_ELECTRA_BITS != 0) {
            return usage();
        }
        return send_electra(code);
    }
    return usage();
}

esp_err_t cmd_ir_register(void)
{
    static const esp_console_cmd_t cmd = {
        .command = "ir", .help = "Send IR test frames (run `ir` for the options)",
        .hint = "nec <addr> <cmd> | burst <ms> | ac ... | code <hex>", .func = cmd_ir,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmd), TAG, "register ir");
    return ESP_OK;
}
