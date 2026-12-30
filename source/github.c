// SPDX-License-Identifier: GPL-2.0-only
#include "github.h"
#include "http.h"
#include "util.h"

#include <ctype.h>
#include <json-c/json.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_GITHUB_JSON (2u << 20)

static const char* jgetStr(json_object* obj, const char* key) {
    json_object* v = NULL;
    if (obj && json_object_object_get_ex(obj, key, &v) && json_object_is_type(v, json_type_string)) {
        const char* s = json_object_get_string(v);
        return s ? s : "";
    }
    return "";
}

static bool jgetBool(json_object* obj, const char* key) {
    json_object* v = NULL;
    return obj && json_object_object_get_ex(obj, key, &v) &&
        json_object_is_type(v, json_type_boolean) && json_object_get_boolean(v);
}

static uint64_t jgetU64(json_object* obj, const char* key) {
    json_object* v = NULL;
    if (obj && json_object_object_get_ex(obj, key, &v)) {
        return (uint64_t)json_object_get_int64(v);
    }
    return 0;
}

static void cleanChangelog(const char* src, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    size_t j = 0;
    bool prev_nl = false;
    for (size_t i = 0; src && src[i] && j + 1 < cap; i++) {
        char c = src[i];
        if (c == '\r') continue;
        if (c == '\t') c = ' ';
        if (c == '\n') {
            if (prev_nl && j >= 2 && dst[j - 2] == '\n') continue; // collapse >2 blank lines
            prev_nl = true;
        } else {
            prev_nl = false;
        }
        dst[j++] = c;
    }
    dst[j] = '\0';
}

static bool matchReleaseObject(json_object* rel, const RepoConfig* cfg, bool allow_pre,
                               RemoteState* out) {
    if (!rel || !json_object_is_type(rel, json_type_object)) return false;
    if (jgetBool(rel, "draft")) return false;
    const bool pre = jgetBool(rel, "prerelease");
    if (pre && !allow_pre) return false;

    json_object* assets = NULL;
    if (!json_object_object_get_ex(rel, "assets", &assets) ||
        !json_object_is_type(assets, json_type_array)) return false;

    const size_t n = json_object_array_length(assets);
    json_object* matched = NULL;
    json_object* checksum = NULL;

    for (size_t i = 0; i < n; i++) {
        json_object* a = json_object_array_get_idx(assets, i);
        const char* aname = jgetStr(a, "name");
        if (!aname[0]) continue;
        if (!matched && globMatch(cfg->asset_pattern, aname)) {
            matched = a;
        }
        if (!checksum) {
            if (cfg->checksum_asset[0] && globMatch(cfg->checksum_asset, aname)) {
                checksum = a;
            } else if (!cfg->checksum_asset[0] &&
                       (strcasecmp(aname, "SHA256SUMS") == 0 ||
                        strcasecmp(aname, "SHA256SUMS.txt") == 0)) {
                checksum = a;
            }
        }
    }
    if (!matched) return false;

    out->ok = true;
    out->prerelease = pre;
    snprintf(out->tag, sizeof(out->tag), "%s", jgetStr(rel, "tag_name"));
    snprintf(out->release_name, sizeof(out->release_name), "%s", jgetStr(rel, "name"));
    snprintf(out->published_at, sizeof(out->published_at), "%.10s", jgetStr(rel, "published_at"));
    snprintf(out->asset_name, sizeof(out->asset_name), "%s", jgetStr(matched, "name"));
    snprintf(out->download_url, sizeof(out->download_url), "%s",
             jgetStr(matched, "browser_download_url"));
    out->asset_size = jgetU64(matched, "size");

    const char* digest = jgetStr(matched, "digest");
    if (!strncmp(digest, "sha256:", 7) && strlen(digest) == 7 + 64) {
        memcpy(out->asset_sha256, digest + 7, 65);
        for (int k = 0; k < 64; k++)
            out->asset_sha256[k] = (char)tolower((unsigned char)out->asset_sha256[k]);
    } else {
        out->asset_sha256[0] = '\0';
    }

    if (checksum) {
        snprintf(out->checksum_url, sizeof(out->checksum_url), "%s",
                 jgetStr(checksum, "browser_download_url"));
    } else {
        out->checksum_url[0] = '\0';
    }

    cleanChangelog(jgetStr(rel, "body"), out->changelog, sizeof(out->changelog));
    return out->download_url[0] != '\0';
}

