/* BLE commands (FW task 5.2): the link, the bonds, and the pairing window. */
#include <stdio.h>
#include <string.h>

#include "canopy_ble.h"
#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"

static const char *TAG = "cmd_ble";

static int cmd_ble(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "pair") == 0) {
        canopy_ble_open_window();
        printf("Pairing window open for %d s, as with a triple press\n", CANOPY_BLE_WINDOW_S);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "clear") == 0 && strcmp(argv[2], "yes") == 0) {
        canopy_ble_clear_bonds();
        printf("Clearing every bond: each device must pair again\n");
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "changed") == 0) {
        canopy_ble_tell_changed();
        printf("Every bonded device is told, now or when it next connects\n");
        return 0;
    }
    if (argc != 1) {
        printf("usage:\n"
               "  ble            the connections, the pairing window and the bonds\n"
               "  ble pair       open the pairing window, as a triple press does\n"
               "  ble changed    tell the bonded devices to look at the characteristics again\n"
               "  ble clear yes  delete every bond\n");
        return 1;
    }
    canopy_ble_info_t i;
    canopy_ble_info(&i);
    printf("Connections:    %d of %d, %d encrypted with a stored bond\n", i.links,
           CANOPY_BLE_MAX_CONNS, i.connected);
    if (i.window_left_s > 0) {
        printf("Pairing window: open, %d s left\n", i.window_left_s);
    } else {
        printf("Pairing window: closed\n");
    }
    printf("Bonds:          %d of %d%s\n", i.bonds.n, BOND_KEEP,
           i.bonds.n ? ", the most recently connected first" : "");
    for (int k = 0; k < i.bonds.n; k++) {
        const bond_id_t *b = &i.bonds.id[k];
        printf("  %02X:%02X:%02X:%02X:%02X:%02X (%s)\n", b->addr[5], b->addr[4], b->addr[3],
               b->addr[2], b->addr[1], b->addr[0], b->type & 1 ? "random" : "public");
    }
    return 0;
}

esp_err_t cmd_ble_register(void)
{
    static const esp_console_cmd_t cmd = {
        .command = "ble", .help = "Bluetooth: connections, bonds, pairing window",
        .hint = "[pair | changed | clear yes]", .func = cmd_ble,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmd), TAG, "ble");
    return ESP_OK;
}
