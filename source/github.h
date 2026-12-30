// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "config.h"

/// Parses a GitHub releases array JSON string and populates item->remote.
bool githubParseReleasesJson(const char* json_text, const RepoConfig* cfg, RemoteState* out);

/// Parses SHA256SUMS / SHA256SUMS.txt text and extracts the 64-hex hash for asset_name.
bool githubParseSha256Sums(const char* sums_text, const char* asset_name, char out_hex[65]);

/// Fetches (with ETag cache support) latest matching release for a repo from GitHub API.
bool githubFetchRepo(RepoItem* item, const StoreSettings* settings,
                     int* rate_remaining, int* rate_limit, volatile bool* cancel);

/// Downloads and parses a checksum_url (SHA256SUMS*) to find expected sha256 for asset_name.
bool githubFetchAssetChecksum(const char* checksum_url, const char* asset_name,
                              const StoreSettings* settings, volatile bool* cancel,
                              char out_hex[65]);

/// Queries GitHub API for "owner/repo" and auto-detects a sensible RepoConfig.
bool githubAutoDetectRepo(const char* owner_repo, const StoreSettings* settings,
                          RepoConfig* out_cfg, RemoteState* out_remote,
                          int* rate_remaining, int* rate_limit,
                          volatile bool* cancel, char* error, size_t error_size);

/// Downloads catalog/index.json (derived from catalog_url or DEFAULT_INDEX_URL) and applies releases.
bool githubFetchCatalogIndex(StoreState* store, const char* catalog_url, unsigned* out_matched,
                             volatile bool* cancel, char* error, size_t error_size);

/// Downloads remote catalog repos.json, merges missing repos, then best-effort syncs index.json.
bool githubFetchCatalogSync(StoreState* store, const char* catalog_url,
                            unsigned* out_added, unsigned* out_updated_releases,
                            volatile bool* cancel, char* error, size_t error_size);

/// Downloads a JSON catalog URL and merges missing repos into store.
bool githubImportJsonUrl(StoreState* store, const char* url, unsigned* out_added,
                         volatile bool* cancel, char* error, size_t error_size);

/// Parses text with one or more owner/repo entries (optional "| Category"), auto-detects and adds them.
unsigned githubBulkAddText(StoreState* store, const char* bulk_text,
                           int* rate_remaining, int* rate_limit, volatile bool* cancel,
                           void (*progress_cb)(void*, const char*, const char*, float),
                           void* progress_ctx, unsigned* out_skipped, unsigned* out_failed,
                           char* last_err, size_t last_err_size);
