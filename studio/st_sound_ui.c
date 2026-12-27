/* Kirabako Studio: the Sound tab (sound effect designer, tune editor, audio files) and the sound menus other pages
 * use. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "st_app_int.h"
#include "kirabako/kb_platform.h"

static const char *const WAVE_NAMES[ST_WAVE_COUNT] = { "Square", "Triangle", "Saw", "Sine", "Noise" };
static const char *const NOTE_NAMES[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static const char *const CHANNEL_NAMES[ST_TUNE_CHANNELS] = { "1 Melody", "2 Bass", "3 Chords", "4 Drums" };

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

static void note_label(int note, char *out, size_t cap) { snprintf(out, cap, "%s%d", NOTE_NAMES[note % 12], note / 12 - 1); }

static void dim(st_app *a, const char *text) {
    mu_Context *ctx = &a->ui->mu;
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_text(ctx, a->ui->font, text, -1, mu_vec2(r.x, r.y + (r.h - st_font_height(a->ui->font)) / 2), mu_color(150, 146, 170, 255));
}

/* a sound's picture: the loudest point of each column */
static void waveform(st_app *a, const int16_t *pcm, int n, int height, const char *key, double played) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 1, (int[]){ -1 }, height);
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_rect(ctx, r, mu_color(24, 22, 34, 255));
    mu_draw_rect(ctx, mu_rect(r.x, r.y + r.h / 2, r.w, 1), mu_color(70, 64, 96, 255));
    for (int x = 0; x < r.w && n > 0; x++) {
        long from = (long)x * n / r.w, to = (long)(x + 1) * n / r.w;
        if (to <= from) to = from + 1;
        int lo = 0, hi = 0;
        for (long i = from; i < to && i < n; i++) { if (pcm[i] < lo) lo = pcm[i]; if (pcm[i] > hi) hi = pcm[i]; }
        int y0 = r.y + r.h / 2 - hi * (r.h / 2) / 32768, y1 = r.y + r.h / 2 - lo * (r.h / 2) / 32768;
        mu_draw_rect(ctx, mu_rect(r.x + x, y0, 1, y1 - y0 + 1), mu_color(170, 140, 240, 255));
    }
    if (played >= 0 && played <= 1) mu_draw_rect(ctx, mu_rect(r.x + (int)(played * r.w), r.y, 2, r.h), mu_color(255, 220, 120, 255));
    st_ui_register(a->ui, key, r);
}

/* renames a sound from what is typed in its name box (other sounds' names are refused) */
static void sound_name(st_app *a, const char *current) {
    char name[ST_NAME_MAX];
    mu_layout_row(&a->ui->mu, 2, (int[]){ st_label_w(a), -1 }, 0);
    mu_label(&a->ui->mu, "Name");
    if (st_edit_text(a, "Sound name", current, name, sizeof name) && name[0] && strcmp(name, current)) {
        if (st_project_sound_taken(&a->proj, name)) st_app_message(a, true, "Another sound is called \"%s\"", name);
        else {
            st_app_change_grouped(a);
            st_project_rename_sound(&a->proj, current, name);
        }
    }
}

/* the menu of the project's sounds (and "(none)"), for maps, screens and events */
void st_sound_menu(st_app *a, char *model, const char *label, const char *popup, bool music, int width) {
    mu_Context *ctx = &a->ui->mu;
    char t[160];
    snprintf(t, sizeof t, "%s%s", model[0] ? model : music ? "(no music)" : "(none)", label);
    if (st_button(a->ui, t)) mu_open_popup(ctx, popup);
    if (!mu_begin_popup(ctx, popup)) return;
    st_project *p = &a->proj;
    int nf = p->nsfx, nt = nf + p->ntune, na = nt + p->naudio, all = na + p->nsong;
    for (int row = -1; row < all; row++) {   /* for music, songs and tunes come first and the effects last */
        int i = row < 0 || !music ? row : row < p->nsong ? na + row : row < all - nf ? nf + row - p->nsong : row - (all - nf);
        const char *nm = i < 0 ? "" : i < nf ? p->sfx[i].name : i < nt ? p->tune[i - nf].name : i < na ? p->audio[i - nt].name : p->song[i - na].name;
        const char *kind = i < 0 ? "" : i < nf ? "  (effect)" : i < nt ? "  (tune)" : i < na ? "  (audio)" : "  (song)";
        char item[120];
        snprintf(item, sizeof item, "%s%s##snd%d", i < 0 ? (music ? "(no music)" : "(none)") : nm, kind, i);
        mu_layout_row(ctx, 1, (int[]){ width }, 0);
        if (st_button_on(a->ui, item, !strcmp(model, nm))) {
            if (strcmp(model, nm)) { st_app_change(a); snprintf(model, ST_NAME_MAX, "%s", nm); }
            mu_get_current_container(ctx)->open = 0;
        }
    }
    if (all == 0) {
        mu_layout_row(ctx, 1, (int[]){ width }, 0);
        mu_label(ctx, "Make sounds on the Sound tab");
    }
    mu_end_popup(ctx);
}

/* ------------------------------------------------------------------ sound effects */
static void play_sfx(st_app *a, const st_sfx *s) {
    int n = 0;
    int16_t *pcm = st_sfx_render(s, &n);
    st_app_preview(a, pcm, n, 0);
    free(pcm);
}

