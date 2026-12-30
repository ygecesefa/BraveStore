// SPDX-License-Identifier: GPL-2.0-only
#include "http.h"
#include "util.h"

#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#ifdef __SWITCH__
#include <switch.h>
#endif

#define HTTP_MAX_URL 4096
#define HTTP_MAX_REDIRECTS 6
#define HTTP_TIMEOUT_SEC 25

typedef struct {
    int sock;
    bool tls;
#ifdef __SWITCH__
    SslContext ctx;
    SslConnection conn;
    bool ssl_open, ctx_open, conn_open;
#endif
    char buf[0x8000];
    size_t used, size;
} Conn;

typedef struct {
    bool tls;
    char host[256];
    char port[8];
    const char* path;
} ParsedUrl;

static bool parseUrl(const char* text, ParsedUrl* u) {
    if (!text) return false;
    u->tls = !strncmp(text, "https://", 8);
    if (!u->tls && strncmp(text, "http://", 7) != 0) return false;
    text += u->tls ? 8 : 7;
    const size_t auth = strcspn(text, "/?#");
    const char* colon = memchr(text, ':', auth);
    const size_t hlen = colon ? (size_t)(colon - text) : auth;
    const size_t plen = colon ? auth - hlen - 1 : 0;
    if (!hlen || hlen >= sizeof(u->host) || plen >= sizeof(u->port)) return false;
    memcpy(u->host, text, hlen);
    u->host[hlen] = '\0';
    strcpy(u->port, u->tls ? "443" : "80");
    if (plen) {
        memcpy(u->port, colon + 1, plen);
        u->port[plen] = '\0';
    }
    u->path = text[auth] == '/' ? text + auth : "/";
    return !strpbrk(u->path, " \r\n");
}

static bool startTls(Conn* c, const char* host, unsigned* code) {
#ifdef __SWITCH__
    Result rc = sslInitialize(1);
    c->ssl_open = R_SUCCEEDED(rc);
    if (c->ssl_open) rc = sslCreateContext(&c->ctx, SslVersion_Auto);
    c->ctx_open = R_SUCCEEDED(rc);
    if (c->ctx_open) rc = sslContextCreateConnection(&c->ctx, &c->conn);
    c->conn_open = R_SUCCEEDED(rc);
    *code = rc;
    if (!c->conn_open) return false;
    const int ret = socketSslConnectionSetSocketDescriptor(&c->conn, c->sock);
    if (ret < 0 && errno != ENOENT) return false;
    c->sock = ret;
    rc = sslConnectionSetHostName(&c->conn, host, (u32)strlen(host));
    if (R_SUCCEEDED(rc)) rc = sslConnectionDoHandshake(&c->conn, NULL, NULL, NULL, 0);
    if (R_FAILED(rc)) {
        const Result verify = sslConnectionGetVerifyCertError(&c->conn);
        if (R_FAILED(verify)) rc = verify;
    }
    *code = rc;
    return R_SUCCEEDED(rc);
#else
    (void)c;
    (void)host;
    *code = 0;
    return false;
#endif
}

static void closeConn(Conn* c) {
    if (!c) return;
#ifdef __SWITCH__
    if (c->conn_open) sslConnectionClose(&c->conn);
    if (c->ctx_open) sslContextClose(&c->ctx);
    if (c->ssl_open) sslExit();
#endif
    if (c->sock >= 0) close(c->sock);
    free(c);
}

