// SPDX-License-Identifier: GPL-2.0-only
#include "ui.h"
#include "util.h"
#include "logo_emblem.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb_truetype.h"
#pragma GCC diagnostic pop

#define UI_RGB(r, g, b) (0xff000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

//-----------------------------------------------------------------------------
// Theme palettes (Nintendo Store Light default + Nintendo Dark)
//-----------------------------------------------------------------------------

typedef struct {
    uint32_t bg;
    uint32_t header;
    uint32_t footer;
    uint32_t sidebar;
    uint32_t sidebar_div;
    uint32_t sidebar_text;
    uint32_t sidebar_muted;
    uint32_t sidebar_active_bg;
    uint32_t sidebar_active_fg;
    uint32_t sidebar_badge_bg;
    uint32_t sidebar_badge_fg;
    uint32_t sidebar_focus_ring;
    uint32_t brand_badge_bg;
    uint32_t brand_emblem;
    uint32_t brand_pill_bg;
    uint32_t brand_pill_fg;

    uint32_t surface;
    uint32_t surface_sel;
    uint32_t panel;
    uint32_t border;
    uint32_t shadow;
    uint32_t accent;
    uint32_t accent_dark;
    uint32_t accent_fg;
    uint32_t orange;
    uint32_t orange_bg;

    uint32_t text;
    uint32_t muted;
    uint32_t dim;

    uint32_t green;
    uint32_t green_bg;
    uint32_t amber;
    uint32_t amber_bg;
    uint32_t red;
    uint32_t red_bg;
    uint32_t purple;
    uint32_t purple_bg;
    uint32_t cyan;
    uint32_t cyan_bg;
    uint32_t pink;
    uint32_t blue;
    uint32_t slate_bg;
    uint32_t dimmer;
    uint32_t track_bg;
    uint32_t seg_bg;
    uint32_t seg_active_bg;
    uint32_t seg_active_fg;
} ThemePalette;

static const ThemePalette kThemeNintendoLight = {
    .bg                 = UI_RGB(245, 245, 247),
    .header             = UI_RGB(255, 255, 255),
    .footer             = UI_RGB(255, 255, 255),
    .sidebar            = UI_RGB(230, 0, 18),
    .sidebar_div        = UI_RGB(255, 110, 118),
    .sidebar_text       = UI_RGB(255, 255, 255),
    .sidebar_muted      = UI_RGB(255, 214, 218),
    .sidebar_active_bg  = UI_RGB(255, 255, 255),
    .sidebar_active_fg  = UI_RGB(230, 0, 18),
    .sidebar_badge_bg   = UI_RGB(190, 0, 15),
    .sidebar_badge_fg   = UI_RGB(255, 255, 255),
    .sidebar_focus_ring = UI_RGB(255, 196, 0),
    .brand_badge_bg     = UI_RGB(255, 255, 255),
    .brand_emblem       = UI_RGB(230, 0, 18),
    .brand_pill_bg      = UI_RGB(178, 0, 14),
    .brand_pill_fg      = UI_RGB(255, 255, 255),

    .surface            = UI_RGB(255, 255, 255),
    .surface_sel        = UI_RGB(255, 245, 246),
    .panel              = UI_RGB(255, 255, 255),
    .border             = UI_RGB(220, 224, 232),
    .shadow             = UI_RGB(205, 211, 222),
    .accent             = UI_RGB(230, 0, 18),
    .accent_dark        = UI_RGB(255, 232, 235),
    .accent_fg          = UI_RGB(255, 255, 255),
    .orange             = UI_RGB(222, 92, 0),
    .orange_bg          = UI_RGB(255, 237, 218),

    .text               = UI_RGB(30, 34, 42),
    .muted              = UI_RGB(98, 108, 124),
    .dim                = UI_RGB(152, 160, 174),

    .green              = UI_RGB(18, 126, 56),
    .green_bg           = UI_RGB(220, 247, 228),
    .amber              = UI_RGB(188, 86, 0),
    .amber_bg           = UI_RGB(255, 237, 213),
    .red                = UI_RGB(204, 16, 30),
    .red_bg             = UI_RGB(254, 226, 228),
    .purple             = UI_RGB(122, 46, 200),
    .purple_bg          = UI_RGB(239, 227, 255),
    .cyan               = UI_RGB(6, 114, 168),
    .cyan_bg            = UI_RGB(221, 242, 254),
    .pink               = UI_RGB(214, 44, 122),
    .blue               = UI_RGB(26, 110, 224),
    .slate_bg           = UI_RGB(236, 239, 244),
    .dimmer             = UI_RGB(20, 24, 32),
    .track_bg           = UI_RGB(228, 232, 239),
    .seg_bg             = UI_RGB(236, 239, 244),
    .seg_active_bg      = UI_RGB(230, 0, 18),
    .seg_active_fg      = UI_RGB(255, 255, 255),
};

static const ThemePalette kThemeNintendoDark = {
    .bg                 = UI_RGB(20, 22, 27),
    .header             = UI_RGB(28, 31, 38),
    .footer             = UI_RGB(28, 31, 38),
    .sidebar            = UI_RGB(26, 29, 36),
    .sidebar_div        = UI_RGB(56, 62, 76),
    .sidebar_text       = UI_RGB(232, 236, 244),
    .sidebar_muted      = UI_RGB(148, 158, 178),
    .sidebar_active_bg  = UI_RGB(230, 0, 18),
    .sidebar_active_fg  = UI_RGB(255, 255, 255),
    .sidebar_badge_bg   = UI_RGB(48, 54, 66),
    .sidebar_badge_fg   = UI_RGB(230, 235, 244),
    .sidebar_focus_ring = UI_RGB(255, 168, 38),
    .brand_badge_bg     = UI_RGB(255, 255, 255),
    .brand_emblem       = UI_RGB(230, 0, 18),
    .brand_pill_bg      = UI_RGB(68, 20, 28),
    .brand_pill_fg      = UI_RGB(255, 130, 140),

    .surface            = UI_RGB(32, 36, 44),
    .surface_sel        = UI_RGB(48, 32, 36),
    .panel              = UI_RGB(28, 32, 40),
    .border             = UI_RGB(54, 60, 74),
    .shadow             = UI_RGB(12, 14, 18),
    .accent             = UI_RGB(230, 0, 18),
    .accent_dark        = UI_RGB(72, 24, 30),
    .accent_fg          = UI_RGB(255, 255, 255),
    .orange             = UI_RGB(255, 138, 42),
    .orange_bg          = UI_RGB(74, 42, 14),

    .text               = UI_RGB(242, 245, 250),
    .muted              = UI_RGB(154, 164, 182),
    .dim                = UI_RGB(100, 110, 126),

    .green              = UI_RGB(64, 212, 118),
    .green_bg           = UI_RGB(22, 62, 38),
    .amber              = UI_RGB(255, 162, 48),
    .amber_bg           = UI_RGB(74, 46, 14),
    .red                = UI_RGB(255, 92, 102),
    .red_bg             = UI_RGB(76, 24, 30),
    .purple             = UI_RGB(192, 126, 255),
    .purple_bg          = UI_RGB(56, 30, 82),
    .cyan               = UI_RGB(72, 198, 250),
    .cyan_bg            = UI_RGB(20, 56, 78),
    .pink               = UI_RGB(244, 114, 182),
    .blue               = UI_RGB(72, 158, 255),
    .slate_bg           = UI_RGB(48, 54, 66),
    .dimmer             = UI_RGB(6, 8, 12),
    .track_bg           = UI_RGB(44, 49, 60),
    .seg_bg             = UI_RGB(40, 45, 56),
    .seg_active_bg      = UI_RGB(230, 0, 18),
    .seg_active_fg      = UI_RGB(255, 255, 255),
};

static const ThemePalette* T = &kThemeNintendoLight;

typedef struct {
    int x, y, w, h;
} Rect;

#define GLYPH_CACHE_CAP 2048
typedef struct {
    uint32_t codepoint;
    int size;
    unsigned char* pixels;
    int w, h, left, top;
    float advance;
} Glyph;

static stbtt_fontinfo g_text_font, g_sym_font;
static Glyph g_glyphs[GLYPH_CACHE_CAP];
static unsigned g_glyph_count;
static uint32_t* g_px;
static size_t g_stride;
static Rect g_clip = {0, 0, UI_WIDTH, UI_HEIGHT};

//-----------------------------------------------------------------------------
// Layout geometry (shared by uiDraw and uiHitTest)
//-----------------------------------------------------------------------------

#define SIDEBAR_W 226
#define HEADER_H  64
#define FOOTER_Y  664

static Rect sidebarTabRect(int i) {
    if (i < 6) return (Rect){12, 90 + i * 62, 202, 52};
    return (Rect){12, 484 + (i - 6) * 62, 202, 52};
}

