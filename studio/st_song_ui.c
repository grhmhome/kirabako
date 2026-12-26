/* Kirabako Studio: the music editor — a piano roll for songs (Sound tab → Songs).
 *
 * Tracks on the left with their instruments; on the right an arrangement strip (every track, bar by bar, with the
 * markers), a ruler (click: the cursor; drag: the loop), the piano roll of the chosen track (the others faintly
 * behind) and a velocity lane. The song plays on the engine's own song player (kb_song.h), the one the console
 * uses, so what is heard here is what the game plays.
 *
 * Mouse in the roll: click an empty place and drag to draw a note (as long as the drag; a click alone gives the
 * last length); drag a note to move it (the selected ones together); drag its right end to resize it; Shift-click
 * selects more, Shift-drag on an empty place draws a selection box; right-click deletes. Keys (once the roll is
 * clicked): Space plays and stops, Delete deletes, arrows move by a grid step / a semitone (Shift: an octave),
 * Cmd+A / C / X / V select all, copy, cut and paste at the cursor. With Keys on, the computer keyboard is a piano:
 * Z S X D C V G B H N J M , and Q 2 W 3 E R 5 T 6 Y 7 U I; with Record on it writes what is played (at the playhead
 * while playing, at the cursor a grid step at a time while stopped). */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"
#include "st_code.h"
#include "kirabako/kb_song.h"

const char st_piano_letters[ST_PIANO_KEYS + 1] = "ZSXDCVGBHNJM,";   /* the first 13; the upper row in st_main_sdl.c */

