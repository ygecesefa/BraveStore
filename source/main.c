// SPDX-License-Identifier: GPL-2.0-only
// Switch 2 BraveStore: GitHub Homebrew, Emulator, Media & kaiHEN Updater (.nro)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <switch.h>

#include "config.h"
#include "github.h"
#include "i18n.h"
#include "installer.h"
#include "reload.h"
#include "ui.h"
#include "util.h"

#define RELOAD_STUCK_SEC 120

/// 0 returns to hbmenu; 1 exits cleanly to HOME Menu (required after kaiHEN hot-reload).
u32 __nx_applet_exit_mode = 0;

typedef enum {
    Job_None = 0,
    Job_RefreshAll,
    Job_RefreshOne,
    Job_InstallOne,
    Job_UpdateAll,
    Job_RollbackOne,
    Job_AddRepo,
    Job_SyncCatalog,
    Job_BulkAddText,
    Job_BulkImportUrl,
    Job_BulkImportSd,
    Job_HotReload,
} WorkerJob;

typedef enum {
    Confirm_None = 0,
    Confirm_UpdateAll,
    Confirm_DeleteRepo,
    Confirm_Rollback,
    Confirm_HotReload,
    Confirm_ResetDefaults,
} ConfirmAction;

typedef struct {
    char title[96];
    char text[512];
    float fraction;
    bool locked;
    bool lock_done;
    u64 reload_start;
    bool finished;
    bool good;
    bool offer_reload;
    bool exit_home;
    char res_title[96];
    char res_text[640];
} WorkerShared;

static StoreState g_store;
static Mutex g_lock;
static WorkerShared g_shared;
static volatile bool g_cancel = false;
static bool g_closing = false;

static WorkerJob g_job = Job_None;
static unsigned g_job_repo_idx = 0;
static unsigned g_job_indices[MAX_REPOS];
static unsigned g_job_index_count = 0;
static bool g_job_use_index = false;
static char g_job_input[1024] = "";

//-----------------------------------------------------------------------------
// Worker helpers (thread-safe)
//-----------------------------------------------------------------------------

static void workerSetProgress(void* ctx, const char* title, const char* detail, float frac) {
    (void)ctx;
    mutexLock(&g_lock);
    if (title) snprintf(g_shared.title, sizeof(g_shared.title), "%.95s", title);
    if (detail) snprintf(g_shared.text, sizeof(g_shared.text), "%.511s", detail);
    g_shared.fraction = frac;
    mutexUnlock(&g_lock);
}

static bool workerIsClosing(void* ctx) {
    (void)ctx;
    mutexLock(&g_lock);
    const bool c = g_closing;
    mutexUnlock(&g_lock);
    return c;
}

static void workerLockHome(void* ctx) {
    (void)ctx;
    for (bool done = false; !done;) {
        mutexLock(&g_lock);
        if (!g_closing) g_shared.locked = true;
        done = g_shared.lock_done || g_closing;
        mutexUnlock(&g_lock);
        if (!done) svcSleepThread(5000000);
    }
}

static void workerFinish(bool good, bool offer_reload, bool exit_home,
                         const char* title, const char* text) {
    mutexLock(&g_lock);
    if (!g_shared.finished) {
        g_shared.good = good;
        g_shared.offer_reload = offer_reload;
        g_shared.exit_home = exit_home;
        snprintf(g_shared.res_title, sizeof(g_shared.res_title), "%s", title ? title : "");
        snprintf(g_shared.res_text, sizeof(g_shared.res_text), "%s", text ? text : "");
        g_shared.finished = true;
    }
    mutexUnlock(&g_lock);
}

static bool looksLikeUrl(const char* s) {
    return s && (!strncasecmp(s, "http://", 7) || !strncasecmp(s, "https://", 8));
}

static bool isJsonUrl(const char* s) {
    if (!looksLikeUrl(s)) return false;
    const size_t l = strlen(s);
    return (l >= 5 && strcasecmp(s + l - 5, ".json") == 0) || strstr(s, ".json?") != NULL;
}

