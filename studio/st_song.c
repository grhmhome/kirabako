/* Kirabako Studio: songs — the model behind the piano-roll editor, and its file (the engine's song JSON). */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"
#include "st_json.h"
#include "kirabako/kb_json.h"

const char *const st_source_names[ST_SRC_COUNT] = { "Square", "Triangle", "Sawtooth", "Sine", "Noise", "Sample" };
static const char *const SOURCE_IDS[ST_SRC_COUNT] = { "square", "triangle", "saw", "sine", "noise", "sample" };

static void copy_name(char *dst, const char *src) { snprintf(dst, ST_NAME_MAX, "%s", src ? src : ""); }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void st_instrument_defaults(st_instrument *in, int source) {
    memset(in, 0, sizeof *in);
    in->source = clampi(source, 0, ST_SRC_COUNT - 1);
    in->pulse = 50;
    in->attack = 5;
    in->decay = 120;
    in->sustain = 70;
    in->release = 120;
    in->vib_speed = 50;
    in->root = 60;
    switch (in->source) {
    case ST_SRC_TRIANGLE: in->sustain = 85; in->release = 80; break;           /* a soft bass */
    case ST_SRC_SAW: in->attack = 10; in->sustain = 60; in->release = 200; break;
    case ST_SRC_SINE: in->attack = 20; in->sustain = 80; in->release = 300; break;
    case ST_SRC_NOISE: in->attack = 0; in->decay = 90; in->sustain = 0; in->release = 40; break;   /* a hi-hat */
    case ST_SRC_SAMPLE: in->attack = 0; in->decay = 0; in->sustain = 100; in->release = 60; break;
    default: break;
    }
}

static void track_init(st_strack *t, const char *name, int source) {
    memset(t, 0, sizeof *t);
    copy_name(t->name, name);
    st_instrument_defaults(&t->inst, source);
    t->volume = 80;
}

int st_project_find_song(const st_project *p, const char *name) {
    for (int i = 0; i < p->nsong; i++) if (!strcmp(p->song[i].name, name)) return i;
    return -1;
}

int st_project_add_song(st_project *p, const char *name) {
    if (p->nsong >= ST_MAX_SONGS || !name || !name[0] || st_project_sound_taken(p, name)) return -1;
    st_song *ns = realloc(p->song, sizeof *ns * (size_t)(p->nsong + 1));
    if (!ns) return -1;
    p->song = ns;
    st_song *s = &p->song[p->nsong];
    memset(s, 0, sizeof *s);
    copy_name(s->name, name);
    s->bpm = 120;
    s->beats_per_bar = 4;
    s->bars = 8;
    s->loop = true;
    st_song_add_track(s, "Lead", ST_SRC_SQUARE);
    return p->nsong++;
}

void st_song_free(st_song *s) {
    for (int k = 0; k < ST_SONG_TRACKS; k++) { free(s->track[k].notes); s->track[k].notes = NULL; s->track[k].nnotes = s->track[k].cap = 0; }
}

void st_project_delete_song(st_project *p, int i) {
    if (i < 0 || i >= p->nsong) return;
    st_song_free(&p->song[i]);
    memmove(&p->song[i], &p->song[i + 1], sizeof p->song[0] * (size_t)(p->nsong - i - 1));
    p->nsong--;
    if (!p->nsong) { free(p->song); p->song = NULL; }
}

bool st_song_copy(st_song *dst, const st_song *src) {
    *dst = *src;
    for (int k = 0; k < ST_SONG_TRACKS; k++) { dst->track[k].notes = NULL; dst->track[k].cap = 0; }
    for (int k = 0; k < src->ntracks; k++) {
        const st_strack *t = &src->track[k];
        if (!t->nnotes) { dst->track[k].nnotes = 0; continue; }
        dst->track[k].notes = malloc(sizeof(st_snote) * (size_t)t->nnotes);
        if (!dst->track[k].notes) { st_song_free(dst); return false; }
        memcpy(dst->track[k].notes, t->notes, sizeof(st_snote) * (size_t)t->nnotes);
        dst->track[k].cap = t->nnotes;
    }
    return true;
}

