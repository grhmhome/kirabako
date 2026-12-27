/* Kirabako — fundamental types and console constants. */
#ifndef KIRABAKO_KW_TYPES_H
#define KIRABAKO_KW_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KB_VERSION_MAJOR 0
#define KB_VERSION_MINOR 1
#define KB_VERSION_PATCH 1
#define KB_VERSION_STRING "0.1.1"

/* The console's native display. Everything renders at exactly this size. */
#define KB_SCREEN_W 240
#define KB_SCREEN_H 240

/* Exactly five opaque palette slots, plus a separate transparent state. */
#define KB_PALETTE_SIZE 5
#define KB_TRANSPARENT  0xFFu

/* A palette index: 0..4 (opaque) or KB_TRANSPARENT. Never an RGB value. */
typedef uint8_t kb_color;

typedef struct kb_rgb { uint8_t r, g, b; } kb_rgb;

typedef struct kb_recti { int x, y, w, h; } kb_recti;

static inline bool kb_color_is_opaque(kb_color c) { return c < KB_PALETTE_SIZE; }
static inline bool kb_color_is_valid(kb_color c) { return c < KB_PALETTE_SIZE || c == KB_TRANSPARENT; }

static inline uint32_t kb_rgb_pack(kb_rgb c) { return ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b; }
static inline kb_rgb kb_rgb_unpack(uint32_t v) { kb_rgb c = { (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; return c; }

#ifdef __cplusplus
}
#endif
#endif