static Conn* openConn(const ParsedUrl* u, char* err, size_t err_size) {
    Conn* c = calloc(1, sizeof(*c));
    if (!c) {
        snprintf(err, err_size, "Out of memory.");
        return NULL;
    }
    c->sock = -1;
    c->tls = u->tls;

    struct addrinfo hints = {0}, *addrs = NULL;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(u->host, u->port, &hints, &addrs) != 0) {
        snprintf(err, err_size, "DNS error: %s (Wi-Fi connected?)", u->host);
        closeConn(c);
        return NULL;
    }
    const struct timeval tv = {HTTP_TIMEOUT_SEC, 0};
    for (const struct addrinfo* a = addrs; a && c->sock < 0; a = a->ai_next) {
        c->sock = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (c->sock < 0) continue;
        setsockopt(c->sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(c->sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (connect(c->sock, a->ai_addr, a->ai_addrlen) != 0) {
            close(c->sock);
            c->sock = -1;
        }
    }
    freeaddrinfo(addrs);
    if (c->sock < 0) {
        snprintf(err, err_size, "Could not connect to %s:%s.", u->host, u->port);
        closeConn(c);
        return NULL;
    }
    unsigned code = 0;
    if (c->tls && !startTls(c, u->host, &code)) {
        snprintf(err, err_size, "TLS error for %s (0x%x). Check system clock.", u->host, code);
        closeConn(c);
        return NULL;
    }
    return c;
}

static bool sendAll(Conn* c, const char* bytes, size_t size) {
    while (size > 0) {
        size_t sent = 0;
#ifdef __SWITCH__
        u32 written = 0;
        if (c->tls) {
            if (R_FAILED(sslConnectionWrite(&c->conn, bytes, (u32)size, &written))) return false;
            sent = written;
        } else
#endif
        {
            const ssize_t rc = send(c->sock, bytes, size, 0);
            if (rc > 0) sent = (size_t)rc;
        }
        if (!sent) return false;
        bytes += sent;
        size -= sent;
    }
    return true;
}

static int fillBuf(Conn* c) {
    c->used = c->size = 0;
#ifdef __SWITCH__
    if (c->tls) {
        u32 got = 0;
        if (R_FAILED(sslConnectionRead(&c->conn, c->buf, sizeof(c->buf), &got))) return -1;
        c->size = got;
        return got != 0 ? 1 : 0;
    }
#endif
    const ssize_t rc = recv(c->sock, c->buf, sizeof(c->buf), 0);
    if (rc > 0) {
        c->size = (size_t)rc;
        return 1;
    }
    return rc == 0 ? 0 : -1;
}

static bool readLine(Conn* c, char* line, size_t cap) {
    size_t len = 0;
    for (;;) {
        if (c->used == c->size && fillBuf(c) <= 0) return false;
        const char ch = c->buf[c->used++];
        if (ch == '\n') break;
        if (len + 1 >= cap) return false;
        line[len++] = ch;
    }
    if (len && line[len - 1] == '\r') len--;
    line[len] = '\0';
    return true;
}

typedef struct {
    const HttpOptions* opts;
    HttpResponse* resp;
    double start_sec;
    double last_report_sec;
} TransferState;

static void reportProgress(TransferState* ts, bool force) {
    if (!ts->opts || !ts->opts->progress_cb) return;
    const double now = monotonicSeconds();
    if (!force && now - ts->last_report_sec < 0.08) return;
    ts->last_report_sec = now;
    const double elapsed = now - ts->start_sec;
    const double bps = elapsed > 0.05 ? (double)ts->resp->bytes_received / elapsed : 0.0;
    ts->opts->progress_cb(ts->opts->progress_ctx, ts->resp->bytes_received,
                          ts->resp->content_length, bps);
}

static bool readBody(Conn* c, uint64_t size, HttpSink sink, void* ctx, TransferState* ts) {
    while (size > 0) {
        if (ts->opts && ts->opts->cancel_flag && *ts->opts->cancel_flag) {
            ts->resp->cancelled = true;
            return false;
        }
        if (c->used == c->size) {
            const int rc = fillBuf(c);
            if (rc <= 0) {
                reportProgress(ts, true);
                return rc == 0 && size == UINT64_MAX;
            }
        }
        size_t part = c->size - c->used;
        if (size != UINT64_MAX && part > size) part = (size_t)size;
        if (sink && !sink(ctx, c->buf + c->used, part)) return false;
        c->used += part;
        ts->resp->bytes_received += part;
        if (size != UINT64_MAX) size -= part;
        reportProgress(ts, false);
    }
    reportProgress(ts, true);
    return true;
}

static bool readChunks(Conn* c, HttpSink sink, void* ctx, TransferState* ts) {
    char line[256];
    for (;;) {
        if (ts->opts && ts->opts->cancel_flag && *ts->opts->cancel_flag) {
            ts->resp->cancelled = true;
            return false;
        }
        if (!readLine(c, line, sizeof(line))) return false;
        char* end = line;
        errno = 0;
        const unsigned long long sz = strtoull(line, &end, 16);
        if (end == line || errno || sz > INT64_MAX) return false;
        if (sz == 0) {
            reportProgress(ts, true);
            return true;
        }
        if (!readBody(c, sz, sink, ctx, ts) || !readLine(c, line, sizeof(line)) || line[0])
            return false;
    }
}

static bool doRequest(char* url, const HttpOptions* opts, HttpSink sink, void* sink_ctx,
                      bool* redirected, HttpResponse* resp) {
    ParsedUrl u;
    if (!parseUrl(url, &u)) {
        snprintf(resp->error, sizeof(resp->error), "Invalid URL.");
        return false;
    }
    if (opts && opts->cancel_flag && *opts->cancel_flag) {
        resp->cancelled = true;
        snprintf(resp->error, sizeof(resp->error), "Cancelled.");
        return false;
    }

    Conn* c = openConn(&u, resp->error, sizeof(resp->error));
    if (!c) return false;

    const char* ua = (opts && opts->user_agent && opts->user_agent[0])
        ? opts->user_agent : "BraveStore/0.3";
    const char* accept = (opts && opts->accept && opts->accept[0]) ? opts->accept : "*/*";
    const bool send_auth = opts && opts->bearer_token && opts->bearer_token[0] &&
        strcasecmp(u.host, "api.github.com") == 0;
    const bool send_etag = opts && opts->if_none_match && opts->if_none_match[0] &&
        strcasecmp(u.host, "api.github.com") == 0;

    char* req = malloc(HTTP_MAX_URL + 1536);
    if (!req) {
        closeConn(c);
        snprintf(resp->error, sizeof(resp->error), "Out of memory.");
        return false;
    }

    const bool custom_port = strcmp(u.port, u.tls ? "443" : "80") != 0;
    int len = snprintf(req, HTTP_MAX_URL + 1536,
        "GET %s HTTP/1.1\r\n"
        "Host: %s%s%s\r\n"
        "User-Agent: %s\r\n"
        "Accept: %s\r\n"
        "Connection: close\r\n",
        u.path, u.host, custom_port ? ":" : "", custom_port ? u.port : "", ua, accept);

    if (send_auth && len > 0) {
        len += snprintf(req + len, (HTTP_MAX_URL + 1536) - (size_t)len,
                        "Authorization: Bearer %s\r\n", opts->bearer_token);
    }
    if (send_etag && len > 0) {
        len += snprintf(req + len, (HTTP_MAX_URL + 1536) - (size_t)len,
                        "If-None-Match: %s\r\n", opts->if_none_match);
    }
    if (len > 0 && (size_t)len + 3 < HTTP_MAX_URL + 1536) {
        memcpy(req + len, "\r\n", 3);
        len += 2;
    }

    char line[HTTP_MAX_URL + 256];
    bool ok = len > 0 && (size_t)len < HTTP_MAX_URL + 1536 &&
        sendAll(c, req, (size_t)len) &&
        readLine(c, line, sizeof(line)) && !strncmp(line, "HTTP/1.", 7);
    free(req);

    resp->status_code = ok && strlen(line) > 9 ? atoi(line + 9) : 0;
    resp->content_length = UINT64_MAX;
    bool chunked = false;
    char location[HTTP_MAX_URL] = "";

    while (ok && (ok = readLine(c, line, sizeof(line))) && line[0]) {
        char* val = strchr(line, ':');
        if (!val) continue;
        *val++ = '\0';
        val += strspn(val, " \t");
        if (!strcasecmp(line, "Content-Length")) {
            resp->content_length = strtoull(val, NULL, 10);
        } else if (!strcasecmp(line, "Transfer-Encoding")) {
            chunked = strstr(val, "chunked") != NULL || strstr(val, "CHUNKED") != NULL;
        } else if (!strcasecmp(line, "Location") && strlen(val) < sizeof(location)) {
            strcpy(location, val);
        } else if (!strcasecmp(line, "ETag")) {
            snprintf(resp->etag, sizeof(resp->etag), "%s", val);
        } else if (!strcasecmp(line, "X-RateLimit-Remaining")) {
            resp->rate_remaining = atoi(val);
        } else if (!strcasecmp(line, "X-RateLimit-Limit")) {
            resp->rate_limit = atoi(val);
        }
    }

    if (!ok) {
        snprintf(resp->error, sizeof(resp->error), "%s did not reply.", u.host);
    } else if (resp->status_code >= 301 && resp->status_code <= 308 && location[0]) {
        if (u.tls && strncmp(location, "https://", 8) != 0) {
            ok = false;
            snprintf(resp->error, sizeof(resp->error), "Blocked insecure redirect from %s.", u.host);
        } else {
            *redirected = true;
            strcpy(url, location);
        }
    } else if (resp->status_code == 304) {
        resp->not_modified = true;
        ok = true;
    } else if (resp->status_code == 403 && resp->rate_remaining == 0) {
        ok = false;
        snprintf(resp->error, sizeof(resp->error),
                 "GitHub API limit reached (0/%d). Add token in Settings.",
                 resp->rate_limit > 0 ? resp->rate_limit : 60);
    } else if (resp->status_code != 200) {
        ok = false;
        snprintf(resp->error, sizeof(resp->error), "%s returned HTTP %d.", u.host, resp->status_code);
    } else {
        TransferState ts = {
            .opts = opts,
            .resp = resp,
            .start_sec = monotonicSeconds(),
            .last_report_sec = 0.0,
        };
        ok = chunked ? readChunks(c, sink, sink_ctx, &ts)
                     : readBody(c, resp->content_length, sink, sink_ctx, &ts);
        if (!ok) {
            if (resp->cancelled)
                snprintf(resp->error, sizeof(resp->error), "Download cancelled.");
            else
                snprintf(resp->error, sizeof(resp->error), "Download interrupted from %s.", u.host);
        }
    }
    closeConn(c);
    return ok;
}

bool httpGetEx(const char* url, const HttpOptions* opts, HttpSink sink, void* sink_ctx,
               HttpResponse* resp) {
    memset(resp, 0, sizeof(*resp));
    resp->content_length = UINT64_MAX;
    resp->rate_remaining = -1;
    resp->rate_limit = -1;
    if (!url || strlen(url) >= HTTP_MAX_URL) {
        snprintf(resp->error, sizeof(resp->error), "URL too long.");
        return false;
    }
    char cur[HTTP_MAX_URL];
    strcpy(cur, url);
    for (int i = 0; i <= HTTP_MAX_REDIRECTS; i++) {
        bool redirected = false;
        resp->bytes_received = 0;
        if (!doRequest(cur, opts, sink, sink_ctx, &redirected, resp)) return false;
        if (!redirected) return true;
    }
    snprintf(resp->error, sizeof(resp->error), "Too many redirects.");
    return false;
}

typedef struct {
    char* data;
    size_t size;
    size_t cap;
    size_t max_bytes;
} MemSink;

static bool memSinkWrite(void* ctx, const void* bytes, size_t size) {
    MemSink* ms = (MemSink*)ctx;
    if (size > ms->max_bytes - ms->size) return false;
    if (ms->size + size + 1 > ms->cap) {
        size_t next = ms->cap ? ms->cap * 2 : 8192;
        while (next < ms->size + size + 1) next *= 2;
        if (next > ms->max_bytes + 1) next = ms->max_bytes + 1;
        char* p = realloc(ms->data, next);
        if (!p) return false;
        ms->data = p;
        ms->cap = next;
    }
    memcpy(ms->data + ms->size, bytes, size);
    ms->size += size;
    ms->data[ms->size] = '\0';
    return true;
}

bool httpGetText(const char* url, const HttpOptions* opts, size_t max_bytes,
                 char** out_text, size_t* out_size, HttpResponse* resp) {
    *out_text = NULL;
    if (out_size) *out_size = 0;
    MemSink ms = {.max_bytes = max_bytes};
    if (!httpGetEx(url, opts, memSinkWrite, &ms, resp)) {
        free(ms.data);
        return false;
    }
    if (!ms.data && !resp->not_modified) {
        ms.data = calloc(1, 1);
    }
    *out_text = ms.data;
    if (out_size) *out_size = ms.size;
    return true;
}
