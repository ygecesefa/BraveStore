// SPDX-License-Identifier: GPL-2.0-only
#include "installer.h"
#include "github.h"
#include "http.h"
#include "util.h"

#include <json-c/json.h>
#include <minizip/unzip.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define MAX_STAGE_FILES 2048
#define STAGE_DIR       WORK_DIR "/staging"
#define DL_FILE         WORK_DIR "/download.part"

typedef struct {
    char rel[MAX_STAGE_FILES][256]; ///< Relative to SD root, no leading slash
    unsigned count;
} RelFileList;

static bool relListHas(const RelFileList* list, const char* rel) {
    for (unsigned i = 0; i < list->count; i++) {
        if (strcmp(list->rel[i], rel) == 0) return true;
    }
    return false;
}

static bool matchesExclude(const RepoConfig* cfg, bool protect_patched, const char* rel,
                           const char* dst_full) {
    // 1. Hard golden protection: saves are NEVER overwritten!
    if (isHardProtectedSavePath(rel)) return true;

    // 2. Existing user config files / prod.keys are NEVER overwritten!
    if (isProtectedUserConfig(rel) && fileExists(dst_full)) return true;

    // 3. Repo exclude patterns (standin.nso, kanso-loader.nro, *.cfg, etc.)
    if (protect_patched) {
        const char* base = strrchr(rel, '/');
        base = base ? base + 1 : rel;
        for (unsigned i = 0; i < cfg->exclude_count; i++) {
            const char* pat = cfg->exclude_patterns[i];
            if (globMatch(pat, rel) || (!strchr(pat, '/') && globMatch(pat, base))) {
                // Only protect if it's a wildcard config or the protected file exists / is explicitly excluded
                if (strchr(pat, '/') != NULL || fileExists(dst_full)) return true;
            }
        }
    }
    return false;
}

//-----------------------------------------------------------------------------
// Backup manifest (for zip_extract & kaihen_pkg rollback)
//-----------------------------------------------------------------------------

static bool saveBackupManifest(const char* backup_dir, const char* prev_tag,
                               const RelFileList* installed, const bool* had_old) {
    json_object* root = json_object_new_object();
    json_object* files = json_object_new_array();
    if (!root || !files) {
        if (root) json_object_put(root);
        if (files) json_object_put(files);
        return false;
    }
    json_object_object_add(root, "prev_tag", json_object_new_string(prev_tag ? prev_tag : ""));
    for (unsigned i = 0; i < installed->count; i++) {
        json_object* f = json_object_new_object();
        json_object_object_add(f, "path", json_object_new_string(installed->rel[i]));
        json_object_object_add(f, "existed", json_object_new_boolean(had_old[i]));
        json_object_array_add(files, f);
    }
    json_object_object_add(root, "files", files);
    char mpath[1024];
    if (snprintf(mpath, sizeof(mpath), "%s/manifest.json", backup_dir) >= (int)sizeof(mpath)) {
        json_object_put(root);
        return false;
    }
    const char* s = json_object_to_json_string_ext(root, JSON_C_TO_STRING_PRETTY);
    const bool ok = s && writeFileAtomic(mpath, s, strlen(s));
    json_object_put(root);
    return ok;
}

static bool commitStagedFiles(const RelFileList* files, const char* backup_dir,
                              const char* prev_tag, InstallProgressCb progress, void* prog_ctx,
                              UiLang lang, char* err, size_t err_size) {
    removeTree(backup_dir);
    if (!makeDirs(backup_dir)) {
        snprintf(err, err_size, "Could not create backup folder.");
        return false;
    }

    bool had_old[MAX_STAGE_FILES];
    memset(had_old, 0, sizeof(had_old));

    unsigned done = 0;
    bool ok = true;
    for (; ok && done < files->count; done++) {
        char src[PATH_BUF_SIZE], dst[PATH_BUF_SIZE], bak[1024];
        snprintf(src, sizeof(src), "%s/%s", STAGE_DIR, files->rel[done]);
        makeSdPath(dst, sizeof(dst), files->rel[done]);
        if (snprintf(bak, sizeof(bak), "%s/files/%s", backup_dir, files->rel[done]) >= (int)sizeof(bak)) {
            ok = false;
            break;
        }

        if (progress) {
            progress(prog_ctx, tr(lang, Str_BusyInstalling), files->rel[done],
                     (float)done / (float)(files->count ? files->count : 1));
        }

        if (!makeParents(dst)) {
            ok = false;
            break;
        }
        if (fileExists(dst)) {
            had_old[done] = true;
            if (!makeParents(bak) || rename(dst, bak) != 0) {
                ok = false;
                break;
            }
        }
        if (rename(src, dst) != 0) {
            // Rollback current file immediately if old existed
            if (had_old[done] && fileExists(bak)) rename(bak, dst);
            ok = false;
            break;
        }
    }

    if (!ok) {
        // Atomic rollback of all previously moved files
        while (done > 0) {
            done--;
            char dst[PATH_BUF_SIZE], bak[1024];
            makeSdPath(dst, sizeof(dst), files->rel[done]);
            if (snprintf(bak, sizeof(bak), "%s/files/%s", backup_dir, files->rel[done]) >= (int)sizeof(bak))
                continue;
            unlink(dst);
            if (had_old[done] && fileExists(bak)) {
                rename(bak, dst);
            }
        }
        removeTree(backup_dir);
        snprintf(err, err_size, "File replacement failed; previous files restored.");
        return false;
    }

    saveBackupManifest(backup_dir, prev_tag, files, had_old);
    return true;
}