bool st_song_equal(const st_song *a, const st_song *b) {
    if (strcmp(a->name, b->name) || a->bpm != b->bpm || a->beats_per_bar != b->beats_per_bar || a->bars != b->bars || a->loop != b->loop ||
        a->loop_start != b->loop_start || a->loop_end != b->loop_end || a->ntracks != b->ntracks || a->nmarkers != b->nmarkers || a->ntempos != b->ntempos)
        return false;
    for (int m = 0; m < a->ntempos; m++)
        if (a->tempo[m].tick != b->tempo[m].tick || a->tempo[m].bpm != b->tempo[m].bpm) return false;
    for (int m = 0; m < a->nmarkers; m++)
        if (strcmp(a->marker[m].name, b->marker[m].name) || a->marker[m].tick != b->marker[m].tick) return false;
    for (int k = 0; k < a->ntracks; k++) {
        const st_strack *x = &a->track[k], *y = &b->track[k];
        if (strcmp(x->name, y->name) || memcmp(&x->inst, &y->inst, sizeof x->inst) || x->volume != y->volume || x->pan != y->pan ||
            x->mute != y->mute || x->solo != y->solo || x->nnotes != y->nnotes)
            return false;
        if (x->nnotes && memcmp(x->notes, y->notes, sizeof(st_snote) * (size_t)x->nnotes)) return false;
    }
    return true;
}

int st_song_add_track(st_song *s, const char *name, int source) {
    if (s->ntracks >= ST_SONG_TRACKS) return -1;
    track_init(&s->track[s->ntracks], name, source);
    return s->ntracks++;
}

void st_song_delete_track(st_song *s, int k) {
    if (k < 0 || k >= s->ntracks) return;
    free(s->track[k].notes);
    memmove(&s->track[k], &s->track[k + 1], sizeof s->track[0] * (size_t)(s->ntracks - k - 1));
    s->ntracks--;
    memset(&s->track[s->ntracks], 0, sizeof s->track[0]);
}

void st_song_move_track(st_song *s, int k, int dir) {
    int j = k + dir;
    if (k < 0 || k >= s->ntracks || j < 0 || j >= s->ntracks) return;
    st_strack t = s->track[k];
    s->track[k] = s->track[j];
    s->track[j] = t;
}

int st_song_length(const st_song *s) { return s->bars * s->beats_per_bar * ST_SONG_PPQ; }

double st_song_seconds(const st_song *s, int tick) {
    double sec = 0;
    int at = 0, bpm = s->bpm > 0 ? s->bpm : 120;
    for (int i = 0; i < s->ntempos && s->tempo[i].tick < tick; i++) {
        sec += (s->tempo[i].tick - at) * 60.0 / ((double)ST_SONG_PPQ * bpm);
        at = s->tempo[i].tick;
        bpm = s->tempo[i].bpm;
    }
    return sec + (tick - at) * 60.0 / ((double)ST_SONG_PPQ * bpm);
}
int st_song_set_tempo(st_song *s, int tick, int bpm) {
    int at = 0;
    while (at < s->ntempos && s->tempo[at].tick < tick) at++;
    if (at == s->ntempos || s->tempo[at].tick != tick) {
        if (s->ntempos >= ST_SONG_TEMPOS) return -1;
        memmove(&s->tempo[at + 1], &s->tempo[at], sizeof s->tempo[0] * (size_t)(s->ntempos - at));
        s->ntempos++;
    }
    s->tempo[at] = (st_tempo){ tick, clampi(bpm, 20, 400) };
    return at;
}
void st_song_delete_tempo(st_song *s, int i) {
    if (i < 0 || i >= s->ntempos) return;
    memmove(&s->tempo[i], &s->tempo[i + 1], sizeof s->tempo[0] * (size_t)(s->ntempos - i - 1));
    s->ntempos--;
}