/* one labelled row of typed numbers; true if any changed */
static bool numbers(st_app *a, const char *label, const char *unit, int count, const char *const *keys, int **vals, const int *lo, const int *hi) {
    mu_Context *ctx = &a->ui->mu;
    int w[6], n = 0;
    w[n++] = px(a, 150);
    for (int i = 0; i < count; i++) w[n++] = px(a, 80);
    w[n++] = -1;
    mu_layout_row(ctx, n, w, 0);
    mu_label(ctx, label);
    bool changed = false;
    for (int i = 0; i < count; i++) changed |= st_number_field(a, keys[i], vals[i], lo[i], hi[i]);
    dim(a, unit);
    return changed;
}

void st_sfx_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_sfx *s = &p->sfx[a->sel_sfx];
    char t[160];
    snprintf(t, sizeof t, "Sound effect: %s", s->name);
    st_heading(a->ui, t);
    sound_name(a, s->name);
    s = &p->sfx[a->sel_sfx];
    /* play, and the ready-made kinds */
    int bw = px(a, 96), fit = (mu_get_current_container(ctx)->body.w - 2 * ctx->style->padding) / (ST_PRESET_COUNT + 2) - ctx->style->spacing;
    if (fit < bw) bw = fit < px(a, 72) ? px(a, 72) : fit;   /* all of them in the window */
    mu_layout_row(ctx, ST_PRESET_COUNT + 2, (int[]){ bw < px(a, 96) ? bw : px(a, 120), bw, bw, bw, bw, bw, bw, bw, bw, bw }, px(a, 34));
    bool play = st_button_on(a->ui, "Play##sfx", true);
    for (int k = 0; k < ST_PRESET_COUNT; k++) {
        snprintf(t, sizeof t, "%s##preset", st_preset_names[k]);
        if (st_button(a->ui, t)) {
            st_app_change(a);
            s = &p->sfx[a->sel_sfx];
            st_sfx_preset(s, k, (uint32_t)(a->now * 1000.0) ^ (uint32_t)k * 77u);
            play = true;
        }
    }
    if (st_button(a->ui, "Mutate")) {
        st_app_change(a);
        s = &p->sfx[a->sel_sfx];
        st_sfx_mutate(s, (uint32_t)(a->now * 1000.0));
        play = true;
    }
    s = &p->sfx[a->sel_sfx];
    int n = 0;
    int16_t *pcm = st_sfx_render(s, &n);
    double played = a->preview && !a->preview_tune && n ? (a->now - a->preview_t0) * ST_SOUND_RATE / n : -1;
    snprintf(t, sizeof t, "%.2f seconds", (double)n / ST_SOUND_RATE);
    waveform(a, pcm, n, px(a, 110), "Sound wave", played);
    free(pcm);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    dim(a, t);
    /* the settings */
    mu_layout_row(ctx, ST_WAVE_COUNT + 1, (int[]){ px(a, 150), bw, bw, bw, bw, bw }, 0);
    mu_label(ctx, "Wave");
    for (int w = 0; w < ST_WAVE_COUNT; w++) {
        snprintf(t, sizeof t, "%s##wave", WAVE_NAMES[w]);
        if (st_button_on(a->ui, t, s->wave == w) && s->wave != w) { st_app_change(a); p->sfx[a->sel_sfx].wave = w; play = true; }
        s = &p->sfx[a->sel_sfx];
    }
    bool ch = false;
    ch |= numbers(a, "Pitch", "Hz, at the start and at the end (a slide when they differ)", 2,
                  (const char *const[]){ "sfx freq", "sfx freq end" }, (int *[]){ &s->freq, &s->freq_end }, (int[]){ 20, 20 }, (int[]){ 8000, 8000 });
    s = &p->sfx[a->sel_sfx];
    ch |= numbers(a, "Attack, hold, decay", "milliseconds: fading in, full, fading out", 3,
                  (const char *const[]){ "sfx attack", "sfx hold", "sfx decay" }, (int *[]){ &s->attack, &s->hold, &s->decay },
                  (int[]){ 0, 0, 0 }, (int[]){ 5000, 5000, 5000 });
    s = &p->sfx[a->sel_sfx];
    if (s->wave == ST_WAVE_SQUARE) {
        ch |= numbers(a, "Pulse width", "percent: 50 is round, small numbers are thin and buzzy", 1, (const char *const[]){ "sfx duty" },
                      (int *[]){ &s->duty }, (int[]){ 5 }, (int[]){ 95 });
        s = &p->sfx[a->sel_sfx];
    }
    ch |= numbers(a, "Vibrato", "depth in tenths of a note, speed in tenths of a wobble a second", 2,
                  (const char *const[]){ "sfx vibrato depth", "sfx vibrato speed" }, (int *[]){ &s->vib_depth, &s->vib_speed },
                  (int[]){ 0, 0 }, (int[]){ 120, 500 });
    s = &p->sfx[a->sel_sfx];
    ch |= numbers(a, "Pitch jump", "notes up (or down) after so many milliseconds; 0 notes: none", 2,
                  (const char *const[]){ "sfx jump notes", "sfx jump after" }, (int *[]){ &s->arp, &s->arp_time },
                  (int[]){ -24, 0 }, (int[]){ 24, 5000 });
    s = &p->sfx[a->sel_sfx];
    ch |= numbers(a, "Volume", "percent", 1, (const char *const[]){ "sfx volume" }, (int *[]){ &s->volume }, (int[]){ 0 }, (int[]){ 100 });
    s = &p->sfx[a->sel_sfx];
    if (play || ch) play_sfx(a, s);
    st_paragraph(a, "Use it in an event (Play a sound) or a script: game.sound(\"name\"). Called jump, collect, hurt, stomp, "
                    "bounce, break, next map, win or start, it replaces the game's own beep for that moment.");
    mu_layout_row(ctx, 1, (int[]){ px(a, 200) }, 0);
    if (st_button(a->ui, "Delete sound effect")) {
        st_app_change(a);
        st_project_delete_sfx(p, a->sel_sfx);
        st_app_preview(a, NULL, 0, 0);
    }
}

