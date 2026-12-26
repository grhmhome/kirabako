/* Kirabako Studio: sounds as small Ogg Vorbis files, for the games it makes (the engine plays them: kb_vorbis.c).
 * The encoder is Xiph's own (third_party/xiph); only the Studio has it, no game does. */
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"
#include "ogg/ogg.h"
#include "vorbis/codec.h"
#include "vorbis/vorbisenc.h"

typedef struct { uint8_t *p; size_t n, cap; bool bad; } bytes;
static void put(bytes *b, const unsigned char *p, long n) {
    if (b->bad || n <= 0) return;
    if (b->n + (size_t)n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 65536;
        while (cap < b->n + (size_t)n) cap *= 2;
        uint8_t *q = realloc(b->p, cap);
        if (!q) { b->bad = true; return; }
        b->p = q;
        b->cap = cap;
    }
    memcpy(b->p + b->n, p, (size_t)n);
    b->n += (size_t)n;
}
static void put_page(bytes *b, const ogg_page *pg) { put(b, pg->header, pg->header_len); put(b, pg->body, pg->body_len); }

uint8_t *st_ogg_encode(const int16_t *pcm, int frames, int rate, int quality, size_t *len) {
    *len = 0;
    if (!pcm || frames < 1 || rate < 8000) return NULL;
    vorbis_info vi;
    vorbis_comment vc;
    vorbis_dsp_state vd;
    vorbis_block vb;
    ogg_stream_state os;
    bytes out = { 0 };
    vorbis_info_init(&vi);
    if (vorbis_encode_init_vbr(&vi, 1, rate, (float)(quality < 0 ? 0 : quality > 100 ? 100 : quality) / 100.0f)) { vorbis_info_clear(&vi); return NULL; }
    vorbis_comment_init(&vc);
    vorbis_analysis_init(&vd, &vi);
    vorbis_block_init(&vd, &vb);
    ogg_stream_init(&os, 0x4B42);   /* the same number every time: the same sound makes the same file */
    ogg_packet h[3], op;
    ogg_page pg;
    vorbis_analysis_headerout(&vd, &vc, &h[0], &h[1], &h[2]);
    for (int i = 0; i < 3; i++) ogg_stream_packetin(&os, &h[i]);
    while (ogg_stream_flush(&os, &pg)) put_page(&out, &pg);
    for (int at = 0; at <= frames && !out.bad;) {
        int n = frames - at < 1024 ? frames - at : 1024;
        if (n > 0) {
            float **buf = vorbis_analysis_buffer(&vd, n);
            for (int i = 0; i < n; i++) buf[0][i] = (float)pcm[at + i] / 32768.0f;
        }
        vorbis_analysis_wrote(&vd, n);   /* (0: the end) */
        at += n > 0 ? n : 1;
        while (vorbis_analysis_blockout(&vd, &vb) == 1) {
            vorbis_analysis(&vb, NULL);
            vorbis_bitrate_addblock(&vb);
            while (vorbis_bitrate_flushpacket(&vd, &op)) {
                ogg_stream_packetin(&os, &op);
                while (ogg_stream_pageout(&os, &pg)) put_page(&out, &pg);
            }
        }
    }
    while (ogg_stream_flush(&os, &pg)) put_page(&out, &pg);
    ogg_stream_clear(&os);
    vorbis_block_clear(&vb);
    vorbis_dsp_clear(&vd);
    vorbis_comment_clear(&vc);
    vorbis_info_clear(&vi);
    if (out.bad) { free(out.p); return NULL; }
    *len = out.n;
    return out.p;
}