enum { DRAG_NONE, DRAG_DRAW, DRAG_MOVE, DRAG_RESIZE, DRAG_BOX, DRAG_VEL, DRAG_LOOP, DRAG_ARR, DRAG_KEY };
static const char *const NOTE_NAMES[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static const struct { const char *label; int ticks; } SNAPS[] = {
    { "Beat##snap", ST_SONG_PPQ }, { "1/8##snap", ST_SONG_PPQ / 2 }, { "1/16##snap", ST_SONG_PPQ / 4 },
    { "1/32##snap", ST_SONG_PPQ / 8 }, { "Triplets##snap", ST_SONG_PPQ / 6 }, { "Free##snap", 1 },
};
#define NSNAPS ((int)(sizeof SNAPS / sizeof SNAPS[0]))

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* the roll as last drawn, for st_songed_point and the mouse */
static mu_Rect g_roll, g_keys, g_vel, g_ruler, g_arr;

/* ------------------------------------------------------------------ state */
void st_songed_reset(st_app *a) {
    st_song_stop(a);
    kb_song_notes_silence();
    st_songed *e = &a->se;
    for (int i = 0; i < e->ncache; i++) kb_sound_free(e->cache[i].snd);
    free(e->sel);
    free(e->clip);
    for (int k = 0; k < ST_SONG_TRACKS; k++) free(e->bars_clip[k]);
    memset(e, 0, sizeof *e);
    e->song = e->track = -1;
    e->arr_from = e->arr_to = -1;
    a->song_focus = false;
}

void st_songed_drop_samples(st_app *a) {
    st_song_stop(a);
    kb_song_notes_silence();
    for (int i = 0; i < a->se.ncache; i++) kb_sound_free(a->se.cache[i].snd);
    a->se.ncache = 0;
}

static void ensure_state(st_app *a) {
    st_songed *e = &a->se;
    if (!e->snap) {
        e->snap = ST_SONG_PPQ / 4;
        e->zoom = 64;
        e->key_h = 10;
        e->top_pitch = 84;
        e->last_len = ST_SONG_PPQ / 2;
        e->follow = true;
        e->keys_on = true;
        e->octave = 48;
        e->arr_from = e->arr_to = -1;
        for (int i = 0; i < ST_PIANO_KEYS; i++) e->rec_start[i] = e->rec_note[i] = -1;
    }
    if (e->song != a->sel_song || e->track < 0) {
        e->song = a->sel_song;
        e->track = 0;
        e->scroll_tick = e->cursor = 0;
        e->arr_from = e->arr_to = -1;
        if (e->sel) memset(e->sel, 0, (size_t)e->selcap);
    }
}

static st_song *cur_song(st_app *a) {
    if (a->sel_song < 0 || a->sel_song >= a->proj.nsong) return NULL;
    return &a->proj.song[a->sel_song];
}
static st_strack *cur_track(st_app *a) {
    st_song *s = cur_song(a);
    if (!s || !s->ntracks) return NULL;
    if (a->se.track >= s->ntracks) a->se.track = s->ntracks - 1;
    if (a->se.track < 0) a->se.track = 0;
    return &s->track[a->se.track];
}

/* the selection follows the track's notes: one flag each */
static bool sel_fit(st_app *a, int n) {
    st_songed *e = &a->se;
    if (n <= e->selcap) return true;
    int cap = n + 64;
    unsigned char *s = realloc(e->sel, (size_t)cap);
    if (!s) return false;
    memset(s + e->selcap, 0, (size_t)(cap - e->selcap));
    e->sel = s;
    e->selcap = cap;
    return true;
}
static bool is_sel(st_app *a, int i) { return i >= 0 && i < a->se.selcap && a->se.sel[i]; }
static void sel_none(st_app *a) { if (a->se.sel) memset(a->se.sel, 0, (size_t)a->se.selcap); }
static int sel_count(st_app *a, const st_strack *t) {
    int n = 0;
    for (int i = 0; i < t->nnotes; i++) n += is_sel(a, i);
    return n;
}
/* sorts the notes and their selection flags together */
static void sort_with_sel(st_app *a, st_strack *t) {
    if (!sel_fit(a, t->nnotes)) return;
    for (int i = 1; i < t->nnotes; i++) {   /* insertion sort: notes are nearly in order after a move */
        st_snote n = t->notes[i];
        unsigned char f = a->se.sel[i];
        int j = i;
        while (j > 0 && (t->notes[j - 1].start > n.start || (t->notes[j - 1].start == n.start && t->notes[j - 1].pitch > n.pitch))) {
            t->notes[j] = t->notes[j - 1];
            a->se.sel[j] = a->se.sel[j - 1];
            j--;
        }
        t->notes[j] = n;
        a->se.sel[j] = f;
    }
}
/* adds a note and keeps the selection lined up; returns its index */
static int add_note(st_app *a, st_strack *t, int start, int len, int pitch, int vel) {
    if (!sel_fit(a, t->nnotes + 1)) return -1;
    int i = st_song_add_note(t, start, len, pitch, vel);
    if (i < 0) return -1;
    memmove(a->se.sel + i + 1, a->se.sel + i, (size_t)(t->nnotes - 1 - i));
    a->se.sel[i] = 0;
    return i;
}
static void delete_note(st_app *a, st_strack *t, int i) {
    if (i < 0 || i >= t->nnotes) return;
    if (i < a->se.selcap) memmove(a->se.sel + i, a->se.sel + i + 1, (size_t)(a->se.selcap - i - 1));
    st_song_delete_note(t, i);
}

/* ------------------------------------------------------------------ playing */
static struct kb_sound *sample_for(st_app *a, const char *path) {
    st_songed *e = &a->se;
    for (int i = 0; i < e->ncache; i++) if (!strcmp(e->cache[i].file, path)) return e->cache[i].snd;
    if (e->ncache >= ST_MAX_AUDIO) return NULL;
    kb_sound *s = NULL;
    for (int i = 0; i < a->proj.naudio && !s; i++) {   /* a project audio: its trimmed part, as the game gets it */
        char mine[96];
        snprintf(mine, sizeof mine, "sounds/%s.wav", a->proj.audio[i].file);
        if (strcmp(mine, path)) continue;
        int n = 0;
        int16_t *pcm = st_audio_read(a->dir, &a->proj.audio[i], &n);
        if (!pcm) return NULL;
        s = calloc(1, sizeof *s);
        if (!s) { free(pcm); return NULL; }
        s->data = pcm;
        s->frames = (uint32_t)n;
        s->channels = 1;
        s->rate = ST_SOUND_RATE;
    }
    if (!s) {
        char full[1300], err[160];
        snprintf(full, sizeof full, "%s/%s", a->dir, path);
        s = kb_sound_load_wav_file(full, err, sizeof err);
        if (!s) return NULL;
    }
    snprintf(e->cache[e->ncache].file, sizeof e->cache[0].file, "%s", path);
    e->cache[e->ncache++].snd = s;
    return s;
}
static kb_sound *song_sample(void *ud, const char *path, char *err, size_t errlen) {
    kb_sound *s = sample_for((st_app *)ud, path);
    if (!s) snprintf(err, errlen, "cannot read %s", path);
    return s;
}
/* the samples a song uses belong to the editor's cache, not to the song */
static void free_song(kb_song *s) {
    if (!s) return;
    for (int k = 0; k < KB_SONG_TRACKS; k++) s->owned[k] = NULL;
    kb_song_free(s);
}

static uint64_t song_hash(const st_song *s) {
    uint64_t h = 1469598103934665603ull;
#define MIX(p, n) do { const unsigned char *b_ = (const unsigned char *)(p); for (size_t i_ = 0; i_ < (size_t)(n); i_++) { h ^= b_[i_]; h *= 1099511628211ull; } } while (0)
    MIX(&s->bpm, sizeof s->bpm);
    MIX(&s->beats_per_bar, sizeof s->beats_per_bar);
    MIX(&s->bars, sizeof s->bars);
    MIX(&s->ntempos, sizeof s->ntempos);
    MIX(s->tempo, sizeof s->tempo[0] * (size_t)s->ntempos);
    MIX(&s->loop, sizeof s->loop);
    MIX(&s->loop_start, sizeof s->loop_start);
    MIX(&s->loop_end, sizeof s->loop_end);
    MIX(&s->ntracks, sizeof s->ntracks);
    for (int k = 0; k < s->ntracks; k++) {
        const st_strack *t = &s->track[k];
        MIX(&t->inst, sizeof t->inst);
        MIX(&t->volume, sizeof t->volume);
        MIX(&t->pan, sizeof t->pan);
        MIX(&t->mute, sizeof t->mute);
        MIX(&t->solo, sizeof t->solo);
        MIX(&t->nnotes, sizeof t->nnotes);
        if (t->nnotes) MIX(t->notes, sizeof(st_snote) * (size_t)t->nnotes);
    }
#undef MIX
    return h;
}

/* the song as the engine plays it: solo mutes the other tracks */
static kb_song *build(st_app *a, const st_song *s, char *err, int errlen) {
    st_song tmp = *s;   /* shallow: only read */
    bool any_solo = false;
    for (int k = 0; k < s->ntracks; k++) any_solo |= s->track[k].solo;
    for (int k = 0; k < s->ntracks; k++) tmp.track[k].mute = s->track[k].mute || (any_solo && !s->track[k].solo);
    char *json = st_song_json(&a->proj, &tmp);
    if (!json) { snprintf(err, (size_t)errlen, "out of memory"); return NULL; }
    kb_song *k = kb_song_load_json(json, strlen(json), song_sample, a, err, (size_t)errlen);
    free(json);
    return k;
}

void st_song_stop(st_app *a) {
    st_songed *e = &a->se;
    if (e->ks) {
        kb_song_stop();
        free_song(e->ks);
        e->ks = NULL;
    }
    kb_song_metronome(false);
}

bool st_song_is_playing(const st_app *a) { return a->se.ks != NULL && kb_song_current() == a->se.ks; }

void st_song_play(st_app *a, bool from_cursor) {
    st_song *s = cur_song(a);
    if (!s) return;
    st_song_stop(a);
    char why[300];
    st_song_problems(&a->proj, s, why, sizeof why);
    if (why[0]) { st_app_message(a, true, "Cannot play %s", why); return; }
    char err[200];
    kb_song *k = build(a, s, err, sizeof err);
    if (!k) { st_app_message(a, true, "Cannot play the song: %s", err); return; }
    a->se.ks = k;
    a->se.ks_hash = song_hash(s);
    kb_song_metronome(a->se.metronome);
    kb_song_play(k, 1.0f, from_cursor ? (double)a->se.cursor / ST_SONG_PPQ : 0);
}

/* a change while it plays: the edited song takes over where the old one was */
static void sync_playing(st_app *a) {
    st_songed *e = &a->se;
    if (!e->ks) return;
    if (kb_song_current() != e->ks) { free_song(e->ks); e->ks = NULL; return; }   /* it ended */
    st_song *s = cur_song(a);
    if (!s) { st_song_stop(a); return; }
    uint64_t h = song_hash(s);
    if (h == e->ks_hash) return;
    char err[200];
    kb_song *k = build(a, s, err, sizeof err);
    if (!k) return;
    kb_song_swap(k);
    free_song(e->ks);
    e->ks = k;
    e->ks_hash = h;
}

static double playhead(st_app *a) { return st_song_is_playing(a) ? kb_song_beat() * ST_SONG_PPQ : -1; }

static void to_kb_inst(st_app *a, const st_instrument *in, kb_song_instrument *k) {
    memset(k, 0, sizeof *k);
    k->source = in->source;
    k->pulse = in->pulse / 100.0f;
    k->attack = in->attack / 1000.0f;
    k->decay = in->decay / 1000.0f;
    k->sustain = in->sustain / 100.0f;
    k->release = in->release / 1000.0f;
    k->slide = (float)in->slide;
    k->slide_time = in->slide_ms / 1000.0f;
    k->vibrato = in->vib_depth / 10.0f;
    k->vibrato_hz = in->vib_speed / 10.0f;
    k->vibrato_delay = in->vib_delay / 1000.0f;
    k->root = in->root;
    k->loop_start = (uint32_t)in->loop_start;
    k->loop_end = (uint32_t)in->loop_end;
    if (in->source == ST_SRC_SAMPLE) {
        for (int i = 0; i < a->proj.naudio; i++)
            if (!strcmp(a->proj.audio[i].name, in->sample)) {
                char path[96];
                snprintf(path, sizeof path, "sounds/%s.wav", a->proj.audio[i].file);
                k->sample = sample_for(a, path);
            }
        if (!k->sample) k->source = KB_SRC_SINE;   /* no sample yet: a plain tone so the key still sounds */
    }
}
static void audition(st_app *a, int pitch, int id, bool on) {
    st_strack *t = cur_track(a);
    if (!t) return;
    if (on) {
        kb_song_instrument k;
        to_kb_inst(a, &t->inst, &k);
        kb_song_note_on(&k, pitch, 100, t->volume / 100.0f, id);
    } else kb_song_note_off(id);
}

/* ------------------------------------------------------------------ geometry */
static int tick_x(const st_songed *e, int tick) { return g_roll.x + (int)((long)(tick - e->scroll_tick) * e->zoom / ST_SONG_PPQ); }
static int x_tick(const st_songed *e, int x) { return e->scroll_tick + (int)((long)(x - g_roll.x) * ST_SONG_PPQ / (e->zoom > 0 ? e->zoom : 1)); }
static int pitch_y(const st_songed *e, int pitch) { return g_roll.y + (e->top_pitch - pitch) * e->key_h; }
static int y_pitch(const st_songed *e, int y) { return e->top_pitch - (y - g_roll.y) / (e->key_h > 0 ? e->key_h : 1); }
static int snap_tick(const st_songed *e, int t) { return e->snap > 1 ? (t / e->snap) * e->snap : t; }

bool st_songed_point(const st_app *a, int tick, int pitch, int *x, int *y) {
    const st_songed *e = &a->se;
    if (!e->zoom || !e->key_h) return false;
    int xx = tick_x(e, tick), yy = pitch_y(e, pitch) + e->key_h / 2;
    if (x) *x = xx;
    if (y) *y = yy;
    return xx >= g_roll.x && xx < g_roll.x + g_roll.w && yy >= g_roll.y && yy < g_roll.y + g_roll.h;
}

static void note_name(int pitch, char *out, size_t cap) { snprintf(out, cap, "%s%d", NOTE_NAMES[pitch % 12], pitch / 12 - 1); }
static bool black_key(int pitch) { int n = pitch % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }

/* ------------------------------------------------------------------ editing commands */
static void select_all(st_app *a) {
    st_strack *t = cur_track(a);
    if (!t || !sel_fit(a, t->nnotes)) return;
    for (int i = 0; i < t->nnotes; i++) a->se.sel[i] = 1;
}
static void copy_sel(st_app *a, bool cut) {
    st_strack *t = cur_track(a);
    if (!t) return;
    int n = sel_count(a, t);
    if (!n) { st_app_message(a, true, "Select notes first (click or drag a box with Shift)"); return; }
    st_snote *c = malloc(sizeof *c * (size_t)n);
    if (!c) return;
    int first = -1, end = 0, k = 0;
    for (int i = 0; i < t->nnotes; i++)
        if (is_sel(a, i)) {
            c[k++] = t->notes[i];
            if (first < 0 || t->notes[i].start < first) first = t->notes[i].start;
            if (t->notes[i].start + t->notes[i].len > end) end = t->notes[i].start + t->notes[i].len;
        }
    for (int i = 0; i < n; i++) c[i].start -= first;
    free(a->se.clip);
    a->se.clip = c;
    a->se.nclip = n;
    a->se.clip_span = end - first;
    if (cut) {
        st_app_change(a);
        t = cur_track(a);
        for (int i = t->nnotes - 1; i >= 0; i--) if (is_sel(a, i)) delete_note(a, t, i);
    }
    st_app_message(a, false, "%s %d note%s", cut ? "Cut" : "Copied", n, n == 1 ? "" : "s");
}
static void paste(st_app *a) {
    st_strack *t = cur_track(a);
    if (!t || !a->se.nclip) { st_app_message(a, true, "Nothing copied yet"); return; }
    st_app_change(a);
    t = cur_track(a);
    sel_none(a);
    for (int i = 0; i < a->se.nclip; i++) {
        const st_snote *n = &a->se.clip[i];
        int k = add_note(a, t, a->se.cursor + n->start, n->len, n->pitch, n->vel);
        if (k >= 0) a->se.sel[k] = 1;
    }
    a->se.cursor += a->se.clip_span;   /* paste again: right after */
}
static void delete_sel(st_app *a) {
    st_strack *t = cur_track(a);
    if (!t || !sel_count(a, t)) return;
    st_app_change(a);
    t = cur_track(a);
    for (int i = t->nnotes - 1; i >= 0; i--) if (is_sel(a, i)) delete_note(a, t, i);
}
static void nudge(st_app *a, int dt, int dp) {
    st_strack *t = cur_track(a);
    st_song *s = cur_song(a);
    if (!t || !sel_count(a, t)) return;
    for (int i = 0; i < t->nnotes; i++)   /* nothing moves if one would leave the song */
        if (is_sel(a, i) && (t->notes[i].start + dt < 0 || t->notes[i].start + dt >= st_song_length(s) || t->notes[i].pitch + dp < 0 ||
                             t->notes[i].pitch + dp > 127)) return;
    st_app_change(a);
    t = cur_track(a);
    for (int i = 0; i < t->nnotes; i++)
        if (is_sel(a, i)) { t->notes[i].start += dt; t->notes[i].pitch += dp; }
    sort_with_sel(a, t);
}

/* Copy bars / Paste bars / Clear bars on the arrangement: every track at once */
static void bars_range(st_app *a, int *from, int *to) {
    *from = a->se.arr_from < a->se.arr_to ? a->se.arr_from : a->se.arr_to;
    *to = a->se.arr_from < a->se.arr_to ? a->se.arr_to : a->se.arr_from;
}
static void bars_copy(st_app *a) {
    st_song *s = cur_song(a);
    int from, to;
    bars_range(a, &from, &to);
    if (!s || from < 0 || to <= from) { st_app_message(a, true, "Drag across the bars on the strip above the roll first"); return; }
    for (int k = 0; k < ST_SONG_TRACKS; k++) { free(a->se.bars_clip[k]); a->se.bars_clip[k] = NULL; a->se.bars_n[k] = 0; }
    for (int k = 0; k < s->ntracks; k++) {
        const st_strack *t = &s->track[k];
        int n = 0;
        for (int i = 0; i < t->nnotes; i++) n += t->notes[i].start >= from && t->notes[i].start < to;
        if (!n) continue;
        a->se.bars_clip[k] = malloc(sizeof(st_snote) * (size_t)n);
        if (!a->se.bars_clip[k]) return;
        for (int i = 0; i < t->nnotes; i++)
            if (t->notes[i].start >= from && t->notes[i].start < to) {
                st_snote c = t->notes[i];
                c.start -= from;
                if (c.start + c.len > to - from) c.len = to - from - c.start;   /* cut at the range's end */
                a->se.bars_clip[k][a->se.bars_n[k]++] = c;
            }
    }
    a->se.bars_span = to - from;
    st_app_message(a, false, "Copied %d bar%s of every track", (to - from) / (s->beats_per_bar * ST_SONG_PPQ),
                   (to - from) / (s->beats_per_bar * ST_SONG_PPQ) == 1 ? "" : "s");
}
static void bars_clear_range(st_song *s, int from, int to) {
    for (int k = 0; k < s->ntracks; k++) {
        st_strack *t = &s->track[k];
        for (int i = t->nnotes - 1; i >= 0; i--) if (t->notes[i].start >= from && t->notes[i].start < to) st_song_delete_note(t, i);
    }
}
static void bars_paste(st_app *a) {
    st_song *s = cur_song(a);
    if (!s || !a->se.bars_span) { st_app_message(a, true, "Copy bars first"); return; }
    st_app_change(a);
    s = cur_song(a);
    int bar = s->beats_per_bar * ST_SONG_PPQ;
    int at = a->se.cursor / bar * bar;   /* at the start of the cursor's bar */
    int need = (at + a->se.bars_span + bar - 1) / bar;
    if (need > s->bars) s->bars = clampi(need, 1, ST_SONG_MAX_BARS);   /* the song grows to hold them */
    bars_clear_range(s, at, at + a->se.bars_span);
    for (int k = 0; k < s->ntracks; k++)
        for (int i = 0; i < a->se.bars_n[k]; i++) {
            const st_snote *n = &a->se.bars_clip[k][i];
            st_song_add_note(&s->track[k], at + n->start, n->len, n->pitch, n->vel);
        }
    sel_none(a);
    a->se.cursor = at + a->se.bars_span;
    a->se.arr_from = at;
    a->se.arr_to = at + a->se.bars_span;
}
static void bars_clear(st_app *a) {
    int from, to;
    bars_range(a, &from, &to);
    if (from < 0 || to <= from) return;
    st_app_change(a);
    bars_clear_range(cur_song(a), from, to);
    sel_none(a);
}

/* ------------------------------------------------------------------ the keyboard */
static void handle_keys(st_app *a) {
    if (!a->song_focus) { a->nkeys = 0; return; }
    for (int i = 0; i < a->nkeys; i++) {
        int k = a->keys[i] & 0xff;
        bool shift = (a->keys[i] & ST_KEY_SHIFT) != 0;
        if (k == ST_KEY_SPACE) { if (st_song_is_playing(a)) st_song_stop(a); else st_song_play(a, true); }
        else if (k == ST_KEY_DELETE || k == ST_KEY_BACKSPACE) delete_sel(a);
        else if (k == ST_KEY_LEFT) nudge(a, -(a->se.snap > 1 ? a->se.snap : 1), 0);
        else if (k == ST_KEY_RIGHT) nudge(a, a->se.snap > 1 ? a->se.snap : 1, 0);
        else if (k == ST_KEY_UP) nudge(a, 0, shift ? 12 : 1);
        else if (k == ST_KEY_DOWN) nudge(a, 0, shift ? -12 : -1);
        else if (k == ST_KEY_SELECT_ALL) select_all(a);
        else if (k == ST_KEY_COPY) copy_sel(a, false);
        else if (k == ST_KEY_CUT) copy_sel(a, true);
        else if (k == ST_KEY_PASTE) paste(a);
    }
    a->nkeys = 0;
}

/* the computer keyboard as a piano: heard, and written down with Record */
static void piano(st_app *a) {
    st_songed *e = &a->se;
    unsigned held = a->song_focus && e->keys_on ? a->piano_keys : 0;
    unsigned down = held & ~e->piano_prev, up = e->piano_prev & ~held;
    e->piano_prev = held;
    st_strack *t = cur_track(a);
    st_song *s = cur_song(a);
    if (!t || !s) return;
    double ph = playhead(a);
    for (int k = 0; k < ST_PIANO_KEYS; k++) {
        int pitch = e->octave + k;
        if (pitch > 127) continue;
        if (down & (1u << k)) {
            audition(a, pitch, 2000 + k, true);
            if (e->record) {
                st_app_change_grouped(a);
                t = cur_track(a);
                if (ph >= 0) {   /* live: from the playhead, snapped; its length when the key comes up */
                    int at = clampi(snap_tick(e, (int)(ph + e->snap / 2.0)), 0, st_song_length(s) - 1);
                    e->rec_start[k] = at;
                    e->rec_note[k] = add_note(a, t, at, e->snap > 1 ? e->snap : 1, pitch, 100);
                } else {         /* step input: a grid step at the cursor, then on */
                    int len = e->snap > 1 ? e->snap : ST_SONG_PPQ / 4;
                    if (e->cursor < st_song_length(s)) add_note(a, t, e->cursor, len, pitch, 100);
                    bool chord = false;
                    for (int j = 0; j < ST_PIANO_KEYS; j++) chord |= j != k && (e->piano_prev & (1u << j)) && !(down & (1u << j));
                    if (!chord) e->cursor += len;   /* keys held together make a chord on one step */
                }
            }
        }
        if (up & (1u << k)) {
            audition(a, pitch, 2000 + k, false);
            if (e->record && e->rec_start[k] >= 0 && ph >= 0) {
                int end = snap_tick(e, (int)(ph + e->snap / 2.0));
                if (end <= e->rec_start[k]) end += st_song_length(s);   /* it looped meanwhile */
                int len = end - e->rec_start[k];
                if (len < 1) len = 1;
                for (int i = 0; i < t->nnotes; i++)   /* the note (its index may have moved as others were added) */
                    if (t->notes[i].start == e->rec_start[k] && t->notes[i].pitch == pitch) { t->notes[i].len = len; break; }
            }
            e->rec_start[k] = e->rec_note[k] = -1;
        }
    }
}

/* ------------------------------------------------------------------ drawing */
static mu_Color col(int r, int g, int b) { return mu_color(r, g, b, 255); }

static void draw_text(st_app *a, const char *s, int x, int y, mu_Color c) {
    mu_draw_text(&a->ui->mu, a->ui->font, s, -1, mu_vec2(x, y), c);
}

static void arrangement(st_app *a, st_song *s, mu_Rect r) {
    mu_Context *ctx = &a->ui->mu;
    st_songed *e = &a->se;
    g_arr = r;
    st_ui_register(a->ui, "Arrangement", r);
    mu_draw_rect(ctx, r, col(28, 25, 40));
    int len = st_song_length(s), bar = s->beats_per_bar * ST_SONG_PPQ;
    if (len <= 0) return;
    double per = (double)r.w / len;
    int from, to;
    bars_range(a, &from, &to);
    if (from >= 0 && to > from) mu_draw_rect(ctx, mu_rect(r.x + (int)(from * per), r.y, (int)((to - from) * per) + 1, r.h), col(70, 60, 120));
    for (int b = 0; b <= s->bars; b++) {
        int x = r.x + (int)(b * bar * per);
        mu_draw_rect(ctx, mu_rect(x, r.y, 1, r.h), b % 4 ? col(45, 40, 62) : col(70, 64, 96));
    }
    int lane = s->ntracks ? (r.h - px(a, 12)) / s->ntracks : 0;
    for (int k = 0; k < s->ntracks && lane > 0; k++) {
        const st_strack *t = &s->track[k];
        int y = r.y + px(a, 12) + k * lane;
        mu_Color c = k == e->track ? col(255, 170, 220) : col(150, 130, 200);
        for (int i = 0; i < t->nnotes; i++) {
            const st_snote *n = &t->notes[i];
            int x = r.x + (int)(n->start * per), w = (int)(n->len * per);
            int ny = y + (int)((127 - n->pitch) * (lane - 1) / 127);
            mu_draw_rect(ctx, mu_rect(x, ny, w > 0 ? w : 1, lane > 6 ? 2 : 1), c);
        }
    }
    for (int m = 0; m < s->nmarkers; m++) {
        int x = r.x + (int)(s->marker[m].tick * per);
        mu_draw_rect(ctx, mu_rect(x, r.y, 2, r.h), col(255, 220, 120));
        draw_text(a, s->marker[m].name, x + px(a, 3), r.y, col(255, 220, 120));
    }
    for (int m = 0; m < s->ntempos; m++) {   /* tempo changes: from below, with the new tempo */
        int x = r.x + (int)(s->tempo[m].tick * per);
        char t[16];
        snprintf(t, sizeof t, "%d", s->tempo[m].bpm);
        mu_draw_rect(ctx, mu_rect(x, r.y + r.h / 2, 2, r.h - r.h / 2), col(140, 210, 255));
        draw_text(a, t, x + px(a, 3), r.y + r.h - st_font_height(a->ui->font), col(140, 210, 255));
    }
    /* what the roll shows, and where it plays */
    int vx = r.x + (int)(e->scroll_tick * per), vw = (int)((x_tick(e, g_roll.x + g_roll.w) - e->scroll_tick) * per);
    mu_draw_box(ctx, mu_rect(vx, r.y, vw > 2 ? vw : 2, r.h), col(220, 210, 255));
    double ph = playhead(a);
    if (ph >= 0) mu_draw_rect(ctx, mu_rect(r.x + (int)(ph * per), r.y, 2, r.h), col(120, 255, 160));
    /* drag across bars to choose them; a click moves the cursor and the view there */
    mu_Id id = mu_get_id(ctx, "Arrangement", 11);
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    int t = clampi((int)((ctx->mouse_pos.x - r.x) / per), 0, len);
    int tb = (t + bar / 2) / bar * bar;
    if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT) {
        e->drag = DRAG_ARR;
        e->drag_tick = t / bar * bar;
        e->drag_moved = 0;
        a->song_focus = true;
    }
    if (e->drag == DRAG_ARR) {
        if (abs(tb - e->drag_tick) >= bar) {
            e->drag_moved = 1;
            e->arr_from = e->drag_tick;
            e->arr_to = tb;
        }
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) {
            if (!e->drag_moved) {
                e->cursor = clampi(t / bar * bar, 0, len - 1);
                e->arr_from = e->cursor;
                e->arr_to = e->cursor + bar;
                int span = x_tick(e, g_roll.x + g_roll.w) - e->scroll_tick;
                e->scroll_tick = clampi(e->cursor - span / 4, 0, len);
                e->scroll_tick = e->scroll_tick / bar * bar;
            }
            e->drag = DRAG_NONE;
        }
    }
}