static const Rect kViewSwitchBox = {494, 13, 272, 38};

static Rect viewSwitchBtnRect(int idx) {
    static const int kX[3] = {498, 586, 668};
    static const int kW[3] = {86, 80, 94};
    return (Rect){kX[idx], 16, kW[idx], 32};
}

static Rect gridCardRect(int slot) {
    const int col = slot % UI_GRID_COLS;
    const int row = slot / UI_GRID_COLS;
    return (Rect){248 + col * 338, 78 + row * 180, 322, 166};
}

static const Rect kGridQuickBar = {248, 616, 998, 36};

static Rect listRowRect(int visible_idx) {
    return (Rect){248, 78 + visible_idx * 94, 608, 84};
}

static const Rect kSidePanel = {884, 78, 372, 566};

static const Rect kCompactHeader = {248, 78, 998, 34};

static Rect compactRowRect(int visible_idx) {
    return (Rect){248, 120 + visible_idx * 48, 998, 42};
}

static const Rect kBulkBanner = {248, 78, 1008, 108};

static Rect bulkRowRect(int idx) {
    return (Rect){248, 200 + idx * 88, 1008, 78};
}

static Rect settingsRowRect(int idx) {
    return (Rect){248, 80 + idx * 71, 1008, 62};
}

static Rect detailBtnRect(int idx) {
    return (Rect){248 + idx * 257, 578, 237, 58};
}

static Rect confirmBtnRect(int idx) {
    return idx == 0 ? (Rect){280, 452, 340, 62} : (Rect){660, 452, 340, 62};
}

static const Rect kResultBtn = {470, 456, 340, 62};
static const Rect kModalRect = {200, 176, 880, 368};

