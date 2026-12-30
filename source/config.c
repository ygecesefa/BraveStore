// SPDX-License-Identifier: GPL-2.0-only
#include "config.h"
#include "util.h"

#include <json-c/json.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

const char* categoryToStr(RepoCategory c) {
    switch (c) {
    case Cat_Launcher: return "Launcher";
    case Cat_Emulator: return "Emulator";
    case Cat_Kaihen:   return "CFW-kaiHEN";
    case Cat_Tool:     return "Tool";
    case Cat_Media:    return "Media";
    }
    return "Tool";
}

RepoCategory categoryFromStr(const char* s) {
    if (!s) return Cat_Tool;
    if (!strcasecmp(s, "Launcher")) return Cat_Launcher;
    if (!strcasecmp(s, "Emulator") || !strcasecmp(s, "Emulation")) return Cat_Emulator;
    if (!strcasecmp(s, "CFW-kaiHEN") || !strcasecmp(s, "kaiHEN")) return Cat_Kaihen;
    if (!strcasecmp(s, "Media") || !strcasecmp(s, "Streaming")) return Cat_Media;
    return Cat_Tool;
}

const char* modeToStr(InstallMode m) {
    switch (m) {
    case Mode_DirectNro:  return "direct_nro";
    case Mode_ZipExtract: return "zip_extract";
    case Mode_KaihenPkg:  return "kaihen_pkg";
    }
    return "direct_nro";
}

InstallMode modeFromStr(const char* s) {
    if (!s) return Mode_DirectNro;
    if (!strcasecmp(s, "zip_extract")) return Mode_ZipExtract;
    if (!strcasecmp(s, "kaihen_pkg")) return Mode_KaihenPkg;
    return Mode_DirectNro;
}

static const char* jstr(json_object* obj, const char* key, const char* def) {
    json_object* val = NULL;
    if (obj && json_object_object_get_ex(obj, key, &val) && json_object_is_type(val, json_type_string)) {
        const char* s = json_object_get_string(val);
        return s ? s : def;
    }
    return def;
}

static bool jbool(json_object* obj, const char* key, bool def) {
    json_object* val = NULL;
    if (obj && json_object_object_get_ex(obj, key, &val) && json_object_is_type(val, json_type_boolean)) {
        return json_object_get_boolean(val);
    }
    return def;
}

static uint64_t ju64(json_object* obj, const char* key, uint64_t def) {
    json_object* val = NULL;
    if (obj && json_object_object_get_ex(obj, key, &val) &&
        (json_object_is_type(val, json_type_int) || json_object_is_type(val, json_type_double))) {
        return (uint64_t)json_object_get_int64(val);
    }
    return def;
}

//-----------------------------------------------------------------------------
// Default curated Switch 2 repository catalog
//-----------------------------------------------------------------------------

static void addDefaultRepo(RepoConfig* dst, const char* id, const char* name, const char* repo,
                           RepoCategory cat, bool pre, const char* pattern, InstallMode mode,
                           const char* target, const char* detect, const char* archive_root,
                           const char* checksum, bool hot_reload,
                           const char* const* excludes, unsigned exc_count) {
    memset(dst, 0, sizeof(*dst));
    snprintf(dst->id, sizeof(dst->id), "%s", id);
    snprintf(dst->name, sizeof(dst->name), "%s", name);
    snprintf(dst->repo, sizeof(dst->repo), "%s", repo);
    dst->category = cat;
    dst->include_prereleases = pre;
    snprintf(dst->asset_pattern, sizeof(dst->asset_pattern), "%s", pattern);
    dst->install_mode = mode;
    snprintf(dst->target_path, sizeof(dst->target_path), "%s", target);
    if (detect) snprintf(dst->detect_path, sizeof(dst->detect_path), "%s", detect);
    if (archive_root) snprintf(dst->archive_root, sizeof(dst->archive_root), "%s", archive_root);
    if (checksum) snprintf(dst->checksum_asset, sizeof(dst->checksum_asset), "%s", checksum);
    dst->hot_reload_after = hot_reload;
    for (unsigned i = 0; i < exc_count && i < MAX_EXCLUDES; i++) {
        snprintf(dst->exclude_patterns[dst->exclude_count++], sizeof(dst->exclude_patterns[0]),
                 "%s", excludes[i]);
    }
}

