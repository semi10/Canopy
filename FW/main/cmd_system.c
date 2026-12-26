/* System commands: version, restart, heap, parts. */
#include <stdio.h>

#include "cmd.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_chip_info.h"
#include "esp_console.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"

static const char *TAG = "cmd_system";

static int cmd_version(int argc, char **argv)
{
    const esp_app_desc_t *app = esp_app_get_description();
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    printf("Canopy %s (built %s %s)\n", app->version, app->date, app->time);
    printf("ESP-IDF %s\n", app->idf_ver);
    printf("Chip ESP32-C6 rev v%d.%d, %d core(s)\n",
           chip.revision / 100, chip.revision % 100, chip.cores);
    return 0;
}

static int cmd_restart(int argc, char **argv)
{
    printf("Restarting...\n");
    esp_restart();
}

static int cmd_heap(int argc, char **argv)
{
    printf("Free heap: %lu bytes (minimum since boot: %lu)\n",
           (unsigned long)esp_get_free_heap_size(),
           (unsigned long)esp_get_minimum_free_heap_size());
    return 0;
}

static int cmd_parts(int argc, char **argv)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    printf("%-10s %-4s %-7s %-10s %-10s\n", "Label", "Type", "Subtype", "Offset", "Size");
    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, NULL);
    for (; it != NULL; it = esp_partition_next(it)) {
        const esp_partition_t *p = esp_partition_get(it);
        printf("%-10s 0x%02x 0x%02x    0x%06lx   %4lu KB%s\n", p->label, p->type, p->subtype,
               (unsigned long)p->address, (unsigned long)(p->size / 1024),
               p == running ? "  <- running" : "");
    }
    esp_partition_iterator_release(it);
    return 0;
}

static const esp_console_cmd_t k_cmds[] = {
    { .command = "version", .help = "Show firmware, ESP-IDF and chip versions", .func = cmd_version },
    { .command = "restart", .help = "Reboot the C6", .func = cmd_restart },
    { .command = "heap",    .help = "Show free heap", .func = cmd_heap },
    { .command = "parts",   .help = "List flash partitions", .func = cmd_parts },
};

esp_err_t cmd_system_register(void)
{
    for (size_t i = 0; i < sizeof(k_cmds) / sizeof(k_cmds[0]); i++) {
        ESP_RETURN_ON_ERROR(esp_console_cmd_register(&k_cmds[i]), TAG, "register %s", k_cmds[i].command);
    }
    return ESP_OK;
}