//-----------------------------------------------------------------------------
// Streaming download with live SHA-256 and speed
//-----------------------------------------------------------------------------

typedef struct {
    FILE* fp;
    BrewSha256 sha;
    uint64_t written;
    bool write_err;
    InstallProgressCb progress;
    void* prog_ctx;
    UiLang lang;
    char label[128];
} DlContext;

static bool dlSink(void* ctx, const void* bytes, size_t size) {
    DlContext* d = (DlContext*)ctx;
    if (fwrite(bytes, 1, size, d->fp) != size) {
        d->write_err = true;
        return false;
    }
    brewSha256Update(&d->sha, bytes, size);
    d->written += size;
    return true;
}

static void dlProgress(void* ctx, uint64_t done, uint64_t total, double bps) {
    DlContext* d = (DlContext*)ctx;
    if (!d->progress) return;
    char done_s[32], tot_s[32], spd_s[32], detail[256];
    formatSize(done, done_s, sizeof(done_s));
    formatSize((uint64_t)(bps > 0 ? bps : 0), spd_s, sizeof(spd_s));
    if (total != UINT64_MAX && total > 0) {
        formatSize(total, tot_s, sizeof(tot_s));
        snprintf(detail, sizeof(detail), "%s\n%s / %s  (%s/s)", d->label, done_s, tot_s, spd_s);
        d->progress(d->prog_ctx, tr(d->lang, Str_BusyDownloading), detail,
                    (float)done / (float)total);
    } else {
        snprintf(detail, sizeof(detail), "%s\n%s  (%s/s)", d->label, done_s, spd_s);
        d->progress(d->prog_ctx, tr(d->lang, Str_BusyDownloading), detail, -1.0f);
    }
}

//-----------------------------------------------------------------------------
// Zip extraction helpers
//-----------------------------------------------------------------------------

static bool extractOneZipFile(unzFile zf, const char* dst_path, char* buf) {
    if (!makeParents(dst_path) || unzOpenCurrentFile(zf) != UNZ_OK) return false;
    FILE* out = fopen(dst_path, "wb");
    int r = out ? 1 : -1;
    while (r > 0) {
        r = unzReadCurrentFile(zf, buf, COPY_BUF_SIZE);
        if (r > 0 && fwrite(buf, 1, (size_t)r, out) != (size_t)r) r = -1;
    }
    if (out && fclose(out) != 0) r = -1;
    return unzCloseCurrentFile(zf) == UNZ_OK && r == 0;
}

typedef enum {
    KaihenLayout_None = 0,
    KaihenLayout_Standard,  ///< [prefix/]kaihen/... (+ optional [prefix/]bootstrap.bin)
    KaihenLayout_BinRoot,   ///< okaihen style: hen/main, ro/main, attach/*, bootstrap.bin at root
} KaihenLayout;

static KaihenLayout detectKaihenZipLayout(unzFile zf, char prefix[256]) {
    prefix[0] = '\0';
    unz_global_info64 gi;
    if (unzGetGlobalInfo64(zf, &gi) != UNZ_OK || gi.number_entry > 4096) return KaihenLayout_None;

    bool has_root_hen = false, has_root_ro = false;
    bool found_std = false;

    for (uint64_t i = 0; i < gi.number_entry; i++) {
        char name[512] = "";
        if ((i ? unzGoToNextFile(zf) : unzGoToFirstFile(zf)) != UNZ_OK) break;
        if (unzGetCurrentFileInfo64(zf, NULL, name, sizeof(name) - 1, NULL, 0, NULL, 0) != UNZ_OK)
            break;

        const char* k = strstr(name, "kaihen/bin/hen/main");
        if (k && (k == name || k[-1] == '/')) {
            const size_t plen = (size_t)(k - name);
            if (plen < 256) {
                memcpy(prefix, name, plen);
                prefix[plen] = '\0';
                found_std = true;
                break;
            }
        }
        if (strcmp(name, "hen/main") == 0) has_root_hen = true;
        if (strcmp(name, "ro/main") == 0) has_root_ro = true;
    }

    if (found_std) return KaihenLayout_Standard;
    if (has_root_hen && has_root_ro) return KaihenLayout_BinRoot;
    return KaihenLayout_None;
}