static void workerMain(void* arg) {
    (void)arg;
    const UiLang lang = g_store.settings.lang;

    if (g_job == Job_HotReload) {
        mutexLock(&g_lock);
        g_shared.reload_start = armGetSystemTick();
        mutexUnlock(&g_lock);
        ReloadOutcome rout;
        kaihenPerformHotReload(lang, workerSetProgress, NULL, workerLockHome,
                               workerIsClosing, &rout);
        workerFinish(rout.ok, false, rout.exit_to_home, rout.title, rout.message);
        return;
    }

    if (g_job == Job_RollbackOne) {
        InstallOutcome out;
        if (installerRollbackRepo(&g_store, g_job_repo_idx, workerSetProgress, NULL,
                                  workerLockHome, &out)) {
            workerFinish(true, out.offer_hot_reload, false,
                         tr(lang, Str_ResSuccess), out.summary);
        } else {
            workerFinish(false, false, false, tr(lang, Str_ResFailed), out.error);
        }
        return;
    }

    Result rc = socketInitializeDefault();
    if (R_FAILED(rc)) {
        char msg[160];
        snprintf(msg, sizeof(msg),
                 lang == Lang_TR ? "Ağ başlatılamadı (0x%x). Wi-Fi bağlantısını kontrol edin."
                                 : "Network unavailable (0x%x). Check Wi-Fi.", rc);
        workerFinish(false, false, false, tr(lang, Str_ResFailed), msg);
        return;
    }

    if (g_job == Job_RefreshAll) {
        unsigned idx_matched = 0;
        if (g_job_use_index) {
            workerSetProgress(NULL, tr(lang, Str_BusySyncingCatalog),
                              "catalog/index.json (0 API quota)", -1.0f);
            char idx_err[128] = "";
            githubFetchCatalogIndex(&g_store, g_store.settings.catalog_url,
                                    &idx_matched, &g_cancel, idx_err, sizeof(idx_err));
        }

        unsigned ok_cnt = 0, upd_cnt = 0, err_cnt = 0;
        bool rate_stopped = false;
        const unsigned total = g_job_index_count ? g_job_index_count : g_store.count;
        for (unsigned pos = 0; pos < total && !g_cancel; pos++) {
            const unsigned i = g_job_index_count ? g_job_indices[pos] : pos;
            if (i >= g_store.count) continue;
            // When index.json already refreshed this repo (fresh, non-cache), skip direct GitHub API call.
            if (g_job_use_index && idx_matched > 0 &&
                g_store.items[i].remote.checked && g_store.items[i].remote.ok &&
                !g_store.items[i].remote.from_cache) {
                ok_cnt++;
                if (repoHasUpdate(&g_store.items[i])) upd_cnt++;
                continue;
            }
            if (!g_store.settings.github_token[0] &&
                g_store.rate_remaining >= 0 && g_store.rate_remaining <= 2) {
                rate_stopped = true;
                break;
            }
            char detail[192];
            snprintf(detail, sizeof(detail), "%u / %u: %s",
                     pos + 1, total, g_store.items[i].cfg.name);
            workerSetProgress(NULL, tr(lang, Str_BusyRefreshing), detail,
                              (float)pos / (float)(total ? total : 1));
            if (githubFetchRepo(&g_store.items[i], &g_store.settings,
                                &g_store.rate_remaining, &g_store.rate_limit, &g_cancel)) {
                ok_cnt++;
                if (repoHasUpdate(&g_store.items[i])) upd_cnt++;
            } else {
                err_cnt++;
            }
        }
        storeScanLocal(&g_store);
        char msg[360];
        if (g_cancel) {
            snprintf(msg, sizeof(msg),
                     lang == Lang_TR ? "Yenileme iptal edildi (%u repo kontrol edildi)."
                                     : "Refresh cancelled (%u checked).", ok_cnt);
            workerFinish(false, false, false, tr(lang, Str_ResCancelled), msg);
        } else if (rate_stopped) {
            snprintf(msg, sizeof(msg),
                     lang == Lang_TR ? "%u/%u repo kontrol edildi (%u güncelleme, %u indeks).\nAPI limiti azaldı (kalan: %d). Toplu Ekle -> Katalog Eşitle kullanın."
                                     : "%u/%u checked (%u update(s), %u via index).\nLow API quota (left: %d). Use Bulk Add -> Sync Catalog.",
                     ok_cnt, total, upd_cnt, idx_matched, g_store.rate_remaining);
            workerFinish(true, false, false, tr(lang, Str_ResSuccess), msg);
        } else {
            snprintf(msg, sizeof(msg),
                     lang == Lang_TR ? "%u repo kontrol edildi (%u indeks), %u güncelleme bulundu%s."
                                     : "%u repos checked (%u via index), %u update(s) found%s.",
                     ok_cnt, idx_matched, upd_cnt,
                     err_cnt ? (lang == Lang_TR ? " (bazı hatalar var)" : " (some errors)") : "");
            workerFinish(err_cnt == 0, false, false, tr(lang, Str_ResSuccess), msg);
        }
    } else if (g_job == Job_RefreshOne) {
        if (g_job_repo_idx < g_store.count) {
            workerSetProgress(NULL, tr(lang, Str_BusyRefreshing),
                              g_store.items[g_job_repo_idx].cfg.repo, -1.0f);
            const bool ok = githubFetchRepo(&g_store.items[g_job_repo_idx], &g_store.settings,
                                            &g_store.rate_remaining, &g_store.rate_limit, &g_cancel);
            storeScanLocal(&g_store);
            if (ok) {
                char msg[256];
                snprintf(msg, sizeof(msg), "%s: %s",
                         g_store.items[g_job_repo_idx].cfg.name,
                         g_store.items[g_job_repo_idx].remote.tag);
                workerFinish(true, false, false, tr(lang, Str_ResSuccess), msg);
            } else {
                workerFinish(false, false, false, tr(lang, Str_ResFailed),
                             g_store.items[g_job_repo_idx].remote.error);
            }
        }
    } else if (g_job == Job_InstallOne) {
        InstallOutcome out;
        if (installerInstallRepo(&g_store, g_job_repo_idx, workerSetProgress, NULL,
                                 workerLockHome, &g_cancel, &out)) {
            workerFinish(true, out.offer_hot_reload, false,
                         tr(lang, Str_ResSuccess), out.summary);
        } else {
            workerFinish(false, false, false,
                         out.cancelled ? tr(lang, Str_ResCancelled) : tr(lang, Str_ResFailed),
                         out.error);
        }
    } else if (g_job == Job_UpdateAll) {
        unsigned updated = 0, failed = 0;
        bool want_reload = false;
        char last_err[256] = "";
        for (unsigned i = 0; i < g_store.count && !g_cancel; i++) {
            if (!repoHasUpdate(&g_store.items[i])) continue;
            InstallOutcome out;
            if (installerInstallRepo(&g_store, i, workerSetProgress, NULL,
                                     workerLockHome, &g_cancel, &out)) {
                updated++;
                if (out.offer_hot_reload) want_reload = true;
            } else {
                failed++;
                snprintf(last_err, sizeof(last_err), "%.60s: %.180s",
                         g_store.items[i].cfg.name, out.error);
            }
        }
        char msg[384];
        if (updated == 0 && failed == 0) {
            snprintf(msg, sizeof(msg), "%s", tr(lang, Str_ResUpToDateAll));
            workerFinish(true, false, false, tr(lang, Str_ResSuccess), msg);
        } else {
            snprintf(msg, sizeof(msg),
                     lang == Lang_TR ? "%u paket güncellendi, %u başarısız.%s%s"
                                     : "%u package(s) updated, %u failed.%s%s",
                     updated, failed, last_err[0] ? "\n" : "", last_err);
            workerFinish(failed == 0, want_reload, false,
                         failed == 0 ? tr(lang, Str_ResSuccess) : tr(lang, Str_ResFailed), msg);
        }
    } else if (g_job == Job_AddRepo) {
        workerSetProgress(NULL, tr(lang, Str_BusyAddingRepo), g_job_input, -1.0f);
        RepoConfig cfg;
        RemoteState rem;
        char err[256] = "";
        if (g_store.count >= MAX_REPOS) {
            workerFinish(false, false, false, tr(lang, Str_ResFailed), "Repository list is full.");
        } else if (githubAutoDetectRepo(g_job_input, &g_store.settings, &cfg, &rem,
                                        &g_store.rate_remaining, &g_store.rate_limit,
                                        &g_cancel, err, sizeof(err))) {
            char base_id[64];
            strcpy(base_id, cfg.id);
            int suffix = 2;
            while (storeFindById(&g_store, cfg.id) >= 0 && suffix < 99) {
                snprintf(cfg.id, sizeof(cfg.id), "%.58s_%d", base_id, suffix++);
            }
            RepoItem* slot = &g_store.items[g_store.count++];
            memset(slot, 0, sizeof(*slot));
            slot->cfg = cfg;
            slot->remote = rem;
            storeSaveRepos(&g_store);
            storeScanLocal(&g_store);
            char msg[256];
            snprintf(msg, sizeof(msg), "%.64s (%.32s)\n%.64s -> %.80s",
                     cfg.name, rem.tag, cfg.asset_pattern, cfg.target_path);
            workerFinish(true, false, false, tr(lang, Str_ResRepoAdded), msg);
        } else {
            workerFinish(false, false, false, tr(lang, Str_ResFailed), err);
        }
    } else if (g_job == Job_SyncCatalog) {
        const char* url = g_store.settings.catalog_url[0]
            ? g_store.settings.catalog_url : DEFAULT_CATALOG_URL;
        workerSetProgress(NULL, tr(lang, Str_BusySyncingCatalog), url, -1.0f);
        unsigned added = 0, rels = 0;
        char err[256] = "";
        if (githubFetchCatalogSync(&g_store, url, &added, &rels, &g_cancel, err, sizeof(err))) {
            char msg[320];
            snprintf(msg, sizeof(msg),
                     lang == Lang_TR ? "Katalog eşitlendi!\n+%u yeni repo eklendi.\n%u sürüm bilgisi güncellendi (0 API kota)."
                                     : "Catalog synced!\n+%u new repo(s) added.\n%u release(s) updated (0 API quota).",
                     added, rels);
            workerFinish(true, false, false, tr(lang, Str_ResSuccess), msg);
        } else {
            workerFinish(false, false, false, tr(lang, Str_ResFailed), err);
        }
    } else if (g_job == Job_BulkImportUrl) {
        workerSetProgress(NULL, tr(lang, Str_BusySyncingCatalog), g_job_input, -1.0f);
        unsigned added = 0;
        char err[256] = "";
        if (githubImportJsonUrl(&g_store, g_job_input, &added, &g_cancel, err, sizeof(err))) {
            char msg[256];
            snprintf(msg, sizeof(msg),
                     lang == Lang_TR ? "JSON katalog içe aktarıldı.\n+%u yeni repo eklendi (toplam: %u)."
                                     : "JSON catalog imported.\n+%u new repo(s) added (total: %u).",
                     added, g_store.count);
            workerFinish(true, false, false, tr(lang, Str_ResSuccess), msg);
        } else {
            workerFinish(false, false, false, tr(lang, Str_ResFailed), err);
        }
    } else if (g_job == Job_BulkAddText) {
        workerSetProgress(NULL, tr(lang, Str_BusyBulkAdding), g_job_input, 0.0f);
        unsigned skipped = 0, failed = 0;
        char last_err[256] = "";
        const unsigned added = githubBulkAddText(&g_store, g_job_input,
                                                 &g_store.rate_remaining, &g_store.rate_limit,
                                                 &g_cancel, workerSetProgress, NULL,
                                                 &skipped, &failed, last_err, sizeof(last_err));
        char msg[384];
        snprintf(msg, sizeof(msg),
                 lang == Lang_TR ? "+%u eklendi, %u atlandı, %u hata.%s%s"
                                 : "+%u added, %u skipped, %u failed.%s%s",
                 added, skipped, failed, last_err[0] ? "\n" : "", last_err);
        workerFinish(failed == 0 || added > 0, false, false,
                     (added > 0 || failed == 0) ? tr(lang, Str_ResSuccess) : tr(lang, Str_ResFailed),
                     msg);
    } else if (g_job == Job_BulkImportSd) {
        unsigned json_added = 0, txt_added = 0, skipped = 0, failed = 0;
        char last_err[256] = "";

        char* js = readFileText(BULK_JSON_FILE, 2u << 20, NULL);
        if (js) {
            workerSetProgress(NULL, tr(lang, Str_BusyBulkAdding), BULK_JSON_FILE, -1.0f);
            unsigned sk = 0;
            json_added = storeMergeReposJson(&g_store, js, &sk);
            skipped += sk;
            free(js);
        }
        char* txt = readFileText(BULK_TXT_FILE, 512 * 1024, NULL);
        if (txt) {
            workerSetProgress(NULL, tr(lang, Str_BusyBulkAdding), BULK_TXT_FILE, 0.0f);
            unsigned sk = 0;
            txt_added = githubBulkAddText(&g_store, txt,
                                          &g_store.rate_remaining, &g_store.rate_limit,
                                          &g_cancel, workerSetProgress, NULL,
                                          &sk, &failed, last_err, sizeof(last_err));
            skipped += sk;
            free(txt);
        }
        char msg[384];
        snprintf(msg, sizeof(msg),
                 lang == Lang_TR ? "SD içe aktarma tamamlandı.\n+%u (JSON), +%u (TXT), %u atlandı, %u hata.%s%s"
                                 : "SD import finished.\n+%u (JSON), +%u (TXT), %u skipped, %u failed.%s%s",
                 json_added, txt_added, skipped, failed, last_err[0] ? "\n" : "", last_err);
        workerFinish(failed == 0 || (json_added + txt_added) > 0, false, false,
                     (failed == 0 || (json_added + txt_added) > 0)
                         ? tr(lang, Str_ResSuccess) : tr(lang, Str_ResFailed),
                     msg);
    }

    socketExit();
}

