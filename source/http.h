// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*HttpSink)(void* context, const void* bytes, size_t size);
typedef void (*HttpProgressCb)(void* context, uint64_t downloaded, uint64_t total, double bytes_per_sec);

typedef struct {
    const char* user_agent;       ///< Default: "BraveStore/0.3"
    const char* bearer_token;     ///< Sent ONLY to api.github.com
    const char* if_none_match;    ///< Optional ETag for conditional GET
    const char* accept;           ///< Optional Accept header (default "*/*")
    volatile bool* cancel_flag;   ///< Checked during download
    HttpProgressCb progress_cb;
    void* progress_ctx;
} HttpOptions;

typedef struct {
    int status_code;
    bool not_modified;
    bool cancelled;
    uint64_t content_length;      ///< UINT64_MAX if unknown
    uint64_t bytes_received;
    char etag[128];
    int rate_remaining;           ///< -1 if header absent
    int rate_limit;               ///< -1 if header absent
    char error[256];
} HttpResponse;

/// Performs an HTTP/HTTPS GET request following up to 6 redirects.
/// Returns true on HTTP 200 (body written to sink) or HTTP 304 (resp->not_modified = true).
bool httpGetEx(const char* url, const HttpOptions* opts, HttpSink sink, void* sink_ctx,
               HttpResponse* resp);

/// Convenience wrapper: downloads entire response body into a heap buffer (NUL-terminated).
bool httpGetText(const char* url, const HttpOptions* opts, size_t max_bytes,
                 char** out_text, size_t* out_size, HttpResponse* resp);