static unsigned buildDefaultRepos(RepoConfig* out, unsigned max_count) {
    unsigned n = 0;
    static const char* const kNx2FlowEx[] = {"nx2-flow/standin.nso", "*.cfg", "prod.keys"};
    static const char* const kKansoEx[]   = {"switch/kanso/kanso-loader.nro", "*.cfg", "prod.keys"};
    static const char* const kCfgKeysEx[] = {"*.cfg", "prod.keys"};
    static const char* const kCfgEx[]     = {"*.cfg"};
    static const char* const kCfgIniEx[]  = {"*.cfg", "*.ini"};
    static const char* const kIniCfgEx[]  = {"*.ini", "*.cfg"};
    static const char* const kIzpsxEx[]   = {"iz2s/modules/izpsx/saves/*", "*.cfg"};

    // --- Launchers (5) ---
    if (n < max_count)
        addDefaultRepo(&out[n++], "nx2-flow", "nx2-flow", "Olmectron/nx2-flow",
                       Cat_Launcher, true, "nx2-flow-*.zip", Mode_ZipExtract,
                       "/", "switch/nx2-flow/nx2-flow.nro", "", "", false, kNx2FlowEx, 3);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kanso", "Kanso", "v0lumehi/kanso",
                       Cat_Launcher, false, "kanso-switch2.zip", Mode_ZipExtract,
                       "/", "switch/kanso/kanso.nro", "", "SHA256SUMS", false, kKansoEx, 3);
    if (n < max_count)
        addDefaultRepo(&out[n++], "nx2-brerun", "NX2 BreRun", "byizmysh/nx2-brerun",
                       Cat_Launcher, false, "nx2-brerun-v*.zip", Mode_ZipExtract,
                       "/", "switch/nx2-brerun/nx2-brerun.nro", "", "SHA256SUMS", false, kCfgKeysEx, 2);
    if (n < max_count)
        addDefaultRepo(&out[n++], "seedswap", "SeedSwap", "Hinoaaaaaf212/SeedSwap",
                       Cat_Launcher, false, "seedswap.nro", Mode_DirectNro,
                       "/switch/seedswap.nro", "switch/seedswap.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "n-launcher", "N-Launcher", "davidkalil10/n-launcher",
                       Cat_Launcher, false, "N-Launcher-*-Switch2.zip", Mode_ZipExtract,
                       "/", "switch/n-launcher/n-launcher.nro", "", "SHA256SUMS.txt", false, kCfgKeysEx, 2);

    // --- Emulators (17) ---
    if (n < max_count)
        addDefaultRepo(&out[n++], "retroarch", "RetroArch", "NerdsMcGee/retroarch-s2",
                       Cat_Emulator, false, "retroarch-switch2-*.zip", Mode_ZipExtract,
                       "/", "switch/retroarch/retroarch_switch.nro", "", "", false, kCfgEx, 1);
    if (n < max_count)
        addDefaultRepo(&out[n++], "dolphin-nx2", "Dolphin NX2 (GC/Wii)", "MegaCadeDev/dolphin-nx2",
                       Cat_Emulator, false, "dolphin.nro", Mode_DirectNro,
                       "/switch/dolphin.nro", "switch/dolphin.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "cemu-nx2", "Cemu-NX2 (Wii U)", "TheAJLive/Cemu-NX2",
                       Cat_Emulator, false, "cemu-switch2.nro", Mode_DirectNro,
                       "/switch/cemu/cemu-switch2.nro", "switch/cemu/cemu-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "ppsspp-nx2", "PPSSPP-NX2 (PSP)", "davidkalil10/ppsspp-nx2",
                       Cat_Emulator, false, "PPSSPP-switch2.nro", Mode_DirectNro,
                       "/switch/ppsspp/PPSSPP-switch2.nro", "switch/ppsspp/PPSSPP-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "ppsspp-xitrix", "PPSSPP-NX2 (XITRIX)", "XITRIX/ppsspp-nx2",
                       Cat_Emulator, false, "PPSSPP-NX2.nro", Mode_DirectNro,
                       "/switch/ppsspp-xitrix/PPSSPP-NX2.nro", "switch/ppsspp-xitrix/PPSSPP-NX2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "vita3k-nx2", "Vita3K-NX2 (PS Vita)", "NaGaa95/Vita3K-nx",
                       Cat_Emulator, false, "Vita3K-NX2.nro", Mode_DirectNro,
                       "/switch/vita3k/Vita3K-NX2.nro", "switch/vita3k/Vita3K-NX2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "toronja", "Toronja (3DS)", "Olmectron/toronja",
                       Cat_Emulator, false, "toronja-switch2.nro", Mode_DirectNro,
                       "/switch/toronja/toronja-switch2.nro", "switch/toronja/toronja-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaizhar", "Kaizhar / Azahar (3DS)", "wowilookgood/kaizhar",
                       Cat_Emulator, false, "kaizhar.nro", Mode_DirectNro,
                       "/switch/kaizhar.nro", "switch/kaizhar.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "ouncesx2", "OunceSX2 (PS2)", "nyathea/OunceSX2",
                       Cat_Emulator, false, "OunceSX2.nro", Mode_DirectNro,
                       "/switch/OunceSX2.nro", "switch/OunceSX2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "sw2ps2", "SW2PS2 (PS2)", "Rodpad/SW2PS2",
                       Cat_Emulator, false, "sw2ps2.nro", Mode_DirectNro,
                       "/switch/sw2ps2/sw2ps2.nro", "switch/sw2ps2/sw2ps2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "izpsx", "IZPSX (PS1 / IZ2S)", "byizmysh/IZPSX-emulator",
                       Cat_Emulator, false, "izpsx-emulator-*.zip", Mode_ZipExtract,
                       "/", "iz2s/modules/izpsx/launcher.iza", "", "", false, kIzpsxEx, 2);
    if (n < max_count)
        addDefaultRepo(&out[n++], "melonds-switch2", "melonDS (NDS)", "ac1dburnz/melonDS-switch2",
                       Cat_Emulator, true, "melonds-switch2*.zip", Mode_ZipExtract,
                       "/", "switch/melonds/melonds-switch2.nro", "", "", false, kCfgIniEx, 2);
    if (n < max_count)
        addDefaultRepo(&out[n++], "mgba-switch2", "mGBA (GBA/GBC 1080p)", "wowilookgood/mgba",
                       Cat_Emulator, false, "mgba.nro", Mode_DirectNro,
                       "/switch/mgba/mgba.nro", "switch/mgba/mgba.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "sw2nes", "SW2NES (NES)", "Rodpad/SW2NES",
                       Cat_Emulator, false, "sw2nes.nro", Mode_DirectNro,
                       "/switch/sw2nes/sw2nes.nro", "switch/sw2nes/sw2nes.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "sw2snes", "SW2SNES (SNES)", "Rodpad/SW2SNES",
                       Cat_Emulator, false, "sw2snes.nro", Mode_DirectNro,
                       "/switch/sw2snes/sw2snes.nro", "switch/sw2snes/sw2snes.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "eden-switch2", "Eden Switch 2 PoC", "Olmectron/eden-switch2-poc",
                       Cat_Emulator, false, "eden.nro", Mode_DirectNro,
                       "/switch/eden.nro", "switch/eden.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "scummvm-s2", "ScummVM-S2", "Netfreak25/scummvm-s2",
                       Cat_Emulator, false, "scummvm-s2-*-default-engines.zip", Mode_ZipExtract,
                       "/switch/scummvm", "switch/scummvm/scummvm.nro", "scummvm", "", false, kIniCfgEx, 2);

    // --- kaiHEN (4) ---
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaihen-official", "kaiHEN (Resmi)", "ouncebrew/kaihen",
                       Cat_Kaihen, false, "kaiHEN-*.zip", Mode_KaihenPkg,
                       "/", "kaihen/bin/hen/main", "", "", true, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaihen-seanheuc", "kaiHEN (SeanHeuc)", "SeanHeuc/kaihen",
                       Cat_Kaihen, false, "kaiHEN-*.zip", Mode_KaihenPkg,
                       "/", "kaihen/bin/hen/main", "", "", true, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaihen-nx2-fork", "kaiHEN (nx2-fork)", "Olmectron/nx2-flow",
                       Cat_Kaihen, true, "kaihen-nx2-fork-*.zip", Mode_KaihenPkg,
                       "/", "kaihen/bin/hen/main", "", "", true, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "okaihen", "okaihen (Custom)",
                       "Doofenshmirtz-Homebrew-Incorporated/okaihen",
                       Cat_Kaihen, false, "okaihen.zip", Mode_KaihenPkg,
                       "/", "kaihen/bin/hen/main", "", "SHA256SUMS.txt", true, NULL, 0);

    // --- Tools & Plugins (23) ---
    if (n < max_count)
        addDefaultRepo(&out[n++], "bravestore", "BraveStore", "ygecesefa/BraveStore",
                       Cat_Tool, false, "bravestore.nro", Mode_DirectNro,
                       "/switch/bravestore.nro", "switch/bravestore.nro", "", "SHA256SUMS.txt", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaihen-updater", "kaiHEN Updater", "ouncebrew/kaihen-updater",
                       Cat_Tool, false, "kaihen-updater.nro", Mode_DirectNro,
                       "/switch/kaihen-updater.nro", "switch/kaihen-updater.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "sw2transfer", "SW2Transfer (FTP/Web)", "Rodpad/SW2Transfer",
                       Cat_Tool, false, "sw2transfer.nro", Mode_DirectNro,
                       "/switch/sw2transfer.nro", "switch/sw2transfer.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "ouncemtp", "OunceMTP (USB)", "venustrikes/ouncemtp",
                       Cat_Tool, false, "ouncemtp.nro", Mode_DirectNro,
                       "/switch/ouncemtp.nro", "switch/ouncemtp.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "sphaira", "Sphaira (HBMenu)", "NaGaa95/sphaira",
                       Cat_Tool, false, "sphaira.zip", Mode_ZipExtract,
                       "/switch/sphaira", "switch/sphaira/sphaira.nro", "nx2/switch/sphaira", "", false, kIniCfgEx, 2);
    if (n < max_count)
        addDefaultRepo(&out[n++], "jksv-ns2", "JKSV-NS2 (Save)", "Aster145/JKSV-NS2",
                       Cat_Tool, false, "JKSV-NS2-*.nro", Mode_DirectNro,
                       "/switch/JKSV/JKSV.nro", "switch/JKSV/JKSV.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "checkpoint", "Checkpoint (Save)", "wowilookgood/Checkpoint",
                       Cat_Tool, false, "Checkpoint-hen.nro", Mode_DirectNro,
                       "/switch/checkpoint/Checkpoint-hen.nro", "switch/checkpoint/Checkpoint-hen.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "pksm", "PKSM (Pokemon Save)", "wowilookgood/PKSM",
                       Cat_Tool, false, "PKSM-hen.nro", Mode_DirectNro,
                       "/switch/pksm/PKSM-hen.nro", "switch/pksm/PKSM-hen.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "pkforge-switch2", "PKForge (Pokemon)", "sh00kapic/PKForge-Switch2",
                       Cat_Tool, false, "PKForge.nro", Mode_DirectNro,
                       "/switch/PKForge/PKForge.nro", "switch/PKForge/PKForge.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "nhse", "NHSE (ACNH Save)", "sh00kapic/nhse",
                       Cat_Tool, false, "nhse.nro", Mode_DirectNro,
                       "/switch/nhse.nro", "switch/nhse.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "iz2s-cheese", "IZ2S Cheese", "byizmysh/iz2s-cheese",
                       Cat_Tool, false, "iz2s-cheese.nro", Mode_DirectNro,
                       "/switch/iz2s-cheese/iz2s-cheese.nro", "switch/iz2s-cheese/iz2s-cheese.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaivesper", "KaiVesper", "Sank-kab/KaiVesper",
                       Cat_Tool, true, "kaivesper.nro", Mode_DirectNro,
                       "/switch/kaivesper.nro", "switch/kaivesper.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "civ-autoloader", "Civ-Autoloader S2", "SeanHeuc/Civ-Autoloader",
                       Cat_Tool, false, "Civ-Autoloader-S2.nro", Mode_DirectNro,
                       "/switch/Civ-Autoloader-S2.nro", "switch/Civ-Autoloader-S2.nro", "", "SHA256SUMS.txt", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "hpak", "hpak (Pkg Manager)", "ouncebrew/hpak",
                       Cat_Tool, false, "hpak.nro", Mode_DirectNro,
                       "/switch/hpak.nro", "switch/hpak.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "90dns-tester", "90DNS Tester", "souldbminerr/90DNS-Tester",
                       Cat_Tool, false, "Switch_90DNS_tester.nro", Mode_DirectNro,
                       "/switch/Switch_90DNS_tester.nro", "switch/Switch_90DNS_tester.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "cheeky-nands", "cheeky-nands (NAND)", "s8n/cheeky-nands",
                       Cat_Tool, false, "cheeky-nands-switch2.nro", Mode_DirectNro,
                       "/switch/cheeky-nands-switch2.nro", "switch/cheeky-nands-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "blacklist-tool", "blacklist-tool", "s8n/blacklist-tool",
                       Cat_Tool, false, "blacklist-tool-switch2.nro", Mode_DirectNro,
                       "/switch/blacklist-tool-switch2.nro", "switch/blacklist-tool-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "sdbench", "SDBench (SD Hız)", "Horizon-OC/sdbench",
                       Cat_Tool, false, "sdbench_ounce.nro", Mode_DirectNro,
                       "/switch/sdbench_ounce.nro", "switch/sdbench_ounce.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "screentester-ounce", "ScreenTester-Ounce", "syboxez/ScreenTester-Ounce",
                       Cat_Tool, false, "ScreenTester-Ounce.nro", Mode_DirectNro,
                       "/switch/ScreenTester-Ounce.nro", "switch/ScreenTester-Ounce.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "internal-speakers", "Force Internal Speakers", "souldbminerr/switch_internal_speakers_nro",
                       Cat_Tool, false, "switch_internal_speakers_nro.nro", Mode_DirectNro,
                       "/switch/internal-speakers/switch_internal_speakers_nro.nro", "switch/internal-speakers/switch_internal_speakers_nro.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "nxgallery", "NXGallery", "wowilookgood/NXGallery",
                       Cat_Tool, false, "NXGallery-hen.nro", Mode_DirectNro,
                       "/switch/nxgallery/NXGallery-hen.nro", "switch/nxgallery/NXGallery-hen.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaihen-ftpd-plugin", "FTPD Plugin (kaiHEN)", "NerdsMcGee/kaihen-ftpd-plugin",
                       Cat_Tool, false, "kaihen-ftpd-plugin-*.zip", Mode_ZipExtract,
                       "/", "kaihen/plugins/ftpd.nso", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "webmanager-nx2", "Web File Manager Plugin", "OverkillLabs3/webmanager-nx2",
                       Cat_Tool, false, "webmanager-nx2-*.zip", Mode_ZipExtract,
                       "/", "kaihen/plugins/webfm.nso", "", "SHA256SUMS.txt", false, NULL, 0);

    // --- Media & Streaming (15) ---
    if (n < max_count)
        addDefaultRepo(&out[n++], "akira-ounce", "Akira / Chiaki (PS5)", "chiaki-ng/akira-ounce",
                       Cat_Media, false, "akira.nro", Mode_DirectNro,
                       "/switch/akira/akira.nro", "switch/akira/akira.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "super-moonlight-nx2", "Super Moonlight NX2", "davidkalil10/super-moonlight-nx2",
                       Cat_Media, false, "super-moonlight-nx2.nro", Mode_DirectNro,
                       "/switch/moonlight-nx2/super-moonlight-nx2.nro", "switch/moonlight-nx2/super-moonlight-nx2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "green-nx", "Green NX (Xbox)", "davidkalil10/green-nx_switch-2",
                       Cat_Media, true, "green-nx-switch2.nro", Mode_DirectNro,
                       "/switch/green-nx/green-nx-switch2.nro", "switch/green-nx/green-nx-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "switchnow", "SwitchNOW (GFN)", "davidkalil10/Switch2NOW",
                       Cat_Media, false, "SwitchNOW-switch2.nro", Mode_DirectNro,
                       "/switch/switch2now/SwitchNOW-switch2.nro", "switch/switch2now/SwitchNOW-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "chromium-nx", "Chromium NX2", "shodowlo/chromium-nx",
                       Cat_Media, false, "chromium-nx2.nro", Mode_DirectNro,
                       "/switch/chromium-nx/chromium-nx2.nro", "switch/chromium-nx/chromium-nx2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "netsurf-switch2", "NetSurf Browser", "davidkalil10/netsurf-switch2",
                       Cat_Media, false, "netsurf-switch2.nro", Mode_DirectNro,
                       "/switch/netsurf/netsurf-switch2.nro", "switch/netsurf/netsurf-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaitube", "KaiTube (YouTube)", "Sank-kab/KaiTube",
                       Cat_Media, true, "KaiTube*.nro", Mode_DirectNro,
                       "/switch/kaitube/KaiTube.nro", "switch/kaitube/KaiTube.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaiplayer", "KaiPlayer", "mizuiroame/kaiplayer",
                       Cat_Media, false, "KaiPlayer.nro", Mode_DirectNro,
                       "/switch/kaiplayer/KaiPlayer.nro", "switch/kaiplayer/KaiPlayer.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kaivideo", "KaiVideo", "mizuiroame/kaivideo",
                       Cat_Media, false, "KaiVideo.nro", Mode_DirectNro,
                       "/switch/kaivideo/KaiVideo.nro", "switch/kaivideo/KaiVideo.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "kairadio", "KaiRadio", "mizuiroame/kairadio",
                       Cat_Media, false, "KaiRadio.nro", Mode_DirectNro,
                       "/switch/kairadio/KaiRadio.nro", "switch/kairadio/KaiRadio.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "ouncefin", "Ouncefin (Jellyfin)", "souldbminerr/ouncefin",
                       Cat_Media, false, "ouncefin.nro", Mode_DirectNro,
                       "/switch/ouncefin/ouncefin.nro", "switch/ouncefin/ouncefin.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "switchfin-nx2", "Switchfin NX2", "Lucaspec72/switchfin",
                       Cat_Media, false, "SwitchfinNX2.nro", Mode_DirectNro,
                       "/switch/SwitchfinNX2/SwitchfinNX2.nro", "switch/SwitchfinNX2/SwitchfinNX2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "stremnx2", "StremNX2 (Stremio)", "davidkalil10/StremNX2",
                       Cat_Media, false, "stremnx-switch2.nro", Mode_DirectNro,
                       "/switch/stremnx-switch2.nro", "switch/stremnx-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "switch2iptv", "Switch2IPTV", "davidkalil10/switch2iptv",
                       Cat_Media, false, "IptvPlayerSwitch-switch2.nro", Mode_DirectNro,
                       "/switch/switch2iptv/IptvPlayerSwitch-switch2.nro", "switch/switch2iptv/IptvPlayerSwitch-switch2.nro", "", "", false, NULL, 0);
    if (n < max_count)
        addDefaultRepo(&out[n++], "gmca", "GMCA Media Center", "thcolin/gamepad-media-center-aggregator",
                       Cat_Media, false, "GMCA-switch2.nro.zip", Mode_ZipExtract,
                       "/switch/GMCA", "switch/GMCA/GMCA-switch2.nro", "", "", false, NULL, 0);

    return n;
}