bool githubParseReleasesJson(const char* json_text, const RepoConfig* cfg, RemoteState* out) {
    memset(out, 0, sizeof(*out));
    out->checked = true;
    if (!json_text || !json_text[0]) {
        snprintf(out->error, sizeof(out->error), "Empty response from GitHub.");
        return false;
    }

    json_object* root = json_tokener_parse(json_text);
    if (!root) {
        snprintf(out->error, sizeof(out->error), "Invalid JSON from GitHub.");
        return false;
    }

    bool found = false;
    if (json_object_is_type(root, json_type_array)) {
        const size_t n = json_object_array_length(root);
        for (size_t i = 0; i < n && !found; i++) {
            found = matchReleaseObject(json_object_array_get_idx(root, i), cfg,
                                       cfg->include_prereleases, out);
        }
        // Fallback: if no stable release matches, try prereleases so beta-only SW2 tools still resolve.
        if (!found && !cfg->include_prereleases) {
            for (size_t i = 0; i < n && !found; i++) {
                found = matchReleaseObject(json_object_array_get_idx(root, i), cfg, true, out);
            }
        }
    } else if (json_object_is_type(root, json_type_object)) {
        const char* msg = jgetStr(root, "message");
        if (msg[0]) {
            snprintf(out->error, sizeof(out->error), "GitHub: %s", msg);
        } else {
            found = matchReleaseObject(root, cfg, cfg->include_prereleases, out);
            if (!found && !cfg->include_prereleases) {
                found = matchReleaseObject(root, cfg, true, out);
            }
        }
    }

    json_object_put(root);
    if (!found && !out->error[0]) {
        snprintf(out->error, sizeof(out->error), "No release matching '%s'%s.",
                 cfg->asset_pattern, cfg->include_prereleases ? "" : " (enable pre-releases?)");
    }
    return found;
}

bool githubParseSha256Sums(const char* sums_text, const char* asset_name, char out_hex[65]) {
    if (!sums_text || !asset_name || !asset_name[0]) return false;
    const char* p = sums_text;
    while (*p) {
        const char* eol = strchr(p, '\n');
        const size_t len = eol ? (size_t)(eol - p) : strlen(p);
        if (len >= 66) {
            bool hex_ok = true;
            for (int i = 0; i < 64; i++) {
                if (!isxdigit((unsigned char)p[i])) {
                    hex_ok = false;
                    break;
                }
            }
            if (hex_ok && (p[64] == ' ' || p[64] == '\t')) {
                const char* fn = p + 64;
                const char* end = p + len;
                while (fn < end && (*fn == ' ' || *fn == '\t' || *fn == '*')) fn++;
                while (end > fn && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) end--;
                // Strip leading "./" or directory prefix if present
                const char* slash = NULL;
                for (const char* q = fn; q < end; q++) {
                    if (*q == '/') slash = q;
                }
                const char* base = slash ? slash + 1 : fn;
                const size_t blen = (size_t)(end - base);
                if (blen == strlen(asset_name) && strncasecmp(base, asset_name, blen) == 0) {
                    for (int i = 0; i < 64; i++)
                        out_hex[i] = (char)tolower((unsigned char)p[i]);
                    out_hex[64] = '\0';
                    return true;
                }
            }
        }
        p = eol ? eol + 1 : p + len;
    }
    return false;
}