static int note_cmp(const void *x, const void *y) {
    const st_snote *a = x, *b = y;
    if (a->start != b->start) return a->start < b->start ? -1 : 1;
    if (a->pitch != b->pitch) return a->pitch < b->pitch ? -1 : 1;
    return a->len < b->len ? -1 : a->len > b->len;
}
void st_song_sort(st_strack *t) { if (t->nnotes > 1) qsort(t->notes, (size_t)t->nnotes, sizeof *t->notes, note_cmp); }

int st_song_add_note(st_strack *t, int start, int len, int pitch, int vel) {
    if (t->nnotes >= ST_SONG_MAX_NOTES || start < 0 || len < 1 || pitch < 0 || pitch > 127) return -1;
    if (t->nnotes == t->cap) {
        int cap = t->cap ? t->cap * 2 : 32;
        st_snote *n = realloc(t->notes, sizeof *n * (size_t)cap);
        if (!n) return -1;
        t->notes = n;
        t->cap = cap;
    }
    st_snote nn = { start, len, pitch, clampi(vel, 1, 127) };
    int i = t->nnotes;
    while (i > 0 && note_cmp(&t->notes[i - 1], &nn) > 0) { t->notes[i] = t->notes[i - 1]; i--; }
    t->notes[i] = nn;
    t->nnotes++;
    return i;
}

void st_song_delete_note(st_strack *t, int i) {
    if (i < 0 || i >= t->nnotes) return;
    memmove(&t->notes[i], &t->notes[i + 1], sizeof t->notes[0] * (size_t)(t->nnotes - i - 1));
    t->nnotes--;
}

int st_song_note_at(const st_strack *t, int tick, int pitch) {
    int best = -1;
    for (int i = 0; i < t->nnotes; i++) {
        const st_snote *n = &t->notes[i];
        if (n->start > tick) break;
        if (n->pitch == pitch && tick < n->start + n->len) best = i;
    }
    return best;
}

/* ------------------------------------------------------------------ the file */
typedef struct { char *s; size_t n, cap; bool bad; } sbuf;
static void add(sbuf *b, const char *fmt, ...) {
    if (b->bad) return;
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) { va_end(ap2); b->bad = true; return; }
    if (b->n + (size_t)need + 1 > b->cap) {
        size_t cap = (b->cap ? b->cap * 2 : 4096) + (size_t)need;
        char *s = realloc(b->s, cap);
        if (!s) { va_end(ap2); b->bad = true; return; }
        b->s = s;
        b->cap = cap;
    }
    vsnprintf(b->s + b->n, b->cap - b->n, fmt, ap2);
    va_end(ap2);
    b->n += (size_t)need;
}
static void add_str(sbuf *b, const char *s) {
    add(b, "\"");
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) {
        if (*c == '"' || *c == '\\') add(b, "\\%c", *c);
        else if (*c < 0x20) add(b, "\\u%04x", *c);
        else if (*c < 0x80) add(b, "%c", *c);
        else {   /* never half a character */
            int n = st_utf8_len((const char *)c);
            if (!n) continue;
            add(b, "%.*s", n, (const char *)c);
            c += n - 1;
        }
    }
    add(b, "\"");
}

static int find_audio(const st_project *p, const char *name) {
    for (int i = 0; i < p->naudio; i++) if (!strcmp(p->audio[i].name, name)) return i;
    return -1;
}