//-----------------------------------------------------------------------------
// Load / Save JSON files
//-----------------------------------------------------------------------------

static void loadSettings(StoreSettings* s) {
    s->lang = Lang_TR;
    s->theme = Theme_NintendoLight;
    s->view_mode = View_Grid;
    s->protect_patched_files = true;
    s->github_token[0] = '\0';
    snprintf(s->catalog_url, sizeof(s->catalog_url), "%s", DEFAULT_CATALOG_URL);

    char* text = readFileText(SETTINGS_FILE, 65536, NULL);
    if (!text) return;
    json_object* root = json_tokener_parse(text);
    free(text);
    if (!root || !json_object_is_type(root, json_type_object)) {
        if (root) json_object_put(root);
        return;
    }
    const char* lang = jstr(root, "lang", "tr");
    s->lang = (!strcasecmp(lang, "en")) ? Lang_EN : Lang_TR;
    const char* theme = jstr(root, "theme", "nintendo_light");
    s->theme = (!strcasecmp(theme, "nintendo_dark") || !strcasecmp(theme, "dark"))
        ? Theme_NintendoDark : Theme_NintendoLight;
    const char* vm = jstr(root, "view_mode", "grid");
    if (!strcasecmp(vm, "list")) s->view_mode = View_List;
    else if (!strcasecmp(vm, "compact")) s->view_mode = View_Compact;
    else s->view_mode = View_Grid;
    s->protect_patched_files = jbool(root, "protect_patched_files", true);
    snprintf(s->github_token, sizeof(s->github_token), "%s", jstr(root, "github_token", ""));
    const char* cat_url = jstr(root, "catalog_url", DEFAULT_CATALOG_URL);
    snprintf(s->catalog_url, sizeof(s->catalog_url), "%s",
             (cat_url && cat_url[0]) ? cat_url : DEFAULT_CATALOG_URL);
    json_object_put(root);
}