static void ruler(st_app *a, st_song *s, mu_Rect r) {
    mu_Context *ctx = &a->ui->mu;
    st_songed *e = &a->se;
    g_ruler = r;
    st_ui_register(a->ui, "Song ruler", r);
    mu_draw_rect(ctx, r, col(34, 30, 48));
    mu_push_clip_rect(ctx, r);
    int len = st_song_length(s);
    if (s->loop) {
        int ls = s->loop_start, le = s->loop_end ? s->loop_end : len;
        mu_draw_rect(ctx, mu_rect(tick_x(e, ls), r.y + r.h - px(a, 5), tick_x(e, le) - tick_x(e, ls), px(a, 5)), col(110, 200, 140));
    }
    for (int b = e->scroll_tick / ST_SONG_PPQ; b * ST_SONG_PPQ <= len; b++) {
        int x = tick_x(e, b * ST_SONG_PPQ);
        if (x > r.x + r.w) break;
        bool bar = b % s->beats_per_bar == 0;
        mu_draw_rect(ctx, mu_rect(x, r.y + (bar ? 0 : r.h / 2), 1, bar ? r.h : r.h / 2), col(110, 100, 150));
        if (bar) {
            char t[16];
            snprintf(t, sizeof t, "%d", b / s->beats_per_bar + 1);
            draw_text(a, t, x + px(a, 3), r.y + px(a, 1), col(200, 190, 230));
        }
    }
    for (int m = 0; m < s->nmarkers; m++) {
        int x = tick_x(e, s->marker[m].tick);
        mu_draw_rect(ctx, mu_rect(x, r.y, 2, r.h), col(255, 220, 120));
    }
    mu_draw_rect(ctx, mu_rect(tick_x(e, e->cursor) - 1, r.y, 3, r.h), col(255, 140, 200));
    mu_pop_clip_rect(ctx);
    /* click: the cursor; drag: the loop */
    mu_Id id = mu_get_id(ctx, "Song ruler", 10);
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    int t = clampi(x_tick(e, ctx->mouse_pos.x), 0, len);
    if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT) {
        e->drag = DRAG_LOOP;
        e->drag_tick = snap_tick(e, t);
        e->drag_moved = 0;
        a->song_focus = true;
    }
    if (e->drag == DRAG_LOOP) {
        int t2 = snap_tick(e, t + (e->snap > 1 ? e->snap / 2 : 0));
        if (abs(t2 - e->drag_tick) >= (e->snap > 1 ? e->snap : 1) && t2 != e->drag_tick) {
            if (!e->drag_moved) st_app_change(a);
            s = cur_song(a);
            e->drag_moved = 1;
            int lo = e->drag_tick < t2 ? e->drag_tick : t2, hi = e->drag_tick < t2 ? t2 : e->drag_tick;
            s->loop = true;
            s->loop_start = clampi(lo, 0, len - 1);
            s->loop_end = clampi(hi, s->loop_start + 1, len);
            if (s->loop_end == len) s->loop_end = 0;
            a->last_change = a->now;
        }
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) {
            if (!e->drag_moved) {
                e->cursor = clampi(e->drag_tick, 0, len - 1);
                if (st_song_is_playing(a)) kb_song_jump((double)e->cursor / ST_SONG_PPQ);
            }
            e->drag = DRAG_NONE;
        }
    }
}