static bool isBootstrapEntry(const char* name, const char* prefix) {
    const size_t plen = strlen(prefix);
    size_t parent = plen ? plen - 1 : 0;
    while (parent && prefix[parent - 1] != '/') parent--;
    return (!strncmp(name, prefix, plen) && strcmp(name + plen, "bootstrap.bin") == 0) ||
           (!strncmp(name, prefix, parent) && strcmp(name + parent, "bootstrap.bin") == 0);
}

static bool stageKaihenZip(const char* zip_path, RelFileList* files,
                           InstallProgressCb progress, void* prog_ctx, UiLang lang,
                           char* err, size_t err_size) {
    unzFile zf = unzOpen64(zip_path);
    if (!zf) {
        snprintf(err, err_size, "Could not open kaiHEN zip archive.");
        return false;
    }

    char prefix[256] = "";
    const KaihenLayout layout = detectKaihenZipLayout(zf, prefix);
    if (layout == KaihenLayout_None) {
        unzClose(zf);
        snprintf(err, err_size, "Zip does not contain a valid kaiHEN package (hen/main missing).");
        return false;
    }

    unz_global_info64 gi;
    char* buf = malloc(COPY_BUF_SIZE);
    bool ok = buf && unzGetGlobalInfo64(zf, &gi) == UNZ_OK;
    const size_t plen = strlen(prefix);

    for (uint64_t i = 0; ok && i < gi.number_entry; i++) {
        char name[512] = "";
        if ((i ? unzGoToNextFile(zf) : unzGoToFirstFile(zf)) != UNZ_OK ||
            unzGetCurrentFileInfo64(zf, NULL, name, sizeof(name) - 1, NULL, 0, NULL, 0) != UNZ_OK) {
            ok = false;
            break;
        }
        const size_t nlen = strlen(name);
        if (!nlen || name[nlen - 1] == '/') continue;

        char rel[256] = "";
        if (layout == KaihenLayout_Standard) {
            if (isBootstrapEntry(name, prefix)) {
                snprintf(rel, sizeof(rel), "kaihen/bin/bootstrap.bin");
            } else if (!strncmp(name, prefix, plen) &&
                       !strncmp(name + plen, "kaihen/", 7)) {
                snprintf(rel, sizeof(rel), "%s", name + plen);
            } else {
                continue; // skip hbmenu.nro, README.txt, etc.
            }
        } else { // KaihenLayout_BinRoot (okaihen)
            if (!strncmp(name, "hen/", 4) || !strncmp(name, "ro/", 3) ||
                !strncmp(name, "attach/", 7) || strcmp(name, "bootstrap.bin") == 0) {
                if (snprintf(rel, sizeof(rel), "kaihen/bin/%s", name) >= (int)sizeof(rel)) continue;
            } else {
                continue; // skip libkaihen/ SDK files
            }
        }

        if (!isSafeRelPath(rel) || relListHas(files, rel)) continue;
        if (files->count >= MAX_STAGE_FILES) {
            ok = false;
            break;
        }
        if (progress) {
            progress(prog_ctx, tr(lang, Str_BusyExtracting), rel,
                     (float)i / (float)(gi.number_entry ? gi.number_entry : 1));
        }
        char stage_dst[PATH_BUF_SIZE];
        snprintf(stage_dst, sizeof(stage_dst), "%s/%s", STAGE_DIR, rel);
        if (!extractOneZipFile(zf, stage_dst, buf)) {
            ok = false;
            break;
        }
        snprintf(files->rel[files->count++], sizeof(files->rel[0]), "%s", rel);
    }

    free(buf);
    unzClose(zf);

    if (!ok || !relListHas(files, "kaihen/bin/hen/main")) {
        snprintf(err, err_size, "kaiHEN extraction failed or hen/main missing.");
        return false;
    }

    // Put kaihen/system.json last so interrupted install is always detectable
    for (unsigned i = 0; i + 1 < files->count; i++) {
        if (strcmp(files->rel[i], "kaihen/system.json") == 0) {
            char tmp[256];
            strcpy(tmp, files->rel[files->count - 1]);
            strcpy(files->rel[files->count - 1], files->rel[i]);
            strcpy(files->rel[i], tmp);
            break;
        }
    }
    return true;
}

