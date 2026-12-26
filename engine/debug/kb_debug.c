/* Kirabako — violation log, frame validator, engine log. */
#include "kirabako/kb_debug.h"
#include "kirabako/kb_palette.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static kb_violation_log g_vlog = { .last_source = -1 };

static const char *const g_src_names[KB_VSRC_COUNT] = {
    "pset", "line", "rect", "circ", "tri", "cls", "blit", "text", "surface",
    "palette", "draw_pal", "fillp", "framebuffer", "external",
};

void kb_violation_report(kb_vsource src, unsigned v) {
    if ((int)src < 0 || src >= KB_VSRC_COUNT) src = KB_VSRC_EXTERNAL;
    g_vlog.count[src]++;
    g_vlog.total++;
    g_vlog.last_value = v;
    g_vlog.last_source = (int)src;
}

const kb_violation_log *kb_violations(void) { return &g_vlog; }
void kb_violations_clear(void) { memset(&g_vlog, 0, sizeof g_vlog); g_vlog.last_source = -1; }
const char *kb_vsource_name(int s) { return (s >= 0 && s < KB_VSRC_COUNT) ? g_src_names[s] : "none"; }

/* ------------------------------------------------------------ unique colours */
#define SET_CAP 2048   /* power of two, > 1024 tracked colours */
int kb_count_unique_rgb(const uint32_t *px, size_t n, uint32_t *out_colors, uint32_t *out_counts, int max_out) {
    static uint32_t keys[SET_CAP];
    static uint32_t cnts[SET_CAP];
    static uint8_t  used[SET_CAP];
    memset(used, 0, sizeof used);
    int unique = 0, stored = 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t c = px[i] & 0xFFFFFFu;
        uint32_t h = (c * 2654435761u) & (SET_CAP - 1);
        for (;;) {
            if (!used[h]) {
                if (unique >= 1024) goto next;   /* saturate */
                used[h] = 1; keys[h] = c; cnts[h] = 1; unique++;
                if (out_colors && stored < max_out) out_colors[stored++] = c;
                break;
            }
            if (keys[h] == c) { cnts[h]++; break; }
            h = (h + 1) & (SET_CAP - 1);
        }
    next:;
    }
    if (out_counts && out_colors) {
        for (int k = 0; k < stored; k++) {
            uint32_t c = out_colors[k], h = (c * 2654435761u) & (SET_CAP - 1);
            while (keys[h] != c || !used[h]) h = (h + 1) & (SET_CAP - 1);
            out_counts[k] = cnts[h];
        }
    }
    return unique;
}

bool kb_validate_frame(const kb_surface *fb, const uint32_t *resolved, kb_frame_report *r) {
    if (!fb || !r) return false;
    memset(r, 0, sizeof *r);
    for (int y = 0; y < fb->h; y++) {
        const uint8_t *row = fb->pixels + (size_t)y * (size_t)fb->pitch;
        for (int x = 0; x < fb->w; x++) {
            uint8_t v = row[x];
            if (v < KB_PALETTE_SIZE) r->index_histogram[v]++;
            else if (v == KB_TRANSPARENT) r->transparent_pixels++;
            else r->invalid_indices++;
        }
    }
    if (resolved) {
        size_t n = (size_t)fb->w * (size_t)fb->h;
        r->unique_opaque = kb_count_unique_rgb(resolved, n, r->colors, r->color_pixels, KB_REPORT_MAX_COLORS);
        const kb_palette *p = kb_palette_get();
        for (int k = 0; k < r->unique_opaque && k < KB_REPORT_MAX_COLORS; k++) {
            bool in = false;
            for (int i = 0; i < KB_PALETTE_SIZE; i++)
                if (kb_rgb_pack(p->colors[i]) == r->colors[k]) in = true;
            if (!in) r->outside_palette += r->color_pixels[k];
        }
    }
    r->ok = r->unique_opaque <= KB_PALETTE_SIZE && r->invalid_indices == 0 && r->outside_palette == 0;
    return r->ok;
}

/* ----------------------------------------------------------------- engine log */
#define LOG_LINES 64
#define LOG_LEN   96
static char g_log[LOG_LINES][LOG_LEN];
static int  g_log_head, g_log_n;
static bool g_log_stderr = true;

void kb_log_set_stderr(bool on) { g_log_stderr = on; }

void kb_log(kb_log_level lvl, const char *fmt, ...) {
    static const char *const tag[] = { "info", "warn", "error" };
    char msg[500];   /* the terminal gets all of it, the log on the console its start */
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    int slot = (g_log_head + g_log_n) % LOG_LINES;
    if (g_log_n == LOG_LINES) g_log_head = (g_log_head + 1) % LOG_LINES;
    else g_log_n++;
    const char *kind = tag[lvl < 0 || lvl > 2 ? 0 : lvl];
    snprintf(g_log[slot], LOG_LEN, "[%s] %.*s", kind, LOG_LEN - 10, msg);
    if (g_log_stderr) fprintf(stderr, "kirabako: [%s] %s\n", kind, msg);
}

int kb_log_count(void) { return g_log_n; }
const char *kb_log_line(int i) { return (i < 0 || i >= g_log_n) ? "" : g_log[(g_log_head + i) % LOG_LINES]; }
