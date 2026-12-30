// SPDX-License-Identifier: GPL-2.0-only
// Software RGBA8888 1280x720 Nintendo Store themed UI (uses zero Horizon services
// while drawing, so it stays responsive even during a live kaiHEN hot-reload).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "config.h"
#include "i18n.h"

#define UI_WIDTH        1280
#define UI_HEIGHT       720
#define UI_TAB_COUNT    8
#define UI_GRID_COLS    3
#define UI_GRID_ROWS    3
#define UI_GRID_VISIBLE 9
#define UI_LIST_ROWS    6
#define UI_COMPACT_ROWS 11
#define UI_BULK_COUNT   5
#define UI_SETTINGS_COUNT 8
#define UI_DETAIL_BTN_COUNT 4

typedef enum {
    Tab_All      = 0,
    Tab_Launcher = 1,
    Tab_Emulator = 2,
    Tab_Kaihen   = 3,
    Tab_Tools    = 4,
    Tab_Media    = 5,
    Tab_BulkAdd  = 6,
    Tab_Settings = 7,
} UiTab;

typedef enum {
    Screen_Main = 0,
    Screen_Detail,
    Screen_Busy,
    Screen_Confirm,
    Screen_Result,
} UiScreen;

typedef struct {
    const StoreState* store;
    UiScreen screen;
    UiTab tab;
    bool focus_sidebar;

    // Filtered list of repo indices for the current tab
    unsigned filtered[MAX_REPOS];
    unsigned filtered_count;
    unsigned list_sel;
    unsigned list_scroll;

    // Bulk Add & Settings tab selections
    unsigned bulk_sel;
    unsigned sd_bulk_count;
    unsigned settings_sel;
    bool kaihen_reload_ready;

    // Detail screen
    unsigned detail_repo_idx;
    unsigned detail_btn_sel;
    int changelog_scroll;

    // Busy modal
    char busy_title[96];
    char busy_text[512];
    float busy_fraction; ///< 0..1 or <0 for indeterminate
    bool busy_locked;    ///< HOME button blocked; cannot cancel

    // Confirm modal
    char confirm_title[96];
    char confirm_text[640];
    char confirm_btn0[64];
    char confirm_btn1[64];
    unsigned confirm_sel;

    // Result modal
    bool result_good;
    char result_title[96];
    char result_text[640];
    char result_btn[64];

    double seconds;
} UiModel;

typedef enum {
    Hit_None = 0,
    Hit_Tab,
    Hit_ViewMode,
    Hit_ListRow,
    Hit_BulkRow,
    Hit_SettingsRow,
    Hit_DetailBtn,
    Hit_ConfirmBtn,
    Hit_ResultBtn,
} UiHitKind;

typedef struct {
    UiHitKind kind;
    int index;
} UiHit;

bool uiInitialize(const void* text_font, const void* symbol_font);
void uiShutdown(void);
void uiDraw(uint32_t* pixels, size_t stride, const UiModel* m);
UiHit uiHitTest(const UiModel* m, int x, int y);