static void piano_keys(st_app *a, mu_Rect r) {
    mu_Context *ctx = &a->ui->mu;
    st_songed *e = &a->se;
    g_keys = r;
    st_ui_register(a->ui, "Piano keys", r);
    mu_push_clip_rect(ctx, r);
    for (int p = e->top_pitch; p >= 0; p--) {
        int y = pitch_y(e, p);
        if (y > r.y + r.h) break;
        bool held = p >= e->octave && p < e->octave + ST_PIANO_KEYS && ((e->piano_prev >> (p - e->octave)) & 1u);
        mu_Color c = held ? col(255, 170, 220) : black_key(p) ? col(40, 36, 52) : col(225, 222, 235);
        mu_draw_rect(ctx, mu_rect(r.x, y, r.w, e->key_h - 1), c);
        if (p % 12 == 0 && e->key_h >= 8) {
            char t[16];
            note_name(p, t, sizeof t);
            draw_text(a, t, r.x + px(a, 3), y + (e->key_h - st_font_height(a->ui->font)) / 2, col(60, 50, 90));
        }
    }
    mu_pop_clip_rect(ctx);
    /* a click plays the note */
    mu_Id id = mu_get_id(ctx, "Piano keys", 10);
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT) {
        e->drag = DRAG_KEY;
        e->drag_pitch = clampi(y_pitch(e, ctx->mouse_pos.y), 0, 127);
        audition(a, e->drag_pitch, 1000, true);
        a->song_focus = true;
    }
    if (e->drag == DRAG_KEY && !(ctx->mouse_down & MU_MOUSE_LEFT)) {
        audition(a, e->drag_pitch, 1000, false);
        e->drag = DRAG_NONE;
    }
}