static bool stageGenericZip(const char* zip_path, const RepoConfig* cfg, bool protect_patched,
                            RelFileList* files, InstallOutcome* out,
                            InstallProgressCb progress, void* prog_ctx, UiLang lang) {
    unzFile zf = unzOpen64(zip_path);
    if (!zf) {
        snprintf(out->error, sizeof(out->error), "Could not open zip archive.");
        return false;
    }

    unz_global_info64 gi;
    if (unzGetGlobalInfo64(zf, &gi) != UNZ_OK || gi.number_entry == 0 || gi.number_entry > 8192) {
        unzClose(zf);
        snprintf(out->error, sizeof(out->error), "Invalid or empty zip archive.");
        return false;
    }

    // Normalize optional cfg->archive_root (strip leading and trailing slashes)
    char aroot[132] = "";
    size_t aroot_len = 0;
    if (cfg->archive_root[0]) {
        const char* ar = stripLeadingSlash(cfg->archive_root);
        snprintf(aroot, sizeof(aroot) - 2, "%s", ar);
        aroot_len = strlen(aroot);
        while (aroot_len > 0 && aroot[aroot_len - 1] == '/') aroot[--aroot_len] = '\0';
        if (aroot_len > 0) {
            aroot[aroot_len++] = '/';
            aroot[aroot_len] = '\0';
        }
    }

    // Scan once: check if archive_root matches any entry, and check if all entries start with "sdcard/"
    bool has_aroot = false;
    bool all_sdcard = true;
    for (uint64_t i = 0; i < gi.number_entry; i++) {
        char name[512] = "";
        if ((i ? unzGoToNextFile(zf) : unzGoToFirstFile(zf)) != UNZ_OK ||
            unzGetCurrentFileInfo64(zf, NULL, name, sizeof(name) - 1, NULL, 0, NULL, 0) != UNZ_OK) {
            all_sdcard = false;
            break;
        }
        const char* stripped = stripLeadingSlash(name);
        if (aroot_len > 0 && strncmp(stripped, aroot, aroot_len) == 0) {
            has_aroot = true;
        }
        if (strncmp(name, "sdcard/", 7) != 0) {
            all_sdcard = false;
        }
    }

    const char* target_rel = stripLeadingSlash(cfg->target_path);
    char* buf = malloc(COPY_BUF_SIZE);
    bool ok = buf != NULL;

    for (uint64_t i = 0; ok && i < gi.number_entry; i++) {
        char name[512] = "";
        if ((i ? unzGoToNextFile(zf) : unzGoToFirstFile(zf)) != UNZ_OK ||
            unzGetCurrentFileInfo64(zf, NULL, name, sizeof(name) - 1, NULL, 0, NULL, 0) != UNZ_OK) {
            ok = false;
            break;
        }
        const size_t nlen = strlen(name);
        if (!nlen || name[nlen - 1] == '/') continue;

        const char* entry = stripLeadingSlash(name);
        if (has_aroot) {
            if (strncmp(entry, aroot, aroot_len) != 0) continue;
            entry += aroot_len;
        } else if (all_sdcard) {
            entry = name + 7;
        }
        entry = stripLeadingSlash(entry);
        if (!entry[0]) continue;
        // Ignore macOS AppleDouble junk
        if (strncmp(entry, "__MACOSX/", 9) == 0 || strstr(entry, "/._") != NULL ||
            strncmp(entry, "._", 2) == 0) continue;

        char rel[256];
        if (target_rel[0]) {
            size_t tlen = strlen(target_rel);
            const bool slash = target_rel[tlen - 1] == '/';
            if (snprintf(rel, sizeof(rel), "%s%s%s", target_rel, slash ? "" : "/", entry) >=
                (int)sizeof(rel)) {
                ok = false;
                break;
            }
        } else {
            if (snprintf(rel, sizeof(rel), "%s", entry) >= (int)sizeof(rel)) {
                ok = false;
                break;
            }
        }

        if (!isSafeRelPath(rel)) {
            ok = false;
            snprintf(out->error, sizeof(out->error), "Unsafe path in zip: %s", rel);
            break;
        }

        char dst_full[PATH_BUF_SIZE];
        makeSdPath(dst_full, sizeof(dst_full), rel);
        if (matchesExclude(cfg, protect_patched, rel, dst_full)) {
            out->skipped_protected++;
            if (!out->skipped_example[0]) {
                snprintf(out->skipped_example, sizeof(out->skipped_example), "%s", rel);
            }
            continue;
        }

        if (files->count >= MAX_STAGE_FILES) {
            ok = false;
            snprintf(out->error, sizeof(out->error), "Archive contains too many files.");
            break;
        }

        if (progress) {
            progress(prog_ctx, tr(lang, Str_BusyExtracting), rel,
                     (float)i / (float)gi.number_entry);
        }

        char stage_dst[PATH_BUF_SIZE];
        snprintf(stage_dst, sizeof(stage_dst), "%s/%s", STAGE_DIR, rel);
        if (!extractOneZipFile(zf, stage_dst, buf)) {
            ok = false;
            snprintf(out->error, sizeof(out->error), "Failed extracting: %s (CRC/disk error).", rel);
            break;
        }

        // Verify NRO0 magic on every extracted .nro!
        if (hasExtensionCase(rel, ".nro") && !checkNroMagicFile(stage_dst)) {
            ok = false;
            snprintf(out->error, sizeof(out->error), "Invalid NRO header (not NRO0): %s", rel);
            break;
        }

        snprintf(files->rel[files->count++], sizeof(files->rel[0]), "%s", rel);
    }

    free(buf);
    unzClose(zf);
    if (ok && files->count == 0) {
        snprintf(out->error, sizeof(out->error), "No installable files found in archive.");
        return false;
    }
    return ok;
}