static bool startWorker(Thread* th, WorkerJob job, unsigned repo_idx, const char* input) {
    memset(&g_shared, 0, sizeof(g_shared));
    g_shared.fraction = -1.0f;
    g_cancel = false;
    g_job = job;
    g_job_repo_idx = repo_idx;
    snprintf(g_job_input, sizeof(g_job_input), "%s", input ? input : "");

    if (R_FAILED(threadCreate(th, workerMain, NULL, NULL, 0x30000, 0x2c, -2))) return false;
    if (R_SUCCEEDED(threadStart(th))) return true;
    threadClose(th);
    return false;
}

//-----------------------------------------------------------------------------
// Software keyboard (swkbd)
//-----------------------------------------------------------------------------

static bool showKeyboard(const char* header, const char* guide, const char* initial,
                         char* out, size_t out_size) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetType(&kbd, SwkbdType_QWERTY);
    swkbdConfigSetHeaderText(&kbd, header);
    swkbdConfigSetGuideText(&kbd, guide);
    swkbdConfigSetInitialText(&kbd, initial ? initial : "");
    const u32 max_len = out_size > 500 ? 500u : (u32)(out_size - 1);
    swkbdConfigSetStringLenMax(&kbd, max_len);
    Result rc = swkbdShow(&kbd, out, out_size);
    swkbdClose(&kbd);
    return R_SUCCEEDED(rc);
}