static void roll(st_app *a, st_song *s, mu_Rect r) {
    mu_Context *ctx = &a->ui->mu;
    st_songed *e = &a->se;
    st_strack *t = cur_track(a);
    g_roll = r;
    st_ui_register(a->ui, "Piano roll", r);
    int len = st_song_length(s);
    /* wheel: up and down the notes (Shift or a sideways swipe: along the song) */
    if (mu_mouse_over(ctx, r) && (ctx->scroll_delta.x || ctx->scroll_delta.y)) {
        bool sideways = ctx->scroll_delta.x != 0 || (ctx->key_down & MU_KEY_SHIFT);
        if (sideways) e->scroll_tick += (ctx->scroll_delta.x ? ctx->scroll_delta.x : ctx->scroll_delta.y) * ST_SONG_PPQ / (e->zoom ? e->zoom : 1);
        else e->top_pitch -= ctx->scroll_delta.y / (e->key_h ? e->key_h : 1);
        ctx->scroll_delta = mu_vec2(0, 0);
        ctx->scroll_target = NULL;
    }
    int rows = r.h / (e->key_h ? e->key_h : 1);
    e->top_pitch = clampi(e->top_pitch, rows - 1 < 127 ? rows - 1 : 127, 127);
    int span = x_tick(e, r.x + r.w) - e->scroll_tick;
    e->scroll_tick = clampi(e->scroll_tick, 0, len > span / 2 ? len - span / 2 : 0);
    double ph = playhead(a);
    if (e->follow && ph >= 0 && (ph < e->scroll_tick || ph > e->scroll_tick + span * 9 / 10)) e->scroll_tick = (int)ph / ST_SONG_PPQ * ST_SONG_PPQ;

    mu_push_clip_rect(ctx, r);
    mu_draw_rect(ctx, r, col(30, 27, 42));
    for (int p = e->top_pitch; p >= 0; p--) {
        int y = pitch_y(e, p);
        if (y > r.y + r.h) break;
        if (black_key(p)) mu_draw_rect(ctx, mu_rect(r.x, y, r.w, e->key_h), col(25, 22, 35));
        if (p % 12 == 0) mu_draw_rect(ctx, mu_rect(r.x, y + e->key_h - 1, r.w, 1), col(60, 54, 84));
    }
    if (s->loop) {   /* outside the loop is darker */
        int le = s->loop_end ? s->loop_end : len;
        if (s->loop_start > 0) mu_draw_rect(ctx, mu_rect(r.x, r.y, tick_x(e, s->loop_start) - r.x, r.h), mu_color(0, 0, 0, 60));
        if (le < len) mu_draw_rect(ctx, mu_rect(tick_x(e, le), r.y, r.w, r.h), mu_color(0, 0, 0, 60));
    }
    int step = e->snap > 1 ? e->snap : ST_SONG_PPQ / 4;
    for (int tk = e->scroll_tick / step * step; tk <= len; tk += step) {
        int x = tick_x(e, tk);
        if (x > r.x + r.w) break;
        bool bar = tk % (s->beats_per_bar * ST_SONG_PPQ) == 0, beat = tk % ST_SONG_PPQ == 0;
        mu_draw_rect(ctx, mu_rect(x, r.y, 1, r.h), bar ? col(92, 84, 128) : beat ? col(58, 52, 80) : col(40, 36, 56));
    }
    mu_draw_rect(ctx, mu_rect(tick_x(e, len), r.y, r.w, r.h), col(18, 16, 26));   /* past the end */
    /* the other tracks, faintly */
    for (int k = 0; k < s->ntracks; k++) {
        if (k == e->track) continue;
        const st_strack *o = &s->track[k];
        for (int i = 0; i < o->nnotes; i++) {
            const st_snote *n = &o->notes[i];
            int x = tick_x(e, n->start), w = tick_x(e, n->start + n->len) - x;
            if (x > r.x + r.w || x + w < r.x) continue;
            mu_draw_rect(ctx, mu_rect(x, pitch_y(e, n->pitch) + 1, w > 1 ? w - 1 : 1, e->key_h - 2), col(70, 64, 100));
        }
    }
    /* this track's notes: brighter with velocity; selected ones outlined */
    if (t)
        for (int i = 0; i < t->nnotes; i++) {
            const st_snote *n = &t->notes[i];
            int x = tick_x(e, n->start), w = tick_x(e, n->start + n->len) - x, y = pitch_y(e, n->pitch);
            if (x > r.x + r.w || x + w < r.x || y > r.y + r.h || y + e->key_h < r.y) continue;
            int v = 120 + n->vel;
            mu_draw_rect(ctx, mu_rect(x, y, w > 2 ? w - 1 : 2, e->key_h - 1), col(v > 255 ? 255 : v, 110 + n->vel / 2, 200));
            if (is_sel(a, i)) mu_draw_box(ctx, mu_rect(x, y, w > 2 ? w - 1 : 2, e->key_h - 1), col(255, 255, 255));
        }
    if (e->drag == DRAG_BOX) {
        int x0 = tick_x(e, e->box_t0), y0 = pitch_y(e, e->box_p0);
        int x1 = ctx->mouse_pos.x, y1 = ctx->mouse_pos.y;
        mu_draw_box(ctx, mu_rect(x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1, abs(x1 - x0), abs(y1 - y0)), col(255, 220, 120));
    }
    mu_draw_rect(ctx, mu_rect(tick_x(e, e->cursor), r.y, 1, r.h), col(255, 140, 200));
    if (ph >= 0) mu_draw_rect(ctx, mu_rect(tick_x(e, (int)ph), r.y, 2, r.h), col(120, 255, 160));
    mu_pop_clip_rect(ctx);

    if (!t) return;
    /* the mouse */
    mu_Id id = mu_get_id(ctx, "Piano roll", 10);
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    int mt = x_tick(e, ctx->mouse_pos.x), mp = clampi(y_pitch(e, ctx->mouse_pos.y), 0, 127);
    bool shift = (ctx->key_down & MU_KEY_SHIFT) != 0;
    if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_RIGHT) {   /* right-click deletes */
        a->song_focus = true;
        int hit = st_song_note_at(t, mt, mp);
        if (hit >= 0) {
            if (is_sel(a, hit) && sel_count(a, t) > 1) delete_sel(a);
            else { st_app_change(a); t = cur_track(a); delete_note(a, t, hit); }
        }
    }
    if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT && mt < len) {
        a->song_focus = true;
        int hit = st_song_note_at(t, mt, mp);
        e->drag_x = ctx->mouse_pos.x;
        e->drag_y = ctx->mouse_pos.y;
        e->drag_moved = 0;
        if (hit >= 0) {
            const st_snote *n = &t->notes[hit];
            int right = tick_x(e, n->start + n->len);
            if (shift) {   /* Shift-click: in or out of the selection */
                if (sel_fit(a, t->nnotes)) a->se.sel[hit] = !a->se.sel[hit];
            } else {
                if (!is_sel(a, hit)) { sel_none(a); if (sel_fit(a, t->nnotes)) a->se.sel[hit] = 1; }
                e->drag = ctx->mouse_pos.x >= right - px(a, 5) ? DRAG_RESIZE : DRAG_MOVE;
                e->drag_note = hit;
                e->drag_tick = n->start;
                e->drag_pitch = n->pitch;
                e->drag_len = n->len;
                audition(a, n->pitch, 1001, true);
            }
        } else if (shift) {
            e->drag = DRAG_BOX;
            e->box_t0 = mt;
            e->box_p0 = mp;
        } else {   /* a new note */
            st_app_change(a);
            t = cur_track(a);
            sel_none(a);
            int start = snap_tick(e, mt);
            int k = add_note(a, t, start, e->last_len, mp, 100);
            if (k >= 0) {
                e->drag = DRAG_DRAW;
                e->drag_note = k;
                e->drag_tick = start;
                e->drag_pitch = mp;
                a->se.sel[k] = 1;
                audition(a, mp, 1001, true);
            } else st_app_message(a, true, "A track holds up to %d notes", ST_SONG_MAX_NOTES);
        }
    }
    if (e->drag == DRAG_DRAW || e->drag == DRAG_RESIZE) {
        int k = e->drag_note;
        if (k >= 0 && k < t->nnotes) {
            int end = e->snap > 1 ? (mt + e->snap - 1) / e->snap * e->snap : mt + 1;
            int len2 = end - t->notes[k].start;
            int minlen = e->snap > 1 ? e->snap : 1;
            if (e->drag == DRAG_DRAW && abs(ctx->mouse_pos.x - e->drag_x) < px(a, 4)) len2 = e->last_len;   /* a click alone */
            if (len2 < minlen) len2 = minlen;
            if (t->notes[k].start + len2 > len) len2 = len - t->notes[k].start;
            if (len2 != t->notes[k].len) {
                if (e->drag == DRAG_RESIZE && !e->drag_moved) { st_app_change(a); t = cur_track(a); }
                e->drag_moved = 1;
                t->notes[k].len = len2 < 1 ? 1 : len2;
                a->last_change = a->now;
            }
        }
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) {
            if (k >= 0 && k < t->nnotes) e->last_len = t->notes[k].len;
            audition(a, 0, 1001, false);
            e->drag = DRAG_NONE;
        }
    }
    if (e->drag == DRAG_MOVE) {
        int k = e->drag_note;
        if (k >= 0 && k < t->nnotes) {
            int dt = snap_tick(e, x_tick(e, ctx->mouse_pos.x) - x_tick(e, e->drag_x) + (e->snap > 1 ? e->snap / 2 : 0));
            if (e->snap > 1) dt = (int)floor((double)(x_tick(e, ctx->mouse_pos.x) - x_tick(e, e->drag_x)) / e->snap + 0.5) * e->snap;
            int dp = y_pitch(e, ctx->mouse_pos.y) - y_pitch(e, e->drag_y);
            int want_t = e->drag_tick + dt, want_p = e->drag_pitch + dp;
            int now_dt = want_t - t->notes[k].start, now_dp = want_p - t->notes[k].pitch;
            if (now_dt || now_dp) {
                bool ok = true;
                for (int i = 0; i < t->nnotes && ok; i++)
                    if (is_sel(a, i))
                        ok = t->notes[i].start + now_dt >= 0 && t->notes[i].start + now_dt < len && t->notes[i].pitch + now_dp >= 0 &&
                             t->notes[i].pitch + now_dp <= 127;
                if (ok) {
                    if (!e->drag_moved) {
                        st_app_change(a);
                        t = cur_track(a);
                    }
                    e->drag_moved = 1;
                    for (int i = 0; i < t->nnotes; i++)
                        if (is_sel(a, i)) { t->notes[i].start += now_dt; t->notes[i].pitch += now_dp; }
                    if (now_dp) { audition(a, 0, 1001, false); audition(a, t->notes[k].pitch, 1001, true); }
                    a->last_change = a->now;
                }
            }
        }
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) {
            sort_with_sel(a, t);
            audition(a, 0, 1001, false);
            e->drag = DRAG_NONE;
        }
    }
    if (e->drag == DRAG_BOX && !(ctx->mouse_down & MU_MOUSE_LEFT)) {
        int t0 = e->box_t0 < mt ? e->box_t0 : mt, t1 = e->box_t0 < mt ? mt : e->box_t0;
        int p0 = e->box_p0 < mp ? e->box_p0 : mp, p1 = e->box_p0 < mp ? mp : e->box_p0;
        if (sel_fit(a, t->nnotes))
            for (int i = 0; i < t->nnotes; i++) {
                const st_snote *n = &t->notes[i];
                if (n->start < t1 && n->start + n->len > t0 && n->pitch >= p0 && n->pitch <= p1) a->se.sel[i] = 1;
            }
        e->drag = DRAG_NONE;
    }
}

