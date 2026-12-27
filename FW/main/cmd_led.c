/* LED commands (FW tasks 1.7, 1.8). An RGB command takes the LED from the app task
 * (moisture and fault, task 3.6) until `led auto` hands it back. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "leds.h"
#include "app.h"

static const char *TAG = "cmd_led";

#define SWEEP_STEP_MS 300
#define DEFAULT_CRITICAL 55 /* % : the watering default (System ADR-007) */

static bool parse_u8(const char *s, long max, uint8_t *out)
{
    char *end;
    long v = strtol(s, &end, 0);
    if (*s == '\0' || *end != '\0' || v < 0 || v > max) {
        return false;
    }
    *out = (uint8_t)v;
    return true;
}

static int usage(void)
{
    printf("usage:\n"
           "  led blue off|on|blink        blink is 2 Hz (pairing window)\n"
           "  led rgb <r> <g> <b> | off    fixed colour, 0-255, unscaled\n"
           "  led moist <pct> [critical]   gradient colour (critical default %d)\n"
           "  led sweep [critical]         gradient from 100 %% down to 0 %%, %d ms a step\n"
           "  led fault                    red blinking at 1 Hz\n"
           "  led white                    steady dim white (no valid %%)\n"
           "  led auto                     RGB back to the app (moisture, fault)\n"
           "Every RGB command but `auto` keeps the RGB LED until `led auto`.\n",
           DEFAULT_CRITICAL, SWEEP_STEP_MS);
    return 1;
}

static int cmd_led(int argc, char **argv)
{
    if (argc < 2) {
        return usage();
    }
    const char *sub = argv[1];

    if (strcmp(sub, "blue") == 0 && argc == 3) {
        if (strcmp(argv[2], "off") == 0) {
            leds_blue_set(LEDS_BLUE_OFF);
        } else if (strcmp(argv[2], "on") == 0) {
            leds_blue_set(LEDS_BLUE_ON);
        } else if (strcmp(argv[2], "blink") == 0) {
            leds_blue_set(LEDS_BLUE_BLINK);
        } else {
            return usage();
        }
        return 0;
    }

    if (strcmp(sub, "auto") == 0 && argc == 2) {
        app_led_manual(false);
        return 0;
    }
    /* From here on every command drives the RGB LED by hand. */
    bool rgb_cmd = strcmp(sub, "rgb") == 0 || strcmp(sub, "moist") == 0 ||
                   strcmp(sub, "sweep") == 0 || strcmp(sub, "fault") == 0 ||
                   strcmp(sub, "white") == 0;
    if (rgb_cmd) {
        app_led_manual(true);
    }

    if (strcmp(sub, "white") == 0 && argc == 2) {
        leds_rgb_no_reading();
        return 0;
    }

    if (strcmp(sub, "rgb") == 0) {
        uint8_t r, g, b;
        if (argc == 3 && strcmp(argv[2], "off") == 0) {
            leds_rgb_off();
            return 0;
        }
        if (argc == 5 && parse_u8(argv[2], 255, &r) && parse_u8(argv[3], 255, &g) &&
            parse_u8(argv[4], 255, &b)) {
            leds_rgb_color(r, g, b);
            return 0;
        }
        return usage();
    }

    if (strcmp(sub, "moist") == 0 && (argc == 3 || argc == 4)) {
        uint8_t pct, crit = DEFAULT_CRITICAL;
        if (!parse_u8(argv[2], 100, &pct) || (argc == 4 && !parse_u8(argv[3], 100, &crit))) {
            return usage();
        }
        leds_rgb_moisture(pct, crit);
        return 0;
    }

    if (strcmp(sub, "sweep") == 0 && (argc == 2 || argc == 3)) {
        uint8_t crit = DEFAULT_CRITICAL;
        if (argc == 3 && !parse_u8(argv[2], 100, &crit)) {
            return usage();
        }
        for (int pct = 100; pct >= 0; pct -= 5) {
            printf("%3d %%%s\n", pct, pct <= crit ? "  (at or below critical)" : "");
            leds_rgb_moisture((uint8_t)pct, crit);
            vTaskDelay(pdMS_TO_TICKS(SWEEP_STEP_MS));
        }
        return 0;
    }

    if (strcmp(sub, "fault") == 0 && argc == 2) {
        leds_rgb_fault();
        return 0;
    }
    return usage();
}

esp_err_t cmd_led_register(void)
{
    static const esp_console_cmd_t cmd = {
        .command = "led", .help = "Drive the blue and RGB LEDs (run `led` for the options)",
        .hint = "blue|rgb|moist|sweep|fault|white|auto ...", .func = cmd_led,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmd), TAG, "register led");
    return ESP_OK;
}