//-----------------------------------------------------------------------------
// Helpers for UI state & scrolling
//-----------------------------------------------------------------------------

static void clampScroll(UiModel* m) {
    if (m->list_sel >= m->filtered_count) {
        m->list_sel = m->filtered_count ? m->filtered_count - 1 : 0;
    }
    const UiViewMode vm = g_store.settings.view_mode;
    if (vm == View_Grid) {
        const unsigned visible = UI_GRID_VISIBLE;
        if (m->filtered_count <= visible) {
            m->list_scroll = 0;
            return;
        }
        // Keep scroll aligned to grid row starts (multiple of UI_GRID_COLS)
        if (m->list_sel < m->list_scroll) {
            m->list_scroll = (m->list_sel / UI_GRID_COLS) * UI_GRID_COLS;
        } else if (m->list_sel >= m->list_scroll + visible) {
            const unsigned sel_row = m->list_sel / UI_GRID_COLS;
            m->list_scroll = (sel_row + 1 - UI_GRID_ROWS) * UI_GRID_COLS;
        }
        m->list_scroll = (m->list_scroll / UI_GRID_COLS) * UI_GRID_COLS;
        const unsigned total_rows = (m->filtered_count + UI_GRID_COLS - 1) / UI_GRID_COLS;
        const unsigned max_scroll = total_rows > UI_GRID_ROWS
            ? (total_rows - UI_GRID_ROWS) * UI_GRID_COLS : 0;
        if (m->list_scroll > max_scroll) m->list_scroll = max_scroll;
    } else {
        const unsigned visible = (vm == View_Compact) ? UI_COMPACT_ROWS : UI_LIST_ROWS;
        if (m->filtered_count <= visible) {
            m->list_scroll = 0;
            return;
        }
        if (m->list_sel < m->list_scroll) m->list_scroll = m->list_sel;
        if (m->list_sel >= m->list_scroll + visible) m->list_scroll = m->list_sel - visible + 1;
        if (m->list_scroll > m->filtered_count - visible)
            m->list_scroll = m->filtered_count - visible;
    }
}

static void rebuildFilter(UiModel* m) {
    m->filtered_count = 0;
    for (unsigned i = 0; i < g_store.count; i++) {
        if (m->tab == Tab_All ||
            (m->tab == Tab_Launcher && g_store.items[i].cfg.category == Cat_Launcher) ||
            (m->tab == Tab_Emulator && g_store.items[i].cfg.category == Cat_Emulator) ||
            (m->tab == Tab_Kaihen && g_store.items[i].cfg.category == Cat_Kaihen) ||
            (m->tab == Tab_Tools && g_store.items[i].cfg.category == Cat_Tool) ||
            (m->tab == Tab_Media && g_store.items[i].cfg.category == Cat_Media)) {
            m->filtered[m->filtered_count++] = i;
        }
    }
    clampScroll(m);
}

static void cycleViewMode(UiModel* m, int delta) {
    const int cur = (int)g_store.settings.view_mode;
    g_store.settings.view_mode = (UiViewMode)((cur + delta + 3) % 3);
    storeSaveSettings(&g_store);
    clampScroll(m);
}

static void blockHome(bool block) {
    static bool blocked = false;
    if (block == blocked) return;
    blocked = block;
    if (block) {
        appletLockExit();
        appletBeginBlockingHomeButtonShortAndLongPressed(0);
    } else {
        appletEndBlockingHomeButtonShortAndLongPressed();
        appletUnlockExit();
    }
}

static bool mustStayOpen(bool busy) {
    mutexLock(&g_lock);
    g_closing = true;
    const bool stay = busy && g_shared.locked;
    mutexUnlock(&g_lock);
    return stay;
}

static void openConfirm(UiModel* m, ConfirmAction* action_slot, ConfirmAction act,
                        const char* title, const char* text,
                        const char* btn0, const char* btn1) {
    *action_slot = act;
    snprintf(m->confirm_title, sizeof(m->confirm_title), "%s", title);
    snprintf(m->confirm_text, sizeof(m->confirm_text), "%s", text);
    snprintf(m->confirm_btn0, sizeof(m->confirm_btn0), "%s", btn0);
    snprintf(m->confirm_btn1, sizeof(m->confirm_btn1), "%s", btn1);
    m->confirm_sel = 0;
    m->screen = Screen_Confirm;
}

static void openResult(UiModel* m, bool good, const char* title, const char* text, const char* btn) {
    m->result_good = good;
    snprintf(m->result_title, sizeof(m->result_title), "%s", title);
    snprintf(m->result_text, sizeof(m->result_text), "%s", text);
    snprintf(m->result_btn, sizeof(m->result_btn), "%s", btn);
    m->screen = Screen_Result;
}

static bool launchAddInput(UiModel* m, Thread* worker, bool* worker_running, const char* raw) {
    if (!raw || !raw[0]) return false;
    const WorkerJob job = isJsonUrl(raw) ? Job_BulkImportUrl : Job_BulkAddText;
    if (startWorker(worker, job, 0, raw)) {
        *worker_running = true;
        appletSetAutoSleepDisabled(true);
        m->screen = Screen_Busy;
        return true;
    }
    return false;
}