/* ------------------------------------------------------------------ tunes */
static void play_tune(st_app *a, const st_tune *t) {
    int n = 0;
    int16_t *pcm = st_tune_render(t, &n);
    st_app_preview(a, pcm, n, a->sel_tune + 1);
    free(pcm);
}

/* plays one note (with its effect and length) on its own */
static void play_tune_note(st_app *a, const st_tune *t, int c, int start) {
    st_tune *one = malloc(sizeof *one);
    if (!one) return;
    *one = *t;
    int end = st_tune_note_end(t, c, start);
    one->steps = end - start + 1;
    st_tune_clear(one, -1);
    one->note[c][0] = t->note[c][start];
    one->fx[c][0] = t->fx[c][start];
    for (int k = 1; k < end - start; k++) one->note[c][k] = ST_NOTE_HOLD;
    int n = 0;
    int16_t *pcm = st_tune_render(one, &n);
    st_app_preview(a, pcm, n, 0);
    free(pcm);
    free(one);
}

void st_tune_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_tune *t = &p->tune[a->sel_tune];
    char tx[160];
    snprintf(tx, sizeof tx, "Tune: %s", t->name);
    st_heading(a->ui, tx);
    sound_name(a, t->name);
    t = &p->tune[a->sel_tune];
    /* play, tempo, length */
    int nw = px(a, 70);
    mu_layout_row(ctx, 7, (int[]){ px(a, 90), px(a, 90), px(a, 60), nw, px(a, 70), nw, -1 }, 0);
    if (st_button_on(a->ui, "Play##tune", true)) play_tune(a, t);
    if (st_button(a->ui, "Stop##tune")) st_app_preview(a, NULL, 0, 0);
    mu_label(ctx, "Tempo");
    st_number_field(a, "Tempo", &t->bpm, 30, 300);
    t = &p->tune[a->sel_tune];
    mu_label(ctx, "Steps");
    st_number_field(a, "Steps", &t->steps, 1, ST_TUNE_MAX_STEPS);
    t = &p->tune[a->sel_tune];
    snprintf(tx, sizeof tx, "beats a minute; %d steps = %.1f seconds", t->steps, t->steps * 60.0 / (t->bpm * 4.0));
    dim(a, tx);
    /* the piano roll can do more: the same tune as a song (four tracks), to go on with there */
    mu_layout_row(ctx, 2, (int[]){ px(a, 230), -1 }, 0);
    if (st_button(a->ui, "Make a song from this tune")) {
        char nm[ST_NAME_MAX];
        st_project_unique_sound_name(p, t->name, nm, sizeof nm);
        st_app_change(a);
        int si = st_project_song_from_tune(&a->proj, a->sel_tune, nm);
        if (si >= 0) {
            a->sel_song = si;
            st_app_show(a, ST_VIEW_SONG);
            st_app_message(a, false, "Made the song \"%s\" (Songs, on the left): the tune stays as it was", nm);
            return;
        }
        st_app_message(a, true, "A project can have up to %d songs", ST_MAX_SONGS);
    }
    dim(a, "the song editor has eight tracks, any note length, samples and more (note effects other than chords become plain notes)");
    t = &p->tune[a->sel_tune];
    /* channels */
    mu_layout_row(ctx, ST_TUNE_CHANNELS + 1, (int[]){ px(a, 90), px(a, 120), px(a, 120), px(a, 120), px(a, 120) }, 0);
    mu_label(ctx, "Channel");
    for (int c = 0; c < ST_TUNE_CHANNELS; c++) {
        snprintf(tx, sizeof tx, "%s##ch", CHANNEL_NAMES[c]);
        if (st_button_on(a->ui, tx, a->tune_ch == c) && a->tune_ch != c) {
            a->tune_ch = c;
            a->tune_low = c == 1 ? 36 : c == 3 ? 48 : 60;   /* bass lower; the drums' pitch picks the sound */
        }
    }
    int c = a->tune_ch;
    int bw = px(a, 90);
    mu_layout_row(ctx, ST_WAVE_COUNT + 5, (int[]){ px(a, 90), bw, bw, bw, bw, bw, px(a, 64), nw, px(a, 60), nw }, 0);
    mu_label(ctx, "Wave");
    for (int w = 0; w < ST_WAVE_COUNT; w++) {
        snprintf(tx, sizeof tx, "%s##twave", WAVE_NAMES[w]);
        if (st_button_on(a->ui, tx, t->wave[c] == w) && t->wave[c] != w) { st_app_change(a); p->tune[a->sel_tune].wave[c] = w; }
        t = &p->tune[a->sel_tune];
    }
    mu_label(ctx, "Volume");
    st_number_field(a, "Channel volume", &t->volume[c], 0, 100);
    t = &p->tune[a->sel_tune];
    mu_label(ctx, "Fade");
    st_number_field(a, "Channel fade", &t->decay[c], 0, 5000);
    t = &p->tune[a->sel_tune];
    /* the grid: rows are notes (two octaves from tune_low), columns are steps (32 at a time) */
    int first = a->tune_page * 32;
    if (first >= t->steps) { a->tune_page = 0; first = 0; }
    int shown = t->steps - first < 32 ? t->steps - first : 32;
    mu_layout_row(ctx, 7, (int[]){ px(a, 110), px(a, 110), px(a, 40), px(a, 40), px(a, 180), px(a, 150), -1 }, 0);
    if (st_button(a->ui, "Higher##oct") && a->tune_low + 24 <= ST_NOTE_HIGH) a->tune_low += 12;
    if (st_button(a->ui, "Lower##oct") && a->tune_low - 12 >= ST_NOTE_LOW) a->tune_low -= 12;
    if (st_button(a->ui, "<##page") && a->tune_page > 0) a->tune_page--;
    if (st_button(a->ui, ">##page") && first + 32 < t->steps) a->tune_page++;
    snprintf(tx, sizeof tx, "Steps %d to %d of %d", first + 1, first + shown, t->steps);
    dim(a, tx);
    if (st_button(a->ui, "Clear channel")) {
        st_app_change(a);
        st_tune_clear(&p->tune[a->sel_tune], c);
    }
    dim(a, a->tune_fx ? "click a note to give it this effect (again: take it off)"
                      : "click: a note (on a note: take it away); drag a note's right end: longer or shorter");
    /* effects: pick one, then click notes; Notes goes back to placing notes */
    {
        int w[ST_FX_COUNT + 1];
        w[0] = px(a, 90);
        for (int f = 0; f < ST_FX_COUNT; f++) w[f + 1] = f == 0 ? px(a, 80) : px(a, 104);
        mu_layout_row(ctx, ST_FX_COUNT + 1, w, 0);
        mu_label(ctx, "Effect");
        for (int f = 0; f < ST_FX_COUNT; f++) {
            snprintf(tx, sizeof tx, "%s##fx", f == 0 ? "Notes" : st_fx_names[f]);
            if (st_button_on(a->ui, tx, a->tune_fx == f)) a->tune_fx = f;
        }
    }
    t = &p->tune[a->sel_tune];
    int rows = 25, label_w = px(a, 44);
    int avail = st_space_left(a, st_row_h(a) * 2);
    int cell_h = avail / rows;
    if (cell_h > px(a, 22)) cell_h = px(a, 22);
    if (cell_h < px(a, 10)) cell_h = px(a, 10);
    mu_layout_row(ctx, 1, (int[]){ -1 }, cell_h * rows);
    mu_Rect r = mu_layout_next(ctx);
    int cell_w = (r.w - label_w) / 32;
    if (cell_w < px(a, 8)) cell_w = px(a, 8);
    int gx = r.x + label_w, top = a->tune_low + rows - 1;
    a->grid_x = gx;
    a->grid_y = r.y;
    a->grid_cw = cell_w;
    a->grid_ch = cell_h;
    a->grid_step0 = first;
    a->grid_top = top;
    mu_Rect grid = mu_rect(gx, r.y, cell_w * shown, cell_h * rows);
    st_ui_register(a->ui, "Tune grid", grid);
    mu_Id id = mu_get_id(ctx, "tune grid", 9);
    mu_update_control(ctx, id, grid, 0);
    for (int row = 0; row < rows; row++) {
        int note = top - row, y = r.y + row * cell_h;
        bool black = strchr(NOTE_NAMES[note % 12], '#') != NULL;
        char nl[16];
        note_label(note, nl, sizeof nl);
        if (note % 12 == 0 || !black)
            mu_draw_text(ctx, a->ui->font, nl, -1, mu_vec2(r.x + 2, y + (cell_h - st_font_height(a->ui->font)) / 2),
                         note % 12 == 0 ? mu_color(230, 220, 255, 255) : mu_color(140, 136, 160, 255));
        mu_draw_rect(ctx, mu_rect(gx, y, cell_w * shown, cell_h), black ? mu_color(30, 28, 42, 255) : mu_color(38, 35, 52, 255));
        if (note % 12 == 0) mu_draw_rect(ctx, mu_rect(gx, y + cell_h - 1, cell_w * shown, 1), mu_color(90, 80, 120, 255));
    }
    for (int k = 0; k <= shown; k++)
        mu_draw_rect(ctx, mu_rect(gx + k * cell_w, r.y, 1, cell_h * rows), (first + k) % 4 == 0 ? mu_color(90, 80, 120, 255) : mu_color(52, 48, 70, 255));
    /* the notes: each held note continues the one before at its pitch */
    static const mu_Color chc[ST_TUNE_CHANNELS] = { { 240, 160, 220, 255 }, { 140, 200, 255, 255 }, { 170, 230, 160, 255 }, { 250, 210, 120, 255 } };
    for (int ch2 = 0; ch2 < ST_TUNE_CHANNELS; ch2++) {
        int playing = 0;
        for (int k = 0; k < first + shown; k++) {
            int v = t->note[ch2][k];
            if (v >= ST_NOTE_LOW) playing = v;
            else if (v == ST_NOTE_REST) playing = 0;
            if (k < first || !playing || playing > top || playing <= top - rows) continue;
            int row = top - playing;
            mu_Rect cell = mu_rect(gx + (k - first) * cell_w + 1, r.y + row * cell_h + 1, cell_w - 1, cell_h - 1);
            mu_Color col = chc[ch2];
            if (ch2 != c) { col.a = 70; cell = mu_rect(cell.x + 2, cell.y + cell_h / 3, cell.w - 4, cell_h / 3); }
            if (v == ST_NOTE_HOLD && ch2 == c) cell = mu_rect(cell.x - 1, cell.y + 2, cell.w + 1, cell.h - 4);
            mu_draw_rect(ctx, cell, col);
            if (ch2 != c) continue;
            int start = st_tune_note_start(t, c, k);
            if (start >= 0 && st_tune_note_end(t, c, start) == k + 1)   /* the end you can drag */
                mu_draw_rect(ctx, mu_rect(cell.x + cell.w - 3, cell.y + 1, 2, cell.h - 2), mu_color(40, 30, 60, 255));
            if (v >= ST_NOTE_LOW && t->fx[c][k] > ST_FX_NONE && t->fx[c][k] < ST_FX_COUNT)
                mu_draw_text(ctx, a->ui->font, st_fx_marks[t->fx[c][k]], -1,
                             mu_vec2(cell.x + 2, cell.y + (cell.h - st_font_height(a->ui->font)) / 2), mu_color(30, 20, 50, 255));
        }
    }
    /* the playhead */
    if (a->preview && a->preview_tune == a->sel_tune + 1) {
        double step = (a->now - a->preview_t0) * t->bpm * 4.0 / 60.0;
        if (step >= first && step < first + shown) mu_draw_rect(ctx, mu_rect(gx + (int)((step - first) * cell_w), r.y, 2, cell_h * rows), mu_color(255, 220, 120, 255));
    }
    /* dragging a note's end: one undo step for the whole drag */
    if (a->tune_drag >= 0) {
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) a->tune_drag = -1;
        else {
            int k = (int)floor((double)(ctx->mouse_pos.x - gx) / cell_w) + first;
            st_tune *tt = &p->tune[a->sel_tune];
            int len = k - a->tune_drag + 1;
            if (len < 1) len = 1;
            if (a->tune_drag + len > tt->steps) len = tt->steps - a->tune_drag;
            if (st_tune_note_end(tt, c, a->tune_drag) - a->tune_drag != len) st_tune_set_length(tt, c, a->tune_drag, len);
        }
    }
    /* clicks */
    if (ctx->hover == id && ctx->mouse_pressed && a->tune_drag < 0) {
        int k = (ctx->mouse_pos.x - gx) / cell_w, row = (ctx->mouse_pos.y - r.y) / cell_h;
        if (k >= 0 && k < shown && row >= 0 && row < rows) {
            int step = first + k, note = top - row;
            st_tune *tt = &p->tune[a->sel_tune];
            int start = st_tune_note_start(tt, c, step);
            bool on_note = start >= 0 && tt->note[c][start] == note;   /* a note of this channel, at this pitch */
            bool at_end = on_note && st_tune_note_end(tt, c, start) == step + 1 &&
                          ctx->mouse_pos.x - (gx + k * cell_w) >= cell_w * 6 / 10;
            if (ctx->mouse_pressed & MU_MOUSE_RIGHT) {
                st_app_change(a);
                tt = &p->tune[a->sel_tune];
                uint8_t *cell = &tt->note[c][step];
                *cell = *cell == ST_NOTE_HOLD ? ST_NOTE_REST : ST_NOTE_HOLD;
                tt->fx[c][step] = ST_FX_NONE;
            } else if (a->tune_fx != ST_FX_NONE) {
                if (on_note) {
                    st_app_change(a);
                    tt = &p->tune[a->sel_tune];
                    tt->fx[c][start] = tt->fx[c][start] == a->tune_fx ? ST_FX_NONE : (uint8_t)a->tune_fx;
                    play_tune_note(a, tt, c, start);
                }
            } else if (at_end) {
                st_app_change_grouped(a);
                a->tune_drag = start;
            } else if (on_note) {          /* take the whole note away */
                st_app_change(a);
                tt = &p->tune[a->sel_tune];
                int end = st_tune_note_end(tt, c, start);
                for (int q = start; q < end; q++) { tt->note[c][q] = ST_NOTE_REST; tt->fx[c][q] = ST_FX_NONE; }
            } else {
                st_app_change(a);
                tt = &p->tune[a->sel_tune];
                if (start >= 0) st_tune_set_length(tt, c, start, step - start);   /* a new note cuts the one it lands in */
                tt->note[c][step] = (uint8_t)note;
                tt->fx[c][step] = ST_FX_NONE;
                for (int q = step + 1; q < tt->steps && tt->note[c][q] == ST_NOTE_HOLD; q++) tt->note[c][q] = ST_NOTE_REST;
                play_tune_note(a, tt, c, step);
            }
        }
    }
    mu_layout_row(ctx, 2, (int[]){ px(a, 160), -1 }, 0);
    if (st_button(a->ui, "Delete tune")) {
        st_app_change(a);
        st_project_delete_tune(p, a->sel_tune);
        st_app_preview(a, NULL, 0, 0);
        return;
    }
    dim(a, "Maps, the title and the end screen loop it as music; events can start it with Play music.");
}

