// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "i18n.h"

typedef void (*ReloadProgressCb)(void* ctx, const char* title, const char* detail, float fraction);
typedef bool (*ReloadClosingCb)(void* ctx);
typedef void (*ReloadLockCb)(void* ctx);

typedef struct {
    bool ok;
    bool exit_to_home; ///< True when old HEN sessions ended: must exit to HOME Menu
    char title[96];
    char message[512];
} ReloadOutcome;

/// Opens the HEN homebrew session at startup (must be called in main() before anything else).
void kaihenReloadInit(void);
void kaihenReloadExit(void);
bool kaihenReloadAvailable(void);

/// Executes live kaiHEN hot-reload without rebooting the console.
void kaihenPerformHotReload(UiLang lang, ReloadProgressCb progress, void* ctx,
                            ReloadLockCb lock_cb, ReloadClosingCb closing_cb,
                            ReloadOutcome* out);