//-----------------------------------------------------------------------------
// Core install from local downloaded/staged file
//-----------------------------------------------------------------------------

bool installerInstallLocalFile(StoreState* store, unsigned repo_index,
                               const char* local_file, const char* tag,
                               const char* asset_name, const char* expected_sha256,
                               InstallProgressCb progress, void* prog_ctx,
                               InstallLockCb lock_cb, InstallOutcome* out) {
    memset(out, 0, sizeof(*out));
    if (repo_index >= store->count) {
        snprintf(out->error, sizeof(out->error), "Invalid repo index.");
        return false;
    }

    RepoItem* item = &store->items[repo_index];
    const RepoConfig* cfg = &item->cfg;
    const UiLang lang = store->settings.lang;

    // Step 1: SHA-256 verification
    if (progress) progress(prog_ctx, tr(lang, Str_BusyVerifying), asset_name, -1.0f);
    char actual_sha[65] = "";
    uint64_t actual_size = 0;
    if (!brewSha256FileHex(local_file, actual_sha, &actual_size)) {
        snprintf(out->error, sizeof(out->error), "Could not read downloaded file for SHA-256.");
        return false;
    }
    if (expected_sha256 && expected_sha256[0]) {
        if (strcasecmp(actual_sha, expected_sha256) != 0) {
            snprintf(out->error, sizeof(out->error),
                     "SHA-256 mismatch!\nExpected: %.16s...\nActual:   %.16s...",
                     expected_sha256, actual_sha);
            return false;
        }
        out->sha256_verified = true;
    }

    char ts[32];
    formatTimestamp(ts, sizeof(ts));

    // Step 2: Mode-specific validation & atomic install
    if (cfg->install_mode == Mode_DirectNro) {
        if (!checkNroMagicFile(local_file)) {
            snprintf(out->error, sizeof(out->error),
                     "Invalid .nro file (missing NRO0 magic at 0x10).");
            return false;
        }

        char target_rel[256];
        const char* raw_t = stripLeadingSlash(cfg->target_path);
        if (!raw_t[0] || raw_t[strlen(raw_t) - 1] == '/') {
            snprintf(target_rel, sizeof(target_rel), "%s%s",
                     raw_t[0] ? raw_t : "switch/", asset_name);
        } else {
            snprintf(target_rel, sizeof(target_rel), "%s", raw_t);
        }
        if (!isSafeRelPath(target_rel)) {
            snprintf(out->error, sizeof(out->error), "Unsafe target path: %s", target_rel);
            return false;
        }

        char dst[400], part[420], bak[420];
        makeSdPath(dst, sizeof(dst), target_rel);
        snprintf(part, sizeof(part), "%s.part", dst);
        snprintf(bak, sizeof(bak), "%s.bak", dst);

        if (!makeParents(dst)) {
            snprintf(out->error, sizeof(out->error), "Could not create target directory.");
            return false;
        }

        // Put file into <target>.part (same filesystem for atomic rename!)
        if (strcmp(local_file, part) != 0) {
            if (!copyFile(local_file, part)) {
                snprintf(out->error, sizeof(out->error), "Could not stage %s.part.", target_rel);
                return false;
            }
        }

        if (lock_cb) lock_cb(prog_ctx);
        if (progress) progress(prog_ctx, tr(lang, Str_BusyInstalling), target_rel, 0.85f);

        bool had_old = fileExists(dst);
        if (had_old) {
            if (fileExists(bak)) unlink(bak);
            if (rename(dst, bak) != 0) {
                unlink(part);
                snprintf(out->error, sizeof(out->error), "Could not back up existing %s.", target_rel);
                return false;
            }
        }
        if (rename(part, dst) != 0) {
            unlink(part);
            if (had_old && fileExists(bak)) rename(bak, dst);
            snprintf(out->error, sizeof(out->error), "Atomic rename failed for %s.", target_rel);
            return false;
        }

        out->files_installed = 1;
        out->ok = true;

        item->inst.known = true;
        snprintf(item->inst.tag, sizeof(item->inst.tag), "%s", tag ? tag : "");
        snprintf(item->inst.asset_name, sizeof(item->inst.asset_name), "%s", asset_name ? asset_name : "");
        item->inst.size = actual_size;
        snprintf(item->inst.sha256, sizeof(item->inst.sha256), "%s", actual_sha);
        snprintf(item->inst.installed_at, sizeof(item->inst.installed_at), "%s", ts);
        if (had_old) {
            snprintf(item->inst.backup_path, sizeof(item->inst.backup_path), "%s", bak);
            item->inst.has_backup = true;
        }
        item->inst.file_present = true;
        storeSaveInstalled(store);

        snprintf(out->summary, sizeof(out->summary), "%s %s\n-> /%s%s",
                 cfg->name, tag ? tag : "", target_rel,
                 out->sha256_verified ? "\nSHA-256 + NRO0 OK" : "\nNRO0 OK");
        return true;
    }

    // Archive modes: zip_extract & kaihen_pkg
    removeTree(STAGE_DIR);
    if (!makeDirs(STAGE_DIR)) {
        snprintf(out->error, sizeof(out->error), "Could not create staging directory.");
        return false;
    }

    RelFileList* files = calloc(1, sizeof(RelFileList));
    if (!files) {
        snprintf(out->error, sizeof(out->error), "Out of memory.");
        return false;
    }

    bool staged = false;
    if (cfg->install_mode == Mode_KaihenPkg) {
        staged = stageKaihenZip(local_file, files, progress, prog_ctx, lang,
                                out->error, sizeof(out->error));
    } else {
        staged = stageGenericZip(local_file, cfg, store->settings.protect_patched_files,
                                 files, out, progress, prog_ctx, lang);
    }

    if (!staged) {
        free(files);
        removeTree(STAGE_DIR);
        return false;
    }

    // For kaiHEN: take dedicated dated backup in /kaihen/backups/<timestamp>/ BEFORE touching /kaihen/bin/
    if (cfg->install_mode == Mode_KaihenPkg) {
        char cur_bin[PATH_BUF_SIZE], cur_sys[PATH_BUF_SIZE];
        makeSdPath(cur_bin, sizeof(cur_bin), "kaihen/bin");
        makeSdPath(cur_sys, sizeof(cur_sys), "kaihen/system.json");
        if (isDirectory(cur_bin)) {
            char kbak[384], kbak_bin[600], kbak_sys[600];
            makeSdPath(kbak, sizeof(kbak), "kaihen/backups");
            snprintf(out->kaihen_backup_dir, sizeof(out->kaihen_backup_dir),
                     "%s/%s", kbak, ts);
            snprintf(kbak_bin, sizeof(kbak_bin), "%s/bin", out->kaihen_backup_dir);
            snprintf(kbak_sys, sizeof(kbak_sys), "%s/system.json", out->kaihen_backup_dir);
            if (progress) progress(prog_ctx, tr(lang, Str_BusyBackingUp), "/kaihen/backups/...", -1.0f);
            if (!copyTree(cur_bin, kbak_bin)) {
                free(files);
                removeTree(STAGE_DIR);
                snprintf(out->error, sizeof(out->error), "Could not back up /kaihen/bin.");
                return false;
            }
            if (fileExists(cur_sys)) copyFile(cur_sys, kbak_sys);
        }
    }

    char bdir[400];
    snprintf(bdir, sizeof(bdir), "%s/%s", BACKUP_DIR, cfg->id);

    if (lock_cb) lock_cb(prog_ctx);
    const bool committed = commitStagedFiles(files, bdir, item->inst.tag,
                                             progress, prog_ctx, lang,
                                             out->error, sizeof(out->error));
    out->files_installed = files->count;
    free(files);
    removeTree(STAGE_DIR);
    if (!committed) return false;

    out->ok = true;
    item->inst.known = true;
    snprintf(item->inst.tag, sizeof(item->inst.tag), "%s", tag ? tag : "");
    snprintf(item->inst.asset_name, sizeof(item->inst.asset_name), "%s", asset_name ? asset_name : "");
    item->inst.size = actual_size;
    snprintf(item->inst.sha256, sizeof(item->inst.sha256), "%s", actual_sha);
    snprintf(item->inst.installed_at, sizeof(item->inst.installed_at), "%s", ts);
    snprintf(item->inst.backup_path, sizeof(item->inst.backup_path), "%s", bdir);
    item->inst.has_backup = true;
    item->inst.file_present = true;
    storeSaveInstalled(store);
    storeScanLocal(store);

    if (cfg->install_mode == Mode_KaihenPkg) {
        int reload_ver = 0;
        char kver[64];
        const bool has_sys = readKaihenSystemJson(kver, sizeof(kver), &reload_ver);
        if (cfg->hot_reload_after && (!has_sys || reload_ver == 1)) {
            out->offer_hot_reload = true;
        } else {
            out->kaihen_needs_reboot = true;
        }
    }

    char extra[320] = "";
    if (out->skipped_protected > 0) {
        snprintf(extra, sizeof(extra), "\n%u protected file(s) kept (%.120s)",
                 out->skipped_protected, out->skipped_example);
    }
    char bak_note[160] = "";
    if (out->kaihen_backup_dir[0]) {
        snprintf(bak_note, sizeof(bak_note), "\nBackup: /kaihen/backups/%s", ts);
    }
    snprintf(out->summary, sizeof(out->summary), "%s %s (%u files)%s%s%s",
             cfg->name, tag ? tag : "", out->files_installed,
             out->sha256_verified ? "\nSHA-256 OK" : "", extra, bak_note);
    return true;
}