/* ------------------------------------------------------------------ audio files */
static void import_midi(st_app *a, const char *src, const char *name) {
    FILE *f = fopen(src, "rb");
    if (!f) { st_app_message(a, true, "Cannot open %s", src); return; }
    size_t cap = 4u << 20, n = 0;   /* MIDI files are small; four megabytes is plenty */
    uint8_t *d = malloc(cap);
    if (d) n = fread(d, 1, cap, f);
    fclose(f);
    if (!d) { st_app_message(a, true, "Out of memory"); return; }
    char msg[400];
    /* read once to see that it works (a refused file changes nothing), then again after the undo step */
    int si = st_project_song_from_midi(&a->proj, d, n, name, msg, sizeof msg);
    if (si >= 0) {
        st_project_delete_song(&a->proj, si);
        st_app_change(a);
        si = st_project_song_from_midi(&a->proj, d, n, name, msg, sizeof msg);
    }
    free(d);
    if (si < 0) { st_app_message(a, true, "%s: %s", src, msg); return; }
    a->sel_song = si;
    st_app_show(a, ST_VIEW_SONG);
    const st_song *s = &a->proj.song[si];
    int notes = 0;
    for (int k = 0; k < s->ntracks; k++) notes += s->track[k].nnotes;
    st_app_message(a, false, "Imported the MIDI file as the song \"%s\": %d tracks, %d notes, %d bars at %d. %s", name, s->ntracks, notes, s->bars,
                   s->bpm, msg);
}

