// SPDX-License-Identifier: GPL-2.0-only
#include "reload.h"
#include "config.h"

#include <stdio.h>
#include <string.h>
#ifdef __SWITCH__
#include <switch.h>
#include <kaihen.h>
#endif

#define RELOAD_BEGIN_TIMEOUT_SEC 15

#ifdef __SWITCH__
static Service g_hen_srv;
static Result g_hen_rc = MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
#endif

void kaihenReloadInit(void) {
#ifdef __SWITCH__
    Service ro = {0};
    g_hen_rc = kaihenGetRoSession(&ro);
    if (R_SUCCEEDED(g_hen_rc)) {
        g_hen_rc = kaihenOpenHomebrewSession(&ro, &g_hen_srv);
    }
#endif
}

void kaihenReloadExit(void) {
#ifdef __SWITCH__
    if (g_hen_srv.session) {
        svcCloseHandle(g_hen_srv.session);
        g_hen_srv.session = 0;
    }
#endif
}

bool kaihenReloadAvailable(void) {
#ifdef __SWITCH__
    return R_SUCCEEDED(g_hen_rc) && g_hen_srv.session != 0;
#else
    return false;
#endif
}

#ifdef __SWITCH__
static const char* reloadStageText(UiLang lang, u32 stage) {
    if (lang == Lang_TR) {
        switch (stage) {
        case HenReloadStage_CheckRo:
        case HenReloadStage_StartProcess:
        case HenReloadStage_HandOver: return "Yeni kaiHEN başlatılıyor...";
        case HenReloadStage_CheckIdle:
        case HenReloadStage_LayeredFs: return "LayeredFS çıkarılıyor...";
        case HenReloadStage_Plugins: return "Plugin'ler kapatılıyor...";
        case HenReloadStage_SwitchRo:
        case HenReloadStage_Finish: return "Yeni kaiHEN'e geçiliyor...";
        default: return "Hazırlanıyor...";
        }
    }
    switch (stage) {
    case HenReloadStage_CheckRo:
    case HenReloadStage_StartProcess:
    case HenReloadStage_HandOver: return "Starting new kaiHEN...";
    case HenReloadStage_CheckIdle:
    case HenReloadStage_LayeredFs: return "Unloading LayeredFS...";
    case HenReloadStage_Plugins: return "Stopping plugins...";
    case HenReloadStage_SwitchRo:
    case HenReloadStage_Finish: return "Switching to new kaiHEN...";
    default: return "Preparing...";
    }
}
#endif

void kaihenPerformHotReload(UiLang lang, ReloadProgressCb progress, void* ctx,
                            ReloadLockCb lock_cb, ReloadClosingCb closing_cb,
                            ReloadOutcome* out) {
    memset(out, 0, sizeof(*out));
#ifndef __SWITCH__
    (void)progress; (void)ctx; (void)lock_cb; (void)closing_cb;
    snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResFailed));
    snprintf(out->message, sizeof(out->message), "Hot-reload only available on Switch 2.");
    return;
