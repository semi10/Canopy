/*
 * Debug console over USB Serial/JTAG (FW task 0.6).
 * Commands live in main/cmd_<area>.c (FW ADR-005).
 */
#pragma once

#include "esp_err.h"

/** Register all commands and start the REPL task. Prompt: "canopy> ". */
esp_err_t app_console_start(void);