static void import_audio(st_app *a) {
    st_project *p = &a->proj;
    const char *src = a->sound_path;
    if (!src[0]) { st_app_message(a, true, "Type the path of a sound file first (%s)", st_audio_formats); return; }
    /* the sound's name is the file's name; its file in the project is that name made safe */
    const char *base = strrchr(src, '/');
    base = base ? base + 1 : src;
    char nm[ST_NAME_MAX], stem[48], dir[1100], dst[1300];
    snprintf(nm, sizeof nm, "%.40s", base);
    char *dot = strrchr(nm, '.');
    if (dot && dot != nm) *dot = 0;
    char unique[ST_NAME_MAX];
    st_project_unique_sound_name(p, nm, unique, sizeof unique);
    {   /* a MIDI file becomes a song (its notes), not audio */
        const char *ext = strrchr(base, '.');
        bool midi = ext && (!strcasecmp(ext, ".mid") || !strcasecmp(ext, ".midi"));
        FILE *mf = fopen(src, "rb");
        unsigned char head[4] = { 0 };
        if (mf) { if (fread(head, 1, 4, mf) != 4) head[0] = 0; fclose(mf); }
        if (midi || !memcmp(head, "MThd", 4)) { import_midi(a, src, unique); return; }
    }
    if (p->naudio >= ST_MAX_AUDIO) { st_app_message(a, true, "A project can have up to %d audio files", ST_MAX_AUDIO); return; }
    snprintf(dir, sizeof dir, "%s/sounds", a->dir);
    if (!kb_platform_mkdirs(dir)) { st_app_message(a, true, "Cannot create %s", dir); return; }
    char slug[40];
    st_slug(unique, "audio", slug, sizeof slug);
    snprintf(stem, sizeof stem, "%s", slug);
    struct stat sb;
    for (int k = 2; k < 1000; k++) {
        snprintf(dst, sizeof dst, "%s/%s.wav", dir, stem);
        bool used = stat(dst, &sb) == 0;
        for (int i = 0; i < p->naudio && !used; i++) used = !strcmp(p->audio[i].file, stem);
        if (!used) break;
        snprintf(stem, sizeof stem, "%.36s-%d", slug, k);
    }
    snprintf(dst, sizeof dst, "%s/%s.wav", dir, stem);
    int frames = 0;
    char err[400];
    if (!st_audio_import(src, dst, a->import_trim, a->import_normalise, &frames, err, sizeof err)) { st_app_message(a, true, "%s", err); return; }
    st_app_change(a);
    int i = st_project_add_audio(p, unique, stem, frames);
    if (i < 0) { st_app_message(a, true, "Could not add the audio"); return; }
    a->sel_audio = i;
    int n = 0;
    int16_t *pcm = st_audio_read(a->dir, &p->audio[i], &n);
    int note = pcm ? st_audio_find_note(pcm, n, ST_SOUND_RATE, NULL) : -1;   /* its note, for a sample instrument */
    free(pcm);
    if (note >= 0) p->audio[i].root = note;
    p->audio[i].compact = frames > 4 * ST_SOUND_RATE;   /* music and long sounds: small in the game */
    a->audio_sel_from = a->audio_sel_to = -1;
    st_app_message(a, false, "Imported %s: %.1f seconds", unique, (double)frames / ST_SOUND_RATE);
}