//-----------------------------------------------------------------------------
// Main event loop
//-----------------------------------------------------------------------------

static void runApp(Framebuffer* fb) {
    UiModel m;
    memset(&m, 0, sizeof(m));
    m.store = &g_store;
    m.screen = Screen_Main;
    m.tab = Tab_All;
    m.kaihen_reload_ready = kaihenReloadAvailable();
    m.sd_bulk_count = storeCountSdBulkEntries();
    rebuildFilter(&m);

    PadState pad;
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    padInitializeAny(&pad);
    hidInitializeTouchScreen();

    Thread worker = {0};
    bool worker_running = false;
    bool exit_home_after_result = false;
    UiScreen return_screen = Screen_Main;
    ConfirmAction pending_confirm = Confirm_None;
    bool prev_touch = false;
    bool closing = false;
    double last_scroll_sec = 0.0;

    for (;;) {
        if (!appletMainLoop()) closing = true;
        if (closing && !mustStayOpen(worker_running)) {
            __nx_applet_exit_mode = 1;
            break;
        }

        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        const HidAnalogStickState rstick = padGetStickPos(&pad, 1);

        HidTouchScreenState touch = {0};
        hidGetTouchScreenStates(&touch, 1);
        UiHit hit = {Hit_None, -1};
        if (touch.count > 0 && !prev_touch) {
            hit = uiHitTest(&m, (int)touch.touches[0].x, (int)touch.touches[0].y);
        }
        prev_touch = (touch.count > 0);

        const UiLang lang = g_store.settings.lang;
        m.seconds = monotonicSeconds();

        if (m.screen == Screen_Busy) {
            if ((down & HidNpadButton_B) && !m.busy_locked) {
                g_cancel = true;
            }

            mutexLock(&g_lock);
            const u64 rstart = g_shared.reload_start;
            if (!g_shared.finished && rstart &&
                armGetSystemTick() - rstart > armNsToTicks((u64)RELOAD_STUCK_SEC * 1000000000ull)) {
                g_shared.finished = true;
                g_shared.good = false;
                g_shared.exit_home = true;
                snprintf(g_shared.res_title, sizeof(g_shared.res_title), "%s", tr(lang, Str_ResFailed));
                snprintf(g_shared.res_text, sizeof(g_shared.res_text),
                         lang == Lang_TR ? "kaiHEN hot-reload zaman aşımına uğradı. Konsolu yeniden başlatın."
                                         : "kaiHEN reload timed out. Restart console.");
            }
            WorkerShared snap = g_shared;
            mutexUnlock(&g_lock);

            snprintf(m.busy_title, sizeof(m.busy_title), "%s", snap.title);
            snprintf(m.busy_text, sizeof(m.busy_text), "%s", snap.text);
            m.busy_fraction = snap.fraction;
            m.busy_locked = snap.locked;

            if (!closing || !snap.finished) blockHome(snap.locked && !snap.finished);
            if (snap.locked && !snap.lock_done) {
                mutexLock(&g_lock);
                g_shared.lock_done = true;
                mutexUnlock(&g_lock);
            }

            if (snap.finished) {
                if (worker_running && !snap.exit_home) {
                    threadWaitForExit(&worker);
                    threadClose(&worker);
                } else if (worker_running && snap.exit_home && !rstart) {
                    threadWaitForExit(&worker);
                    threadClose(&worker);
                }
                worker_running = false;
                appletSetAutoSleepDisabled(false);
                m.sd_bulk_count = storeCountSdBulkEntries();
                rebuildFilter(&m);

                exit_home_after_result = snap.exit_home;
                if (snap.offer_reload) {
                    char body[640];
                    snprintf(body, sizeof(body), "%.300s\n\n%.320s",
                             snap.res_text, tr(lang, Str_ConfirmReloadBody));
                    openConfirm(&m, &pending_confirm, Confirm_HotReload,
                                tr(lang, Str_ConfirmReloadTitle), body,
                                tr(lang, Str_BtnReloadNow), tr(lang, Str_BtnLater));
                } else {
                    openResult(&m, snap.good, snap.res_title, snap.res_text,
                               snap.exit_home ? tr(lang, Str_BtnClose) : tr(lang, Str_BtnOk));
                }
            }
        } else if (m.screen == Screen_Result) {
            if ((down & (HidNpadButton_A | HidNpadButton_B)) || hit.kind == Hit_ResultBtn) {
                if (exit_home_after_result) {
                    __nx_applet_exit_mode = 1;
                    break;
                }
                m.screen = return_screen;
                rebuildFilter(&m);
            }
        } else if (m.screen == Screen_Confirm) {
            if (down & HidNpadButton_AnyLeft) m.confirm_sel = 0;
            if (down & HidNpadButton_AnyRight) m.confirm_sel = 1;
            if (hit.kind == Hit_ConfirmBtn) m.confirm_sel = (unsigned)hit.index;

            const bool chosen = (down & HidNpadButton_A) || (hit.kind == Hit_ConfirmBtn);
            if ((down & HidNpadButton_B) || (chosen && m.confirm_sel == 1)) {
                pending_confirm = Confirm_None;
                m.screen = return_screen;
            } else if (chosen && m.confirm_sel == 0) {
                const ConfirmAction act = pending_confirm;
                pending_confirm = Confirm_None;
                if (act == Confirm_UpdateAll) {
                    if (startWorker(&worker, Job_UpdateAll, 0, NULL)) {
                        worker_running = true;
                        appletSetAutoSleepDisabled(true);
                        m.screen = Screen_Busy;
                    }
                } else if (act == Confirm_Rollback) {
                    if (startWorker(&worker, Job_RollbackOne, m.detail_repo_idx, NULL)) {
                        worker_running = true;
                        appletSetAutoSleepDisabled(true);
                        m.screen = Screen_Busy;
                    }
                } else if (act == Confirm_HotReload) {
                    if (startWorker(&worker, Job_HotReload, 0, NULL)) {
                        worker_running = true;
                        appletSetAutoSleepDisabled(true);
                        m.screen = Screen_Busy;
                    }
                } else if (act == Confirm_DeleteRepo) {
                    if (m.detail_repo_idx < g_store.count) {
                        for (unsigned k = m.detail_repo_idx; k + 1 < g_store.count; k++) {
                            g_store.items[k] = g_store.items[k + 1];
                        }
                        g_store.count--;
                        storeSaveRepos(&g_store);
                        return_screen = Screen_Main;
                        rebuildFilter(&m);
                        openResult(&m, true, tr(lang, Str_ResSuccess),
                                   tr(lang, Str_ResRepoRemoved), tr(lang, Str_BtnOk));
                    }
                } else if (act == Confirm_ResetDefaults) {
                    const unsigned added = storeRestoreDefaults(&g_store);
                    rebuildFilter(&m);
                    char msg[200];
                    snprintf(msg, sizeof(msg), "%s (+%u)",
                             tr(lang, Str_ResDefaultsRestored), added);
                    openResult(&m, true, tr(lang, Str_ResSuccess), msg, tr(lang, Str_BtnOk));
                }
            }
        } else if (m.screen == Screen_Detail) {
            return_screen = Screen_Detail;
            if (down & HidNpadButton_B) {
                m.screen = Screen_Main;
                return_screen = Screen_Main;
            } else if (down & HidNpadButton_Y) {
                if (startWorker(&worker, Job_RefreshOne, m.detail_repo_idx, NULL)) {
                    worker_running = true;
                    appletSetAutoSleepDisabled(true);
                    m.screen = Screen_Busy;
                }
            } else {
                if ((down & HidNpadButton_AnyLeft) && m.detail_btn_sel > 0) m.detail_btn_sel--;
                if ((down & HidNpadButton_AnyRight) && m.detail_btn_sel + 1 < UI_DETAIL_BTN_COUNT)
                    m.detail_btn_sel++;
                if (down & HidNpadButton_AnyUp && m.changelog_scroll > 0) m.changelog_scroll--;
                if (down & HidNpadButton_AnyDown) m.changelog_scroll++;
                if (abs(rstick.y) > 12000 && m.seconds - last_scroll_sec > 0.08) {
                    last_scroll_sec = m.seconds;
                    if (rstick.y > 0 && m.changelog_scroll > 0) m.changelog_scroll--;
                    else if (rstick.y < 0) m.changelog_scroll++;
                }

                if (hit.kind == Hit_DetailBtn) m.detail_btn_sel = (unsigned)hit.index;
                if ((down & HidNpadButton_A) || hit.kind == Hit_DetailBtn) {
                    RepoItem* item = &g_store.items[m.detail_repo_idx];
                    if (m.detail_btn_sel == 0) {
                        if (startWorker(&worker, Job_InstallOne, m.detail_repo_idx, NULL)) {
                            worker_running = true;
                            appletSetAutoSleepDisabled(true);
                            m.screen = Screen_Busy;
                        }
                    } else if (m.detail_btn_sel == 1 && item->inst.has_backup) {
                        openConfirm(&m, &pending_confirm, Confirm_Rollback,
                                    tr(lang, Str_ConfirmRollbackTitle),
                                    tr(lang, Str_ConfirmRollbackBody),
                                    tr(lang, Str_BtnConfirm), tr(lang, Str_BtnCancel));
                    } else if (m.detail_btn_sel == 2) {
                        item->cfg.include_prereleases = !item->cfg.include_prereleases;
                        storeSaveRepos(&g_store);
                        char cpath[PATH_BUF_SIZE];
                        cacheJsonPath(item->cfg.id, cpath, sizeof(cpath));
                        char* cached = readFileText(cpath, 2u << 20, NULL);
                        if (cached) {
                            githubParseReleasesJson(cached, &item->cfg, &item->remote);
                            item->remote.from_cache = true;
                            free(cached);
                        }
                    } else if (m.detail_btn_sel == 3) {
                        char body[256];
                        snprintf(body, sizeof(body), "%s (%s)", item->cfg.name, item->cfg.repo);
                        openConfirm(&m, &pending_confirm, Confirm_DeleteRepo,
                                    tr(lang, Str_ConfirmDeleteTitle), body,
                                    tr(lang, Str_BtnConfirm), tr(lang, Str_BtnCancel));
                    }
                }
            }
        } else {
            // Screen_Main
            return_screen = Screen_Main;
            if (down & HidNpadButton_Minus) break;

            if (down & HidNpadButton_L) {
                m.tab = (UiTab)((m.tab + UI_TAB_COUNT - 1) % UI_TAB_COUNT);
                m.focus_sidebar = false;
                if (m.tab == Tab_BulkAdd) m.sd_bulk_count = storeCountSdBulkEntries();
                rebuildFilter(&m);
            } else if (down & HidNpadButton_R) {
                m.tab = (UiTab)((m.tab + 1) % UI_TAB_COUNT);
                m.focus_sidebar = false;
                if (m.tab == Tab_BulkAdd) m.sd_bulk_count = storeCountSdBulkEntries();
                rebuildFilter(&m);
            } else if (hit.kind == Hit_Tab) {
                m.tab = (UiTab)hit.index;
                m.focus_sidebar = false;
                if (m.tab == Tab_BulkAdd) m.sd_bulk_count = storeCountSdBulkEntries();
                rebuildFilter(&m);
            } else if (hit.kind == Hit_ViewMode) {
                g_store.settings.view_mode = (UiViewMode)hit.index;
                storeSaveSettings(&g_store);
                clampScroll(&m);
            } else if (m.focus_sidebar) {
                if ((down & HidNpadButton_AnyUp) && m.tab > 0) {
                    m.tab = (UiTab)(m.tab - 1);
                    if (m.tab == Tab_BulkAdd) m.sd_bulk_count = storeCountSdBulkEntries();
                    rebuildFilter(&m);
                } else if ((down & HidNpadButton_AnyDown) && m.tab + 1 < UI_TAB_COUNT) {
                    m.tab = (UiTab)(m.tab + 1);
                    if (m.tab == Tab_BulkAdd) m.sd_bulk_count = storeCountSdBulkEntries();
                    rebuildFilter(&m);
                } else if (down & (HidNpadButton_AnyRight | HidNpadButton_A)) {
                    m.focus_sidebar = false;
                }
            } else if (m.tab == Tab_BulkAdd) {
                if (down & HidNpadButton_AnyLeft) m.focus_sidebar = true;
                if ((down & HidNpadButton_AnyUp) && m.bulk_sel > 0) m.bulk_sel--;
                if ((down & HidNpadButton_AnyDown) && m.bulk_sel + 1 < UI_BULK_COUNT) m.bulk_sel++;
                if (hit.kind == Hit_BulkRow) m.bulk_sel = (unsigned)hit.index;
                if ((down & HidNpadButton_A) || hit.kind == Hit_BulkRow) {
                    if (m.bulk_sel == 0) {
                        if (startWorker(&worker, Job_SyncCatalog, 0, NULL)) {
                            worker_running = true;
                            appletSetAutoSleepDisabled(true);
                            m.screen = Screen_Busy;
                        }
                    } else if (m.bulk_sel == 1) {
                        char input[512] = "";
                        if (showKeyboard(lang == Lang_TR ? "Toplu Repo Ekle (owner/repo, ...)"
                                                         : "Bulk Add Repos (owner/repo, ...)",
                                         "owner/repo, owner2/repo2 or JSON URL",
                                         "", input, sizeof(input))) {
                            launchAddInput(&m, &worker, &worker_running, input);
                        }
                    } else if (m.bulk_sel == 2) {
                        char url[512] = "";
                        if (showKeyboard("JSON Catalog URL",
                                         "https://raw.githubusercontent.com/.../repos.json",
                                         g_store.settings.catalog_url, url, sizeof(url)) && url[0]) {
                            if (startWorker(&worker, Job_BulkImportUrl, 0, url)) {
                                worker_running = true;
                                appletSetAutoSleepDisabled(true);
                                m.screen = Screen_Busy;
                            }
                        }
                    } else if (m.bulk_sel == 3) {
                        if (startWorker(&worker, Job_BulkImportSd, 0, NULL)) {
                            worker_running = true;
                            appletSetAutoSleepDisabled(true);
                            m.screen = Screen_Busy;
                        }
                    } else if (m.bulk_sel == 4) {
                        char url[384] = "";
                        if (showKeyboard(lang == Lang_TR ? "Katalog URL Düzenle" : "Edit Catalog URL",
                                         DEFAULT_CATALOG_URL,
                                         g_store.settings.catalog_url, url, sizeof(url))) {
                            snprintf(g_store.settings.catalog_url,
                                     sizeof(g_store.settings.catalog_url), "%s",
                                     url[0] ? url : DEFAULT_CATALOG_URL);
                            storeSaveSettings(&g_store);
                        }
                    }
                }
            } else if (m.tab == Tab_Settings) {
                if (down & HidNpadButton_AnyLeft) m.focus_sidebar = true;
                if ((down & HidNpadButton_AnyUp) && m.settings_sel > 0) m.settings_sel--;
                if ((down & HidNpadButton_AnyDown) && m.settings_sel + 1 < UI_SETTINGS_COUNT)
                    m.settings_sel++;
                if (hit.kind == Hit_SettingsRow) m.settings_sel = (unsigned)hit.index;
                if ((down & HidNpadButton_A) || hit.kind == Hit_SettingsRow) {
                    if (m.settings_sel == 0) {
                        g_store.settings.theme = (g_store.settings.theme == Theme_NintendoDark)
                            ? Theme_NintendoLight : Theme_NintendoDark;
                        storeSaveSettings(&g_store);
                    } else if (m.settings_sel == 1) {
                        cycleViewMode(&m, 1);
                    } else if (m.settings_sel == 2) {
                        g_store.settings.lang = (g_store.settings.lang == Lang_TR) ? Lang_EN : Lang_TR;
                        storeSaveSettings(&g_store);
                    } else if (m.settings_sel == 3) {
                        g_store.settings.protect_patched_files = !g_store.settings.protect_patched_files;
                        storeSaveSettings(&g_store);
                    } else if (m.settings_sel == 4) {
                        char tok[160] = "";
                        if (showKeyboard("GitHub Personal Access Token",
                                         "ghp_... (leave empty to clear)",
                                         g_store.settings.github_token, tok, sizeof(tok))) {
                            snprintf(g_store.settings.github_token,
                                     sizeof(g_store.settings.github_token), "%s", tok);
                            storeSaveSettings(&g_store);
                        }
                    } else if (m.settings_sel == 5) {
                        openConfirm(&m, &pending_confirm, Confirm_HotReload,
                                    tr(lang, Str_ConfirmReloadTitle),
                                    tr(lang, Str_ConfirmReloadBody),
                                    tr(lang, Str_BtnReloadNow), tr(lang, Str_BtnCancel));
                    } else if (m.settings_sel == 6) {
                        openConfirm(&m, &pending_confirm, Confirm_ResetDefaults,
                                    tr(lang, Str_ConfirmResetTitle),
                                    tr(lang, Str_ConfirmResetBody),
                                    tr(lang, Str_BtnConfirm), tr(lang, Str_BtnCancel));
                    } else if (m.settings_sel == 7) {
                        storeClearCache();
                        openResult(&m, true, tr(lang, Str_ResSuccess),
                                   tr(lang, Str_ResCacheCleared), tr(lang, Str_BtnOk));
                    }
                }
            } else {
                // Repo list / grid / compact tabs
                if (down & HidNpadButton_ZL) cycleViewMode(&m, -1);
                if (down & HidNpadButton_ZR) cycleViewMode(&m, 1);

                if (g_store.settings.view_mode == View_Grid) {
                    if (down & HidNpadButton_AnyLeft) {
                        if (m.filtered_count == 0 || (m.list_sel % UI_GRID_COLS) == 0) {
                            m.focus_sidebar = true;
                        } else {
                            m.list_sel--;
                        }
                    }
                    if (down & HidNpadButton_AnyRight) {
                        if ((m.list_sel % UI_GRID_COLS) + 1 < UI_GRID_COLS &&
                            m.list_sel + 1 < m.filtered_count) {
                            m.list_sel++;
                        }
                    }
                    if (down & HidNpadButton_AnyUp) {
                        if (m.list_sel >= UI_GRID_COLS) m.list_sel -= UI_GRID_COLS;
                    }
                    if (down & HidNpadButton_AnyDown) {
                        if (m.list_sel + UI_GRID_COLS < m.filtered_count) {
                            m.list_sel += UI_GRID_COLS;
                        } else if (m.filtered_count > 0 &&
                                   (m.list_sel / UI_GRID_COLS) < ((m.filtered_count - 1) / UI_GRID_COLS)) {
                            m.list_sel = m.filtered_count - 1;
                        }
                    }
                } else {
                    if (down & HidNpadButton_AnyLeft) m.focus_sidebar = true;
                    if ((down & HidNpadButton_AnyUp) && m.list_sel > 0) m.list_sel--;
                    if ((down & HidNpadButton_AnyDown) && m.list_sel + 1 < m.filtered_count)
                        m.list_sel++;
                }
                clampScroll(&m);

                if (hit.kind == Hit_ListRow) {
                    if ((unsigned)hit.index == m.list_sel) {
                        m.detail_repo_idx = m.filtered[m.list_sel];
                        m.detail_btn_sel = 0;
                        m.changelog_scroll = 0;
                        m.screen = Screen_Detail;
                    } else {
                        m.list_sel = (unsigned)hit.index;
                        clampScroll(&m);
                    }
                } else if ((down & HidNpadButton_A) && m.filtered_count > 0) {
                    m.detail_repo_idx = m.filtered[m.list_sel];
                    m.detail_btn_sel = 0;
                    m.changelog_scroll = 0;
                    m.screen = Screen_Detail;
                } else if (down & HidNpadButton_Y) {
                    g_job_use_index = (m.tab == Tab_All);
                    g_job_index_count = m.filtered_count;
                    if (g_job_index_count > MAX_REPOS) g_job_index_count = MAX_REPOS;
                    for (unsigned k = 0; k < g_job_index_count; k++) {
                        g_job_indices[k] = m.filtered[k];
                    }
                    if (g_job_index_count > 0 && startWorker(&worker, Job_RefreshAll, 0, NULL)) {
                        worker_running = true;
                        appletSetAutoSleepDisabled(true);
                        m.screen = Screen_Busy;
                    }
                } else if (down & HidNpadButton_X) {
                    unsigned upd = 0;
                    for (unsigned i = 0; i < g_store.count; i++) {
                        if (repoHasUpdate(&g_store.items[i])) upd++;
                    }
                    if (upd == 0) {
                        openResult(&m, true, tr(lang, Str_ResSuccess),
                                   tr(lang, Str_ResUpToDateAll), tr(lang, Str_BtnOk));
                    } else {
                        char body[256];
                        snprintf(body, sizeof(body),
                                 lang == Lang_TR ? "%u paket için güncelleme indirilecek ve kurulacak.\nDevam edilsin mi?"
                                                 : "%u package(s) will be downloaded and updated.\nProceed?",
                                 upd);
                        openConfirm(&m, &pending_confirm, Confirm_UpdateAll,
                                    tr(lang, Str_ConfirmUpdateAllTitle), body,
                                    tr(lang, Str_BtnConfirm), tr(lang, Str_BtnCancel));
                    }
                } else if (down & HidNpadButton_Plus) {
                    char input[512] = "";
                    if (showKeyboard(lang == Lang_TR ? "Repo Ekle (tekli veya virgülle toplu)"
                                                     : "Add Repo(s) (single or comma-separated)",
                                     "owner/repo, owner2/repo2 or JSON URL",
                                     "", input, sizeof(input))) {
                        launchAddInput(&m, &worker, &worker_running, input);
                    }
                }
            }
        }

        u32 stride = 0;
        u32* pixels = (u32*)framebufferBegin(fb, &stride);
        uiDraw(pixels, stride / sizeof(u32), &m);
        framebufferEnd(fb);
    }

    blockHome(false);
}