static bool rectContains(Rect r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

//-----------------------------------------------------------------------------
// Fast pixel / shape primitives
//-----------------------------------------------------------------------------

static inline uint32_t blendColor(uint32_t under, uint32_t over, unsigned a) {
    if (a >= 255) return over;
    if (a == 0) return under;
    const unsigned inv = 255 - a;
    const unsigned r = ((under & 0xffu) * inv + (over & 0xffu) * a + 127u) / 255u;
    const unsigned g = (((under >> 8) & 0xffu) * inv + ((over >> 8) & 0xffu) * a + 127u) / 255u;
    const unsigned b = (((under >> 16) & 0xffu) * inv + ((over >> 16) & 0xffu) * a + 127u) / 255u;
    return 0xff000000u | (b << 16) | (g << 8) | r;
}

static inline void plot(int x, int y, uint32_t col, unsigned a) {
    if (a == 0 || x < g_clip.x || y < g_clip.y || x >= g_clip.x + g_clip.w ||
        y >= g_clip.y + g_clip.h) return;
    uint32_t* p = &g_px[(size_t)y * g_stride + (size_t)x];
    *p = (a >= 255) ? col : blendColor(*p, col, a);
}

static void drawAlphaMask(int x, int y, int w, int h, const uint8_t* alpha, uint32_t col) {
    for (int iy = 0; iy < h; iy++) {
        const uint8_t* row = alpha + (size_t)iy * (size_t)w;
        for (int ix = 0; ix < w; ix++) {
            const unsigned a = row[ix];
            if (a) plot(x + ix, y + iy, col, a);
        }
    }
}

static void fillSolid(Rect r, uint32_t col, unsigned alpha) {
    int x0 = r.x < g_clip.x ? g_clip.x : r.x;
    int y0 = r.y < g_clip.y ? g_clip.y : r.y;
    int x1 = r.x + r.w > g_clip.x + g_clip.w ? g_clip.x + g_clip.w : r.x + r.w;
    int y1 = r.y + r.h > g_clip.y + g_clip.h ? g_clip.y + g_clip.h : r.y + r.h;
    if (x0 >= x1 || y0 >= y1) return;
    if (alpha >= 255) {
        for (int y = y0; y < y1; y++) {
            uint32_t* row = &g_px[(size_t)y * g_stride + (size_t)x0];
            for (int x = 0; x < x1 - x0; x++) row[x] = col;
        }
    } else {
        for (int y = y0; y < y1; y++) {
            uint32_t* row = &g_px[(size_t)y * g_stride + (size_t)x0];
            for (int x = 0; x < x1 - x0; x++) row[x] = blendColor(row[x], col, alpha);
        }
    }
}

static float sdRoundRect(Rect r, float rad, float px, float py) {
    const float hw = (float)r.w * 0.5f;
    const float hh = (float)r.h * 0.5f;
    const float dx = fabsf(px - (float)r.x - hw) - hw + rad;
    const float dy = fabsf(py - (float)r.y - hh) - hh + rad;
    const float ox = dx > 0 ? dx : 0;
    const float oy = dy > 0 ? dy : 0;
    const float inner = dx > dy ? dx : dy;
    return sqrtf(ox * ox + oy * oy) + (inner < 0 ? inner : 0) - rad;
}

static inline unsigned cov(float d) {
    return d <= -0.5f ? 255u : d >= 0.5f ? 0u : (unsigned)((0.5f - d) * 255.0f);
}

static void fillRoundRect(Rect r, float rad, uint32_t col, unsigned alpha) {
    if (rad <= 0.5f) {
        fillSolid(r, col, alpha);
        return;
    }
    const int ri = (int)ceilf(rad) + 1;
    if (r.h > 2 * ri) {
        fillSolid((Rect){r.x, r.y + ri, r.w, r.h - 2 * ri}, col, alpha);
    }
    for (int y = r.y; y < r.y + r.h; y++) {
        if (r.h > 2 * ri && y >= r.y + ri && y < r.y + r.h - ri) continue;
        if (r.w > 2 * ri) {
            fillSolid((Rect){r.x + ri, y, r.w - 2 * ri, 1}, col, alpha);
        }
        for (int x = r.x; x < r.x + r.w; x++) {
            if (r.w > 2 * ri && x >= r.x + ri && x < r.x + r.w - ri) {
                x = r.x + r.w - ri - 1;
                continue;
            }
            const unsigned c = cov(sdRoundRect(r, rad, (float)x + 0.5f, (float)y + 0.5f));
            plot(x, y, col, alpha * c / 255u);
        }
    }
}

static void strokeRoundRect(Rect r, float rad, float thick, uint32_t col) {
    const int band = (int)ceilf(rad + thick) + 2;
    const int t = (int)ceilf(thick) + 1;
    for (int y = r.y; y < r.y + r.h; y++) {
        const bool mid_y = y >= r.y + band && y < r.y + r.h - band;
        for (int x = r.x; x < r.x + r.w; x++) {
            if (mid_y && x == r.x + t) {
                x = r.x + r.w - t;
                if (x >= r.x + r.w) break;
            }
            const float d = sdRoundRect(r, rad, (float)x + 0.5f, (float)y + 0.5f);
            plot(x, y, col, cov(fabsf(d + thick * 0.5f) - thick * 0.5f));
        }
    }
}

static void drawCardSurface(Rect r, float rad, bool selected) {
    // Soft 2px drop shadow
    fillRoundRect((Rect){r.x, r.y + 2, r.w, r.h}, rad, T->shadow, selected ? 140 : 85);
    fillRoundRect(r, rad, selected ? T->surface_sel : T->surface, 255);
    strokeRoundRect(r, rad, selected ? 3.5f : 1.5f, selected ? T->accent : T->border);
}

//-----------------------------------------------------------------------------
// Text & UTF-8 rendering (supports full Turkish + NintendoExt glyphs)
//-----------------------------------------------------------------------------

static uint32_t nextUtf8(const char** s) {
    const unsigned char* p = (const unsigned char*)*s;
    uint32_t v = *p++;
    int extra = v >= 0xf0 ? 3 : v >= 0xe0 ? 2 : v >= 0xc0 ? 1 : 0;
    if (extra) v &= (uint32_t)(0x3f >> extra);
    while (extra > 0 && (*p & 0xc0) == 0x80) {
        v = (v << 6) | (*p++ & 0x3fu);
        extra--;
    }
    *s = (const char*)p;
    return v;
}

static const Glyph* getGlyph(uint32_t cp, int size) {
    for (unsigned i = 0; i < g_glyph_count; i++) {
        if (g_glyphs[i].codepoint == cp && g_glyphs[i].size == size) return &g_glyphs[i];
    }
    if (g_glyph_count >= GLYPH_CACHE_CAP) return NULL;

    const stbtt_fontinfo* font = &g_text_font;
    if (!stbtt_FindGlyphIndex(font, (int)cp) && stbtt_FindGlyphIndex(&g_sym_font, (int)cp)) {
        font = &g_sym_font;
    }
    const float scale = stbtt_ScaleForPixelHeight(font, (float)size);
    Glyph* g = &g_glyphs[g_glyph_count++];
    int adv = 0, lsb = 0;
    g->codepoint = cp;
    g->size = size;
    g->pixels = stbtt_GetCodepointBitmap(font, scale, scale, (int)cp, &g->w, &g->h, &g->left, &g->top);
    stbtt_GetCodepointHMetrics(font, (int)cp, &adv, &lsb);
    g->advance = (float)adv * scale;
    return g;
}

static float measureText(const char* text, int size) {
    float w = 0;
    while (text && *text && *text != '\n') {
        const Glyph* g = getGlyph(nextUtf8(&text), size);
        if (g) w += g->advance;
    }
    return w;
}

static void drawText(float x, int y, int size, uint32_t col, const char* text) {
    while (text && *text && *text != '\n') {
        const Glyph* g = getGlyph(nextUtf8(&text), size);
        if (!g) continue;
        const int gx = (int)lroundf(x) + g->left;
        if (g->pixels) {
            for (int r = 0; r < g->h; r++) {
                const int py = y + g->top + r;
                if (py < g_clip.y || py >= g_clip.y + g_clip.h) continue;
                for (int c = 0; c < g->w; c++) {
                    const unsigned a = g->pixels[r * g->w + c];
                    if (a) plot(gx + c, py, col, a);
                }
            }
        }
        x += g->advance;
    }
}

static void drawTextCentered(int cx, int y, int size, uint32_t col, const char* text) {
    drawText((float)cx - measureText(text, size) * 0.5f, y, size, col, text);
}

static void drawTextEllipsis(float x, int y, int max_w, int size, uint32_t col, const char* text) {
    if (!text) return;
    char buf[260];
    size_t len = strlen(text);
    if (len > 255) len = 255;
    memcpy(buf, text, len);
    buf[len] = '\0';
    char* nl = strchr(buf, '\n');
    if (nl) {
        *nl = '\0';
        len = (size_t)(nl - buf);
    }
    while (len > 0 && measureText(buf, size) > (float)max_w) {
        do len--;
        while (len > 0 && (((unsigned char)buf[len]) & 0xc0u) == 0x80u);
        strcpy(buf + len, "...");
    }
    drawText(x, y, size, col, buf);
}

static int drawWrappedText(int x, int y, int max_w, int size, int line_h, uint32_t col,
                           const char* text, int skip_lines, int max_lines, bool centered) {
    if (!text) return 0;
    int cur_line = 0;
    int drawn = 0;
    char line[320] = "";

    const char* p = text;
    while (*p) {
        if (*p == '\n') {
            if (cur_line >= skip_lines && drawn < max_lines) {
                if (centered) drawTextCentered(x + max_w / 2, y + drawn * line_h, size, col, line);
                else drawText((float)x, y + drawn * line_h, size, col, line);
                drawn++;
            }
            cur_line++;
            line[0] = '\0';
            p++;
            continue;
        }
        const size_t wlen = strcspn(p, " \n");
        char word[256];
        const size_t cp = wlen < sizeof(word) - 1 ? wlen : sizeof(word) - 1;
        memcpy(word, p, cp);
        word[cp] = '\0';

        char trial[320];
        if (line[0]) snprintf(trial, sizeof(trial), "%s %.250s", line, word);
        else snprintf(trial, sizeof(trial), "%.255s", word);

        if (line[0] && measureText(trial, size) > (float)max_w) {
            if (cur_line >= skip_lines && drawn < max_lines) {
                if (centered) drawTextCentered(x + max_w / 2, y + drawn * line_h, size, col, line);
                else drawText((float)x, y + drawn * line_h, size, col, line);
                drawn++;
            }
            cur_line++;
            snprintf(line, sizeof(line), "%.255s", word);
        } else {
            snprintf(line, sizeof(line), "%.315s", trial);
        }
        p += wlen;
        if (*p == ' ') p++;
    }
    if (line[0]) {
        if (cur_line >= skip_lines && drawn < max_lines) {
            if (centered) drawTextCentered(x + max_w / 2, y + drawn * line_h, size, col, line);
            else drawText((float)x, y + drawn * line_h, size, col, line);
            drawn++;
        }
        cur_line++;
    }
    return cur_line;
}

static int drawPill(int x, int y, int h, int font_sz, uint32_t bg, uint32_t fg, const char* text) {
    const int tw = (int)ceilf(measureText(text, font_sz));
    const int w = tw + 16;
    fillRoundRect((Rect){x, y, w, h}, (float)h * 0.45f, bg, 255);
    drawText((float)x + 8.0f, y + h / 2 + font_sz * 3 / 10, font_sz, fg, text);
    return w;
}

//-----------------------------------------------------------------------------
// Init / Shutdown
//-----------------------------------------------------------------------------

bool uiInitialize(const void* text_font, const void* symbol_font) {
    const unsigned char* tf = (const unsigned char*)text_font;
    const unsigned char* sf = (const unsigned char*)symbol_font;
    if (!stbtt_InitFont(&g_text_font, tf, stbtt_GetFontOffsetForIndex(tf, 0))) return false;
    if (!stbtt_InitFont(&g_sym_font, sf, stbtt_GetFontOffsetForIndex(sf, 0))) return false;
    g_glyph_count = 0;
    return true;
}

void uiShutdown(void) {
    for (unsigned i = 0; i < g_glyph_count; i++) {
        if (g_glyphs[i].pixels) stbtt_FreeBitmap(g_glyphs[i].pixels, NULL);
    }
    g_glyph_count = 0;
}

//-----------------------------------------------------------------------------
// Status helpers
//-----------------------------------------------------------------------------

static void repoStatusVisual(const RepoItem* item, UiLang lang,
                             const char** out_label, uint32_t* out_bg, uint32_t* out_fg) {
    if (item->remote.checked && !item->remote.ok) {
        *out_label = tr(lang, Str_StatusError);
        *out_bg = T->red_bg;
        *out_fg = T->red;
    } else if (repoHasUpdate(item)) {
        *out_label = tr(lang, Str_StatusUpdateAvail);
        *out_bg = T->orange_bg;
        *out_fg = T->orange;
    } else if (item->inst.known && item->remote.checked && item->remote.ok) {
        *out_label = tr(lang, Str_StatusUpToDate);
        *out_bg = T->green_bg;
        *out_fg = T->green;
    } else if (item->inst.file_present || item->inst.known) {
        *out_label = tr(lang, Str_StatusInstalledLocal);
        *out_bg = T->cyan_bg;
        *out_fg = T->cyan;
    } else {
        *out_label = tr(lang, Str_StatusNotInstalled);
        *out_bg = T->slate_bg;
        *out_fg = T->muted;
    }
}

static uint32_t categoryAccent(RepoCategory c) {
    switch (c) {
    case Cat_Launcher: return T->blue;
    case Cat_Emulator: return T->green;
    case Cat_Kaihen:   return T->purple;
    case Cat_Tool:     return T->cyan;
    case Cat_Media:    return T->pink;
    }
    return T->muted;
}

static uint32_t categorySoftBg(RepoCategory c) {
    switch (c) {
    case Cat_Launcher: return T->cyan_bg;
    case Cat_Emulator: return T->green_bg;
    case Cat_Kaihen:   return T->purple_bg;
    case Cat_Tool:     return T->cyan_bg;
    case Cat_Media:    return T->accent_dark;
    }
    return T->slate_bg;
}

static const char* tabTitle(UiLang lang, int tab_idx) {
    static const StrId kTabStrs[UI_TAB_COUNT] = {
        Str_TabAll, Str_TabLauncher, Str_TabEmulator, Str_TabKaihen,
        Str_TabTools, Str_TabMedia, Str_TabBulkAdd, Str_TabSettings
    };
    if (tab_idx < 0 || tab_idx >= UI_TAB_COUNT) return "";
    return tr(lang, kTabStrs[tab_idx]);
}

static void drawScrollbar(int x, int y, int track_h, unsigned total, unsigned visible, unsigned scroll) {
    if (total <= visible) return;
    fillRoundRect((Rect){x, y, 6, track_h}, 3, T->track_bg, 255);
    int thumb_h = track_h * (int)visible / (int)total;
    if (thumb_h < 34) thumb_h = 34;
    int max_scroll = (int)(total - visible);
    int thumb_y = y + (track_h - thumb_h) * (int)scroll / (max_scroll > 0 ? max_scroll : 1);
    fillRoundRect((Rect){x, thumb_y, 6, thumb_h}, 3, T->accent, 255);
}

//-----------------------------------------------------------------------------
// Sidebar & Top Header
//-----------------------------------------------------------------------------

static void drawSidebar(const UiModel* m, bool safe_busy) {
    const StoreState* s = m->store;
    const UiLang lang = s->settings.lang;

    // Sidebar fill + right separator
    fillSolid((Rect){0, 0, SIDEBAR_W, FOOTER_Y}, T->sidebar, 255);
    fillSolid((Rect){SIDEBAR_W, 0, 2, FOOTER_Y}, T->sidebar_div, 255);

    // Brand block
    fillRoundRect((Rect){16, 14, 48, 52}, 10, T->brand_badge_bg, 255);
    drawAlphaMask(22, 18, LOGO_EMBLEM_W, LOGO_EMBLEM_H, kLogoEmblemAlpha, T->brand_emblem);
    drawText(72, 39, 23, T->sidebar_text, tr(lang, Str_AppTitle));
    drawPill(72, 46, 20, 12, T->brand_pill_bg, T->brand_pill_fg, "SW2 v0.3");

    if (safe_busy) return;

    // Divider line separating categories from utilities
    fillSolid((Rect){18, 468, SIDEBAR_W - 36, 1}, T->sidebar_div, 180);

    for (int i = 0; i < UI_TAB_COUNT; i++) {
        const Rect r = sidebarTabRect(i);
        const bool active = ((int)m->tab == i);
        const bool focused = active && m->focus_sidebar && (m->screen == Screen_Main);

        if (active) {
            fillRoundRect(r, 12, T->sidebar_active_bg, 255);
            if (focused) {
                strokeRoundRect(r, 12, 3.0f, T->sidebar_focus_ring);
            }
        } else {
            // Subtle hover-free indicator strip for category color on dark theme
            if (i >= 1 && i <= 5) {
                fillRoundRect((Rect){r.x + 8, r.y + 15, 4, 22}, 2,
                              categoryAccent((RepoCategory)(i - 1)), 210);
            }
        }

        const uint32_t fg = active ? T->sidebar_active_fg : T->sidebar_text;
        const int tx = (i >= 1 && i <= 5 && !active) ? r.x + 20 : r.x + 14;
        drawTextEllipsis((float)tx, r.y + 33, 128, 19, fg, tabTitle(lang, i));

        if (i < 6) {
            unsigned cnt = 0;
            for (unsigned k = 0; k < s->count; k++) {
                if (i == 0 || (int)s->items[k].cfg.category == i - 1) cnt++;
            }
            char cb[16];
            snprintf(cb, sizeof(cb), "%u", cnt);
            const int cw = (int)ceilf(measureText(cb, 14)) + 14;
            const uint32_t cbg = active ? T->accent_dark : T->sidebar_badge_bg;
            const uint32_t cfg = active ? T->sidebar_active_fg : T->sidebar_badge_fg;
            fillRoundRect((Rect){r.x + r.w - 10 - cw, r.y + 15, cw, 22}, 11, cbg, 255);
            drawTextCentered(r.x + r.w - 10 - cw / 2, r.y + 31, 14, cfg, cb);
        }
    }

    // Bottom catalog usage hint inside sidebar
    char cap[48];
    snprintf(cap, sizeof(cap), "%u / %u repos", s->count, MAX_REPOS);
    drawTextCentered(SIDEBAR_W / 2, 640, 14, T->sidebar_muted, cap);
}

static void drawTopHeader(const UiModel* m, bool safe_busy) {
    const StoreState* s = m->store;
    const UiLang lang = s->settings.lang;

    fillSolid((Rect){SIDEBAR_W + 2, 0, UI_WIDTH - (SIDEBAR_W + 2), HEADER_H}, T->header, 255);
    fillSolid((Rect){SIDEBAR_W + 2, HEADER_H, UI_WIDTH - (SIDEBAR_W + 2), 2}, T->border, 255);

    if (safe_busy) {
        drawText(248, 41, 26, T->text, tr(lang, Str_AppTitle));
        return;
    }

    // Active tab title + count
    char heading[96];
    if (m->screen == Screen_Detail) {
        snprintf(heading, sizeof(heading), "%.48s",
                 m->detail_repo_idx < s->count ? s->items[m->detail_repo_idx].cfg.name : "");
    } else if (m->tab <= Tab_Media) {
        snprintf(heading, sizeof(heading), "%s (%u)", tabTitle(lang, (int)m->tab), m->filtered_count);
    } else {
        snprintf(heading, sizeof(heading), "%s", tabTitle(lang, (int)m->tab));
    }
    drawTextEllipsis(248, 41, 232, 25, T->text, heading);

    // Center-right View Switcher (only on repo tabs in Screen_Main)
    if (m->screen == Screen_Main && m->tab <= Tab_Media) {
        fillRoundRect(kViewSwitchBox, 10, T->seg_bg, 255);
        strokeRoundRect(kViewSwitchBox, 10, 1.0f, T->border);
        const char* vlabels[3] = {
            tr(lang, Str_ViewGrid),
            tr(lang, Str_ViewList),
            tr(lang, Str_ViewCompact),
        };
        for (int i = 0; i < 3; i++) {
            const Rect vr = viewSwitchBtnRect(i);
            const bool act = ((int)s->settings.view_mode == i);
            if (act) fillRoundRect(vr, 8, T->seg_active_bg, 255);
            drawTextCentered(vr.x + vr.w / 2, vr.y + 22, 16,
                             act ? T->seg_active_fg : T->muted, vlabels[i]);
        }
    }

    // Far-right status pills (API quota, kaiHEN version, updates count)
    int rx = UI_WIDTH - 24;
    if (s->rate_limit > 0) {
        char api[40];
        snprintf(api, sizeof(api), "API %d/%d", s->rate_remaining, s->rate_limit);
        const int pw = (int)ceilf(measureText(api, 15)) + 16;
        if (rx - pw > 778) {
            rx -= pw;
            drawPill(rx, 18, 28, 15,
                     s->rate_remaining < 10 ? T->amber_bg : T->slate_bg,
                     s->rate_remaining < 10 ? T->amber : T->muted, api);
            rx -= 8;
        }
    }
    {
        char kv[64];
        snprintf(kv, sizeof(kv), "kaiHEN %.18s", s->kaihen_version[0] ? s->kaihen_version : "?");
        const int pw = (int)ceilf(measureText(kv, 15)) + 16;
        if (rx - pw > 778) {
            rx -= pw;
            drawPill(rx, 18, 28, 15, T->purple_bg, T->purple, kv);
            rx -= 8;
        }
    }
    unsigned upd = 0;
    for (unsigned i = 0; i < s->count; i++) {
        if (repoHasUpdate(&s->items[i])) upd++;
    }
    if (upd > 0) {
        char ub[40];
        snprintf(ub, sizeof(ub), lang == Lang_TR ? "%u Günc." : "%u Upd.", upd);
        const int pw = (int)ceilf(measureText(ub, 15)) + 16;
        if (rx - pw > 778) {
            rx -= pw;
            drawPill(rx, 18, 28, 15, T->orange_bg, T->orange, ub);
        }
    }
}

//-----------------------------------------------------------------------------
// Content views: Grid (default), List, Compact
//-----------------------------------------------------------------------------

static void drawGridView(const UiModel* m) {
    const StoreState* s = m->store;
    const UiLang lang = s->settings.lang;

    if (m->filtered_count == 0) {
        drawCardSurface((Rect){248, 78, 998, 156}, 14, false);
        drawWrappedText(280, 146, 930, 21, 30, T->muted, tr(lang, Str_LabelNoRepos), 0, 4, true);
        return;
    }

    for (unsigned slot = 0; slot < UI_GRID_VISIBLE && m->list_scroll + slot < m->filtered_count; slot++) {
        const unsigned fi = m->list_scroll + slot;
        const RepoItem* item = &s->items[m->filtered[fi]];
        const RepoConfig* c = &item->cfg;
        const Rect r = gridCardRect((int)slot);
        const bool sel = (!m->focus_sidebar && fi == m->list_sel);

        drawCardSurface(r, 14, sel);

        // Top category accent band inside clipped card top
        fillRoundRect((Rect){r.x + 12, r.y + 8, r.w - 24, 5}, 2.5f, categoryAccent(c->category), 255);

        // Category pill (top-left) + status pill (top-right)
        drawPill(r.x + 14, r.y + 20, 23, 13, categorySoftBg(c->category),
                 categoryAccent(c->category), categoryToStr(c->category));

        const char* st_lbl = "";
        uint32_t st_bg = T->slate_bg, st_fg = T->muted;
        repoStatusVisual(item, lang, &st_lbl, &st_bg, &st_fg);
        const int spw = (int)ceilf(measureText(st_lbl, 13)) + 16;
        drawPill(r.x + r.w - 14 - spw, r.y + 20, 23, 13, st_bg, st_fg, st_lbl);

        // App name + repo
        drawTextEllipsis((float)(r.x + 16), r.y + 72, r.w - 32, 22, T->text, c->name);
        drawTextEllipsis((float)(r.x + 16), r.y + 96, r.w - 32, 15, T->muted, c->repo);

        // Version + asset size row
        char ver[128] = "";
        if (item->remote.ok && item->inst.tag[0] && repoHasUpdate(item)) {
            snprintf(ver, sizeof(ver), "%.24s -> %.24s", item->inst.tag, item->remote.tag);
        } else if (item->remote.ok) {
            snprintf(ver, sizeof(ver), "%.32s", item->remote.tag);
        } else if (item->inst.tag[0]) {
            snprintf(ver, sizeof(ver), "%.32s", item->inst.tag);
        } else {
            snprintf(ver, sizeof(ver), "%.32s", c->asset_pattern);
        }
        drawTextEllipsis((float)(r.x + 16), r.y + 123, r.w - 110, 15,
                         repoHasUpdate(item) ? T->orange : T->text, ver);

        if (item->remote.ok && item->remote.asset_size > 0) {
            char sz[32];
            formatSize(item->remote.asset_size, sz, sizeof(sz));
            const float sw = measureText(sz, 14);
            drawText((float)(r.x + r.w - 16) - sw, r.y + 123, 14, T->muted, sz);
        }

        // Bottom micro badges row
        int bx = r.x + 14;
        if (c->include_prereleases) {
            bx += drawPill(bx, r.y + 135, 20, 11, T->purple_bg, T->purple,
                           tr(lang, Str_BadgePre)) + 6;
        }
        if (c->hot_reload_after) {
            bx += drawPill(bx, r.y + 135, 20, 11, T->cyan_bg, T->cyan,
                           tr(lang, Str_BadgeHotReload)) + 6;
        }
        if (c->exclude_count > 0 && s->settings.protect_patched_files) {
            bx += drawPill(bx, r.y + 135, 20, 11, T->cyan_bg, T->cyan,
                           tr(lang, Str_BadgeProtected)) + 6;
        }
        if (item->inst.has_backup && bx < r.x + r.w - 72) {
            drawPill(bx, r.y + 135, 20, 11, T->green_bg, T->green,
                     tr(lang, Str_BadgeBackup));
        }
    }

    drawScrollbar(1258, 78, 526, m->filtered_count, UI_GRID_VISIBLE, m->list_scroll);

    // Quick Preview bar below grid
    fillRoundRect(kGridQuickBar, 10, T->surface, 255);
    strokeRoundRect(kGridQuickBar, 10, 1.0f, T->border);
    if (m->list_sel < m->filtered_count) {
        const RepoItem* sel_item = &s->items[m->filtered[m->list_sel]];
        char qline[320];
        snprintf(qline, sizeof(qline), "%s  |  %s: %s  |  %s",
                 sel_item->cfg.name,
                 tr(lang, Str_LabelTarget), sel_item->cfg.target_path,
                 sel_item->remote.ok && sel_item->remote.changelog[0]
                     ? sel_item->remote.changelog
                     : (sel_item->remote.checked ? tr(lang, Str_LabelNoChangelog)
                                                 : tr(lang, Str_LabelNoCheckYet)));
        drawTextEllipsis((float)(kGridQuickBar.x + 16), kGridQuickBar.y + 24,
                         kGridQuickBar.w - 32, 16, T->muted, qline);
    }
}

static void drawSidePreview(const UiModel* m) {
    const StoreState* s = m->store;
    const UiLang lang = s->settings.lang;
    drawCardSurface(kSidePanel, 14, false);

    if (m->filtered_count == 0 || m->list_sel >= m->filtered_count) {
        drawWrappedText(kSidePanel.x + 22, kSidePanel.y + 60, kSidePanel.w - 44, 19, 28,
                        T->muted, tr(lang, Str_LabelNoRepos), 0, 6, false);
        return;
    }

    const RepoItem* item = &s->items[m->filtered[m->list_sel]];
    const RepoConfig* c = &item->cfg;
    const int x = kSidePanel.x + 20;
    const int w = kSidePanel.w - 40;
    int y = kSidePanel.y + 38;

    drawTextEllipsis((float)x, y, w, 25, T->text, c->name);
    y += 24;
    drawTextEllipsis((float)x, y, w, 17, T->accent, c->repo);
    y += 14;

    int bx = x;
    bx += drawPill(bx, y, 23, 13, categorySoftBg(c->category), categoryAccent(c->category),
                   categoryToStr(c->category)) + 6;
    if (c->include_prereleases) {
        bx += drawPill(bx, y, 23, 13, T->purple_bg, T->purple, tr(lang, Str_BadgePre)) + 6;
    }
    if (c->exclude_count > 0 && s->settings.protect_patched_files) {
        bx += drawPill(bx, y, 23, 13, T->cyan_bg, T->cyan, tr(lang, Str_BadgeProtected)) + 6;
    }
    if (item->inst.has_backup && bx < x + w - 68) {
        drawPill(bx, y, 23, 13, T->green_bg, T->green, tr(lang, Str_BadgeBackup));
    }
    y += 40;
    fillSolid((Rect){x, y, w, 1}, T->border, 255);
    y += 26;

    char line[256];
    const char* inst_ver = item->inst.tag[0]
        ? item->inst.tag : (item->inst.file_present ? tr(lang, Str_StatusInstalledLocal)
                                                    : tr(lang, Str_LabelNone));
    snprintf(line, sizeof(line), "%s: %.60s", tr(lang, Str_LabelInstalled), inst_ver);
    drawTextEllipsis((float)x, y, w, 18, T->text, line);
    y += 26;

    const char* rem_ver = item->remote.checked
        ? (item->remote.ok ? item->remote.tag : item->remote.error)
        : tr(lang, Str_StatusUnchecked);
    snprintf(line, sizeof(line), "%s: %.120s%s", tr(lang, Str_LabelLatest), rem_ver,
             item->remote.from_cache ? " (cache)" : "");
    drawTextEllipsis((float)x, y, w, 18,
                     item->remote.ok ? (repoHasUpdate(item) ? T->orange : T->green) : T->muted,
                     line);
    y += 26;

    if (item->remote.ok && item->remote.asset_size > 0) {
        char sz[32];
        formatSize(item->remote.asset_size, sz, sizeof(sz));
        snprintf(line, sizeof(line), "%s: %.96s (%s)", tr(lang, Str_LabelAsset),
                 item->remote.asset_name, sz);
    } else {
        snprintf(line, sizeof(line), "%s: %.96s", tr(lang, Str_LabelAsset), c->asset_pattern);
    }
    drawTextEllipsis((float)x, y, w, 17, T->muted, line);
    y += 24;

    snprintf(line, sizeof(line), "%s: %.160s", tr(lang, Str_LabelTarget), c->target_path);
    drawTextEllipsis((float)x, y, w, 17, T->muted, line);
    y += 24;

    if (c->exclude_count > 0) {
        snprintf(line, sizeof(line), "%s: %.96s%s", tr(lang, Str_LabelProtected),
                 c->exclude_patterns[0], c->exclude_count > 1 ? ", ..." : "");
        drawTextEllipsis((float)x, y, w, 16, T->cyan, line);
        y += 22;
    }

    y += 6;
    fillSolid((Rect){x, y, w, 1}, T->border, 255);
    y += 24;

    const char* notes = (item->remote.ok && item->remote.changelog[0])
        ? item->remote.changelog
        : (item->remote.checked ? tr(lang, Str_LabelNoChangelog) : tr(lang, Str_LabelNoCheckYet));
    g_clip = (Rect){x, y - 18, w, (kSidePanel.y + kSidePanel.h - 14) - (y - 18)};
    drawWrappedText(x, y, w, 17, 23, T->muted, notes, 0, 11, false);
    g_clip = (Rect){0, 0, UI_WIDTH, UI_HEIGHT};
}

static void drawListView(const UiModel* m) {
    const StoreState* s = m->store;
    const UiLang lang = s->settings.lang;

    if (m->filtered_count == 0) {
        drawCardSurface((Rect){248, 78, 608, 140}, 12, false);
        drawWrappedText(272, 138, 560, 20, 28, T->muted, tr(lang, Str_LabelNoRepos), 0, 4, true);
    }

    for (unsigned i = 0; i < UI_LIST_ROWS && m->list_scroll + i < m->filtered_count; i++) {
        const unsigned fi = m->list_scroll + i;
        const RepoItem* item = &s->items[m->filtered[fi]];
        const RepoConfig* c = &item->cfg;
        const Rect r = listRowRect((int)i);
        const bool sel = (!m->focus_sidebar && fi == m->list_sel);

        drawCardSurface(r, 12, sel);
        fillRoundRect((Rect){r.x + 8, r.y + 12, 5, r.h - 24}, 2.5f, categoryAccent(c->category), 255);

        drawTextEllipsis((float)(r.x + 24), r.y + 34, 290, 23, T->text, c->name);
        float bx = (float)(r.x + 24) + measureText(c->name, 23) + 10.0f;
        if (bx < (float)(r.x + 350) && c->include_prereleases) {
            bx += (float)drawPill((int)bx, r.y + 14, 20, 12, T->purple_bg, T->purple,
                                  tr(lang, Str_BadgePre)) + 6.0f;
        }
        if (bx < (float)(r.x + 390) && c->hot_reload_after) {
            drawPill((int)bx, r.y + 14, 20, 12, T->cyan_bg, T->cyan,
                     tr(lang, Str_BadgeHotReload));
        }

        char sub[220];
        if (item->remote.ok && item->remote.asset_size > 0) {
            char sz[32];
            formatSize(item->remote.asset_size, sz, sizeof(sz));
            snprintf(sub, sizeof(sub), "%.100s  •  %s", c->repo, sz);
        } else {
            snprintf(sub, sizeof(sub), "%.100s  •  %.80s", c->repo, c->asset_pattern);
        }
        drawTextEllipsis((float)(r.x + 24), r.y + 64, 370, 17, T->muted, sub);

        const char* st_lbl = "";
        uint32_t st_bg = T->slate_bg, st_fg = T->muted;
        repoStatusVisual(item, lang, &st_lbl, &st_bg, &st_fg);
        const int pw = (int)ceilf(measureText(st_lbl, 14)) + 16;
        drawPill(r.x + r.w - 16 - pw, r.y + 12, 24, 14, st_bg, st_fg, st_lbl);

        char ver[128] = "";
        if (item->remote.ok && item->inst.tag[0] && repoHasUpdate(item)) {
            snprintf(ver, sizeof(ver), "%.24s -> %.24s", item->inst.tag, item->remote.tag);
        } else if (item->remote.ok) {
            snprintf(ver, sizeof(ver), "%.32s", item->remote.tag);
        } else if (item->inst.tag[0]) {
            snprintf(ver, sizeof(ver), "%.32s", item->inst.tag);
        }
        if (ver[0]) {
            const float vw = measureText(ver, 16);
            const float vx = (float)(r.x + r.w - 18) - (vw > 190.0f ? 190.0f : vw);
            drawTextEllipsis(vx, r.y + 64, 190, 16, repoHasUpdate(item) ? T->orange : T->muted, ver);
        }
    }

    drawScrollbar(866, 78, (UI_LIST_ROWS - 1) * 94 + 84, m->filtered_count, UI_LIST_ROWS, m->list_scroll);
    drawSidePreview(m);
}

static void drawCompactView(const UiModel* m) {
    const StoreState* s = m->store;
    const UiLang lang = s->settings.lang;

    // Header row
    fillRoundRect(kCompactHeader, 8, T->slate_bg, 255);
    drawText(kCompactHeader.x + 20, kCompactHeader.y + 23, 15, T->muted, "Uygulama");
    drawText(kCompactHeader.x + 336, kCompactHeader.y + 23, 15, T->muted, "Repo");
    drawText(kCompactHeader.x + 628, kCompactHeader.y + 23, 15, T->muted, "Kategori");
    drawText(kCompactHeader.x + 754, kCompactHeader.y + 23, 15, T->muted, "Sürüm");
    drawText(kCompactHeader.x + 876, kCompactHeader.y + 23, 15, T->muted, "Durum");

    if (m->filtered_count == 0) {
        drawCardSurface((Rect){248, 124, 998, 120}, 12, false);
        drawWrappedText(280, 180, 930, 20, 28, T->muted, tr(lang, Str_LabelNoRepos), 0, 3, true);
        return;
    }

    for (unsigned i = 0; i < UI_COMPACT_ROWS && m->list_scroll + i < m->filtered_count; i++) {
        const unsigned fi = m->list_scroll + i;
        const RepoItem* item = &s->items[m->filtered[fi]];
        const RepoConfig* c = &item->cfg;
        const Rect r = compactRowRect((int)i);
        const bool sel = (!m->focus_sidebar && fi == m->list_sel);

        fillRoundRect(r, 9, sel ? T->surface_sel : T->surface, 255);
        strokeRoundRect(r, 9, sel ? 3.0f : 1.0f, sel ? T->accent : T->border);
        fillRoundRect((Rect){r.x + 6, r.y + 8, 4, r.h - 16}, 2, categoryAccent(c->category), 255);

        drawTextEllipsis((float)(r.x + 20), r.y + 27, 300, 17, T->text, c->name);
        drawTextEllipsis((float)(r.x + 336), r.y + 27, 276, 15, T->muted, c->repo);
        drawPill(r.x + 626, r.y + 10, 22, 12, categorySoftBg(c->category),
                 categoryAccent(c->category), categoryToStr(c->category));

        const char* ver = item->remote.ok ? item->remote.tag
                        : (item->inst.tag[0] ? item->inst.tag : "-");
        drawTextEllipsis((float)(r.x + 754), r.y + 27, 112, 15,
                         repoHasUpdate(item) ? T->orange : T->text, ver);

        const char* st_lbl = "";
        uint32_t st_bg = T->slate_bg, st_fg = T->muted;
        repoStatusVisual(item, lang, &st_lbl, &st_bg, &st_fg);
        drawPill(r.x + 872, r.y + 9, 24, 13, st_bg, st_fg, st_lbl);
    }

    drawScrollbar(1258, 120, (UI_COMPACT_ROWS - 1) * 48 + 42,
                  m->filtered_count, UI_COMPACT_ROWS, m->list_scroll);
}

//-----------------------------------------------------------------------------
// Bulk Add & Settings screens
//-----------------------------------------------------------------------------

static void drawBulkAdd(const UiModel* m) {
    const StoreState* s = m->store;
    const UiLang lang = s->settings.lang;

    // Top summary card
    drawCardSurface(kBulkBanner, 14, false);
    fillRoundRect((Rect){kBulkBanner.x + 14, kBulkBanner.y + 16, 6, kBulkBanner.h - 32}, 3, T->accent, 255);
    drawText(kBulkBanner.x + 34, kBulkBanner.y + 38, 24, T->text, tr(lang, Str_BulkBannerTitle));
    drawTextEllipsis((float)(kBulkBanner.x + 34), kBulkBanner.y + 64, 700, 17, T->muted,
                     tr(lang, Str_BulkBannerSub));
    char src[420];
    snprintf(src, sizeof(src), "URL: %.300s",
             s->settings.catalog_url[0] ? s->settings.catalog_url : DEFAULT_CATALOG_URL);
    drawTextEllipsis((float)(kBulkBanner.x + 34), kBulkBanner.y + 90, 940, 15, T->cyan, src);

    char cnt_badge[48];
    snprintf(cnt_badge, sizeof(cnt_badge), "%u / %u", s->count, MAX_REPOS);
    const int cbw = (int)ceilf(measureText(cnt_badge, 16)) + 20;
    drawPill(kBulkBanner.x + kBulkBanner.w - 22 - cbw, kBulkBanner.y + 18, 28, 16,
             T->accent_dark, T->accent, cnt_badge);

    const char* titles[UI_BULK_COUNT] = {
        tr(lang, Str_BulkSyncTitle),
        tr(lang, Str_BulkMultiTitle),
        tr(lang, Str_BulkUrlTitle),
        tr(lang, Str_BulkSdTitle),
        tr(lang, Str_BulkCatalogUrlTitle),
    };
    const char* subs[UI_BULK_COUNT] = {
        tr(lang, Str_BulkSyncSub),
        tr(lang, Str_BulkMultiSub),
        tr(lang, Str_BulkUrlSub),
        tr(lang, Str_BulkSdSub),
        tr(lang, Str_BulkCatalogUrlSub),
    };

    char badges[UI_BULK_COUNT][48];
    snprintf(badges[0], sizeof(badges[0]), "0 API");
    snprintf(badges[1], sizeof(badges[1]), "swkbd");
    snprintf(badges[2], sizeof(badges[2]), "JSON URL");
    snprintf(badges[3], sizeof(badges[3]), lang == Lang_TR ? "%u kayıt" : "%u entries", m->sd_bulk_count);
    snprintf(badges[4], sizeof(badges[4]), "URL");

    for (int i = 0; i < UI_BULK_COUNT; i++) {
        const Rect r = bulkRowRect(i);
        const bool sel = (!m->focus_sidebar && (int)m->bulk_sel == i);
        drawCardSurface(r, 12, sel);
        fillRoundRect((Rect){r.x + 12, r.y + 16, 5, r.h - 32}, 2.5f,
                      i == 0 ? T->accent : (i == 3 ? T->green : T->orange), 255);
        drawTextEllipsis((float)(r.x + 30), r.y + 34, 780, 22, T->text, titles[i]);
        drawTextEllipsis((float)(r.x + 30), r.y + 59, 780, 16, T->muted, subs[i]);

        const int bw = (int)ceilf(measureText(badges[i], 15)) + 20;
        const uint32_t bbg = (i == 0) ? T->green_bg : ((i == 3 && m->sd_bulk_count > 0) ? T->cyan_bg : T->slate_bg);
        const uint32_t bfg = (i == 0) ? T->green : ((i == 3 && m->sd_bulk_count > 0) ? T->cyan : T->muted);
        drawPill(r.x + r.w - 20 - bw, r.y + 25, 28, 15, bbg, bfg, badges[i]);
    }
}

static void drawSettings(const UiModel* m) {
    const StoreState* s = m->store;
    const UiLang lang = s->settings.lang;

    const char* titles[UI_SETTINGS_COUNT] = {
        tr(lang, Str_SetTheme),
        tr(lang, Str_SetViewMode),
        tr(lang, Str_SetLang),
        tr(lang, Str_SetProtect),
        tr(lang, Str_SetToken),
        tr(lang, Str_SetHotReload),
        tr(lang, Str_SetResetDefaults),
        tr(lang, Str_SetClearCache),
    };

    const char* vmode = s->settings.view_mode == View_List ? tr(lang, Str_ViewList)
                      : (s->settings.view_mode == View_Compact ? tr(lang, Str_ViewCompact)
                                                               : tr(lang, Str_ViewGrid));

    char vals[UI_SETTINGS_COUNT][96];
    snprintf(vals[0], sizeof(vals[0]), "%s",
             s->settings.theme == Theme_NintendoDark ? tr(lang, Str_SetThemeDark)
                                                     : tr(lang, Str_SetThemeLight));
    snprintf(vals[1], sizeof(vals[1]), "%s", vmode);
    snprintf(vals[2], sizeof(vals[2]), "%s", tr(lang, Str_SetLangVal));
    snprintf(vals[3], sizeof(vals[3]), "%s",
             s->settings.protect_patched_files ? tr(lang, Str_SetOn) : tr(lang, Str_SetOff));
    snprintf(vals[4], sizeof(vals[4]), "%s",
             s->settings.github_token[0] ? tr(lang, Str_SetTokenSet) : tr(lang, Str_SetTokenEmpty));
    snprintf(vals[5], sizeof(vals[5]), "%s (%.24s)",
             m->kaihen_reload_ready ? "IPC OK" : "No HEN IPC",
             s->kaihen_version);
    snprintf(vals[6], sizeof(vals[6]), "%u / %u", s->count, MAX_REPOS);
    snprintf(vals[7], sizeof(vals[7]), "/config/bravestore/cache");

    for (int i = 0; i < UI_SETTINGS_COUNT; i++) {
        const Rect r = settingsRowRect(i);
        const bool sel = (!m->focus_sidebar && (int)m->settings_sel == i);
        drawCardSurface(r, 12, sel);
        drawTextEllipsis((float)(r.x + 22), r.y + 39, 640, 21, T->text, titles[i]);
        uint32_t vcol = T->muted;
        if (i == 0 || i == 1) vcol = T->accent;
        if (i == 3) vcol = s->settings.protect_patched_files ? T->green : T->amber;
        if (i == 5) vcol = m->kaihen_reload_ready ? T->cyan : T->dim;
        const float vw = measureText(vals[i], 18);
        drawText((float)(r.x + r.w - 22) - vw, r.y + 38, 18, vcol, vals[i]);
    }
}

//-----------------------------------------------------------------------------
// Detail screen & Modals
//-----------------------------------------------------------------------------

static void drawDetail(const UiModel* m) {
    const StoreState* s = m->store;
    const UiLang lang = s->settings.lang;
    if (m->detail_repo_idx >= s->count) return;
    const RepoItem* item = &s->items[m->detail_repo_idx];
    const RepoConfig* c = &item->cfg;

    const Rect top = {248, 78, 1008, 168};
    drawCardSurface(top, 14, false);
    fillRoundRect((Rect){top.x + 16, top.y + 16, 6, top.h - 32}, 3, categoryAccent(c->category), 255);

    drawTextEllipsis(284, 120, 620, 30, T->text, c->name);
    drawTextEllipsis(284, 148, 620, 19, T->accent, c->repo);

    const char* st_lbl = "";
    uint32_t st_bg = T->slate_bg, st_fg = T->muted;
    repoStatusVisual(item, lang, &st_lbl, &st_bg, &st_fg);
    const int pw = (int)ceilf(measureText(st_lbl, 16)) + 20;
    drawPill(top.x + top.w - 22 - pw, top.y + 18, 30, 16, st_bg, st_fg, st_lbl);

    char info1[280], info2[280], info3[200];
    char sz[32] = "-";
    if (item->remote.ok && item->remote.asset_size > 0)
        formatSize(item->remote.asset_size, sz, sizeof(sz));

    snprintf(info1, sizeof(info1), "%s: %.36s   |   %s: %.36s%s   |   %s: %.64s (%s)",
             tr(lang, Str_LabelInstalled), item->inst.tag[0] ? item->inst.tag : tr(lang, Str_LabelNone),
             tr(lang, Str_LabelLatest), item->remote.ok ? item->remote.tag : tr(lang, Str_LabelUnknown),
             item->remote.prerelease ? " [PRE]" : "",
             tr(lang, Str_LabelAsset),
             item->remote.ok ? item->remote.asset_name : c->asset_pattern, sz);
    drawTextEllipsis(284, 186, 944, 18, T->text, info1);

    snprintf(info2, sizeof(info2), "%s: %.120s   |   Mode: %s%s%s",
             tr(lang, Str_LabelTarget), c->target_path, modeToStr(c->install_mode),
             item->remote.asset_sha256[0] ? "   |   SHA-256: API" : "",
             item->remote.checksum_url[0] ? " + SHA256SUMS" : "");
    drawTextEllipsis(284, 218, 640, 17, T->muted, info2);

    if (c->exclude_count > 0) {
        snprintf(info3, sizeof(info3), "%s: %.80s%s", tr(lang, Str_LabelProtected),
                 c->exclude_patterns[0], c->exclude_count > 1 ? ", ..." : "");
        drawTextEllipsis(930, 218, 300, 16,
                         s->settings.protect_patched_files ? T->cyan : T->amber, info3);
    }

    const Rect notes_box = {248, 260, 1008, 304};
    drawCardSurface(notes_box, 14, false);
    drawText(272, 290, 19, T->accent, tr(lang, Str_LabelChangelog));
    fillSolid((Rect){268, 300, 968, 1}, T->border, 255);

    const char* body = (item->remote.ok && item->remote.changelog[0])
        ? item->remote.changelog
        : (item->remote.error[0] ? item->remote.error : tr(lang, Str_LabelNoChangelog));
    g_clip = (Rect){268, 310, 968, 242};
    drawWrappedText(272, 330, 956, 18, 24, T->text, body, m->changelog_scroll, 10, false);
    g_clip = (Rect){0, 0, UI_WIDTH, UI_HEIGHT};

    const char* primary_lbl = repoHasUpdate(item)
        ? tr(lang, Str_BtnUpdate)
        : (item->inst.known || item->inst.file_present ? tr(lang, Str_BtnReinstall)
                                                       : tr(lang, Str_BtnInstall));
    const char* btns[UI_DETAIL_BTN_COUNT] = {
        primary_lbl,
        tr(lang, Str_BtnRollback),
        c->include_prereleases ? tr(lang, Str_BtnPreOn) : tr(lang, Str_BtnPreOff),
        tr(lang, Str_BtnRemoveRepo),
    };
    for (int i = 0; i < UI_DETAIL_BTN_COUNT; i++) {
        const Rect r = detailBtnRect(i);
        const bool sel = ((int)m->detail_btn_sel == i);
        const bool disabled = (i == 1 && !item->inst.has_backup);
        uint32_t bg = sel ? T->surface_sel : T->surface;
        uint32_t bd = sel ? T->accent : T->border;
        uint32_t fg = disabled ? T->dim : T->text;
        if (i == 0 && !disabled) {
            bg = sel ? T->accent : T->accent_dark;
            fg = sel ? T->accent_fg : T->accent;
        } else if (i == 3 && sel) {
            bg = T->red_bg;
            bd = T->red;
            fg = T->red;
        }
        fillRoundRect(r, 12, bg, 255);
        strokeRoundRect(r, 12, sel ? 3.5f : 1.5f, bd);
        drawTextCentered(r.x + r.w / 2, r.y + 37, 20, fg, btns[i]);
    }
}

static void drawModalDimmer(void) {
    fillSolid((Rect){0, 0, UI_WIDTH, UI_HEIGHT}, T->dimmer, 175);
}

static void drawBusyModal(const UiModel* m) {
    drawModalDimmer();
    fillRoundRect(kModalRect, 16, T->panel, 255);
    strokeRoundRect(kModalRect, 16, 2.5f, T->accent);

    drawTextCentered(UI_WIDTH / 2, kModalRect.y + 66, 30, T->text, m->busy_title);
    drawWrappedText(kModalRect.x + 56, kModalRect.y + 124, kModalRect.w - 112, 21, 31,
                    T->muted, m->busy_text, 0, 5, true);

    const Rect track = {kModalRect.x + 68, kModalRect.y + 272, kModalRect.w - 136, 18};
    fillRoundRect(track, 9, T->track_bg, 255);
    Rect fill = track;
    if (m->busy_fraction >= 0.0f) {
        const float f = m->busy_fraction > 1.0f ? 1.0f : m->busy_fraction;
        fill.w = (int)((float)track.w * f);
        if (fill.w >= 14) fillRoundRect(fill, 9, T->accent, 255);
        char pct[16];
        snprintf(pct, sizeof(pct), "%d%%", (int)lroundf(f * 100.0f));
        drawTextCentered(UI_WIDTH / 2, track.y + 48, 22, T->text, pct);
    } else {
        fill.w = track.w / 4;
        fill.x += (int)((sin(m->seconds * 2.6) + 1.0) * 0.5 * (double)(track.w - fill.w));
        fillRoundRect(fill, 9, T->accent, 255);
    }
}

static void drawConfirmModal(const UiModel* m) {
    drawModalDimmer();
    fillRoundRect(kModalRect, 16, T->panel, 255);
    strokeRoundRect(kModalRect, 16, 2.5f, T->accent);

    drawTextCentered(UI_WIDTH / 2, kModalRect.y + 62, 30, T->text, m->confirm_title);
    drawWrappedText(kModalRect.x + 56, kModalRect.y + 114, kModalRect.w - 112, 20, 29,
                    T->muted, m->confirm_text, 0, 6, true);

    const char* labels[2] = {m->confirm_btn0, m->confirm_btn1};
    for (int i = 0; i < 2; i++) {
        const Rect r = confirmBtnRect(i);
        const bool sel = ((int)m->confirm_sel == i);
        fillRoundRect(r, 12, sel ? (i == 0 ? T->accent : T->surface_sel) : T->surface, 255);
        strokeRoundRect(r, 12, sel ? 3.0f : 1.5f, sel ? T->accent : T->border);
        drawTextCentered(r.x + r.w / 2, r.y + 39, 22,
                         (sel && i == 0) ? T->accent_fg : T->text, labels[i]);
    }
}

static void drawResultModal(const UiModel* m) {
    drawModalDimmer();
    fillRoundRect(kModalRect, 16, T->panel, 255);
    strokeRoundRect(kModalRect, 16, 2.5f, m->result_good ? T->green : T->red);

    drawTextCentered(UI_WIDTH / 2, kModalRect.y + 62, 30,
                     m->result_good ? T->green : T->red, m->result_title);
    drawWrappedText(kModalRect.x + 56, kModalRect.y + 112, kModalRect.w - 112, 20, 29,
                    T->text, m->result_text, 0, 6, true);

    fillRoundRect(kResultBtn, 12, T->accent, 255);
    drawTextCentered(kResultBtn.x + kResultBtn.w / 2, kResultBtn.y + 39, 23,
                     T->accent_fg, m->result_btn);
}

static void drawFooter(const UiModel* m) {
    const UiLang lang = m->store->settings.lang;
    fillSolid((Rect){0, FOOTER_Y - 2, UI_WIDTH, 2}, T->border, 255);
    fillSolid((Rect){0, FOOTER_Y, UI_WIDTH, UI_HEIGHT - FOOTER_Y}, T->footer, 255);

    const char* hint = "";
    switch (m->screen) {
    case Screen_Main:
        if (m->tab == Tab_Settings) hint = tr(lang, Str_HintSettings);
        else if (m->tab == Tab_BulkAdd) hint = tr(lang, Str_HintBulk);
        else hint = tr(lang, Str_HintMain);
        break;
    case Screen_Detail:  hint = tr(lang, Str_HintDetail); break;
    case Screen_Busy:
        hint = m->busy_locked ? tr(lang, Str_HintBusyLocked) : tr(lang, Str_HintBusyCanCancel);
        break;
    case Screen_Confirm: hint = tr(lang, Str_HintConfirm); break;
    case Screen_Result:  hint = tr(lang, Str_HintResult); break;
    }
    const float hw = measureText(hint, 19);
    drawText((float)(UI_WIDTH - 28) - hw, 699, 19, T->text, hint);
}

//-----------------------------------------------------------------------------
// Main draw & touch hit-test
//-----------------------------------------------------------------------------

void uiDraw(uint32_t* pixels, size_t stride, const UiModel* m) {
    T = (m->store->settings.theme == Theme_NintendoDark)
        ? &kThemeNintendoDark : &kThemeNintendoLight;
    g_px = pixels;
    g_stride = stride;
    g_clip = (Rect){0, 0, UI_WIDTH, UI_HEIGHT};

    // Fast background clear
    for (size_t y = 0; y < UI_HEIGHT; y++) {
        uint32_t* row = &pixels[y * stride];
        for (size_t x = 0; x < UI_WIDTH; x++) row[x] = T->bg;
    }

    if (m->screen == Screen_Busy) {
        // Avoid reading g_store.items while worker thread mutates remote/installed fields
        drawSidebar(m, true);
        drawTopHeader(m, true);
        drawBusyModal(m);
        drawFooter(m);
        return;
    }

    drawSidebar(m, false);
    drawTopHeader(m, false);

    if (m->screen == Screen_Detail) {
        drawDetail(m);
    } else if (m->tab == Tab_BulkAdd) {
        drawBulkAdd(m);
    } else if (m->tab == Tab_Settings) {
        drawSettings(m);
    } else {
        switch (m->store->settings.view_mode) {
        case View_List:    drawListView(m); break;
        case View_Compact: drawCompactView(m); break;
        case View_Grid:    drawGridView(m); break;
        }
    }

    if (m->screen == Screen_Confirm) drawConfirmModal(m);
    else if (m->screen == Screen_Result) drawResultModal(m);

    drawFooter(m);
}

UiHit uiHitTest(const UiModel* m, int x, int y) {
    if (m->screen == Screen_Result) {
        if (rectContains(kResultBtn, x, y)) return (UiHit){Hit_ResultBtn, 0};
        return (UiHit){Hit_None, -1};
    }
    if (m->screen == Screen_Confirm) {
        for (int i = 0; i < 2; i++) {
            if (rectContains(confirmBtnRect(i), x, y)) return (UiHit){Hit_ConfirmBtn, i};
        }
        return (UiHit){Hit_None, -1};
    }
    if (m->screen == Screen_Busy) return (UiHit){Hit_None, -1};

    if (m->screen == Screen_Detail) {
        for (int i = 0; i < UI_DETAIL_BTN_COUNT; i++) {
            if (rectContains(detailBtnRect(i), x, y)) return (UiHit){Hit_DetailBtn, i};
        }
        return (UiHit){Hit_None, -1};
    }

    // Screen_Main sidebar tabs
    for (int i = 0; i < UI_TAB_COUNT; i++) {
        if (rectContains(sidebarTabRect(i), x, y)) return (UiHit){Hit_Tab, i};
    }

    if (m->tab == Tab_BulkAdd) {
        for (int i = 0; i < UI_BULK_COUNT; i++) {
            if (rectContains(bulkRowRect(i), x, y)) return (UiHit){Hit_BulkRow, i};
        }
        return (UiHit){Hit_None, -1};
    }

    if (m->tab == Tab_Settings) {
        for (int i = 0; i < UI_SETTINGS_COUNT; i++) {
            if (rectContains(settingsRowRect(i), x, y)) return (UiHit){Hit_SettingsRow, i};
        }
        return (UiHit){Hit_None, -1};
    }

    // View mode switcher pills
    for (int i = 0; i < 3; i++) {
        if (rectContains(viewSwitchBtnRect(i), x, y)) return (UiHit){Hit_ViewMode, i};
    }

    // Content cards/rows per view mode
    switch (m->store->settings.view_mode) {
    case View_Grid:
        for (unsigned slot = 0; slot < UI_GRID_VISIBLE && m->list_scroll + slot < m->filtered_count; slot++) {
            if (rectContains(gridCardRect((int)slot), x, y))
                return (UiHit){Hit_ListRow, (int)(m->list_scroll + slot)};
        }
        break;
    case View_List:
        for (unsigned i = 0; i < UI_LIST_ROWS && m->list_scroll + i < m->filtered_count; i++) {
            if (rectContains(listRowRect((int)i), x, y))
                return (UiHit){Hit_ListRow, (int)(m->list_scroll + i)};
        }
        break;
    case View_Compact:
        for (unsigned i = 0; i < UI_COMPACT_ROWS && m->list_scroll + i < m->filtered_count; i++) {
            if (rectContains(compactRowRect((int)i), x, y))
                return (UiHit){Hit_ListRow, (int)(m->list_scroll + i)};
        }
        break;
    }

    return (UiHit){Hit_None, -1};
}
