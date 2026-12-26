#include "led_color.h"

led_rgb_t led_color_moisture(uint8_t percent, uint8_t critical, uint8_t yellow,
                             uint8_t brightness, uint8_t green_scale)
{
    const led_rgb_t red = { brightness, 0, 0 };
    if (percent > 100) {
        percent = 100;
    }
    if (critical >= 100 || percent <= critical) {
        return red;
    }
    if (yellow <= critical || yellow >= 100) {
        yellow = (uint8_t)((critical + 100u) / 2u); /* no room: halfway */
    }

    /* Hue in tenths of a degree: 0 (red) at critical, 600 (yellow) at the
     * yellow point, 1200 (green) at 100 %; linear within each half. */
    uint32_t hue;
    if (percent <= yellow) {
        hue = (uint32_t)(percent - critical) * 600u / (uint32_t)(yellow - critical);
    } else {
        hue = 600u + (uint32_t)(percent - yellow) * 600u / (100u - yellow);
    }

    uint32_t v = brightness;
    led_rgb_t c = { 0, 0, 0 };
    if (hue <= 600) {           /* red -> yellow: red full, green rises */
        c.r = (uint8_t)v;
        c.g = (uint8_t)(v * hue / 600u);
    } else {                    /* yellow -> green: green full, red falls */
        c.r = (uint8_t)(v * (1200u - hue) / 600u);
        c.g = (uint8_t)v;
    }
    if (green_scale > 100) {
        green_scale = 100;
    }
    c.g = (uint8_t)((uint32_t)c.g * green_scale / 100u);
    return c;
}
