// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "i18n.h"

#define CONFIG_DIR     SD_ROOT "/config/bravestore"
#define REPOS_FILE     CONFIG_DIR "/repos.json"
#define INSTALLED_FILE CONFIG_DIR "/installed.json"
#define SETTINGS_FILE  CONFIG_DIR "/settings.json"
#define BULK_TXT_FILE  CONFIG_DIR "/bulk_repos.txt"
#define BULK_JSON_FILE CONFIG_DIR "/bulk_repos.json"
#define CACHE_DIR      CONFIG_DIR "/cache"
#define INDEX_CACHE_FILE CACHE_DIR "/catalog_index.json"
#define BACKUP_DIR     CONFIG_DIR "/backups"
#define WORK_DIR       CONFIG_DIR "/work"

#define DEFAULT_CATALOG_URL "https://raw.githubusercontent.com/ygecesefa/BraveStore/main/catalog/repos.json"
#define DEFAULT_INDEX_URL   "https://raw.githubusercontent.com/ygecesefa/BraveStore/main/catalog/index.json"

#define MAX_REPOS      256
#define CATALOG_VERSION 3
#define MAX_EXCLUDES   12
#define MAX_CHANGELOG  4096

typedef enum {
    Cat_Launcher = 0,
    Cat_Emulator = 1,
    Cat_Kaihen   = 2,
    Cat_Tool     = 3,
    Cat_Media    = 4,
} RepoCategory;

typedef enum {
    Mode_DirectNro  = 0,
    Mode_ZipExtract = 1,
    Mode_KaihenPkg  = 2,
} InstallMode;

typedef struct {
    char id[64];
    char name[96];
    char repo[128];              ///< "owner/repo"
    RepoCategory category;
    bool include_prereleases;
    char asset_pattern[128];     ///< e.g. "nx2-flow-*.zip"
    InstallMode install_mode;
    char target_path[256];       ///< "/switch/seedswap.nro" or "/"
    char detect_path[256];       ///< Optional SD relative path to detect local install
    char archive_root[128];      ///< Optional subdirectory inside zip to strip before extracting
    char exclude_patterns[MAX_EXCLUDES][128];
    unsigned exclude_count;
    char checksum_asset[64];     ///< Optional e.g. "SHA256SUMS" or "SHA256SUMS.txt"
    bool hot_reload_after;
} RepoConfig;

typedef struct {
    bool known;
    char tag[64];
    char asset_name[128];
    uint64_t size;
    char sha256[65];
    char installed_at[32];
    char backup_path[512];       ///< Path to .bak file or backup folder
    bool has_backup;
    bool file_present;
} InstalledState;

typedef struct {
    bool checked;
    bool ok;
    bool from_cache;
    bool prerelease;
    char tag[64];
    char release_name[128];
    char published_at[32];
    char asset_name[128];
    char download_url[1024];
    char asset_sha256[65];       ///< From GitHub API "digest": "sha256:..."
    uint64_t asset_size;
    char checksum_url[1024];     ///< Download URL for SHA256SUMS* if matched
    char changelog[MAX_CHANGELOG];
    char error[256];
} RemoteState;

typedef struct {
    RepoConfig cfg;
    InstalledState inst;
    RemoteState remote;
} RepoItem;

typedef enum {
    Theme_NintendoLight = 0,
    Theme_NintendoDark  = 1,
} UiTheme;

typedef enum {
    View_Grid    = 0,
    View_List    = 1,
    View_Compact = 2,
} UiViewMode;

typedef struct {
    UiLang lang;
    UiTheme theme;
    UiViewMode view_mode;
    bool protect_patched_files;
    char github_token[160];
    char catalog_url[384];
} StoreSettings;

typedef struct {
    RepoItem items[MAX_REPOS];
    unsigned count;
    StoreSettings settings;
    int rate_remaining;          ///< -1 if unknown
    int rate_limit;              ///< -1 if unknown
    char kaihen_version[64];
    int kaihen_reload_ver;
} StoreState;

const char* categoryToStr(RepoCategory c);
RepoCategory categoryFromStr(const char* s);
const char* modeToStr(InstallMode m);
InstallMode modeFromStr(const char* s);

/// Loads settings, repos.json (creating defaults if missing), installed.json, and scans local files.
void storeInit(StoreState* store);
bool storeSaveRepos(const StoreState* store);
bool storeSaveInstalled(const StoreState* store);
bool storeSaveSettings(const StoreState* store);

/// Re-adds any missing built-in default Switch 2 repos without touching custom entries.
unsigned storeRestoreDefaults(StoreState* store);

/// Finds repo index by id, or -1.
int storeFindById(const StoreState* store, const char* id);

/// Finds repo index by owner/repo (case-insensitive), or -1.
int storeFindByRepo(const StoreState* store, const char* repo);

/// Merges entries from a repos.json string (either { "repos": [...] } or [...]) without duplicating IDs.
unsigned storeMergeReposJson(StoreState* store, const char* json_text, unsigned* out_skipped);

/// Applies a catalog/index.json payload to matching items in store (0 GitHub API quota).
unsigned storeApplyCatalogIndexJson(StoreState* store, const char* json_text);

/// Counts non-comment entries in BULK_TXT_FILE plus entries in BULK_JSON_FILE.
unsigned storeCountSdBulkEntries(void);

/// Refreshes local presence, backup status, and /kaihen/system.json info.
void storeScanLocal(StoreState* store);

/// Reads /kaihen/system.json version and hen_reload flag.
bool readKaihenSystemJson(char* version, size_t ver_size, int* hen_reload);

/// Checks if a repo has an update available (installed and remote > installed).
bool repoHasUpdate(const RepoItem* item);

/// Clears ETag & cached JSON files.
void storeClearCache(void);

/// Cache path helpers.
void cacheJsonPath(const char* repo_id, char* out, size_t out_size);
void cacheEtagPath(const char* repo_id, char* out, size_t out_size);