char *st_song_json(const st_project *p, const st_song *s) {
    sbuf b = { 0 };
    add(&b, "{\n  \"kirabako_song\": 1,\n  \"name\": ");
    add_str(&b, s->name);
    add(&b, ",\n  \"bpm\": %d,\n  \"beats_per_bar\": %d,\n  \"bars\": %d,\n  \"length\": %d,\n", s->bpm, s->beats_per_bar, s->bars, st_song_length(s));
    add(&b, "  \"loop\": %s,\n  \"loop_start\": %d,\n  \"loop_end\": %d,\n  \"markers\": [", s->loop ? "true" : "false", s->loop_start, s->loop_end);
    for (int m = 0; m < s->nmarkers; m++) {
        add(&b, "%s\n    { \"name\": ", m ? "," : "");
        add_str(&b, s->marker[m].name);
        add(&b, ", \"tick\": %d }", s->marker[m].tick);
    }
    add(&b, "%s]", s->nmarkers ? "\n  " : "");
    if (s->ntempos) {
        add(&b, ",\n  \"tempos\": [");
        for (int m = 0; m < s->ntempos; m++) add(&b, "%s{ \"tick\": %d, \"bpm\": %d }", m ? ", " : "", s->tempo[m].tick, s->tempo[m].bpm);
        add(&b, "]");
    }
    add(&b, ",\n  \"tracks\": [");
    for (int k = 0; k < s->ntracks; k++) {
        const st_strack *t = &s->track[k];
        const st_instrument *in = &t->inst;
        add(&b, "%s\n    {\n      \"name\": ", k ? "," : "");
        add_str(&b, t->name);
        add(&b, ",\n      \"volume\": %.2f,\n      \"pan\": %.2f,\n      \"mute\": %s,\n      \"solo\": %s,\n", t->volume / 100.0, t->pan / 100.0,
            t->mute ? "true" : "false", t->solo ? "true" : "false");
        add(&b, "      \"instrument\": { \"wave\": \"%s\", \"pulse\": %.2f, \"attack\": %.3f, \"decay\": %.3f, \"sustain\": %.2f, \"release\": %.3f,\n",
            SOURCE_IDS[clampi(in->source, 0, ST_SRC_COUNT - 1)], in->pulse / 100.0, in->attack / 1000.0, in->decay / 1000.0, in->sustain / 100.0,
            in->release / 1000.0);
        add(&b, "                      \"slide\": %d, \"slide_time\": %.3f, \"vibrato\": %.1f, \"vibrato_hz\": %.1f, \"vibrato_delay\": %.3f",
            in->slide, in->slide_ms / 1000.0, in->vib_depth / 10.0, in->vib_speed / 10.0, in->vib_delay / 1000.0);
        if (in->source == ST_SRC_SAMPLE || in->sample[0]) {
            int a = find_audio(p, in->sample);
            add(&b, ",\n                      \"sample\": ");
            if (a >= 0) {
                char path[96];
                snprintf(path, sizeof path, "sounds/%s.wav", p->audio[a].file);
                add_str(&b, path);
            } else add_str(&b, "");
            add(&b, ", \"sample_name\": ");
            add_str(&b, in->sample);
            add(&b, ", \"root\": %d, \"loop_start\": %d, \"loop_end\": %d", in->root, in->loop_start, in->loop_end);
        }
        add(&b, " },\n      \"notes\": \"");
        for (int i = 0; i < t->nnotes; i++) {
            const st_snote *n = &t->notes[i];
            add(&b, "%s%d %d %d %d", i ? (i % 8 ? "  " : " ") : "", n->start, n->len, n->pitch, n->vel);
        }
        add(&b, "\"\n    }");
    }
    add(&b, "%s]\n}\n", s->ntracks ? "\n  " : "");
    if (b.bad) { free(b.s); return NULL; }
    return b.s;
}

static double num(const kb_json *o, const char *key, double def) { return kb_json_number(kb_json_get(o, key), def); }
static int inum(const kb_json *o, const char *key, double def, double scale, int lo, int hi) {
    return clampi((int)lround(num(o, key, def) * scale), lo, hi);
}