static void velocity_lane(st_app *a, mu_Rect r) {
    mu_Context *ctx = &a->ui->mu;
    st_songed *e = &a->se;
    st_strack *t = cur_track(a);
    g_vel = r;
    st_ui_register(a->ui, "Velocity lane", r);
    mu_draw_rect(ctx, r, col(26, 23, 36));
    if (!t) return;
    mu_push_clip_rect(ctx, r);
    for (int i = 0; i < t->nnotes; i++) {
        const st_snote *n = &t->notes[i];
        int x = tick_x(e, n->start);
        if (x < r.x - 4 || x > r.x + r.w) continue;
        int h = n->vel * (r.h - 2) / 127;
        mu_draw_rect(ctx, mu_rect(x, r.y + r.h - h, px(a, 3), h), is_sel(a, i) ? col(255, 255, 255) : col(255, 170, 220));
    }
    mu_pop_clip_rect(ctx);
    /* drag on a note's bar: its velocity (with the selection: all of them, by the same amount) */
    mu_Id id = mu_get_id(ctx, "Velocity lane", 13);
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT) {
        a->song_focus = true;
        int best = -1, bd = px(a, 6);
        for (int i = 0; i < t->nnotes; i++) {
            int d = abs(tick_x(e, t->notes[i].start) - ctx->mouse_pos.x);
            if (d <= bd) { bd = d; best = i; }
        }
        if (best >= 0) {
            st_app_change(a);
            t = cur_track(a);
            e->drag = DRAG_VEL;
            e->drag_note = best;
            if (!is_sel(a, best)) { sel_none(a); if (sel_fit(a, t->nnotes)) a->se.sel[best] = 1; }
        }
    }
    if (e->drag == DRAG_VEL) {
        int v = clampi((r.y + r.h - ctx->mouse_pos.y) * 127 / (r.h > 2 ? r.h - 2 : 1), 1, 127);
        int k = e->drag_note;
        if (k >= 0 && k < t->nnotes && v != t->notes[k].vel) {
            int dv = v - t->notes[k].vel;
            for (int i = 0; i < t->nnotes; i++) if (is_sel(a, i)) t->notes[i].vel = clampi(t->notes[i].vel + dv, 1, 127);
            a->last_change = a->now;
        }
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) e->drag = DRAG_NONE;
    }
}