static const char* themeToStr(UiTheme t) {
    return t == Theme_NintendoDark ? "nintendo_dark" : "nintendo_light";
}

static const char* viewModeToStr(UiViewMode v) {
    switch (v) {
    case View_List:    return "list";
    case View_Compact: return "compact";
    case View_Grid:    return "grid";
    }
    return "grid";
}

bool storeSaveSettings(const StoreState* store) {
    json_object* root = json_object_new_object();
    if (!root) return false;
    json_object_object_add(root, "lang",
                           json_object_new_string(store->settings.lang == Lang_EN ? "en" : "tr"));
    json_object_object_add(root, "theme",
                           json_object_new_string(themeToStr(store->settings.theme)));
    json_object_object_add(root, "view_mode",
                           json_object_new_string(viewModeToStr(store->settings.view_mode)));
    json_object_object_add(root, "protect_patched_files",
                           json_object_new_boolean(store->settings.protect_patched_files));
    json_object_object_add(root, "github_token",
                           json_object_new_string(store->settings.github_token));
    json_object_object_add(root, "catalog_url",
                           json_object_new_string(store->settings.catalog_url[0]
                               ? store->settings.catalog_url : DEFAULT_CATALOG_URL));
    const char* serialized = json_object_to_json_string_ext(root, JSON_C_TO_STRING_PRETTY);
    const bool ok = serialized && writeFileAtomic(SETTINGS_FILE, serialized, strlen(serialized));
    json_object_put(root);
    return ok;
}