int main(void) {
    // Open HEN session immediately at launch before any reload can invalidate old SM sessions.
    kaihenReloadInit();
    mutexInit(&g_lock);
    storeInit(&g_store);

    // Preload cached catalog/index.json first (instant 0-API metadata for all catalog repos)
    char* idx_cached = readFileText(INDEX_CACHE_FILE, 2u << 20, NULL);
    if (idx_cached) {
        storeApplyCatalogIndexJson(&g_store, idx_cached);
        free(idx_cached);
    }

    // Then preload any per-repo cached GitHub release metadata
    for (unsigned i = 0; i < g_store.count; i++) {
        if (g_store.items[i].remote.checked && g_store.items[i].remote.ok) continue;
        char cpath[PATH_BUF_SIZE];
        cacheJsonPath(g_store.items[i].cfg.id, cpath, sizeof(cpath));
        char* cached = readFileText(cpath, 2u << 20, NULL);
        if (cached) {
            if (githubParseReleasesJson(cached, &g_store.items[i].cfg, &g_store.items[i].remote)) {
                g_store.items[i].remote.from_cache = true;
            }
            free(cached);
        }
    }

    PlFontData text_font = {0}, sym_font = {0};
    Framebuffer fb = {0};
    if (R_SUCCEEDED(plInitialize(PlServiceType_User))) {
        if (R_SUCCEEDED(plGetSharedFontByType(&text_font, PlSharedFontType_Standard)) &&
            R_SUCCEEDED(plGetSharedFontByType(&sym_font, PlSharedFontType_NintendoExt)) &&
            uiInitialize(text_font.address, sym_font.address) &&
            R_SUCCEEDED(framebufferCreate(&fb, nwindowGetDefault(), UI_WIDTH, UI_HEIGHT,
                                          PIXEL_FORMAT_RGBA_8888, 2))) {
            framebufferMakeLinear(&fb);
            runApp(&fb);
            uiShutdown();
            framebufferClose(&fb);
        }
        plExit();
    }

    kaihenReloadExit();
    return 0;
}