bool st_song_read(st_project *p, const char *name, const char *json, size_t len, char *err, int errlen) {
    kb_json_doc doc;
    memset(&doc, 0, sizeof doc);
    if (!st_json_parse(json, len, &doc)) {
        snprintf(err, (size_t)errlen, "song \"%s\": line %d: %s", name, doc.error_line, doc.error);
        kb_json_free(&doc);
        return false;
    }
    const kb_json *r = doc.root;
    int i = st_project_add_song(p, name);
    if (i < 0) {
        snprintf(err, (size_t)errlen, "song \"%s\": no name, a name already used, or too many songs", name);
        kb_json_free(&doc);
        return false;
    }
    st_song *s = &p->song[i];
    st_song_delete_track(s, 0);
    s->bpm = inum(r, "bpm", 120, 1, 20, 400);
    s->beats_per_bar = inum(r, "beats_per_bar", 4, 1, 1, 16);
    s->bars = inum(r, "bars", 8, 1, 1, ST_SONG_MAX_BARS);
    s->loop = kb_json_bool(kb_json_get(r, "loop"), true);
    s->loop_start = inum(r, "loop_start", 0, 1, 0, st_song_length(s));
    s->loop_end = inum(r, "loop_end", 0, 1, 0, st_song_length(s));
    const kb_json *ms = kb_json_get(r, "markers");
    for (const kb_json *m = ms && ms->type == KB_JSON_ARRAY ? ms->child : NULL; m && s->nmarkers < ST_SONG_MARKERS; m = m->next) {
        copy_name(s->marker[s->nmarkers].name, kb_json_string(kb_json_get(m, "name"), ""));
        s->marker[s->nmarkers++].tick = inum(m, "tick", 0, 1, 0, st_song_length(s));
    }
    const kb_json *tc = kb_json_get(r, "tempos");
    for (const kb_json *m = tc && tc->type == KB_JSON_ARRAY ? tc->child : NULL; m; m = m->next)
        st_song_set_tempo(s, inum(m, "tick", 0, 1, 0, st_song_length(s)), inum(m, "bpm", 120, 1, 20, 400));
    const kb_json *ts = kb_json_get(r, "tracks");
    bool ok = true;
    for (const kb_json *t = ts && ts->type == KB_JSON_ARRAY ? ts->child : NULL; t && ok; t = t->next) {
        const kb_json *in = kb_json_get(t, "instrument");
        const char *wave = kb_json_string(kb_json_get(in, "wave"), "square");
        int src = 0;
        for (int w = 0; w < ST_SRC_COUNT; w++) if (!strcmp(wave, SOURCE_IDS[w])) src = w;
        int k = st_song_add_track(s, kb_json_string(kb_json_get(t, "name"), ""), src);
        if (k < 0) { snprintf(err, (size_t)errlen, "song \"%s\": more than %d tracks", name, ST_SONG_TRACKS); ok = false; break; }
        st_strack *tr = &s->track[k];
        tr->volume = inum(t, "volume", 0.8, 100, 0, 100);
        tr->pan = inum(t, "pan", 0, 100, -100, 100);
        tr->mute = kb_json_bool(kb_json_get(t, "mute"), false);
        tr->solo = kb_json_bool(kb_json_get(t, "solo"), false);
        st_instrument *x = &tr->inst;
        x->pulse = inum(in, "pulse", 0.5, 100, 5, 95);
        x->attack = inum(in, "attack", 0.005, 1000, 0, 10000);
        x->decay = inum(in, "decay", 0.1, 1000, 0, 10000);
        x->sustain = inum(in, "sustain", 0.7, 100, 0, 100);
        x->release = inum(in, "release", 0.1, 1000, 0, 10000);
        x->slide = inum(in, "slide", 0, 1, -48, 48);
        x->slide_ms = inum(in, "slide_time", 0, 1000, 0, 10000);
        x->vib_depth = inum(in, "vibrato", 0, 10, 0, 120);
        x->vib_speed = inum(in, "vibrato_hz", 5, 10, 0, 500);
        x->vib_delay = inum(in, "vibrato_delay", 0, 1000, 0, 10000);
        copy_name(x->sample, kb_json_string(kb_json_get(in, "sample_name"), ""));
        x->root = inum(in, "root", 60, 1, 0, 127);
        x->loop_start = inum(in, "loop_start", 0, 1, 0, 100000000);
        x->loop_end = inum(in, "loop_end", 0, 1, 0, 100000000);
        const char *c = kb_json_string(kb_json_get(t, "notes"), "");
        long v[4];
        int nv = 0;
        while (ok) {
            while (*c == ' ' || *c == '\n' || *c == ',') c++;
            if (!*c) break;
            if (*c < '0' || *c > '9') { snprintf(err, (size_t)errlen, "song \"%s\", track \"%s\": notes are numbers", name, tr->name); ok = false; break; }
            long n = 0;
            while (*c >= '0' && *c <= '9' && n < 100000000L) n = n * 10 + (*c++ - '0');
            v[nv++] = n;
            if (nv == 4) {
                nv = 0;
                if (v[1] < 1 || v[2] > 127 || st_song_add_note(tr, (int)v[0], (int)v[1], (int)v[2], (int)v[3]) < 0) {
                    snprintf(err, (size_t)errlen, "song \"%s\", track \"%s\": a note is out of range (or there are too many)", name, tr->name);
                    ok = false;
                }
            }
        }
    }
    kb_json_free(&doc);
    if (!ok) st_project_delete_song(p, i);
    return ok;
}