static bool parseRepoObject(json_object* obj, RepoConfig* c) {
    if (!obj || !json_object_is_type(obj, json_type_object)) return false;
    const char* repo = jstr(obj, "repo", "");
    if (!repo[0]) return false;

    memset(c, 0, sizeof(*c));
    const char* id = jstr(obj, "id", "");
    if (id[0]) snprintf(c->id, sizeof(c->id), "%s", id);
    else makeRepoId(repo, c->id, sizeof(c->id));

    const char* name = jstr(obj, "name", "");
    snprintf(c->name, sizeof(c->name), "%s", name[0] ? name : repo);
    snprintf(c->repo, sizeof(c->repo), "%s", repo);
    c->category = categoryFromStr(jstr(obj, "category", "Tool"));
    c->include_prereleases = jbool(obj, "include_prereleases", false);
    snprintf(c->asset_pattern, sizeof(c->asset_pattern), "%s",
             jstr(obj, "asset_pattern", "*.nro"));
    c->install_mode = modeFromStr(jstr(obj, "install_mode", "direct_nro"));
    snprintf(c->target_path, sizeof(c->target_path), "%s",
             jstr(obj, "target_path", "/switch/"));
    snprintf(c->detect_path, sizeof(c->detect_path), "%s",
             jstr(obj, "detect_path", ""));
    snprintf(c->archive_root, sizeof(c->archive_root), "%s",
             jstr(obj, "archive_root", ""));
    snprintf(c->checksum_asset, sizeof(c->checksum_asset), "%s",
             jstr(obj, "checksum_asset", ""));
    c->hot_reload_after = jbool(obj, "hot_reload_after", c->install_mode == Mode_KaihenPkg);

    json_object* ex = NULL;
    if (json_object_object_get_ex(obj, "exclude_patterns", &ex) &&
        json_object_is_type(ex, json_type_array)) {
        const size_t exlen = json_object_array_length(ex);
        for (size_t k = 0; k < exlen && c->exclude_count < MAX_EXCLUDES; k++) {
            json_object* e = json_object_array_get_idx(ex, k);
            if (e && json_object_is_type(e, json_type_string)) {
                snprintf(c->exclude_patterns[c->exclude_count++],
                         sizeof(c->exclude_patterns[0]), "%s", json_object_get_string(e));
            }
        }
    }
    return true;
}

static bool loadRepos(StoreState* store, int* out_catalog_ver) {
    if (out_catalog_ver) *out_catalog_ver = 0;
    char* text = readFileText(REPOS_FILE, 2u << 20, NULL);
    if (!text) return false;
    json_object* root = json_tokener_parse(text);
    free(text);
    if (!root) return false;

    json_object* arr = NULL;
    if (json_object_is_type(root, json_type_array)) {
        arr = root;
    } else if (json_object_is_type(root, json_type_object)) {
        json_object* cv = NULL;
        if (out_catalog_ver && json_object_object_get_ex(root, "catalog_version", &cv))
            *out_catalog_ver = json_object_get_int(cv);
        json_object_object_get_ex(root, "repos", &arr);
    }
    if (!arr || !json_object_is_type(arr, json_type_array)) {
        json_object_put(root);
        return false;
    }

    store->count = 0;
    const size_t len = json_object_array_length(arr);
    for (size_t i = 0; i < len && store->count < MAX_REPOS; i++) {
        json_object* obj = json_object_array_get_idx(arr, i);
        RepoItem* item = &store->items[store->count];
        memset(item, 0, sizeof(*item));
        if (!parseRepoObject(obj, &item->cfg)) continue;
        store->count++;
    }
    json_object_put(root);
    return store->count > 0;
}