/* ------------------------------------------------------------------ the panels */
static void track_list(st_app *a, st_song *s, int w) {
    mu_Context *ctx = &a->ui->mu;
    st_songed *e = &a->se;
    st_heading(a->ui, "Tracks");
    int bw = px(a, 30);
    for (int k = 0; k < s->ntracks; k++) {
        st_strack *t = &s->track[k];
        char l[120];
        mu_layout_row(ctx, 3, (int[]){ w - 2 * bw - 2 * ctx->style->spacing, bw, bw }, 0);
        snprintf(l, sizeof l, "%s · %s##trk%d", t->name[0] ? t->name : "(no name)", st_source_names[t->inst.source], k);
        if (st_button_on(a->ui, l, k == e->track)) {
            if (e->track != k) sel_none(a);
            e->track = k;
        }
        snprintf(l, sizeof l, "M##mute%d", k);
        if (st_button_on(a->ui, l, t->mute)) { st_app_change(a); s = cur_song(a); s->track[k].mute = !s->track[k].mute; }
        snprintf(l, sizeof l, "S##solo%d", k);
        if (st_button_on(a->ui, l, t->solo)) { st_app_change(a); s = cur_song(a); s->track[k].solo = !s->track[k].solo; }
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (s->ntracks < ST_SONG_TRACKS && st_button(a->ui, "+ Track")) {
        st_app_change(a);
        s = cur_song(a);
        char nm[ST_NAME_MAX];
        static const char *const names[] = { "Lead", "Bass", "Chords", "Drums", "Pad", "Arp", "Echo", "Extra" };
        snprintf(nm, sizeof nm, "%s", names[s->ntracks % 8]);
        static const int srcs[] = { ST_SRC_SQUARE, ST_SRC_TRIANGLE, ST_SRC_SAW, ST_SRC_NOISE, ST_SRC_SINE, ST_SRC_SQUARE, ST_SRC_SAW, ST_SRC_TRIANGLE };
        int k = st_song_add_track(s, nm, srcs[s->ntracks % 8]);
        if (k >= 0) { e->track = k; sel_none(a); }
    }
}

static void instrument_panel(st_app *a, st_strack *t) {
    mu_Context *ctx = &a->ui->mu;
    st_instrument *in = &t->inst;
    st_heading(a->ui, "Instrument");
    mu_layout_row(ctx, 2, (int[]){ st_label_w(a), -1 }, 0);
    mu_label(ctx, "Name");
    st_inline_text(a, "Track name", t->name, ST_NAME_MAX);
    int bw = (st_ui_px(a->ui, 300) - 2 * ctx->style->spacing) / 3;
    for (int row = 0; row < 2; row++) {
        mu_layout_row(ctx, 3, (int[]){ bw, bw, bw }, 0);
        for (int i = row * 3; i < row * 3 + 3; i++) {
            char l[48];
            snprintf(l, sizeof l, "%s##src", st_source_names[i]);
            if (st_button_on(a->ui, l, in->source == i) && in->source != i) {
                st_app_change(a);
                t = cur_track(a);
                in = &t->inst;
                char keep[ST_NAME_MAX];
                snprintf(keep, sizeof keep, "%s", in->sample);
                st_instrument_defaults(in, i);
                snprintf(in->sample, sizeof in->sample, "%s", keep);
            }
        }
    }
    if (in->source == ST_SRC_SQUARE) {
        mu_layout_row(ctx, 3, (int[]){ st_label_w(a), px(a, 70), -1 }, 0);
        mu_label(ctx, "Pulse width");
        st_number_field(a, "pulse##inst", &in->pulse, 5, 95);
        st_note(a, "% (50: a plain square; less: thinner)");
    }
    if (in->source == ST_SRC_SAMPLE) {
        mu_layout_row(ctx, 2, (int[]){ st_label_w(a), -1 }, 0);
        mu_label(ctx, "Sample");
        char l[120];
        snprintf(l, sizeof l, "%s##samplemenu", in->sample[0] ? in->sample : "(choose an audio file)");
        if (st_button(a->ui, l)) mu_open_popup(ctx, "Sample menu");
        if (mu_begin_popup(ctx, "Sample menu")) {
            for (int i = 0; i < a->proj.naudio; i++) {
                snprintf(l, sizeof l, "%s##smp%d", a->proj.audio[i].name, i);
                mu_layout_row(ctx, 1, (int[]){ px(a, 240) }, 0);
                if (st_button_on(a->ui, l, !strcmp(in->sample, a->proj.audio[i].name))) {
                    st_app_change(a);
                    t = cur_track(a);
                    in = &t->inst;
                    snprintf(in->sample, sizeof in->sample, "%s", a->proj.audio[i].name);
                    in->root = a->proj.audio[i].root;             /* the audio's own note and loop come with it */
                    in->loop_start = a->proj.audio[i].loop_start;
                    in->loop_end = a->proj.audio[i].loop_end;
                    mu_get_current_container(ctx)->open = 0;
                }
            }
            if (!a->proj.naudio) { mu_layout_row(ctx, 1, (int[]){ px(a, 240) }, 0); mu_label(ctx, "Import audio first (Audio files)"); }
            mu_end_popup(ctx);
        }
        mu_layout_row(ctx, 3, (int[]){ st_label_w(a), px(a, 70), -1 }, 0);
        mu_label(ctx, "Root note");
        st_number_field(a, "root##inst", &in->root, 0, 127);
        char nn[16];
        note_name(in->root, nn, sizeof nn);
        char rn[80];
        snprintf(rn, sizeof rn, "%s: the note it is recorded at", nn);
        st_note(a, rn);
        mu_layout_row(ctx, 4, (int[]){ st_label_w(a), px(a, 80), px(a, 80), -1 }, 0);
        mu_label(ctx, "Loop");
        st_number_field(a, "loop_start##inst", &in->loop_start, 0, 100000000);
        st_number_field(a, "loop_end##inst", &in->loop_end, 0, 100000000);
        st_note(a, "sample frames (22,050 a second); equal: no loop");
    }
    mu_layout_row(ctx, 5, (int[]){ st_label_w(a), px(a, 56), px(a, 56), px(a, 56), px(a, 56) }, 0);
    mu_label(ctx, "Envelope");
    st_number_field(a, "attack##inst", &in->attack, 0, 10000);
    st_number_field(a, "decay##inst", &in->decay, 0, 10000);
    st_number_field(a, "sustain##inst", &in->sustain, 0, 100);
    st_number_field(a, "release##inst", &in->release, 0, 10000);
    mu_layout_row(ctx, 2, (int[]){ st_label_w(a), -1 }, 0);
    mu_label(ctx, "");
    st_note(a, "attack, decay (ms), sustain (%), release (ms)");
    mu_layout_row(ctx, 4, (int[]){ st_label_w(a), px(a, 56), px(a, 56), -1 }, 0);
    mu_label(ctx, "Slide in");
    st_number_field(a, "slide##inst", &in->slide, -48, 48);
    st_number_field(a, "slide_ms##inst", &in->slide_ms, 0, 10000);
    st_note(a, "semitones, ms");
    mu_layout_row(ctx, 5, (int[]){ st_label_w(a), px(a, 56), px(a, 56), px(a, 56), -1 }, 0);
    mu_label(ctx, "Vibrato");
    st_number_field(a, "vib_depth##inst", &in->vib_depth, 0, 120);
    st_number_field(a, "vib_speed##inst", &in->vib_speed, 0, 500);
    st_number_field(a, "vib_delay##inst", &in->vib_delay, 0, 10000);
    st_note(a, "0.1 st, 0.1 Hz, ms");
    mu_layout_row(ctx, 5, (int[]){ st_label_w(a), px(a, 56), px(a, 40), px(a, 56), -1 }, 0);
    mu_label(ctx, "Volume, pan");
    st_number_field(a, "volume##trk", &t->volume, 0, 100);
    st_note(a, "%");
    st_number_field(a, "pan##trk", &t->pan, -100, 100);
    st_note(a, "-100 left, 100 right");
    st_song *s = cur_song(a);
    int k = a->se.track;
    mu_layout_row(ctx, 3, (int[]){ px(a, 96), px(a, 96), -1 }, 0);
    if (st_button(a->ui, "Move up##trk") && k > 0) { st_app_change(a); st_song_move_track(cur_song(a), k, -1); a->se.track--; }
    if (st_button(a->ui, "Move down##trk") && k + 1 < s->ntracks) { st_app_change(a); st_song_move_track(cur_song(a), k, 1); a->se.track++; }
    if (st_button(a->ui, "Delete track")) {
        if (s->ntracks <= 1) st_app_message(a, true, "A song keeps at least one track");
        else { st_app_change(a); st_song_delete_track(cur_song(a), k); if (a->se.track > 0) a->se.track--; sel_none(a); }
    }
}

static void markers_panel(st_app *a, st_song *s) {
    mu_Context *ctx = &a->ui->mu;
    st_heading(a->ui, "Markers");
    st_note(a, "Named places: scripts jump to them (kb.song_jump(\"chorus\"))");
    for (int m = 0; m < s->nmarkers; m++) {
        char key[40];
        mu_layout_row(ctx, 4, (int[]){ px(a, 120), px(a, 60), px(a, 44), -1 }, 0);
        snprintf(key, sizeof key, "Marker name %d", m);
        st_inline_text(a, key, s->marker[m].name, ST_NAME_MAX);
        char t[32];
        int bar = s->beats_per_bar * ST_SONG_PPQ;
        snprintf(t, sizeof t, "bar %d", s->marker[m].tick / bar + 1);
        st_note(a, t);
        snprintf(key, sizeof key, "Go##mk%d", m);
        if (st_button(a->ui, key)) {
            a->se.cursor = s->marker[m].tick;
            a->se.scroll_tick = s->marker[m].tick / bar * bar;
            if (st_song_is_playing(a)) kb_song_jump((double)a->se.cursor / ST_SONG_PPQ);
        }
        snprintf(key, sizeof key, "Delete##mk%d", m);
        if (st_button(a->ui, key)) {
            st_app_change(a);
            s = cur_song(a);
            memmove(&s->marker[m], &s->marker[m + 1], sizeof s->marker[0] * (size_t)(s->nmarkers - m - 1));
            s->nmarkers--;
            break;
        }
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (s->nmarkers < ST_SONG_MARKERS && st_button(a->ui, "+ Marker at the cursor")) {
        st_app_change(a);
        s = cur_song(a);
        st_marker *mk = &s->marker[s->nmarkers++];
        static const char *const names[] = { "intro", "verse", "chorus", "bridge", "outro" };
        snprintf(mk->name, sizeof mk->name, "%s", s->nmarkers <= 5 ? names[s->nmarkers - 1] : "part");
        if (s->nmarkers > 5) snprintf(mk->name, sizeof mk->name, "part %d", s->nmarkers);
        mk->tick = a->se.cursor;
    }
}

static void tempos_panel(st_app *a, st_song *s) {
    mu_Context *ctx = &a->ui->mu;
    char key[40], t[64];
    st_heading(a->ui, "Tempo changes");
    st_note(a, s->ntempos ? "From there on it plays at that tempo:" : "Places where it gets faster or slower");
    int bar = s->beats_per_bar * ST_SONG_PPQ;
    for (int m = 0; m < s->ntempos; m++) {
        mu_layout_row(ctx, 5, (int[]){ px(a, 120), px(a, 60), px(a, 60), px(a, 44), -1 }, 0);
        snprintf(t, sizeof t, "bar %d, beat %d", s->tempo[m].tick / bar + 1, s->tempo[m].tick % bar / ST_SONG_PPQ + 1);
        st_note(a, t);
        snprintf(key, sizeof key, "Tempo at %d", m);
        st_number_field(a, key, &s->tempo[m].bpm, 20, 400);
        s = cur_song(a);
        st_note(a, "a minute");
        snprintf(key, sizeof key, "Go##tc%d", m);
        if (st_button(a->ui, key)) {
            a->se.cursor = s->tempo[m].tick;
            a->se.scroll_tick = s->tempo[m].tick / bar * bar;
            if (st_song_is_playing(a)) kb_song_jump((double)a->se.cursor / ST_SONG_PPQ);
        }
        snprintf(key, sizeof key, "Delete##tc%d", m);
        if (st_button(a->ui, key)) {
            st_app_change(a);
            st_song_delete_tempo(cur_song(a), m);
            break;
        }
    }
    s = cur_song(a);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (s->ntempos < ST_SONG_TEMPOS && st_button(a->ui, "+ Tempo change at the cursor")) {
        if (a->se.cursor <= 0) st_app_message(a, true, "Click the ruler where the tempo changes first: the start has the song's own Tempo");
        else {
            int now = s->bpm;
            for (int m = 0; m < s->ntempos && s->tempo[m].tick <= a->se.cursor; m++) now = s->tempo[m].bpm;
            st_app_change(a);
            st_song_set_tempo(cur_song(a), a->se.cursor, now + 20 > 400 ? now - 20 : now + 20);
        }
    }
}

/* ------------------------------------------------------------------ the page */
void st_song_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    ensure_state(a);
    st_song *s = cur_song(a);
    if (!s) return;
    st_songed *e = &a->se;
    sync_playing(a);
    handle_keys(a);
    piano(a);
    s = cur_song(a);
    if (!s) return;
    /* the song */
    char name[ST_NAME_MAX];
    mu_layout_row(ctx, 10, (int[]){ px(a, 50), px(a, 160), px(a, 50), px(a, 60), px(a, 90), px(a, 44), px(a, 44), px(a, 50), px(a, 110), -1 }, 0);
    mu_label(ctx, "Name");
    if (st_edit_text(a, "Song name", s->name, name, sizeof name) && name[0] && strcmp(name, s->name)) {
        if (st_project_sound_taken(&a->proj, name)) st_app_message(a, true, "Another sound is called \"%s\"", name);
        else { st_app_change_grouped(a); st_project_rename_sound(&a->proj, s->name, name); s = cur_song(a); }
    }
    mu_label(ctx, "Tempo");
    st_number_field(a, "bpm##song", &s->bpm, 20, 400);
    mu_label(ctx, "Bars, beats");
    int bars = s->bars;
    if (st_number_field(a, "bars##song", &bars, 1, ST_SONG_MAX_BARS)) s->bars = bars;
    st_number_field(a, "bpb##song", &s->beats_per_bar, 1, 16);
    if (st_button_on(a->ui, s->loop ? "Loop: on##song" : "Loop: off##song", s->loop)) { st_app_change(a); s = cur_song(a); s->loop = !s->loop; }
    char info[96];
    int secs = (int)lround(st_song_seconds(s, st_song_length(s)));
    snprintf(info, sizeof info, "%d:%02d long", secs / 60, secs % 60);
    st_note(a, info);
    /* playing */
    bool playing = st_song_is_playing(a);
    mu_layout_row(ctx, 9, (int[]){ px(a, 90), px(a, 110), px(a, 120), px(a, 100), px(a, 110), px(a, 90), px(a, 70), px(a, 70), -1 }, 0);
    if (st_button_on(a->ui, playing ? "Stop##song" : "Play##song", playing)) { if (playing) st_song_stop(a); else st_song_play(a, true); }
    if (st_button(a->ui, "From the start")) { e->cursor = 0; st_song_play(a, false); }
    if (st_button_on(a->ui, e->metronome ? "Metronome: on" : "Metronome: off", e->metronome)) { e->metronome = !e->metronome; kb_song_metronome(e->metronome); }
    if (st_button_on(a->ui, e->follow ? "Follow: on" : "Follow: off", e->follow)) e->follow = !e->follow;
    if (st_button_on(a->ui, e->record ? "Record: on" : "Record: off", e->record)) e->record = !e->record;
    if (st_button_on(a->ui, e->keys_on ? "Keys: on" : "Keys: off", e->keys_on)) e->keys_on = !e->keys_on;
    if (st_button(a->ui, "Oct -") && e->octave >= 12) e->octave -= 12;
    if (st_button(a->ui, "Oct +") && e->octave <= 96) e->octave += 12;
    char oc[96];
    char nn[16];
    note_name(e->octave, nn, sizeof nn);
    snprintf(oc, sizeof oc, a->song_focus ? "Keys play from %s (Z)" : "Click the roll for the keys (Z = %s)", nn);
    st_note(a, oc);
    /* the grid */
    mu_layout_row(ctx, NSNAPS + 6, (int[]){ px(a, 40), px(a, 60), px(a, 50), px(a, 56), px(a, 56), px(a, 80), px(a, 54), px(a, 48), px(a, 36), px(a, 36), px(a, 60), -1 }, 0);
    mu_label(ctx, "Grid");
    for (int i = 0; i < NSNAPS; i++) if (st_button_on(a->ui, SNAPS[i].label, e->snap == SNAPS[i].ticks)) e->snap = SNAPS[i].ticks;
    mu_label(ctx, "Zoom");
    if (st_button(a->ui, "-##zoom") && e->zoom > 8) e->zoom /= 2;
    if (st_button(a->ui, "+##zoom") && e->zoom < 512) e->zoom *= 2;
    if (st_button(a->ui, "Rows##zoom")) e->key_h = e->key_h >= 16 ? 6 : e->key_h + 4;
    st_strack *t = cur_track(a);
    char sl[96];
    snprintf(sl, sizeof sl, "%d note%s, %d selected", t ? t->nnotes : 0, t && t->nnotes == 1 ? "" : "s", t ? sel_count(a, t) : 0);
    st_note(a, sl);

    /* left: tracks and the instrument; right: the arrangement, ruler, roll and velocities */
    int left = px(a, 390), h = st_space_left(a, 0);
    if (h < px(a, 300)) h = px(a, 300);
    mu_layout_row(ctx, 2, (int[]){ left, -1 }, h);
    mu_begin_panel(ctx, "Song tracks");
    track_list(a, s, left - 3 * ctx->style->padding);
    t = cur_track(a);
    if (t) instrument_panel(a, t);
    s = cur_song(a);
    if (s) markers_panel(a, s);
    s = cur_song(a);
    if (s) tempos_panel(a, s);
    st_heading(a->ui, "This song");
    mu_layout_row(ctx, 2, (int[]){ px(a, 130), -1 }, 0);
    if (st_button(a->ui, "Delete song")) {
        st_song_stop(a);
        st_app_change(a);
        st_project_delete_song(&a->proj, a->sel_song);
        if (a->sel_song >= a->proj.nsong) a->sel_song = a->proj.nsong - 1;
        if (a->sel_song < 0) a->sel_song = 0;
        a->se.song = -1;
        mu_end_panel(ctx);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "");
        return;
    }
    st_note(a, "Events and scripts that play it play nothing");
    mu_end_panel(ctx);
    s = cur_song(a);
    if (!s) return;
    mu_Rect area = mu_layout_next(ctx);
    int arr_h = px(a, 64), ruler_h = px(a, 20), vel_h = px(a, 60), keys_w = px(a, 46), bar_h = st_row_h(a), gap = ctx->style->spacing;
    mu_Rect arr = mu_rect(area.x, area.y, area.w, arr_h);
    mu_Rect bars_row = mu_rect(area.x, area.y + arr_h + gap, area.w, bar_h);
    int top = bars_row.y + bar_h + gap;
    mu_Rect rul = mu_rect(area.x + keys_w, top, area.w - keys_w, ruler_h);
    mu_Rect keys = mu_rect(area.x, top + ruler_h, keys_w, area.h - (top - area.y) - ruler_h - vel_h - gap);
    mu_Rect rl = mu_rect(area.x + keys_w, keys.y, area.w - keys_w, keys.h);
    mu_Rect vl = mu_rect(area.x + keys_w, keys.y + keys.h + gap, area.w - keys_w, vel_h);
    /* the roll first: the arrangement draws what it shows */
    roll(a, s, rl);
    s = cur_song(a);
    piano_keys(a, keys);
    ruler(a, s, rul);
    s = cur_song(a);
    velocity_lane(a, vl);
    arrangement(a, s, arr);
    /* the bars buttons under the strip */
    {
        int bw = px(a, 110);
        const char *labels[3] = { "Copy bars", "Paste bars", "Clear bars" };
        for (int i = 0; i < 3; i++) {
            mu_Rect b = mu_rect(bars_row.x + i * (bw + gap), bars_row.y, bw, bar_h);
            mu_Id id = mu_get_id(ctx, labels[i], (int)strlen(labels[i]));
            mu_update_control(ctx, id, b, 0);
            mu_draw_control_frame(ctx, id, b, MU_COLOR_BUTTON, 0);
            mu_draw_control_text(ctx, labels[i], b, MU_COLOR_TEXT, MU_OPT_ALIGNCENTER);
            st_ui_register(a->ui, labels[i], b);
            if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id) {
                if (i == 0) bars_copy(a);
                else if (i == 1) bars_paste(a);
                else bars_clear(a);
            }
        }
        int from, to;
        bars_range(a, &from, &to);
        char what[120];
        int bar = s->beats_per_bar * ST_SONG_PPQ;
        if (from >= 0 && to > from) snprintf(what, sizeof what, "bars %d to %d chosen (drag across the strip to choose)", from / bar + 1, to / bar);
        else snprintf(what, sizeof what, "drag across the strip above to choose bars");
        draw_text(a, what, bars_row.x + 3 * (bw + gap) + px(a, 6), bars_row.y + (bar_h - st_font_height(a->ui->font)) / 2, col(150, 146, 170));
    }
    /* a click anywhere but the roll, the strips and the transport buttons gives the keyboard back to the page
     * (so the boxes on the left can be typed in) */
    st_rect p0, p1;
    bool in_transport = st_ui_find(a->ui, "Play##song", &p0) && st_ui_find(a->ui, "Rows##zoom", &p1) && ctx->mouse_pos.y >= p0.y &&
                        ctx->mouse_pos.y < p1.y + p1.h && ctx->mouse_pos.x >= area.x - left;
    if (!st_ui_find(a->ui, "Play##song", &p0)) in_transport = false;
    if (ctx->mouse_pressed && !mu_mouse_over(ctx, area) && !in_transport) a->song_focus = false;
}