/* ------------------------------------------------------------------ from a tune of the note grid */
int st_project_song_from_tune(st_project *p, int ti, const char *name) {
    if (ti < 0 || ti >= p->ntune) return -1;
    int si = st_project_add_song(p, name);
    if (si < 0) return -1;
    const st_tune *t = &p->tune[ti];
    st_song *s = &p->song[si];
    st_song_delete_track(s, 0);
    s->bpm = clampi(t->bpm, 20, 400);
    s->beats_per_bar = 4;
    s->bars = clampi((t->steps + 15) / 16, 1, ST_SONG_MAX_BARS);
    static const char *const names[ST_TUNE_CHANNELS] = { "Melody", "Bass", "Chords", "Drums" };
    const int tick = ST_SONG_PPQ / 4;   /* a step is a quarter of a beat */
    for (int c = 0; c < ST_TUNE_CHANNELS; c++) {
        int k = st_song_add_track(s, names[c], clampi(t->wave[c], 0, ST_SRC_NOISE));
        st_strack *tr = &s->track[k];
        tr->volume = clampi(t->volume[c], 0, 100);
        st_instrument *in = &tr->inst;
        in->attack = 2;
        if (t->decay[c] > 0) { in->decay = t->decay[c]; in->sustain = 0; in->release = 20; }
        else { in->decay = 0; in->sustain = 100; in->release = 20; }
        for (int step = 0; step < t->steps; step++) {
            uint8_t n = t->note[c][step];
            if (n == ST_NOTE_REST || n == ST_NOTE_HOLD) continue;
            int len = st_tune_note_end(t, c, step) - step;
            int fx = t->fx[c][step];
            st_song_add_note(tr, step * tick, len * tick, n, 100);
            if (fx == ST_FX_MAJOR || fx == ST_FX_MINOR) {   /* chords stay chords */
                st_song_add_note(tr, step * tick, len * tick, n + (fx == ST_FX_MAJOR ? 4 : 3), 100);
                st_song_add_note(tr, step * tick, len * tick, n + 7, 100);
            }
        }
    }
    return si;
}

void st_song_problems(const st_project *p, const st_song *s, char *out, int cap) {
    out[0] = 0;
    for (int k = 0; k < s->ntracks; k++) {
        const st_instrument *in = &s->track[k].inst;
        if (in->source != ST_SRC_SAMPLE) continue;
        if (!in->sample[0]) snprintf(out, (size_t)cap, "the song \"%s\": track \"%s\" plays a sample but none is chosen", s->name, s->track[k].name);
        else if (find_audio(p, in->sample) < 0)
            snprintf(out, (size_t)cap, "the song \"%s\": track \"%s\" plays the audio \"%s\", which is not in the project", s->name,
                     s->track[k].name, in->sample);
        if (out[0]) return;
    }
}