bool storeSaveRepos(const StoreState* store) {
    json_object* root = json_object_new_object();
    json_object* arr = json_object_new_array();
    if (!root || !arr) {
        if (root) json_object_put(root);
        if (arr) json_object_put(arr);
        return false;
    }
    json_object_object_add(root, "schema_version", json_object_new_int(1));
    json_object_object_add(root, "catalog_version", json_object_new_int(CATALOG_VERSION));
    for (unsigned i = 0; i < store->count; i++) {
        const RepoConfig* c = &store->items[i].cfg;
        json_object* obj = json_object_new_object();
        json_object_object_add(obj, "id", json_object_new_string(c->id));
        json_object_object_add(obj, "name", json_object_new_string(c->name));
        json_object_object_add(obj, "repo", json_object_new_string(c->repo));
        json_object_object_add(obj, "category", json_object_new_string(categoryToStr(c->category)));
        json_object_object_add(obj, "include_prereleases",
                               json_object_new_boolean(c->include_prereleases));
        json_object_object_add(obj, "asset_pattern", json_object_new_string(c->asset_pattern));
        json_object_object_add(obj, "install_mode",
                               json_object_new_string(modeToStr(c->install_mode)));
        json_object_object_add(obj, "target_path", json_object_new_string(c->target_path));
        if (c->detect_path[0])
            json_object_object_add(obj, "detect_path", json_object_new_string(c->detect_path));
        if (c->archive_root[0])
            json_object_object_add(obj, "archive_root", json_object_new_string(c->archive_root));
        json_object* ex = json_object_new_array();
        for (unsigned k = 0; k < c->exclude_count; k++)
            json_object_array_add(ex, json_object_new_string(c->exclude_patterns[k]));
        json_object_object_add(obj, "exclude_patterns", ex);
        json_object_object_add(obj, "checksum_asset", json_object_new_string(c->checksum_asset));
        json_object_object_add(obj, "hot_reload_after",
                               json_object_new_boolean(c->hot_reload_after));
        json_object_array_add(arr, obj);
    }
    json_object_object_add(root, "repos", arr);
    const char* serialized = json_object_to_json_string_ext(root, JSON_C_TO_STRING_PRETTY);
    const bool ok = serialized && writeFileAtomic(REPOS_FILE, serialized, strlen(serialized));
    json_object_put(root);
    return ok;
}

static void loadInstalled(StoreState* store) {
    char* text = readFileText(INSTALLED_FILE, 512 * 1024, NULL);
    if (!text) return;
    json_object* root = json_tokener_parse(text);
    free(text);
    if (!root || !json_object_is_type(root, json_type_object)) {
        if (root) json_object_put(root);
        return;
    }
    json_object* entries = NULL;
    if (!json_object_object_get_ex(root, "installed", &entries) ||
        !json_object_is_type(entries, json_type_object)) {
        entries = root;
    }

    for (unsigned i = 0; i < store->count; i++) {
        json_object* rec = NULL;
        if (!json_object_object_get_ex(entries, store->items[i].cfg.id, &rec) ||
            !json_object_is_type(rec, json_type_object)) continue;
        InstalledState* st = &store->items[i].inst;
        st->known = true;
        snprintf(st->tag, sizeof(st->tag), "%s", jstr(rec, "tag", ""));
        snprintf(st->asset_name, sizeof(st->asset_name), "%s", jstr(rec, "asset_name", ""));
        st->size = ju64(rec, "size", 0);
        snprintf(st->sha256, sizeof(st->sha256), "%s", jstr(rec, "sha256", ""));
        snprintf(st->installed_at, sizeof(st->installed_at), "%s", jstr(rec, "installed_at", ""));
        snprintf(st->backup_path, sizeof(st->backup_path), "%s", jstr(rec, "backup_path", ""));
    }
    json_object_put(root);
}

bool storeSaveInstalled(const StoreState* store) {
    json_object* root = json_object_new_object();
    json_object* entries = json_object_new_object();
    if (!root || !entries) {
        if (root) json_object_put(root);
        if (entries) json_object_put(entries);
        return false;
    }
    for (unsigned i = 0; i < store->count; i++) {
        const InstalledState* st = &store->items[i].inst;
        if (!st->known && !st->backup_path[0]) continue;
        json_object* rec = json_object_new_object();
        json_object_object_add(rec, "tag", json_object_new_string(st->tag));
        json_object_object_add(rec, "asset_name", json_object_new_string(st->asset_name));
        json_object_object_add(rec, "size", json_object_new_int64((int64_t)st->size));
        json_object_object_add(rec, "sha256", json_object_new_string(st->sha256));
        json_object_object_add(rec, "installed_at", json_object_new_string(st->installed_at));
        json_object_object_add(rec, "backup_path", json_object_new_string(st->backup_path));
        json_object_object_add(entries, store->items[i].cfg.id, rec);
    }
    json_object_object_add(root, "installed", entries);
    const char* serialized = json_object_to_json_string_ext(root, JSON_C_TO_STRING_PRETTY);
    const bool ok = serialized && writeFileAtomic(INSTALLED_FILE, serialized, strlen(serialized));
    json_object_put(root);
    return ok;
}

//-----------------------------------------------------------------------------
// Local inspection & Helpers
//-----------------------------------------------------------------------------