/* the audio file's picture: the part used bright, the loop green, a part chosen by dragging highlighted */
static void audio_picture(st_app *a, const st_audio *au, const int16_t *pcm, int n, int height) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 1, (int[]){ -1 }, height);
    mu_Rect r = mu_layout_next(ctx);
    st_ui_register(a->ui, "Audio wave", r);
    mu_draw_rect(ctx, r, mu_color(24, 22, 34, 255));
    if (n <= 0) return;
    int t0 = au->trim_start, t1 = au->trim_end > 0 ? au->trim_end : n;
    double per = (double)r.w / n;
    if (au->loop_end > au->loop_start)
        mu_draw_rect(ctx, mu_rect(r.x + (int)((t0 + au->loop_start) * per), r.y, (int)((au->loop_end - au->loop_start) * per) + 1, r.h),
                     mu_color(40, 80, 56, 255));
    int s0 = a->audio_sel_from < a->audio_sel_to ? a->audio_sel_from : a->audio_sel_to;
    int s1 = a->audio_sel_from < a->audio_sel_to ? a->audio_sel_to : a->audio_sel_from;
    if (s0 >= 0 && s1 > s0) mu_draw_rect(ctx, mu_rect(r.x + (int)(s0 * per), r.y, (int)((s1 - s0) * per) + 1, r.h), mu_color(70, 60, 120, 255));
    mu_draw_rect(ctx, mu_rect(r.x, r.y + r.h / 2, r.w, 1), mu_color(70, 64, 96, 255));
    for (int x = 0; x < r.w; x++) {
        long from = (long)x * n / r.w, to = (long)(x + 1) * n / r.w;
        if (to <= from) to = from + 1;
        int lo = 0, hi = 0;
        for (long i = from; i < to && i < n; i++) { if (pcm[i] < lo) lo = pcm[i]; if (pcm[i] > hi) hi = pcm[i]; }
        int y0 = r.y + r.h / 2 - hi * (r.h / 2) / 32768, y1 = r.y + r.h / 2 - lo * (r.h / 2) / 32768;
        bool used = from >= t0 && from < t1;
        mu_draw_rect(ctx, mu_rect(r.x + x, y0, 1, y1 - y0 + 1), used ? mu_color(170, 140, 240, 255) : mu_color(70, 62, 96, 255));
    }
    if (a->preview && !a->preview_tune) {   /* where it plays (a looped part wraps) */
        double t = (a->now - a->preview_t0) * ST_SOUND_RATE;
        int len = t1 - t0;
        if (au->loop_end > au->loop_start && t >= au->loop_end)
            t = au->loop_start + fmod(t - au->loop_end, (double)(au->loop_end - au->loop_start));
        if (t < len) mu_draw_rect(ctx, mu_rect(r.x + (int)((t0 + t) * per), r.y, 2, r.h), mu_color(255, 220, 120, 255));
    }
    /* drag across it to choose a part */
    mu_Id id = mu_get_id(ctx, "Audio wave", 10);
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    int at = (int)((ctx->mouse_pos.x - r.x) / per);
    at = at < 0 ? 0 : at > n ? n : at;
    if (ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT) { a->audio_drag = true; a->audio_sel_from = a->audio_sel_to = at; }
    if (a->audio_drag) {
        a->audio_sel_to = at;
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) {
            a->audio_drag = false;
            if (abs(a->audio_sel_to - a->audio_sel_from) < n / 200 + 1) a->audio_sel_from = a->audio_sel_to = -1;   /* a click: none */
        }
    }
}