bool githubFetchRepo(RepoItem* item, const StoreSettings* settings,
                     int* rate_remaining, int* rate_limit, volatile bool* cancel) {
    char url[512];
    snprintf(url, sizeof(url), "https://api.github.com/repos/%s/releases?per_page=8",
             item->cfg.repo);

    char cache_json[PATH_BUF_SIZE], cache_etag[PATH_BUF_SIZE];
    cacheJsonPath(item->cfg.id, cache_json, sizeof(cache_json));
    cacheEtagPath(item->cfg.id, cache_etag, sizeof(cache_etag));

    char* saved_etag = readFileText(cache_etag, 256, NULL);
    if (saved_etag) {
        size_t l = strlen(saved_etag);
        while (l && (saved_etag[l - 1] == '\r' || saved_etag[l - 1] == '\n')) saved_etag[--l] = '\0';
    }
    const bool have_cache = saved_etag && saved_etag[0] && fileExists(cache_json);

    HttpOptions opts = {
        .user_agent = "BraveStore/0.3",
        .bearer_token = settings ? settings->github_token : NULL,
        .if_none_match = have_cache ? saved_etag : NULL,
        .accept = "application/vnd.github+json",
        .cancel_flag = cancel,
    };

    char* body = NULL;
    size_t body_size = 0;
    HttpResponse resp;
    const bool ok = httpGetText(url, &opts, MAX_GITHUB_JSON, &body, &body_size, &resp);
    free(saved_etag);

    if (resp.rate_remaining >= 0 && rate_remaining) *rate_remaining = resp.rate_remaining;
    if (resp.rate_limit >= 0 && rate_limit) *rate_limit = resp.rate_limit;

    if (!ok) {
        free(body);
        // Fallback to cached JSON if available when offline or rate-limited
        char* cached = readFileText(cache_json, MAX_GITHUB_JSON, NULL);
        if (cached) {
            const bool parsed = githubParseReleasesJson(cached, &item->cfg, &item->remote);
            free(cached);
            if (parsed) {
                item->remote.from_cache = true;
                return true;
            }
        }
        memset(&item->remote, 0, sizeof(item->remote));
        item->remote.checked = true;
        item->remote.ok = false;
        snprintf(item->remote.error, sizeof(item->remote.error), "%s", resp.error);
        return false;
    }

    if (resp.not_modified) {
        free(body);
        char* cached = readFileText(cache_json, MAX_GITHUB_JSON, NULL);
        if (!cached) {
            memset(&item->remote, 0, sizeof(item->remote));
            item->remote.checked = true;
            snprintf(item->remote.error, sizeof(item->remote.error), "Cache read error.");
            return false;
        }
        const bool parsed = githubParseReleasesJson(cached, &item->cfg, &item->remote);
        free(cached);
        item->remote.from_cache = true;
        return parsed;
    }

    if (body && body_size > 0) {
        writeFileAtomic(cache_json, body, body_size);
        if (resp.etag[0]) writeFileAtomic(cache_etag, resp.etag, strlen(resp.etag));
    }

    const bool parsed = githubParseReleasesJson(body, &item->cfg, &item->remote);
    free(body);
    return parsed;
}

bool githubFetchAssetChecksum(const char* checksum_url, const char* asset_name,
                              const StoreSettings* settings, volatile bool* cancel,
                              char out_hex[65]) {
    if (!checksum_url || !checksum_url[0]) return false;
    HttpOptions opts = {
        .user_agent = "BraveStore/0.3",
        .bearer_token = settings ? settings->github_token : NULL,
        .accept = "*/*",
        .cancel_flag = cancel,
    };
    char* text = NULL;
    HttpResponse resp;
    if (!httpGetText(checksum_url, &opts, 256 * 1024, &text, NULL, &resp) || !text) {
        free(text);
        return false;
    }
    const bool found = githubParseSha256Sums(text, asset_name, out_hex);
    free(text);
    return found;
}

