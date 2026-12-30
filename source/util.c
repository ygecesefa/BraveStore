// SPDX-License-Identifier: GPL-2.0-only
#include "util.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __SWITCH__
#include <switch.h>
#endif

//-----------------------------------------------------------------------------
// SHA-256 (uses libounce hardware/native SHA-256 on Switch 2, pure C on host)
//-----------------------------------------------------------------------------

#ifdef __SWITCH__
void brewSha256Init(BrewSha256* ctx) {
    sha256ContextCreate(ctx);
}

void brewSha256Update(BrewSha256* ctx, const void* data, size_t len) {
    sha256ContextUpdate(ctx, data, len);
}

void brewSha256FinalHex(BrewSha256* ctx, char out_hex[65]) {
    unsigned char hash[32];
    sha256ContextGetHash(ctx, hash);
    for (int i = 0; i < 32; i++) snprintf(out_hex + i * 2, 3, "%02x", hash[i]);
    out_hex[64] = '\0';
}
#else
static const uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static inline uint32_t rotr32(uint32_t x, unsigned n) {
    return (x >> n) | (x << (32 - n));
}

static void sha256Transform(BrewSha256* ctx, const uint8_t block[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + kSha256K[i] + w[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

void brewSha256Init(BrewSha256* ctx) {
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667u; ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u; ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu; ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu; ctx->state[7] = 0x5be0cd19u;
}

void brewSha256Update(BrewSha256* ctx, const void* data, size_t len) {
    const uint8_t* bytes = (const uint8_t*)data;
    for (size_t i = 0; i < len; i++) {
        ctx->data[ctx->datalen++] = bytes[i];
        if (ctx->datalen == 64) {
            sha256Transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

void brewSha256FinalHex(BrewSha256* ctx, char out_hex[65]) {
    size_t i = ctx->datalen;
    ctx->bitlen += (uint64_t)ctx->datalen * 8;
    ctx->data[i++] = 0x80;
    if (i > 56) {
        while (i < 64) ctx->data[i++] = 0;
        sha256Transform(ctx, ctx->data);
        i = 0;
    }
    while (i < 56) ctx->data[i++] = 0;
    for (int j = 7; j >= 0; j--) ctx->data[56 + (7 - j)] = (uint8_t)(ctx->bitlen >> (j * 8));
    sha256Transform(ctx, ctx->data);
    for (int j = 0; j < 8; j++) {
        snprintf(out_hex + j * 8, 9, "%08x", ctx->state[j]);
    }
    out_hex[64] = '\0';
}
#endif

bool brewSha256FileHex(const char* path, char out_hex[65], uint64_t* out_size) {
    FILE* fp = fopen(path, "rb");
    if (!fp) return false;
    uint8_t* buf = malloc(COPY_BUF_SIZE);
    if (!buf) {
        fclose(fp);
        return false;
    }
    BrewSha256 ctx;
    brewSha256Init(&ctx);
    uint64_t total = 0;
    size_t n;
    while ((n = fread(buf, 1, COPY_BUF_SIZE, fp)) > 0) {
        brewSha256Update(&ctx, buf, n);
        total += n;
    }
    const bool ok = !ferror(fp);
    fclose(fp);
    free(buf);
    if (!ok) return false;
    brewSha256FinalHex(&ctx, out_hex);
    if (out_size) *out_size = total;
    return true;
}

//-----------------------------------------------------------------------------
// Filesystem helpers
//-----------------------------------------------------------------------------

bool fileExists(const char* path) {
    struct stat st;
    return path && path[0] && stat(path, &st) == 0;
}

bool isDirectory(const char* path) {
    struct stat st;
    return path && path[0] && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

bool getFileSize(const char* path, uint64_t* out_size) {
    struct stat st;
    if (!path || !path[0] || stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;
    if (out_size) *out_size = (uint64_t)st.st_size;
    return true;
}

bool makeDirs(const char* dir_path) {
    if (!dir_path || !dir_path[0]) return false;
    char tmp[PATH_BUF_SIZE];
    if (strlen(dir_path) >= sizeof(tmp)) return false;
    strcpy(tmp, dir_path);
    size_t len = strlen(tmp);
    while (len > 1 && tmp[len - 1] == '/') tmp[--len] = '\0';

    size_t start = 0;
    const size_t root_len = strlen(SD_ROOT);
    if (!strncmp(tmp, SD_ROOT "/", root_len + 1)) {
        start = root_len + 1;
    } else if (tmp[0] == '/') {
        start = 1;
    }

    for (char* p = strchr(tmp + start, '/'); p; p = strchr(p + 1, '/')) {
        *p = '\0';
        if (mkdir(tmp, 0777) != 0 && errno != EEXIST && !isDirectory(tmp)) return false;
        *p = '/';
    }
    return mkdir(tmp, 0777) == 0 || errno == EEXIST || isDirectory(tmp);
}

bool makeParents(const char* path) {
    if (!path || !path[0]) return false;
    char tmp[PATH_BUF_SIZE];
    if (strlen(path) >= sizeof(tmp)) return false;
    strcpy(tmp, path);
    char* slash = strrchr(tmp, '/');
    if (!slash) return true;
    if (slash == tmp) return true;
    const size_t root_len = strlen(SD_ROOT);
    if ((size_t)(slash - tmp) == root_len && !strncmp(tmp, SD_ROOT, root_len)) return true;
    *slash = '\0';
    return makeDirs(tmp);
}

void removeTree(const char* path) {
    if (!path || !path[0] || !fileExists(path)) return;
    if (!isDirectory(path)) {
        unlink(path);
        return;
    }
    for (;;) {
        char child[PATH_BUF_SIZE] = "";
        DIR* dir = opendir(path);
        if (!dir) break;
        struct dirent* ent;
        while ((ent = readdir(dir)) != NULL) {
            if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, "..")) continue;
            snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
            break;
        }
        closedir(dir);
        if (!child[0]) break;
        if (isDirectory(child)) removeTree(child);
        else unlink(child);
        if (fileExists(child)) break;
    }
    rmdir(path);
}

bool copyFile(const char* src, const char* dst) {
    if (!makeParents(dst)) return false;
    FILE* in = fopen(src, "rb");
    if (!in) return false;
    char part[PATH_BUF_SIZE];
    if (snprintf(part, sizeof(part), "%s.part", dst) >= (int)sizeof(part)) {
        fclose(in);
        return false;
    }
    FILE* out = fopen(part, "wb");
    if (!out) {
        fclose(in);
        return false;
    }
    uint8_t* buf = malloc(COPY_BUF_SIZE);
    if (!buf) {
        fclose(in);
        fclose(out);
        unlink(part);
        return false;
    }
    bool ok = true;
    size_t n;
    while ((n = fread(buf, 1, COPY_BUF_SIZE, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = false;
            break;
        }
    }
    if (ferror(in)) ok = false;
    if (fclose(out) != 0) ok = false;
    fclose(in);
    free(buf);
    if (!ok) {
        unlink(part);
        return false;
    }
    if (fileExists(dst)) unlink(dst);
    if (rename(part, dst) != 0) {
        unlink(part);
        return false;
    }
    return true;
}

bool copyTree(const char* src_dir, const char* dst_dir) {
    if (!isDirectory(src_dir)) return false;
    if (!makeDirs(dst_dir)) return false;
    DIR* dir = opendir(src_dir);
    if (!dir) return false;
    bool ok = true;
    struct dirent* ent;
    while (ok && (ent = readdir(dir)) != NULL) {
        if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, "..")) continue;
        char s[PATH_BUF_SIZE], d[PATH_BUF_SIZE];
        if (snprintf(s, sizeof(s), "%s/%s", src_dir, ent->d_name) >= (int)sizeof(s) ||
            snprintf(d, sizeof(d), "%s/%s", dst_dir, ent->d_name) >= (int)sizeof(d)) {
            ok = false;
            break;
        }
        if (isDirectory(s)) {
            ok = copyTree(s, d);
        } else {
            ok = copyFile(s, d);
        }
    }
    closedir(dir);
    return ok;
}

char* readFileText(const char* path, size_t max_bytes, size_t* out_size) {
    FILE* fp = fopen(path, "rb");
    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long sz = ftell(fp);
    if (sz < 0 || (size_t)sz > max_bytes) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    char* text = malloc((size_t)sz + 1);
    if (!text) {
        fclose(fp);
        return NULL;
    }
    size_t got = sz > 0 ? fread(text, 1, (size_t)sz, fp) : 0;
    fclose(fp);
    text[got] = '\0';
    if (out_size) *out_size = got;
    return text;
}

bool writeFileAtomic(const char* path, const void* data, size_t size) {
    if (!makeParents(path)) return false;
    char part[PATH_BUF_SIZE];
    if (snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part)) return false;
    FILE* fp = fopen(part, "wb");
    if (!fp) return false;
    bool ok = (size == 0) || (fwrite(data, 1, size, fp) == size);
    if (fclose(fp) != 0) ok = false;
    if (!ok) {
        unlink(part);
        return false;
    }
    if (fileExists(path)) unlink(path);
    if (rename(part, path) != 0) {
        unlink(part);
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------
// Validation & Matching
//-----------------------------------------------------------------------------

bool checkNroMagicFile(const char* path) {
    FILE* fp = fopen(path, "rb");
    if (!fp) return false;
    unsigned char hdr[0x20];
    const size_t got = fread(hdr, 1, sizeof(hdr), fp);
    fclose(fp);
    return got == sizeof(hdr) && memcmp(hdr + 0x10, "NRO0", 4) == 0;
}

bool hasExtensionCase(const char* name, const char* ext) {
    if (!name || !ext) return false;
    const size_t nlen = strlen(name);
    const size_t elen = strlen(ext);
    return nlen >= elen && strcasecmp(name + nlen - elen, ext) == 0;
}

bool globMatch(const char* pattern, const char* text) {
    if (!pattern || !text) return false;
    const char* p = pattern;
    const char* t = text;
    const char* star_p = NULL;
    const char* star_t = NULL;
    while (*t) {
        if (*p == '*') {
            star_p = p++;
            star_t = t;
        } else if (*p == '?' || tolower((unsigned char)*p) == tolower((unsigned char)*t)) {
            p++;
            t++;
        } else if (star_p) {
            p = star_p + 1;
            t = ++star_t;
        } else {
            return false;
        }
    }
    while (*p == '*') p++;
    return *p == '\0';
}

const char* stripLeadingSlash(const char* path) {
    if (!path) return "";
    while (*path == '/') path++;
    while (path[0] == '.' && path[1] == '/') {
        path += 2;
        while (*path == '/') path++;
    }
    return path;
}

bool isSafeRelPath(const char* rel) {
    if (!rel || !*rel || *rel == '/' || strpbrk(rel, "\\:*?\"<>|")) return false;
    for (const char* part = rel; part; part = strchr(part, '/')) {
        if (*part == '/') part++;
        const size_t len = strcspn(part, "/");
        if (!len) return false;
        if ((len == 1 && part[0] == '.') || (len == 2 && part[0] == '.' && part[1] == '.'))
            return false;
    }
    return true;
}

bool isHardProtectedSavePath(const char* rel_path) {
    const char* r = stripLeadingSlash(rel_path);
    static const char* const kSaveGlobs[] = {
        "kanso/*/save*",
        "kanso/*/save*/*",
        "nx2-flow/*/save*",
        "nx2-flow/*/save*/*",
        "nx2-flow/*/lfs-save*",
        "nx2-flow/*/lfs-save*/*",
        "nx2/.donor-saves",
        "nx2/.donor-saves/*",
        "switch/nx2-brerun/contents/*/saves",
        "switch/nx2-brerun/contents/*/saves/*",
        "iz2s/modules/*/saves",
        "iz2s/modules/*/saves/*",
    };
    for (size_t i = 0; i < sizeof(kSaveGlobs) / sizeof(kSaveGlobs[0]); i++) {
        if (globMatch(kSaveGlobs[i], r)) return true;
    }
    return false;
}

bool isProtectedUserConfig(const char* rel_path) {
    const char* r = stripLeadingSlash(rel_path);
    const char* base = strrchr(r, '/');
    base = base ? base + 1 : r;
    static const char* const kProtectedNames[] = {
        "game.cfg",
        "menu.cfg",
        "loader.cfg",
        "appearance.cfg",
        "prod.keys",
    };
    for (size_t i = 0; i < sizeof(kProtectedNames) / sizeof(kProtectedNames[0]); i++) {
        if (strcasecmp(base, kProtectedNames[i]) == 0) return true;
    }
    return false;
}

//-----------------------------------------------------------------------------
// Formatting & Version comparison
//-----------------------------------------------------------------------------

void formatSize(uint64_t bytes, char* out, size_t out_size) {
    if (bytes >= (1024ull * 1024ull)) {
        snprintf(out, out_size, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
    } else if (bytes >= 1024ull) {
        snprintf(out, out_size, "%.1f KB", (double)bytes / 1024.0);
    } else {
        snprintf(out, out_size, "%llu B", (unsigned long long)bytes);
    }
}

void formatTimestamp(char* out, size_t out_size) {
    time_t now = time(NULL);
    struct tm tm_val;
    if (localtime_r(&now, &tm_val)) {
        snprintf(out, out_size, "%04d%02d%02d-%02d%02d%02d",
                 tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                 tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
    } else {
        snprintf(out, out_size, "00000000-000000");
    }
}

void makeSdPath(char* out, size_t out_size, const char* rel) {
    const char* r = stripLeadingSlash(rel);
    if (!r[0]) {
        snprintf(out, out_size, "%s/", SD_ROOT);
    } else {
        snprintf(out, out_size, "%s/%s", SD_ROOT, r);
    }
}

static bool extractNumbers(const char* tag, unsigned long nums[4], int* count, bool* is_date) {
    *count = 0;
    *is_date = false;
    if (!tag) return false;
    while (*tag && !isdigit((unsigned char)*tag)) {
        // Only skip leading 'v' or 'V'
        if (*tag == 'v' || *tag == 'V') {
            tag++;
            break;
        }
        return false;
    }
    if (!isdigit((unsigned char)*tag)) return false;
    const size_t first_digits = strspn(tag, "0123456789");
    if (first_digits == 8) *is_date = true;

    const char* p = tag;
    while (*p && *count < 4) {
        const size_t d = strspn(p, "0123456789");
        if (!d || d > 10) break;
        nums[(*count)++] = strtoul(p, NULL, 10);
        p += d;
        if (*p == '.') p++;
        else break;
    }
    return *count > 0;
}

int compareVersionTags(const char* a, const char* b) {
    if (!a) a = "";
    if (!b) b = "";
    if (strcmp(a, b) == 0) return 0;
    unsigned long na[4] = {0}, nb[4] = {0};
    int ca = 0, cb = 0;
    bool da = false, db = false;
    const bool pa = extractNumbers(a, na, &ca, &da);
    const bool pb = extractNumbers(b, nb, &cb, &db);
    if (pa && pb) {
        // Semver (3+ parts, not date) > date version (kaiHEN convention: 1.0.0 > 20261219.1)
        if (da != db) return da ? -1 : 1;
        for (int i = 0; i < 4; i++) {
            if (na[i] != nb[i]) return na[i] > nb[i] ? 1 : -1;
        }
        return strcmp(a, b);
    }
    return strcmp(a, b);
}

void makeRepoId(const char* repo, char* out, size_t out_size) {
    size_t j = 0;
    for (size_t i = 0; repo && repo[i] && j + 1 < out_size; i++) {
        const unsigned char c = (unsigned char)repo[i];
        if (isalnum(c) || c == '-' || c == '_') {
            out[j++] = (char)tolower(c);
        } else {
            out[j++] = '_';
        }
    }
    if (j == 0 && out_size > 1) out[j++] = 'r';
    out[j] = '\0';
}

double monotonicSeconds(void) {
#ifdef __SWITCH__
    return (double)armTicksToNs(armGetSystemTick()) / 1e9;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}