bool readKaihenSystemJson(char* version, size_t ver_size, int* hen_reload) {
    if (version && ver_size) snprintf(version, ver_size, "unknown");
    if (hen_reload) *hen_reload = 0;
    char path[PATH_BUF_SIZE];
    makeSdPath(path, sizeof(path), "kaihen/system.json");
    char* text = readFileText(path, 65536, NULL);
    if (!text) return false;
    json_object* root = json_tokener_parse(text);
    free(text);
    if (!root || !json_object_is_type(root, json_type_object)) {
        if (root) json_object_put(root);
        return false;
    }
    const char* ver = jstr(root, "version", "");
    const bool found = ver[0] != '\0';
    if (found && version && ver_size) snprintf(version, ver_size, "%s", ver);
    json_object* hr = NULL;
    if (hen_reload && json_object_object_get_ex(root, "hen_reload", &hr)) {
        *hen_reload = json_object_get_int(hr);
    }
    json_object_put(root);
    return found;
}

void storeScanLocal(StoreState* store) {
    readKaihenSystemJson(store->kaihen_version, sizeof(store->kaihen_version),
                         &store->kaihen_reload_ver);

    for (unsigned i = 0; i < store->count; i++) {
        RepoItem* item = &store->items[i];
        const RepoConfig* c = &item->cfg;
        InstalledState* st = &item->inst;

        char check[PATH_BUF_SIZE] = "";
        if (c->detect_path[0]) {
            makeSdPath(check, sizeof(check), c->detect_path);
        } else if (c->install_mode == Mode_DirectNro && c->target_path[0]) {
            makeSdPath(check, sizeof(check), c->target_path);
        } else if (c->install_mode == Mode_KaihenPkg) {
            makeSdPath(check, sizeof(check), "kaihen/bin/hen/main");
        }
        st->file_present = check[0] ? fileExists(check) : st->known;

        // If a kaiHEN package isn't recorded yet in installed.json, reflect system.json on official/seanheuc
        if (!st->known && c->install_mode == Mode_KaihenPkg &&
            strcmp(store->kaihen_version, "unknown") != 0 &&
            (!strcmp(c->id, "kaihen-seanheuc") || !strcmp(c->id, "kaihen-official"))) {
            // Only show as local detected without claiming exact fork unless recorded
            if (!st->tag[0]) snprintf(st->tag, sizeof(st->tag), "%s", store->kaihen_version);
        }

        // Check backup existence
        st->has_backup = false;
        if (st->backup_path[0] && fileExists(st->backup_path)) {
            st->has_backup = true;
        } else if (c->install_mode == Mode_DirectNro && c->target_path[0]) {
            char tgt[384], bak[400];
            makeSdPath(tgt, sizeof(tgt), c->target_path);
            snprintf(bak, sizeof(bak), "%s.bak", tgt);
            if (fileExists(bak)) {
                snprintf(st->backup_path, sizeof(st->backup_path), "%s", bak);
                st->has_backup = true;
            }
        } else {
            char bdir[384];
            snprintf(bdir, sizeof(bdir), "%s/%s/manifest.json", BACKUP_DIR, c->id);
            if (fileExists(bdir)) {
                snprintf(st->backup_path, sizeof(st->backup_path), "%s/%s", BACKUP_DIR, c->id);
                st->has_backup = true;
            }
        }
    }
}

int storeFindById(const StoreState* store, const char* id) {
    for (unsigned i = 0; i < store->count; i++) {
        if (!strcmp(store->items[i].cfg.id, id)) return (int)i;
    }
    return -1;
}

int storeFindByRepo(const StoreState* store, const char* repo) {
    if (!repo || !repo[0]) return -1;
    for (unsigned i = 0; i < store->count; i++) {
        if (!strcasecmp(store->items[i].cfg.repo, repo)) return (int)i;
    }
    return -1;
}

unsigned storeMergeReposJson(StoreState* store, const char* json_text, unsigned* out_skipped) {
    if (out_skipped) *out_skipped = 0;
    if (!json_text || !json_text[0]) return 0;
    json_object* root = json_tokener_parse(json_text);
    if (!root) return 0;

    json_object* arr = NULL;
    if (json_object_is_type(root, json_type_array)) {
        arr = root;
    } else if (json_object_is_type(root, json_type_object)) {
        json_object_object_get_ex(root, "repos", &arr);
    }
    if (!arr || !json_object_is_type(arr, json_type_array)) {
        json_object_put(root);
        return 0;
    }

    unsigned added = 0, skipped = 0;
    const size_t len = json_object_array_length(arr);
    for (size_t i = 0; i < len && store->count < MAX_REPOS; i++) {
        json_object* obj = json_object_array_get_idx(arr, i);
        RepoConfig cfg;
        if (!parseRepoObject(obj, &cfg)) {
            skipped++;
            continue;
        }
        if (storeFindById(store, cfg.id) >= 0) {
            skipped++;
            continue;
        }
        RepoItem* slot = &store->items[store->count++];
        memset(slot, 0, sizeof(*slot));
        slot->cfg = cfg;
        added++;
    }
    json_object_put(root);
    if (out_skipped) *out_skipped = skipped;
    if (added > 0) {
        storeSaveRepos(store);
        storeScanLocal(store);
    }
    return added;
}

unsigned storeApplyCatalogIndexJson(StoreState* store, const char* json_text) {
    if (!json_text || !json_text[0]) return 0;
    json_object* root = json_tokener_parse(json_text);
    if (!root || !json_object_is_type(root, json_type_object)) {
        if (root) json_object_put(root);
        return 0;
    }
    json_object* rels = NULL;
    if (!json_object_object_get_ex(root, "releases", &rels) ||
        !json_object_is_type(rels, json_type_object)) {
        json_object_put(root);
        return 0;
    }

    unsigned updated = 0;
    for (unsigned i = 0; i < store->count; i++) {
        RepoItem* item = &store->items[i];
        json_object* rec = NULL;
        if (!json_object_object_get_ex(rels, item->cfg.id, &rec) ||
            !json_object_is_type(rec, json_type_object)) {
            continue;
        }
        const char* dl = jstr(rec, "download_url", "");
        const char* tag = jstr(rec, "tag", "");
        if (!dl[0] || !tag[0]) continue;

        RemoteState* r = &item->remote;
        memset(r, 0, sizeof(*r));
        r->checked = true;
        r->ok = true;
        r->from_cache = false;
        r->prerelease = jbool(rec, "prerelease", false);
        snprintf(r->tag, sizeof(r->tag), "%s", tag);
        snprintf(r->release_name, sizeof(r->release_name), "%s", jstr(rec, "release_name", ""));
        snprintf(r->published_at, sizeof(r->published_at), "%.10s", jstr(rec, "published_at", ""));
        snprintf(r->asset_name, sizeof(r->asset_name), "%s", jstr(rec, "asset_name", ""));
        r->asset_size = ju64(rec, "asset_size", 0);
        snprintf(r->download_url, sizeof(r->download_url), "%s", dl);
        snprintf(r->asset_sha256, sizeof(r->asset_sha256), "%s", jstr(rec, "asset_sha256", ""));
        snprintf(r->checksum_url, sizeof(r->checksum_url), "%s", jstr(rec, "checksum_url", ""));
        snprintf(r->changelog, sizeof(r->changelog), "%s", jstr(rec, "changelog", ""));
        updated++;
    }
    json_object_put(root);
    return updated;
}