#else
    if (R_FAILED(g_hen_rc)) {
        snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResFailed));
        snprintf(out->message, sizeof(out->message),
                 lang == Lang_TR ? "kaiHEN oturumu açılamadı (0x%x). Konsolu yeniden başlatın."
                                 : "Could not connect to kaiHEN (0x%x). Restart console.",
                 g_hen_rc);
        return;
    }

    char kver[64];
    int reload_ver = 0;
    if (readKaihenSystemJson(kver, sizeof(kver), &reload_ver) && reload_ver != 1) {
        snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResRestartNeeded));
        snprintf(out->message, sizeof(out->message),
                 lang == Lang_TR ? "SD karttaki kaiHEN hot-reload desteklemiyor (hen_reload=%d).\nKonsolu yeniden başlatın."
                                 : "kaiHEN on SD does not support hot-reload (hen_reload=%d).\nRestart console.",
                 reload_ver);
        return;
    }

    if (lock_cb) lock_cb(ctx);
    if (closing_cb && closing_cb(ctx)) {
        snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResCancelled));
        snprintf(out->message, sizeof(out->message),
                 lang == Lang_TR ? "kaiHEN hot-reload iptal edildi." : "kaiHEN reload cancelled.");
        return;
    }

    if (progress) progress(ctx, tr(lang, Str_BusyReloading), "...", 0.05f);
    Service next = {0};
    Result rc = henReloadFromApplication(&g_hen_srv, &next);
    if (rc == KAIHEN_RESULT_UNKNOWN_COMMAND) {
        snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResRestartNeeded));
        snprintf(out->message, sizeof(out->message),
                 lang == Lang_TR ? "Çalışan kaiHEN hot-reload desteklemiyor.\nKonsolu bir kez yeniden başlatın."
                                 : "Running kaiHEN cannot hot-reload itself.\nRestart console once.");
        return;
    }
    if (R_FAILED(rc)) {
        snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResFailed));
        snprintf(out->message, sizeof(out->message),
                 lang == Lang_TR ? "kaiHEN reload başlatılamadı (0x%x)."
                                 : "Could not start kaiHEN reload (0x%x).", rc);
        return;
    }

    // Follow old HEN until handover
    const u64 deadline = armGetSystemTick() + armNsToTicks(RELOAD_BEGIN_TIMEOUT_SEC * 1000000000ull);
    HenReloadStatus st = {0};
    bool withdrawn = false;
    while (R_SUCCEEDED(henGetReloadStatus(&g_hen_srv, &st))) {
        if (st.phase == HenReloadPhase_None ||
            (st.phase == HenReloadPhase_Failed && st.result == KERNELRESULT(Cancelled))) {
            svcCloseHandle(next.session);
            snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResCancelled));
            snprintf(out->message, sizeof(out->message),
                     lang == Lang_TR ? "Eski kaiHEN çalışmaya devam ediyor."
                                     : "Previous kaiHEN is still running.");
            return;
        }
        if (!withdrawn && closing_cb && closing_cb(ctx)) {
            withdrawn = true;
            henCancelReload(&g_hen_srv);
            continue;
        }
        const bool busy = st.phase == HenReloadPhase_Waiting &&
            armGetSystemTick() > deadline && R_SUCCEEDED(henCancelReload(&g_hen_srv));
        if (busy || st.phase == HenReloadPhase_Failed) {
            svcCloseHandle(next.session);
            snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResFailed));
            if (busy) {
                snprintf(out->message, sizeof(out->message),
                         lang == Lang_TR ? "kaiHEN meşgul, reload yapılmadı. Tekrar deneyin."
                                         : "kaiHEN is busy. Try again.");
            } else {
                snprintf(out->message, sizeof(out->message),
                         lang == Lang_TR ? "Reload hatası (adım %u, 0x%x). /kaihen/hen-reload.txt dosyasına bakın."
                                         : "Reload failed (step %u, 0x%x). See /kaihen/hen-reload.txt.",
                         st.stage, st.result);
            }
            return;
        }
        if (progress) {
            progress(ctx, tr(lang, Str_BusyReloading), reloadStageText(lang, st.stage),
                     0.08f + 0.07f * (float)st.stage);
        }
        svcSleepThread(50000000);
    }

    // Now talk to the new HEN
    out->exit_to_home = true;
    memset(&st, 0, sizeof(st));
    while (R_SUCCEEDED(rc = henGetReloadStatus(&next, &st)) &&
           st.phase != HenReloadPhase_Finished && st.phase != HenReloadPhase_Failed) {
        const char* msg = (st.stage == HenReloadStage_ReplaceRo)
            ? (lang == Lang_TR ? "RO yenileniyor..." : "Reloading RO...")
            : (st.phase == HenReloadPhase_Plugins)
                ? (lang == Lang_TR ? "LayeredFS ve plugin'ler başlatılıyor..."
                                   : "Starting LayeredFS and plugins...")
                : (lang == Lang_TR ? "Yeni kaiHEN bekleniyor..." : "Waiting for new kaiHEN...");
        if (progress) {
            progress(ctx, tr(lang, Str_BusyReloading), msg,
                     st.phase == HenReloadPhase_Plugins ? 0.85f : 0.72f);
        }
        svcSleepThread(50000000);
    }

    if (R_SUCCEEDED(rc) && st.phase == HenReloadPhase_Failed) {
        svcCloseHandle(next.session);
        snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResFailed));
        snprintf(out->message, sizeof(out->message),
                 lang == Lang_TR ? "Yeni RO yanıt vermedi (0x%x). Konsolu yeniden başlatın."
                                 : "New RO did not respond (0x%x). Restart console.", st.result);
        return;
    }

    HenLayeredFsStatus lfs = {0};
    if (R_SUCCEEDED(rc)) rc = henGetLayeredFsStatus(&next, &lfs);
    svcCloseHandle(next.session);
    if (R_FAILED(rc)) {
        snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResFailed));
        snprintf(out->message, sizeof(out->message),
                 lang == Lang_TR ? "Yeni kaiHEN yanıt vermedi (0x%x). Konsolu yeniden başlatın."
                                 : "New kaiHEN did not respond (0x%x). Restart console.", rc);
        return;
    }

    const bool mods_lost = lfs.phase != HenLayeredFsPhase_Ready &&
        !(lfs.phase == HenLayeredFsPhase_Disabled &&
          lfs.disabled_reason == HenLayeredFsDisabledReason_UserSwitch);
    char warn[160] = "";
    if (st.stage == HenReloadStage_ReplaceRo) {
        snprintf(warn, sizeof(warn),
                 lang == Lang_TR ? "\nRO yenilenemedi (0x%x): konsolu yeniden başlatın."
                                 : "\nRO was not reloaded (0x%x): restart console.", st.result);
    } else if (R_FAILED(st.result)) {
        snprintf(warn, sizeof(warn),
                 lang == Lang_TR ? "\nBir adım hata verdi (0x%x): /kaihen/hen-reload.txt"
                                 : "\nOne step failed (0x%x): /kaihen/hen-reload.txt", st.result);
    }

    out->ok = !warn[0];
    snprintf(out->title, sizeof(out->title), "%s", tr(lang, Str_ResReloadDone));
    snprintf(out->message, sizeof(out->message),
             lang == Lang_TR ? "Plugin'ler: %u başlatıldı (%u hata).%s%s"
                             : "Plugins: %u started (%u failed).%s%s",
             st.plugins_started, st.plugins_failed,
             mods_lost ? (lang == Lang_TR ? "\nModlar yeniden başlatmaya kadar devre dışı."
                                          : "\nMods disabled until restart.") : "",
             warn);
#endif
}
