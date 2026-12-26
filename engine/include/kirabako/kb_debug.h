/* Kirabako — palette violation log and frame validation. */
#ifndef KIRABAKO_KW_DEBUG_H
#define KIRABAKO_KW_DEBUG_H

#include "kb_surface.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum kb_vsource {
    KB_VSRC_PSET = 0, KB_VSRC_LINE, KB_VSRC_RECT, KB_VSRC_CIRC, KB_VSRC_TRI, KB_VSRC_CLS,
    KB_VSRC_BLIT, KB_VSRC_TEXT, KB_VSRC_SURFACE, KB_VSRC_PALETTE, KB_VSRC_DRAWPAL,
    KB_VSRC_FILLP, KB_VSRC_FRAMEBUFFER, KB_VSRC_EXTERNAL,
    KB_VSRC_COUNT
} kb_vsource;

typedef struct kb_violation_log {
    uint32_t count[KB_VSRC_COUNT];
    uint32_t total;
    unsigned last_value;
    int      last_source;   /* -1 if none */
} kb_violation_log;

void                     kb_violation_report(kb_vsource src, unsigned bad_value);
const kb_violation_log  *kb_violations(void);
void                     kb_violations_clear(void);
const char              *kb_vsource_name(int src);

#define KB_REPORT_MAX_COLORS 16

/* Result of validating one frame. */
typedef struct kb_frame_report {
    int      unique_opaque;                         /* distinct RGB values in the resolved frame */
    uint32_t colors[KB_REPORT_MAX_COLORS];          /* first distinct colours found (0xRRGGBB) */
    uint32_t color_pixels[KB_REPORT_MAX_COLORS];
    uint32_t index_histogram[KB_PALETTE_SIZE];      /* pixels per palette index in the framebuffer */
    uint32_t transparent_pixels;                    /* KB_TRANSPARENT bytes in the framebuffer */
    uint32_t invalid_indices;                       /* bytes that are not 0..4/0xFF */
    uint32_t outside_palette;                       /* resolved pixels whose RGB is not a palette slot */
    bool     ok;                                    /* unique_opaque <= 5 && invalid == 0 && outside == 0 */
} kb_frame_report;

/* Count distinct RGB (alpha ignored) in n ARGB pixels. Stores up to max_out colours/counts.
 * Stops counting new colours after 1024 distinct values (returns 1024). */
int  kb_count_unique_rgb(const uint32_t *argb, size_t n, uint32_t *out_colors, uint32_t *out_counts, int max_out);
/* Validate a framebuffer and (optionally) its resolved image against the active palette. */
bool kb_validate_frame(const kb_surface *fb, const uint32_t *resolved_argb, kb_frame_report *r);

/* Simple engine log (ring buffer) for the developer HUD and stderr. */
typedef enum { KB_LOG_INFO, KB_LOG_WARN, KB_LOG_ERROR } kb_log_level;
void        kb_log(kb_log_level lvl, const char *fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
int         kb_log_count(void);
const char *kb_log_line(int i);   /* 0 = oldest retained line */
void        kb_log_set_stderr(bool on);

#ifdef __cplusplus
}
#endif
#endif