bool installerInstallRepo(StoreState* store, unsigned repo_index,
                          InstallProgressCb progress, void* prog_ctx,
                          InstallLockCb lock_cb, volatile bool* cancel,
                          InstallOutcome* out) {
    memset(out, 0, sizeof(*out));
    if (repo_index >= store->count) {
        snprintf(out->error, sizeof(out->error), "Invalid repo index.");
        return false;
    }

    RepoItem* item = &store->items[repo_index];
    const UiLang lang = store->settings.lang;
    if (!item->remote.ok || !item->remote.download_url[0]) {
        if (!githubFetchRepo(item, &store->settings, &store->rate_remaining,
                             &store->rate_limit, cancel)) {
            snprintf(out->error, sizeof(out->error), "%s",
                     item->remote.error[0] ? item->remote.error : "Could not fetch release info.");
            return false;
        }
    }

    // Determine expected SHA-256: prefer SHA256SUMS* if present, or GitHub digest
    char expected_sha[65] = "";
    if (item->remote.asset_sha256[0]) {
        strcpy(expected_sha, item->remote.asset_sha256);
    }
    if (item->remote.checksum_url[0]) {
        char sums_sha[65] = "";
        if (githubFetchAssetChecksum(item->remote.checksum_url, item->remote.asset_name,
                                     &store->settings, cancel, sums_sha)) {
            strcpy(expected_sha, sums_sha);
        }
    }

    removeTree(WORK_DIR);
    if (!makeDirs(WORK_DIR)) {
        snprintf(out->error, sizeof(out->error), "Could not create work folder on SD.");
        return false;
    }

    DlContext dl;
    memset(&dl, 0, sizeof(dl));
    dl.progress = progress;
    dl.prog_ctx = prog_ctx;
    dl.lang = lang;
    snprintf(dl.label, sizeof(dl.label), "%s %s (%s)",
             item->cfg.name, item->remote.tag, item->remote.asset_name);

    dl.fp = fopen(DL_FILE, "wb");
    if (!dl.fp) {
        snprintf(out->error, sizeof(out->error), "Could not open temporary file on SD.");
        return false;
    }
    setvbuf(dl.fp, NULL, _IOFBF, COPY_BUF_SIZE);
    brewSha256Init(&dl.sha);

    HttpOptions opts = {
        .user_agent = "BraveStore/0.3",
        .bearer_token = store->settings.github_token,
        .accept = "*/*",
        .cancel_flag = cancel,
        .progress_cb = dlProgress,
        .progress_ctx = &dl,
    };

    HttpResponse resp;
    bool ok = httpGetEx(item->remote.download_url, &opts, dlSink, &dl, &resp);
    if (fclose(dl.fp) != 0 && ok) {
        dl.write_err = true;
        ok = false;
    }

    if (!ok) {
        unlink(DL_FILE);
        out->cancelled = resp.cancelled;
        snprintf(out->error, sizeof(out->error), "%s",
                 dl.write_err ? "SD card full or write error." : resp.error);
        return false;
    }

    if (item->remote.asset_size > 0 && dl.written != item->remote.asset_size) {
        unlink(DL_FILE);
        snprintf(out->error, sizeof(out->error), "Incomplete download (%llu / %llu B).",
                 (unsigned long long)dl.written, (unsigned long long)item->remote.asset_size);
        return false;
    }

    char dl_hex[65];
    brewSha256FinalHex(&dl.sha, dl_hex);
    if (expected_sha[0] && strcasecmp(dl_hex, expected_sha) != 0) {
        unlink(DL_FILE);
        snprintf(out->error, sizeof(out->error), "SHA-256 mismatch after download!");
        return false;
    }

    const bool res = installerInstallLocalFile(store, repo_index, DL_FILE, item->remote.tag,
                                               item->remote.asset_name, expected_sha,
                                               progress, prog_ctx, lock_cb, out);
    removeTree(WORK_DIR);
    return res;
}

