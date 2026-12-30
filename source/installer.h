// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "config.h"

/// Progress callback: fraction < 0 means indeterminate.
typedef void (*InstallProgressCb)(void* ctx, const char* title, const char* detail, float fraction);

/// Called right before replacing files on SD card (locks HOME button / exit).
typedef void (*InstallLockCb)(void* ctx);

typedef struct {
    bool ok;
    bool cancelled;
    bool sha256_verified;
    bool offer_hot_reload;
    bool kaihen_needs_reboot;
    unsigned files_installed;
    unsigned skipped_protected;
    char skipped_example[256];
    char kaihen_backup_dir[512];
    char summary[512];
    char error[512];
} InstallOutcome;

/// Downloads, verifies (SHA-256 + NRO0), backs up, and atomically installs a repo's remote release.
bool installerInstallRepo(StoreState* store, unsigned repo_index,
                          InstallProgressCb progress, void* prog_ctx,
                          InstallLockCb lock_cb, volatile bool* cancel,
                          InstallOutcome* out);

/// Installs from a local file already on disk (also used by host unit tests).
bool installerInstallLocalFile(StoreState* store, unsigned repo_index,
                               const char* local_file, const char* tag,
                               const char* asset_name, const char* expected_sha256,
                               InstallProgressCb progress, void* prog_ctx,
                               InstallLockCb lock_cb, InstallOutcome* out);

/// Rolls back the specified repo to its saved .bak file or backup folder.
bool installerRollbackRepo(StoreState* store, unsigned repo_index,
                           InstallProgressCb progress, void* prog_ctx,
                           InstallLockCb lock_cb, InstallOutcome* out);