bool githubAutoDetectRepo(const char* owner_repo, const StoreSettings* settings,
                          RepoConfig* out_cfg, RemoteState* out_remote,
                          int* rate_remaining, int* rate_limit,
                          volatile bool* cancel, char* error, size_t error_size) {
    memset(out_cfg, 0, sizeof(*out_cfg));
    memset(out_remote, 0, sizeof(*out_remote));

    // Trim spaces and optional https://github.com/ prefix
    const char* s = owner_repo ? owner_repo : "";
    while (*s == ' ' || *s == '\t') s++;
    if (!strncmp(s, "https://github.com/", 19)) s += 19;
    else if (!strncmp(s, "http://github.com/", 18)) s += 18;
    else if (!strncmp(s, "github.com/", 11)) s += 11;

    char clean[128];
    snprintf(clean, sizeof(clean), "%s", s);
    size_t clen = strlen(clean);
    while (clen > 0 && (clean[clen - 1] == '/' || clean[clen - 1] == ' ')) clean[--clen] = '\0';

    const char* slash = strchr(clean, '/');
    if (!slash || slash == clean || !slash[1] || strchr(slash + 1, '/')) {
        snprintf(error, error_size, "Format must be owner/repo (e.g. ouncebrew/hbmenu).");
        return false;
    }

    char url[512];
    snprintf(url, sizeof(url), "https://api.github.com/repos/%s/releases?per_page=5", clean);
    HttpOptions opts = {
        .user_agent = "BraveStore/0.3",
        .bearer_token = settings ? settings->github_token : NULL,
        .accept = "application/vnd.github+json",
        .cancel_flag = cancel,
    };
    char* body = NULL;
    size_t body_size = 0;
    HttpResponse resp;
    if (!httpGetText(url, &opts, MAX_GITHUB_JSON, &body, &body_size, &resp)) {
        free(body);
        snprintf(error, error_size, "%s", resp.error);
        return false;
    }
    if (resp.rate_remaining >= 0 && rate_remaining) *rate_remaining = resp.rate_remaining;
    if (resp.rate_limit >= 0 && rate_limit) *rate_limit = resp.rate_limit;

    json_object* root = body ? json_tokener_parse(body) : NULL;
    if (!root || !json_object_is_type(root, json_type_array) || json_object_array_length(root) == 0) {
        if (root) json_object_put(root);
        free(body);
        snprintf(error, error_size, "No GitHub releases found for %s.", clean);
        return false;
    }

    // Pick first non-draft release with a .nro or .zip asset
    bool has_pre = false;
    char chosen_asset[128] = "";
    bool is_nro = false;
    bool is_kaihen = false;

    const size_t nrel = json_object_array_length(root);
    for (size_t i = 0; i < nrel && !chosen_asset[0]; i++) {
        json_object* rel = json_object_array_get_idx(root, i);
        if (jgetBool(rel, "draft")) continue;
        json_object* assets = NULL;
        if (!json_object_object_get_ex(rel, "assets", &assets) ||
            !json_object_is_type(assets, json_type_array)) continue;

        // First pass: prefer .nro, then switch2 .zip, then any .zip
        const size_t na = json_object_array_length(assets);
        for (size_t k = 0; k < na; k++) {
            const char* an = jgetStr(json_object_array_get_idx(assets, k), "name");
            if (hasExtensionCase(an, ".nro")) {
                snprintf(chosen_asset, sizeof(chosen_asset), "%s", an);
                is_nro = true;
                has_pre = jgetBool(rel, "prerelease");
                break;
            }
        }
        if (!chosen_asset[0]) {
            for (size_t k = 0; k < na; k++) {
                const char* an = jgetStr(json_object_array_get_idx(assets, k), "name");
                if (hasExtensionCase(an, ".zip") && !strstr(an, "macos") &&
                    !strstr(an, "windows") && !strstr(an, "linux") && !strstr(an, "switch1")) {
                    snprintf(chosen_asset, sizeof(chosen_asset), "%s", an);
                    is_nro = false;
                    is_kaihen = strcasestr(an, "kaihen") != NULL || strcasestr(clean, "kaihen") != NULL;
                    has_pre = jgetBool(rel, "prerelease");
                    break;
                }
            }
        }
    }
    json_object_put(root);

    if (!chosen_asset[0]) {
        free(body);
        snprintf(error, error_size, "No .nro or .zip asset found in %s releases.", clean);
        return false;
    }

    makeRepoId(clean, out_cfg->id, sizeof(out_cfg->id));
    snprintf(out_cfg->name, sizeof(out_cfg->name), "%s", slash + 1);
    snprintf(out_cfg->repo, sizeof(out_cfg->repo), "%s", clean);
    out_cfg->include_prereleases = has_pre;

    if (is_nro) {
        out_cfg->category = Cat_Tool;
        out_cfg->install_mode = Mode_DirectNro;
        snprintf(out_cfg->asset_pattern, sizeof(out_cfg->asset_pattern), "*.nro");
        snprintf(out_cfg->target_path, sizeof(out_cfg->target_path), "/switch/%s", chosen_asset);
        snprintf(out_cfg->detect_path, sizeof(out_cfg->detect_path), "switch/%s", chosen_asset);
    } else if (is_kaihen) {
        out_cfg->category = Cat_Kaihen;
        out_cfg->install_mode = Mode_KaihenPkg;
        snprintf(out_cfg->asset_pattern, sizeof(out_cfg->asset_pattern), "*.zip");
        snprintf(out_cfg->target_path, sizeof(out_cfg->target_path), "/");
        snprintf(out_cfg->detect_path, sizeof(out_cfg->detect_path), "kaihen/bin/hen/main");
        out_cfg->hot_reload_after = true;
    } else {
        out_cfg->category = Cat_Tool;
        out_cfg->install_mode = Mode_ZipExtract;
        snprintf(out_cfg->asset_pattern, sizeof(out_cfg->asset_pattern), "*.zip");
        snprintf(out_cfg->target_path, sizeof(out_cfg->target_path), "/");
        snprintf(out_cfg->exclude_patterns[out_cfg->exclude_count++],
                 sizeof(out_cfg->exclude_patterns[0]), "*.cfg");
        snprintf(out_cfg->exclude_patterns[out_cfg->exclude_count++],
                 sizeof(out_cfg->exclude_patterns[0]), "prod.keys");
    }

    // Save cache and parse remote state
    char cache_json[PATH_BUF_SIZE], cache_etag[PATH_BUF_SIZE];
    cacheJsonPath(out_cfg->id, cache_json, sizeof(cache_json));
    cacheEtagPath(out_cfg->id, cache_etag, sizeof(cache_etag));
    if (body && body_size > 0) {
        writeFileAtomic(cache_json, body, body_size);
        if (resp.etag[0]) writeFileAtomic(cache_etag, resp.etag, strlen(resp.etag));
    }
    githubParseReleasesJson(body, out_cfg, out_remote);
    free(body);
    return true;
}

