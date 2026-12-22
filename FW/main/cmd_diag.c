/* Diagnostics commands (FW tasks 1.10, 1.11): tasks, log_level, coredump, crash. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmd.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_console.h"
#include "esp_core_dump.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "cmd_diag";

/* Warn when a task has come this close to overflowing its stack. */
#define STACK_LOW_BYTES 512

/* ---- tasks ---- */

static char state_char(eTaskState s)
{
    switch (s) {
    case eRunning:   return 'X';
    case eReady:     return 'R';
    case eBlocked:   return 'B';
    case eSuspended: return 'S';
    case eDeleted:   return 'D';
    default:         return '?';
    }
}

static int compare_by_name(const void *a, const void *b)
{
    return strcmp(((const TaskStatus_t *)a)->pcTaskName, ((const TaskStatus_t *)b)->pcTaskName);
}

static int cmd_tasks(int argc, char **argv)
{
    /* Room for a few tasks created between the count and the snapshot. */
    UBaseType_t cap = uxTaskGetNumberOfTasks() + 4;
    TaskStatus_t *st = malloc(cap * sizeof(*st));
    if (st == NULL) {
        printf("out of memory\n");
        return 1;
    }
    UBaseType_t n = uxTaskGetSystemState(st, cap, NULL);
    qsort(st, n, sizeof(*st), compare_by_name);

    printf("%-16s %-5s %-4s %s\n", "Task", "State", "Prio", "Min free stack");
    for (UBaseType_t i = 0; i < n; i++) {
        /* ESP-IDF counts stack in bytes (StackType_t is uint8_t). */
        unsigned free_bytes = (unsigned)st[i].usStackHighWaterMark;
        printf("%-16s %-5c %-4u %5u B%s\n", st[i].pcTaskName, state_char(st[i].eCurrentState),
               (unsigned)st[i].uxCurrentPriority, free_bytes,
               free_bytes < STACK_LOW_BYTES ? "  <- low" : "");
    }
    printf("State: X running, R ready, B blocked, S suspended, D deleted\n");
    free(st);
    return 0;
}

/* ---- log_level ---- */

static const struct {
    const char *name;
    esp_log_level_t level;
} k_levels[] = {
    { "none", ESP_LOG_NONE }, { "error", ESP_LOG_ERROR }, { "warn", ESP_LOG_WARN },
    { "info", ESP_LOG_INFO }, { "debug", ESP_LOG_DEBUG },
};

static int cmd_log_level(int argc, char **argv)
{
    if (argc == 3) {
        for (size_t i = 0; i < sizeof(k_levels) / sizeof(k_levels[0]); i++) {
            if (strcmp(argv[2], k_levels[i].name) == 0) {
                esp_log_level_set(argv[1], k_levels[i].level);
                printf("%s -> %s\n", argv[1], k_levels[i].name);
                return 0;
            }
        }
    }
    printf("usage: log_level <tag|*> <none|error|warn|info|debug>\n"
           "The tag is the word after the level letter in a log line, e.g. NimBLE in \"I (123) NimBLE: ...\".\n");
    return 1;
}

/* ---- coredump ---- */

static const char *mcause_name(uint32_t mcause)
{
    if (mcause & 0x80000000u) {
        return "interrupt (watchdog?)";
    }
    static const char *const names[] = {
        "instruction address misaligned", "instruction access fault", "illegal instruction",
        "breakpoint / abort", "load address misaligned", "load access fault",
        "store address misaligned", "store access fault",
    };
    return mcause < sizeof(names) / sizeof(names[0]) ? names[mcause] : "other";
}

static int cmd_coredump(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "erase") == 0) {
        esp_err_t err = esp_core_dump_image_erase();
        printf("%s\n", err == ESP_OK ? "Core dump erased" : esp_err_to_name(err));
        return err == ESP_OK ? 0 : 1;
    }
    if (argc != 1) {
        printf("usage: coredump | coredump erase\n");
        return 1;
    }
    size_t addr, size;
    esp_err_t err = esp_core_dump_image_get(&addr, &size);
    ESP_LOGD(TAG, "esp_core_dump_image_get: %s", esp_err_to_name(err));
    if (err != ESP_OK) {
        printf("No valid core dump (%s)\n", esp_err_to_name(err));
        return 0;
    }
    printf("Core dump at 0x%06x: %u bytes (%u%% of the 64 KB partition)\n", (unsigned)addr,
           (unsigned)size, (unsigned)(size * 100 / (64 * 1024)));

    /* The summary holds a 1 KB stack copy: keep it off the console task's stack. */
    esp_core_dump_summary_t *sum = malloc(sizeof(*sum));
    if (sum != NULL && esp_core_dump_get_summary(sum) == ESP_OK) {
        printf("Crashed task: %s at PC 0x%08lx\n", sum->exc_task, (unsigned long)sum->exc_pc);
        printf("Cause: %s (mcause %lu, mtval 0x%08lx)\n", mcause_name(sum->ex_info.mcause),
               (unsigned long)sum->ex_info.mcause, (unsigned long)sum->ex_info.mtval);

        /* coredump-info needs the ELF of the build that crashed. */
        char running[9];
        esp_app_get_elf_sha256(running, sizeof(running));
        bool same = strncmp((const char *)sum->app_elf_sha256, running, 8) == 0;
        printf("Firmware: %.8s (%s)\n", (const char *)sum->app_elf_sha256,
               same ? "this build" : "an older build: decode it with that build's ELF");
    } else {
        printf("Summary not readable\n");
    }
    free(sum);

    char reason[64];
    if (esp_core_dump_get_panic_reason(reason, sizeof(reason)) == ESP_OK) {
        printf("Panic details: %s\n", reason); /* only abort() and watchdog panics have these */
    }
    printf("Decode on the PC: idf.py -p $CANOPY_PORT coredump-info\n");
    return 0;
}

/* ---- crash ---- */

static int cmd_crash(int argc, char **argv)
{
    if (argc != 2 || strcmp(argv[1], "yes") != 0) {
        printf("usage: crash yes   (writes to address 0: panic, core dump, reboot)\n");
        return 1;
    }
    printf("Crashing...\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(50));
    *(volatile int *)0 = 0;
    return 0;
}

static const esp_console_cmd_t k_cmds[] = {
    { .command = "tasks",     .help = "List tasks with state, priority and stack headroom", .func = cmd_tasks },
    { .command = "log_level", .help = "Set the log level of one tag, or of all with *",
      .hint = "<tag|*> <none|error|warn|info|debug>", .func = cmd_log_level },
    { .command = "coredump",  .help = "Show the stored core dump (size, task, cause), or erase it",
      .hint = "[erase]", .func = cmd_coredump },
    { .command = "crash",     .help = "Test the core dump: crash on purpose", .hint = "yes", .func = cmd_crash },
};

esp_err_t cmd_diag_register(void)
{
    for (size_t i = 0; i < sizeof(k_cmds) / sizeof(k_cmds[0]); i++) {
        ESP_RETURN_ON_ERROR(esp_console_cmd_register(&k_cmds[i]), TAG, "register %s", k_cmds[i].command);
    }
    return ESP_OK;
}