static void secs(char *out, size_t cap, int frames) { snprintf(out, cap, "%.2f s", (double)frames / ST_SOUND_RATE); }

void st_audio_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    if (a->sel_audio >= 0 && a->sel_audio < p->naudio) {
        st_audio *au = &p->audio[a->sel_audio];
        char t[300];
        snprintf(t, sizeof t, "Audio: %s", au->name);
        st_heading(a->ui, t);
        sound_name(a, au->name);
        au = &p->audio[a->sel_audio];
        /* the whole file (its picture), and the part used */
        st_audio whole = *au;
        whole.trim_start = whole.trim_end = 0;
        int n = 0;
        int16_t *pcm = st_audio_read(a->dir, &whole, &n);
        int t0 = au->trim_start, t1 = au->trim_end > 0 ? au->trim_end : n, len = t1 > t0 ? t1 - t0 : 0;
        mu_layout_row(ctx, 4, (int[]){ px(a, 90), px(a, 120), px(a, 90), -1 }, 0);
        bool play = st_button_on(a->ui, "Play##audio", true);
        bool play_loop = st_button(a->ui, "Play looped##audio");
        if (st_button(a->ui, "Stop##audio")) st_app_preview(a, NULL, 0, 0);
        char s0[32], s1[32];
        secs(s0, sizeof s0, len);
        secs(s1, sizeof s1, n);
        snprintf(t, sizeof t, "%s used of %s, in the project as sounds/%s.wav", s0, s1, au->file);
        dim(a, t);
        audio_picture(a, au, pcm, n, px(a, 140));
        if (pcm && len > 0) {
            if (play) st_app_preview(a, pcm + t0, len, 0);
            if (play_loop) st_app_preview_loop(a, pcm + t0, len, au->loop_start, au->loop_end);
        }
        /* trim and loop: a part chosen on the picture */
        int c0 = a->audio_sel_from < a->audio_sel_to ? a->audio_sel_from : a->audio_sel_to;
        int c1 = a->audio_sel_from < a->audio_sel_to ? a->audio_sel_to : a->audio_sel_from;
        bool chosen = c0 >= 0 && c1 > c0 && c1 <= n;
        mu_layout_row(ctx, 5, (int[]){ px(a, 170), px(a, 120), px(a, 170), px(a, 100), -1 }, 0);
        if (st_button(a->ui, "Use only this part")) {
            if (!chosen) st_app_message(a, true, "Drag across the picture to choose a part first");
            else {
                st_app_change(a);
                au = &p->audio[a->sel_audio];
                au->trim_start = c0;
                au->trim_end = c1 >= n ? 0 : c1;
                au->loop_start = au->loop_end = 0;   /* a loop of the old part no longer fits */
                a->audio_sel_from = a->audio_sel_to = -1;
                st_songed_drop_samples(a);
            }
        }
        if (st_button(a->ui, "Use it all")) {
            if (au->trim_start || au->trim_end) {
                st_app_change(a);
                au = &p->audio[a->sel_audio];
                if (au->loop_end > au->loop_start) { au->loop_start += au->trim_start; au->loop_end += au->trim_start; }
                au->trim_start = au->trim_end = 0;
                st_songed_drop_samples(a);
            }
        }
        if (st_button(a->ui, "Loop this part")) {
            if (!chosen) st_app_message(a, true, "Drag across the picture to choose the part to repeat first");
            else if (c0 < t0 || c1 > t1) st_app_message(a, true, "The loop must be inside the part used (the bright part)");
            else {
                st_app_change(a);
                au = &p->audio[a->sel_audio];
                au->loop_start = c0 - t0;
                au->loop_end = c1 - t0;
                a->audio_sel_from = a->audio_sel_to = -1;
            }
        }
        if (st_button(a->ui, "No loop") && au->loop_end > au->loop_start) {
            st_app_change(a);
            au = &p->audio[a->sel_audio];
            au->loop_start = au->loop_end = 0;
        }
        au = &p->audio[a->sel_audio];
        if (chosen) { secs(s0, sizeof s0, c0); secs(s1, sizeof s1, c1); snprintf(t, sizeof t, "chosen: %s to %s", s0, s1); }
        else if (au->loop_end > au->loop_start) {
            secs(s0, sizeof s0, au->loop_start);
            secs(s1, sizeof s1, au->loop_end);
            snprintf(t, sizeof t, "loops %s to %s (the green part) after the start", s0, s1);
        } else snprintf(t, sizeof t, "drag across the picture to choose a part");
        dim(a, t);
        /* its note */
        mu_layout_row(ctx, 4, (int[]){ px(a, 120), px(a, 70), px(a, 130), -1 }, 0);
        mu_label(ctx, "Its note");
        st_number_field(a, "root##audio", &au->root, 0, 127);
        au = &p->audio[a->sel_audio];
        if (st_button(a->ui, "Find the note")) {
            double hz = 0;
            int note = pcm && len > 0 ? st_audio_find_note(pcm + t0, len, ST_SOUND_RATE, &hz) : -1;
            if (note < 0) st_app_message(a, true, "It has no clear note (a drum or a noise): type one, or leave it");
            else {
                st_app_change(a);
                p->audio[a->sel_audio].root = note;
                char nn[16];
                note_label(note, nn, sizeof nn);
                st_app_message(a, false, "It sounds like %s (%.1f Hz)", nn, hz);
            }
        }
        au = &p->audio[a->sel_audio];
        {
            char nn[16];
            note_label(au->root, nn, sizeof nn);
            snprintf(t, sizeof t, "%s: a song's sample instrument plays it at its own speed for this note", nn);
            dim(a, t);
        }
        /* how big it is in a finished game */
        mu_layout_row(ctx, 2, (int[]){ px(a, 240), -1 }, 0);
        if (st_button_on(a->ui, au->compact ? "In the game: small (Ogg)" : "In the game: as it is (WAV)", au->compact)) {
            st_app_change(a);
            p->audio[a->sel_audio].compact = !p->audio[a->sel_audio].compact;
        }
        au = &p->audio[a->sel_audio];
        if (au->compact && !st_audio_as_ogg(p, a->sel_audio)) dim(a, "a song plays notes with it: it stays as it is there");
        else {
            snprintf(t, sizeof t, au->compact ? "about %d KB instead of %d, and it sounds the same to most ears" : "%d KB; small: about a sixth, best for music", au->compact ? (int)(len / 3300) + 4 : len / 512, len / 512);
            dim(a, t);
        }
        free(pcm);
        st_paragraph(a, "Use it as music (a map's or a screen's Music, or Play music in an event: the loop repeats after the start), "
                        "as a sound (Play a sound), or as a song's sample instrument (Songs: the instrument's Sample).");
        mu_layout_row(ctx, 1, (int[]){ px(a, 200) }, 0);
        if (st_button(a->ui, "Delete audio")) {
            st_app_change(a);
            st_songed_drop_samples(a);
            st_project_delete_audio(p, a->sel_audio);
            st_app_preview(a, NULL, 0, 0);
            a->sel_audio = p->naudio ? 0 : -1;
            return;
        }
    }
    st_heading(a->ui, "Import a sound or music file");
    {
        char f[120];
        snprintf(f, sizeof f, "%s. An XM or MOD module is played through once and recorded.", st_audio_formats);
        st_paragraph(a, f);
    }
    st_paragraph(a, "Drop the file on this window, or paste its full path here (for example /Users/you/Music/theme.ogg). Then press Import.");
    {   /* not part of the project, so no undo step */
        mu_layout_row(ctx, 2, (int[]){ st_label_w(a), -1 }, 0);
        mu_label(ctx, "File");
        mu_Id id = mu_get_id(ctx, "Import file", 11);
        mu_Rect r = mu_layout_next(ctx);
        mu_textbox_raw(ctx, a->sound_path, (int)sizeof a->sound_path, id, r, MU_OPT_SELECTALL);
        st_ui_register(a->ui, "Import file", r);
    }
    mu_layout_row(ctx, 3, (int[]){ px(a, 200), px(a, 200), px(a, 140) }, 0);
    if (st_button_on(a->ui, a->import_trim ? "Trim silence: yes" : "Trim silence: no", a->import_trim)) a->import_trim = !a->import_trim;
    if (st_button_on(a->ui, a->import_normalise ? "Normalise: yes" : "Normalise: no", a->import_normalise)) a->import_normalise = !a->import_normalise;
    if (st_button(a->ui, "Import##audio")) import_audio(a);
}