static void deriveIndexUrl(const char* catalog_url, char* out, size_t out_size) {
    const char* src = (catalog_url && catalog_url[0]) ? catalog_url : DEFAULT_CATALOG_URL;
    const size_t len = strlen(src);
    const char* suffix = "/repos.json";
    const size_t slen = strlen(suffix);
    if (len > slen && strcmp(src + len - slen, suffix) == 0) {
        const size_t prefix = len - slen;
        if (prefix + 12 < out_size) {
            memcpy(out, src, prefix);
            strcpy(out + prefix, "/index.json");
            return;
        }
    }
    snprintf(out, out_size, "%s", DEFAULT_INDEX_URL);
}

static void trimSpaces(char* s) {
    if (!s) return;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    char* start = s;
    while (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n') start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
}

static void normalizeOwnerRepo(char* dst, size_t dst_size, const char* raw) {
    const char* s = raw ? raw : "";
    while (*s == ' ' || *s == '\t') s++;
    if (!strncmp(s, "https://github.com/", 19)) s += 19;
    else if (!strncmp(s, "http://github.com/", 18)) s += 18;
    else if (!strncmp(s, "github.com/", 11)) s += 11;
    snprintf(dst, dst_size, "%s", s);
    trimSpaces(dst);
    size_t l = strlen(dst);
    while (l > 0 && dst[l - 1] == '/') dst[--l] = '\0';
}

bool githubFetchCatalogIndex(StoreState* store, const char* catalog_url, unsigned* out_matched,
                             volatile bool* cancel, char* error, size_t error_size) {
    if (out_matched) *out_matched = 0;
    char idx_url[512];
    deriveIndexUrl(catalog_url, idx_url, sizeof(idx_url));

    HttpOptions opts = {
        .user_agent = "BraveStore/0.3",
        .bearer_token = NULL,
        .accept = "application/json",
        .cancel_flag = cancel,
    };
    char* body = NULL;
    size_t body_size = 0;
    HttpResponse resp;
    if (!httpGetText(idx_url, &opts, MAX_GITHUB_JSON, &body, &body_size, &resp) || !body) {
        free(body);
        if (error && error_size) snprintf(error, error_size, "%s", resp.error);
        return false;
    }
    if (body_size > 0) writeFileAtomic(INDEX_CACHE_FILE, body, body_size);
    const unsigned matched = storeApplyCatalogIndexJson(store, body);
    free(body);
    if (out_matched) *out_matched = matched;
    return true;
}

bool githubImportJsonUrl(StoreState* store, const char* url, unsigned* out_added,
                         volatile bool* cancel, char* error, size_t error_size) {
    if (out_added) *out_added = 0;
    const char* target = (url && url[0]) ? url : DEFAULT_CATALOG_URL;
    HttpOptions opts = {
        .user_agent = "BraveStore/0.3",
        .bearer_token = NULL,
        .accept = "application/json",
        .cancel_flag = cancel,
    };
    char* body = NULL;
    size_t body_size = 0;
    HttpResponse resp;
    if (!httpGetText(target, &opts, MAX_GITHUB_JSON, &body, &body_size, &resp) || !body) {
        free(body);
        if (error && error_size) snprintf(error, error_size, "%s", resp.error);
        return false;
    }
    unsigned skipped = 0;
    const unsigned added = storeMergeReposJson(store, body, &skipped);
    free(body);
    if (out_added) *out_added = added;
    return true;
}

bool githubFetchCatalogSync(StoreState* store, const char* catalog_url,
                            unsigned* out_added, unsigned* out_updated_releases,
                            volatile bool* cancel, char* error, size_t error_size) {
    if (out_added) *out_added = 0;
    if (out_updated_releases) *out_updated_releases = 0;
    const char* target = (catalog_url && catalog_url[0]) ? catalog_url : DEFAULT_CATALOG_URL;
    if (!githubImportJsonUrl(store, target, out_added, cancel, error, error_size)) {
        return false;
    }
    // Best-effort index sync; custom repos.json without sibling index.json still counts as success.
    char idx_err[128] = "";
    githubFetchCatalogIndex(store, target, out_updated_releases, cancel, idx_err, sizeof(idx_err));
    return true;
}

typedef struct {
    char repo[128];
    bool has_cat;
    RepoCategory cat;
} BulkEntry;

static unsigned parseBulkText(const char* bulk_text, BulkEntry* out, unsigned max_entries) {
    if (!bulk_text || !out || max_entries == 0) return 0;
    size_t tlen = strlen(bulk_text);
    char* copy = malloc(tlen + 1);
    if (!copy) return 0;
    memcpy(copy, bulk_text, tlen + 1);

    unsigned count = 0;
    char* p = copy;
    while (*p && count < max_entries) {
        char* eol = strchr(p, '\n');
        if (eol) *eol = '\0';
        char* hash = strchr(p, '#');
        if (hash) *hash = '\0';
        trimSpaces(p);
        if (*p) {
            char* pipe = strchr(p, '|');
            if (pipe) {
                *pipe = '\0';
                char* cat_str = pipe + 1;
                trimSpaces(p);
                trimSpaces(cat_str);
                char norm[128];
                normalizeOwnerRepo(norm, sizeof(norm), p);
                const char* sl = strchr(norm, '/');
                if (sl && sl != norm && sl[1] && !strchr(sl + 1, '/')) {
                    snprintf(out[count].repo, sizeof(out[count].repo), "%s", norm);
                    out[count].has_cat = (cat_str[0] != '\0');
                    out[count].cat = categoryFromStr(cat_str);
                    count++;
                }
            } else {
                char* tok = p;
                while (*tok && count < max_entries) {
                    while (*tok == ' ' || *tok == '\t' || *tok == ',' || *tok == ';' || *tok == '\r') tok++;
                    if (!*tok) break;
                    char* start = tok;
                    while (*tok && *tok != ' ' && *tok != '\t' && *tok != ',' && *tok != ';' && *tok != '\r') tok++;
                    char saved = *tok;
                    *tok = '\0';
                    char norm[128];
                    normalizeOwnerRepo(norm, sizeof(norm), start);
                    const char* sl = strchr(norm, '/');
                    if (sl && sl != norm && sl[1] && !strchr(sl + 1, '/')) {
                        snprintf(out[count].repo, sizeof(out[count].repo), "%s", norm);
                        out[count].has_cat = false;
                        out[count].cat = Cat_Tool;
                        count++;
                    }
                    *tok = saved;
                }
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
    free(copy);
    return count;
}

unsigned githubBulkAddText(StoreState* store, const char* bulk_text,
                           int* rate_remaining, int* rate_limit, volatile bool* cancel,
                           void (*progress_cb)(void*, const char*, const char*, float),
                           void* progress_ctx, unsigned* out_skipped, unsigned* out_failed,
                           char* last_err, size_t last_err_size) {
    if (out_skipped) *out_skipped = 0;
    if (out_failed) *out_failed = 0;
    if (last_err && last_err_size) last_err[0] = '\0';

    BulkEntry* entries = calloc(MAX_REPOS, sizeof(BulkEntry));
    if (!entries) return 0;
    const unsigned n = parseBulkText(bulk_text, entries, MAX_REPOS);
    unsigned added = 0, skipped = 0, failed = 0;

    for (unsigned i = 0; i < n && (!cancel || !*cancel); i++) {
        if (store->count >= MAX_REPOS) {
            skipped += (n - i);
            break;
        }
        if (storeFindByRepo(store, entries[i].repo) >= 0) {
            skipped++;
            continue;
        }
        if (!store->settings.github_token[0] &&
            rate_remaining && *rate_remaining >= 0 && *rate_remaining <= 2) {
            failed++;
            if (last_err && last_err_size) {
                snprintf(last_err, last_err_size, "GitHub API rate limit low (%d left).",
                         *rate_remaining);
            }
            break;
        }
        if (progress_cb) {
            char detail[192];
            snprintf(detail, sizeof(detail), "%u / %u: %s", i + 1, n, entries[i].repo);
            progress_cb(progress_ctx, NULL, detail, (float)i / (float)(n ? n : 1));
        }
        RepoConfig cfg;
        RemoteState rem;
        char err[256] = "";
        if (githubAutoDetectRepo(entries[i].repo, &store->settings, &cfg, &rem,
                                 rate_remaining, rate_limit, cancel, err, sizeof(err))) {
            if (entries[i].has_cat) cfg.category = entries[i].cat;
            char base_id[64];
            strcpy(base_id, cfg.id);
            int suffix = 2;
            while (storeFindById(store, cfg.id) >= 0 && suffix < 99) {
                snprintf(cfg.id, sizeof(cfg.id), "%.58s_%d", base_id, suffix++);
            }
            RepoItem* slot = &store->items[store->count++];
            memset(slot, 0, sizeof(*slot));
            slot->cfg = cfg;
            slot->remote = rem;
            added++;
        } else {
            failed++;
            if (last_err && last_err_size) {
                snprintf(last_err, last_err_size, "%.60s: %.160s", entries[i].repo, err);
            }
        }
    }

    free(entries);
    if (out_skipped) *out_skipped = skipped;
    if (out_failed) *out_failed = failed;
    if (added > 0) {
        storeSaveRepos(store);
        storeScanLocal(store);
    }
    return added;
}