//-----------------------------------------------------------------------------
// Rollback
//-----------------------------------------------------------------------------

bool installerRollbackRepo(StoreState* store, unsigned repo_index,
                           InstallProgressCb progress, void* prog_ctx,
                           InstallLockCb lock_cb, InstallOutcome* out) {
    memset(out, 0, sizeof(*out));
    if (repo_index >= store->count) {
        snprintf(out->error, sizeof(out->error), "Invalid repo index.");
        return false;
    }

    RepoItem* item = &store->items[repo_index];
    const RepoConfig* cfg = &item->cfg;
    const UiLang lang = store->settings.lang;

    if (!item->inst.has_backup || !item->inst.backup_path[0] || !fileExists(item->inst.backup_path)) {
        snprintf(out->error, sizeof(out->error), "No backup found for %s.", cfg->name);
        return false;
    }

    if (progress) progress(prog_ctx, tr(lang, Str_BusyRollingBack), cfg->name, -1.0f);

    if (cfg->install_mode == Mode_DirectNro) {
        if (!checkNroMagicFile(item->inst.backup_path)) {
            snprintf(out->error, sizeof(out->error), "Backup .bak file is not a valid NRO.");
            return false;
        }
        char dst[400], tmp[420];
        makeSdPath(dst, sizeof(dst), cfg->target_path);
        snprintf(tmp, sizeof(tmp), "%s.oldtmp", dst);

        if (lock_cb) lock_cb(prog_ctx);
        bool had_cur = fileExists(dst);
        if (had_cur && rename(dst, tmp) != 0) {
            snprintf(out->error, sizeof(out->error), "Could not swap current file.");
            return false;
        }
        if (rename(item->inst.backup_path, dst) != 0) {
            if (had_cur) rename(tmp, dst);
            snprintf(out->error, sizeof(out->error), "Could not restore backup file.");
            return false;
        }
        if (had_cur) unlink(tmp);

        item->inst.has_backup = false;
        item->inst.backup_path[0] = '\0';
        snprintf(item->inst.tag, sizeof(item->inst.tag), "rollback");
        storeSaveInstalled(store);
        storeScanLocal(store);
        out->ok = true;
        out->files_installed = 1;
        snprintf(out->summary, sizeof(out->summary), "%s: %s",
                 cfg->name, tr(lang, Str_ResRollbackDone));
        return true;
    }

    // Archive / kaiHEN rollback using manifest.json
    char mpath[600];
    snprintf(mpath, sizeof(mpath), "%s/manifest.json", item->inst.backup_path);
    char* text = readFileText(mpath, 512 * 1024, NULL);
    if (!text) {
        snprintf(out->error, sizeof(out->error), "Backup manifest missing.");
        return false;
    }
    json_object* root = json_tokener_parse(text);
    free(text);
    json_object* files = NULL;
    if (!root || !json_object_object_get_ex(root, "files", &files) ||
        !json_object_is_type(files, json_type_array)) {
        if (root) json_object_put(root);
        snprintf(out->error, sizeof(out->error), "Corrupt backup manifest.");
        return false;
    }

    const char* prev_tag = "";
    json_object* pt = NULL;
    if (json_object_object_get_ex(root, "prev_tag", &pt) && json_object_is_type(pt, json_type_string))
        prev_tag = json_object_get_string(pt);

    if (lock_cb) lock_cb(prog_ctx);
    const size_t n = json_object_array_length(files);
    unsigned restored = 0;
    for (size_t i = 0; i < n; i++) {
        json_object* f = json_object_array_get_idx(files, i);
        json_object* p = NULL;
        json_object* ex = NULL;
        if (!json_object_object_get_ex(f, "path", &p) || !json_object_is_type(p, json_type_string))
            continue;
        const char* rel = json_object_get_string(p);
        if (!isSafeRelPath(rel) || isHardProtectedSavePath(rel)) continue;
        const bool existed = json_object_object_get_ex(f, "existed", &ex) &&
            json_object_get_boolean(ex);

        char dst[400], bak[1024];
        makeSdPath(dst, sizeof(dst), rel);
        if (snprintf(bak, sizeof(bak), "%s/files/%s", item->inst.backup_path, rel) >= (int)sizeof(bak))
            continue;

        if (progress) {
            progress(prog_ctx, tr(lang, Str_BusyRollingBack), rel, (float)i / (float)(n ? n : 1));
        }

        if (existed && fileExists(bak)) {
            if (fileExists(dst)) unlink(dst);
            makeParents(dst);
            if (rename(bak, dst) == 0) restored++;
        } else if (!existed) {
            if (fileExists(dst)) unlink(dst);
        }
    }

    char prev_tag_copy[64];
    snprintf(prev_tag_copy, sizeof(prev_tag_copy), "%s", prev_tag);
    json_object_put(root);

    removeTree(item->inst.backup_path);
    item->inst.has_backup = false;
    item->inst.backup_path[0] = '\0';
    if (prev_tag_copy[0]) {
        snprintf(item->inst.tag, sizeof(item->inst.tag), "%s", prev_tag_copy);
    } else {
        item->inst.known = false;
        item->inst.tag[0] = '\0';
    }
    storeSaveInstalled(store);
    storeScanLocal(store);

    if (cfg->install_mode == Mode_KaihenPkg) {
        int rver = 0;
        char kver[64];
        if (!readKaihenSystemJson(kver, sizeof(kver), &rver) || rver == 1) {
            out->offer_hot_reload = true;
        }
    }

    out->ok = true;
    out->files_installed = restored;
    snprintf(out->summary, sizeof(out->summary), "%s (%u files restored)",
             cfg->name, restored);
    return true;
}