unsigned storeCountSdBulkEntries(void) {
    unsigned count = 0;
    char* txt = readFileText(BULK_TXT_FILE, 512 * 1024, NULL);
    if (txt) {
        char* p = txt;
        while (*p) {
            char* eol = strchr(p, '\n');
            if (eol) *eol = '\0';
            char* s = p;
            while (*s == ' ' || *s == '\t' || *s == '\r') s++;
            if (*s && *s != '#') {
                char* hash = strchr(s, '#');
                if (hash) *hash = '\0';
                char* pipe = strchr(s, '|');
                if (pipe) {
                    if (strchr(s, '/') && strchr(s, '/') < pipe) count++;
                } else {
                    char* tok = s;
                    while (*tok) {
                        while (*tok == ' ' || *tok == '\t' || *tok == ',' || *tok == ';' || *tok == '\r') tok++;
                        if (!*tok) break;
                        char* start = tok;
                        while (*tok && *tok != ' ' && *tok != '\t' && *tok != ',' && *tok != ';' && *tok != '\r') tok++;
                        char saved = *tok;
                        *tok = '\0';
                        if (strchr(start, '/')) count++;
                        *tok = saved;
                    }
                }
            }
            if (!eol) break;
            p = eol + 1;
        }
        free(txt);
    }

    char* js = readFileText(BULK_JSON_FILE, 2u << 20, NULL);
    if (js) {
        json_object* root = json_tokener_parse(js);
        free(js);
        if (root) {
            json_object* arr = NULL;
            if (json_object_is_type(root, json_type_array)) arr = root;
            else if (json_object_is_type(root, json_type_object)) json_object_object_get_ex(root, "repos", &arr);
            if (arr && json_object_is_type(arr, json_type_array)) {
                count += (unsigned)json_object_array_length(arr);
            }
            json_object_put(root);
        }
    }
    return count;
}

unsigned storeRestoreDefaults(StoreState* store) {
    RepoConfig* defs = calloc(128, sizeof(RepoConfig));
    if (!defs) return 0;
    const unsigned n = buildDefaultRepos(defs, 128);
    unsigned added = 0;
    for (unsigned i = 0; i < n && store->count < MAX_REPOS; i++) {
        if (storeFindById(store, defs[i].id) >= 0) continue;
        memset(&store->items[store->count], 0, sizeof(RepoItem));
        store->items[store->count].cfg = defs[i];
        store->count++;
        added++;
    }
    free(defs);
    storeSaveRepos(store);
    storeScanLocal(store);
    return added;
}

void storeInit(StoreState* store) {
    memset(store, 0, sizeof(*store));
    store->rate_remaining = -1;
    store->rate_limit = -1;
    makeDirs(CONFIG_DIR);
    makeDirs(CACHE_DIR);
    makeDirs(BACKUP_DIR);

    loadSettings(&store->settings);
    int loaded_catalog_ver = 0;
    if (!loadRepos(store, &loaded_catalog_ver)) {
        RepoConfig* defs = calloc(128, sizeof(RepoConfig));
        if (defs) {
            const unsigned n = buildDefaultRepos(defs, 128);
            for (unsigned i = 0; i < n && store->count < MAX_REPOS; i++) {
                memset(&store->items[store->count], 0, sizeof(RepoItem));
                store->items[store->count].cfg = defs[i];
                store->count++;
            }
            free(defs);
        }
        storeSaveRepos(store);
    } else if (loaded_catalog_ver < CATALOG_VERSION) {
        // Auto-migrate repos.json to latest catalog version without deleting custom entries.
        storeRestoreDefaults(store);
    }
    if (!fileExists(BULK_TXT_FILE) && !fileExists(BULK_JSON_FILE)) {
        static const char kBulkTemplate[] =
            "# BraveStore Toplu Repo Ekleme Listesi / Bulk Repo Add Queue\n"
            "# Her satira bir repo yazin (istege bagli | Kategori).\n"
            "# Kategoriler: Launcher, Emulator, CFW-kaiHEN, Tool, Media\n"
            "# Ornek:\n"
            "# owner/repo\n"
            "# owner/another-emu | Emulator\n";
        writeFileAtomic(BULK_TXT_FILE, kBulkTemplate, sizeof(kBulkTemplate) - 1);
    }
    loadInstalled(store);
    storeScanLocal(store);
}

bool repoHasUpdate(const RepoItem* item) {
    if (!item->remote.checked || !item->remote.ok || !item->remote.tag[0]) return false;
    if (!item->inst.known || !item->inst.tag[0]) return false;
    return compareVersionTags(item->remote.tag, item->inst.tag) > 0;
}

void storeClearCache(void) {
    removeTree(CACHE_DIR);
    makeDirs(CACHE_DIR);
}

void cacheJsonPath(const char* repo_id, char* out, size_t out_size) {
    snprintf(out, out_size, "%s/%s.json", CACHE_DIR, repo_id);
}

void cacheEtagPath(const char* repo_id, char* out, size_t out_size) {
    snprintf(out, out_size, "%s/%s.etag", CACHE_DIR, repo_id);
}
