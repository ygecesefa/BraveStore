// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef SD_ROOT
#define SD_ROOT "sdmc:"
#endif

#define PATH_BUF_SIZE 768
#define COPY_BUF_SIZE 0x40000

#ifdef __SWITCH__
#include <switch.h>
typedef Sha256Context BrewSha256;
#else
typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
} BrewSha256;
#endif

void brewSha256Init(BrewSha256* ctx);
void brewSha256Update(BrewSha256* ctx, const void* data, size_t len);
void brewSha256FinalHex(BrewSha256* ctx, char out_hex[65]);
bool brewSha256FileHex(const char* path, char out_hex[65], uint64_t* out_size);

bool fileExists(const char* path);
bool isDirectory(const char* path);
bool getFileSize(const char* path, uint64_t* out_size);
bool makeParents(const char* path);
bool makeDirs(const char* dir_path);
void removeTree(const char* path);
bool copyFile(const char* src, const char* dst);
bool copyTree(const char* src_dir, const char* dst_dir);

char* readFileText(const char* path, size_t max_bytes, size_t* out_size);
bool writeFileAtomic(const char* path, const void* data, size_t size);

/// Checks if a file is a valid Switch NRO (size >= 0x20 and bytes 0x10..0x14 == "NRO0").
bool checkNroMagicFile(const char* path);
bool hasExtensionCase(const char* name, const char* ext);

/// Case-insensitive glob matcher supporting '*' and '?'.
bool globMatch(const char* pattern, const char* text);

/// Checks that a relative archive path has no leading slash, no "..", and no invalid chars.
bool isSafeRelPath(const char* rel);

/// Normalizes a relative path by stripping leading '/' or "./".
const char* stripLeadingSlash(const char* path);

/// Built-in golden protection guard: save folders and existing user configs/keys.
/// rel_path is relative to SD root without leading slash (e.g. "nx2-flow/standin.nso").
bool isHardProtectedSavePath(const char* rel_path);
bool isProtectedUserConfig(const char* rel_path);

/// Formats byte counts ("15.5 MB", "412 KB", "820 B").
void formatSize(uint64_t bytes, char* out, size_t out_size);

/// Formats current UTC/local timestamp as "YYYYMMDD-HHMMSS".
void formatTimestamp(char* out, size_t out_size);

/// Builds "sdmc:/<rel>" safely.
void makeSdPath(char* out, size_t out_size, const char* rel);

/// Compares two release tags/versions. Returns >0 if a > b, <0 if a < b, 0 if equal.
int compareVersionTags(const char* a, const char* b);

/// Sanitizes an owner/repo string into a safe filename id (e.g. "Olmectron_nx2-flow").
void makeRepoId(const char* repo, char* out, size_t out_size);

/// Monotonic time in seconds.
double monotonicSeconds(void);
