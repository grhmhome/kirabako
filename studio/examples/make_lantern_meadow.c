/* Builds the Kirabako Studio example project "Lantern Meadow": a small three-level platformer that uses every part
 * of the Studio (palettes, animated sprites, a tile set with collision, auto-tiles, all eight built-in tile flags and
 * a custom Lua flag, three maps with three layers, every behaviour, object scripts, the game API).
 *
 *   kirabako-studio-example <folder>      writes <folder> (a .kbproj); the copy shipped with the Studio is
 *                                          studio/assets/examples/Lantern Meadow.kbproj, made by this program.
 *
 * Everything is written through the Studio's own project code, so the result is exactly what the Studio saves. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"

/* ------------------------------------------------------------------ sounds
 * Effects are settings for the synthesiser (Sound tab). The ones named after the game's own moments (jump,
 * collect, hurt, stomp, next map, win, start) replace its beeps; the others are played by scripts and events. */
static void effect(st_project *p, const char *name, int wave, int f0, int f1, int attack, int hold, int decay, int duty,
                   int vib_depth, int vib_speed, int arp, int arp_time, int volume) {
    int i = st_project_add_sfx(p, name);
    if (i < 0) { fprintf(stderr, "make_lantern_meadow: cannot add the sound %s\n", name); exit(1); }
    st_sfx *s = &p->sfx[i];
    s->wave = wave; s->freq = f0; s->freq_end = f1;
    s->attack = attack; s->hold = hold; s->decay = decay; s->duty = duty;
    s->vib_depth = vib_depth; s->vib_speed = vib_speed; s->arp = arp; s->arp_time = arp_time; s->volume = volume;
}

/* a channel of a tune, one word a step: a note (C4, F#5, Bb3), - (the note before goes on) or . (nothing) */
static void channel(st_tune *t, int ch, const char *steps) {
    int k = 0;
    for (const char *c = steps; *c && k < ST_TUNE_MAX_STEPS;) {
        while (*c == ' ' || *c == '\n' || *c == '|') c++;
        if (!*c) break;
        int v;
        if (*c == '-') { v = ST_NOTE_HOLD; c++; }
        else if (*c == '.') { v = ST_NOTE_REST; c++; }
        else {
            static const int base[7] = { 9, 11, 0, 2, 4, 5, 7 };   /* A B C D E F G */
            if (*c < 'A' || *c > 'G') { fprintf(stderr, "make_lantern_meadow: bad note at \"%.8s\"\n", c); exit(1); }
            v = base[*c++ - 'A'];
            if (*c == '#') { v++; c++; }
            else if (*c == 'b') { v--; c++; }
            v += (*c++ - '0' + 1) * 12;
        }
        t->note[ch][k++] = (uint8_t)v;
    }
    if (k > t->steps) t->steps = k;
}

static st_tune *tune(st_project *p, const char *name, int bpm) {
    int i = st_project_add_tune(p, name);
    if (i < 0) { fprintf(stderr, "make_lantern_meadow: cannot add the tune %s\n", name); exit(1); }
    st_tune *t = &p->tune[i];
    memset(t->note, 0, sizeof t->note);
    t->bpm = bpm;
    t->steps = 0;
    return t;
}

static void make_sounds(st_project *p) {
    /*      name        wave             from  to    att hold decay duty vib  arp  at   vol */
    effect(p, "jump",    ST_WAVE_SQUARE,   280,  620,  0,  20,  90,  25,  0,   0,  0,   0,  50);
    effect(p, "collect", ST_WAVE_SQUARE,   988,  988,  0,  50, 160,  50,  0,   0,  7,  60,  45);
    effect(p, "hurt",    ST_WAVE_NOISE,    320,  110,  0,  40, 220,  50,  0,   0,  0,   0,  70);
    effect(p, "stomp",   ST_WAVE_SQUARE,   520,  140,  0,  30,  90,  30,  0,   0,  0,   0,  55);
    effect(p, "next map",ST_WAVE_TRIANGLE, 392,  784,  0, 180, 320,  50, 30,  60,  0,   0,  60);
    effect(p, "win",     ST_WAVE_SQUARE,   523,  523,  0, 200, 400,  50, 20,  55, 12, 160,  50);
    effect(p, "start",   ST_WAVE_SQUARE,   523,  523,  0, 120, 180,  50,  0,   0, 12,  80,  50);
    effect(p, "lantern", ST_WAVE_SINE,     660,  660,  5,  90, 450,  50, 20,  50,  5,  70,  60);
    effect(p, "gate",    ST_WAVE_TRIANGLE, 196,  392, 20, 300, 500,  50, 40,  40,  0,   0,  65);
    effect(p, "thunder", ST_WAVE_NOISE,     90,   40, 30, 250, 1100, 50, 0,   0,  0,   0,  80);
    effect(p, "squelch", ST_WAVE_SAW,      210,   90,  0,  30, 160,  50, 60, 220,  0,   0,  50);
    effect(p, "chime",   ST_WAVE_SINE,    1047, 1047,  0,  40, 300,  50,  0,   0,  7,  90,  45);

    /* the title: a slow, glowing tune */
    st_tune *t = tune(p, "Lantern Theme", 90);
    channel(t, 0, "E5 - - G5  A5 - - -  G5 - E5 -  D5 - - -  C5 - - E5  D5 - C5 -  A4 - - -  - - . . ");
    channel(t, 1, "A2 - - -  - - - -  F2 - - -  - - - -  C3 - - -  - - - -  G2 - - -  - - - - ");
    channel(t, 2, "C4 . E4 .  A4 . E4 .  F4 . A4 .  C5 . A4 .  E4 . G4 .  C5 . G4 .  D4 . G4 .  B4 . G4 . ");
    t->wave[0] = ST_WAVE_TRIANGLE; t->volume[0] = 70;
    t->wave[2] = ST_WAVE_SINE; t->volume[2] = 35; t->decay[2] = 400;
    t->volume[3] = 0;
    /* the meadow, the pond and the garden: a bouncy walking tune */
    t = tune(p, "Meadow Song", 132);
    channel(t, 0, "C5 . E5 .  G5 . E5 .  F5 . A5 .  G5 - - .  E5 . D5 .  C5 . D5 .  E5 - D5 -  . . . . "
                  "C5 . E5 .  G5 . C6 .  B5 . A5 .  G5 - - .  F5 . E5 .  D5 . E5 .  C5 - - -  . . . . ");
    channel(t, 1, "C3 . G2 .  C3 . G2 .  F2 . C3 .  F2 . C3 .  C3 . G2 .  C3 . G2 .  G2 . D3 .  G2 . D3 . "
                  "C3 . G2 .  C3 . G2 .  F2 . C3 .  F2 . C3 .  G2 . D3 .  G2 . B2 .  C3 . G2 .  C3 . . . ");
    channel(t, 3, "C3 . G5 .  C3 . G5 .  C3 . G5 .  C3 . G5 G5  C3 . G5 .  C3 . G5 .  C3 . G5 .  C3 G5 G5 G5 "
                  "C3 . G5 .  C3 . G5 .  C3 . G5 .  C3 . G5 G5  C3 . G5 .  C3 . G5 .  C3 . G5 .  C3 . . . ");
    t->decay[0] = 220;
    t->volume[3] = 40;
    /* the tower: low and creeping */
    t = tune(p, "Night Tower", 100);
    channel(t, 0, "A4 . . C5  . . B4 .  . . G#4 .  . . . .  A4 . . E5  . . D5 .  . . C5 .  B4 . . . ");
    channel(t, 1, "A2 . A2 .  A2 . A2 .  E2 . E2 .  E2 . E2 .  F2 . F2 .  F2 . F2 .  E2 . E2 .  G#2 . E2 . ");
    channel(t, 3, "C2 . . .  G5 . . .  C2 . . .  G5 . . G5  C2 . . .  G5 . . .  C2 . C2 .  G5 . G5 G5 ");
    t->wave[0] = ST_WAVE_SAW; t->volume[0] = 40; t->decay[0] = 300;
    t->volume[3] = 35;
    /* the end screen: the theme again, brighter */
    t = tune(p, "Home at Last", 120);
    channel(t, 0, "C5 E5 G5 C6  - - B5 -  A5 - G5 -  E5 - - -  F5 - A5 -  G5 - E5 -  D5 - - -  C5 - - - ");
    channel(t, 1, "C3 - - -  E3 - - -  F3 - - -  C3 - - -  F2 - - -  C3 - - -  G2 - - -  C3 - - - ");
    channel(t, 2, "E4 G4 C5 G4  E4 G4 C5 G4  F4 A4 C5 A4  E4 G4 C5 G4  F4 A4 C5 A4  E4 G4 C5 G4  D4 G4 B4 G4  E4 G4 C5 G4 ");
    t->wave[2] = ST_WAVE_TRIANGLE; t->volume[2] = 30; t->decay[2] = 150;
    t->volume[3] = 0;
}

static void die(const char *what) {
    fprintf(stderr, "kirabako-studio-example: %s\n", what);
    exit(1);
}

/* pixel art: one string per row, '.' see-through, '0'..'4' the palette slots (dark to light) */
static void art(uint8_t *px, int w, int h, const char *const *rows) {
    for (int y = 0; y < h; y++) {
        if ((int)strlen(rows[y]) != w) { fprintf(stderr, "row %d: \"%s\"\n", y, rows[y]); die("art row of the wrong width"); }
        for (int x = 0; x < w; x++) px[y * w + x] = rows[y][x] == '.' ? ST_CLEAR : (uint8_t)(rows[y][x] - '0');
    }
}

static int sprite(st_project *p, const char *name, int w, int h, int frames, const char *const *rows) {
    int i = st_project_add_sprite(p, name, w, h);
    if (i < 0) die("cannot add a sprite");
    for (int f = 1; f < frames; f++) st_sprite_add_frame(&p->spr[i], -1);
    for (int f = 0; f < frames; f++) art(st_sprite_frame(&p->spr[i], f), w, h, rows + f * h);
    p->spr[i].nanims = 0;
    return i;
}

static void anim(st_sprite *s, const char *name, int first, int count, int fps, bool loop) {
    st_anim *a = &s->anims[s->nanims++];
    memset(a, 0, sizeof *a);
    snprintf(a->name, sizeof a->name, "%s", name);
    a->first = first;
    a->count = count;
    a->fps = fps;
    a->loop = loop;
}

static void hitbox(st_sprite *s, int x, int y, int w, int h) { s->hx = x; s->hy = y; s->hw = w; s->hh = h; }

/* ------------------------------------------------------------------ the art */
#define HERO_BODY \
    "......0..0......", \
    ".....030030.....", \
    "......0330......", \
    ".......00.......", \
    ".....000000.....", \
    "....04444440....", \
    "...0444444440...", \
    "...04044440440..", \
    "...0444444440...", \
    "...0442442440...", \
    "....04444440....", \
    ".....000000....."
static const char *const HERO[] = {
    /* 0: still */
    HERO_BODY,
    "....02222220....",
    "....02222220....",
    ".....0....0.....",
    ".....00..00.....",
    /* 1: still, blinking */
    "......0..0......",
    ".....030030.....",
    "......0330......",
    ".......00.......",
    ".....000000.....",
    "....04444440....",
    "...0444444440...",
    "...0444444440...",
    "...0400440040...",
    "...0442442440...",
    "....04444440....",
    ".....000000.....",
    "....02222220....",
    "....02222220....",
    ".....0....0.....",
    ".....00..00.....",
    /* 2: running */
    HERO_BODY,
    "....02222220....",
    "...002222220....",
    "...0.......0....",
    "..00.......00...",
    /* 3: running */
    HERO_BODY,
    "....02222220....",
    "....022222200...",
    "......0..0......",
    "......00.00.....",
};

static const char *const SLIME[] = {
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    "......0000......",
    "....00222200....",
    "...0222222220...",
    "..022422224220..",
    "..020222220220..",
    ".02222222222220.",
    ".02222000022220.",
    ".02222222222220.",
    "..002222222200..",
    "....00000000....",
    /* squashed */
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    ".....000000.....",
    "...0022222200...",
    "..022422224220..",
    ".02202222220220.",
    "0222222222222220",
    "0222220000222220",
    ".02222222222220.",
    "..000000000000..",
};

static const char *const BAT[] = {
    "................",
    "................",
    "................",
    "0..............0",
    "00............00",
    "010....00....010",
    "0110..0110..0110",
    "011110111101110.",
    ".01111414111110.",
    "..0111111111110.",
    "...0011001100...",
    ".....0....0.....",
    "................",
    "................",
    "................",
    "................",
    /* wings down */
    "................",
    "................",
    "................",
    "................",
    "................",
    ".......00.......",
    "......0110......",
    "...0001111000...",
    "..0111414111110.",
    ".011111111111110",
    "0110011001100110",
    "010..0....0..010",
    "00............00",
    "0..............0",
    "................",
    "................",
};

static const char *const SEED[] = {
    "...00...",
    "..0330..",
    ".033430.",
    ".033330.",
    ".023320.",
    ".022220.",
    "..0220..",
    "...00...",
    /* glint */
    "...00...",
    "..0440..",
    ".044430.",
    ".034330.",
    ".023320.",
    ".022220.",
    "..0220..",
    "...00...",
};

static const char *const LANTERN[] = {
    /* dark */
    "......0000......",
    ".....0....0.....",
    "......0000......",
    ".....000000.....",
    "....01111110....",
    "....01000010....",
    "....01000010....",
    "....01000010....",
    "....01000010....",
    "....01000010....",
    "....01111110....",
    ".....000000.....",
    ".......00.......",
    ".......00.......",
    "......0000......",
    ".....000000.....",
    /* lit */
    "......0000......",
    ".....0....0.....",
    "......0000......",
    ".....000000.....",
    "....01111110....",
    "....01344310....",
    "....01444410....",
    "....01434410....",
    "....01444410....",
    "....01344310....",
    "....01111110....",
    ".....000000.....",
    ".......00.......",
    ".......00.......",
    "......0000......",
    ".....000000.....",
    /* lit, flicker */
    "......0000......",
    ".....0....0.....",
    "......0000......",
    ".....000000.....",
    "....01111110....",
    "....01433410....",
    "....01444410....",
    "....01444310....",
    "....01344410....",
    "....01433410....",
    "....01111110....",
    ".....000000.....",
    ".......00.......",
    ".......00.......",
    "......0000......",
    ".....000000.....",
};

static const char *const THORN[] = {
    "................",
    "................",
    "................",
    "................",
    "................",
    ".......0........",
    "......030.......",
    "...0..030..0....",
    "..030.030.030...",
    "..030.030.030...",
    "...0300300300...",
    "....03333330....",
    "....01111110....",
    ".....011110.....",
    ".....011110.....",
    "....00000000....",
};

static const char *const NEST[] = {
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    "...0000000000...",
    "..011121112110..",
    ".01210000001210.",
    ".02100000000120.",
    ".01200000000210.",
    "..012111211210..",
    "...0000000000...",
    "................",
    "................",
    "................",
};

static const char *const TOTEM[] = {
    "....00000000....",
    "...0333333330...",
    "...0300330030...",
    "...0333333330...",
    "...0330000330...",
    "...0333333330...",
    "....00000000....",
    "...0222222220...",
    "...0200220020...",
    "...0222222220...",
    "...0222000220...",
    "...0222222220...",
    "....00000000....",
    "....01111110....",
    "....01111110....",
    "...0000000000...",
};

/* tiles, 16×16 */
static const char *const T_DIRT[] = {
    "3333333333333333", "3343333334333333", "2323332323323232", "2222222222222222",
    "1111111111111111", "1111011111111101", "1111111111111111", "1101111111111111",
    "1111111110111111", "1111111111111111", "1111111111110111", "1011111111111111",
    "1111111011111111", "1111111111111111", "1111111111101111", "1111111111111111",
};
static const char *const T_BRICK[] = {
    "0000000000000000", "2223222222322222", "2222222222222222", "1111111111111111",
    "0000000000000000", "2222232222222322", "2222222222222222", "1111111111111111",
    "0000000000000000", "2223222222322222", "2222222222222222", "1111111111111111",
    "0000000000000000", "2222232222222322", "2222222222222222", "1111111111111111",
};
static const char *const T_PLANK[] = {
    "0000000000000000", "3343333333343333", "3333333333333333", "2222222022222222",
    "0000000000000000", ".0............0.", ".0............0.", "................",
    "................", "................", "................", "................",
    "................", "................", "................", "................",
};
static const char *const T_LADDER[] = {
    "..03........30..", "..03........30..", "..033333333330..", "..022222222220..",
    "..03........30..", "..03........30..", "..03........30..", "..03........30..",
    "..03........30..", "..03........30..", "..033333333330..", "..022222222220..",
    "..03........30..", "..03........30..", "..03........30..", "..03........30..",
};
static const char *const T_WATER[] = {
    "3333444333333444", "2333333223333333", "2222222222222222", "2222322222222232",
    "2222222222222222", "2222222222322222", "2232222222222222", "2222222222222222",
    "2222222232222222", "2222222222222222", "2222222222222232", "2223222222222222",
    "2222222222222222", "2222222322222222", "2222222222222222", "2222222222222222",
};
static const char *const T_SPIKES[] = {
    "................", "................", "................", "................",
    "................", "................", "...4.......4....", "...4.......4....",
    "..444.....444...", "..434.....434...", ".44344...44344..", ".43334...43334..",
    "4433344.4433344.", "4333334.4333334.", "1111111111111111", "0000000000000000",
};
static const char *const T_ICE[] = {
    "4444444444444444", "4333333333333334", "4344333333333334", "4343333333333334",
    "4333333333333334", "4333333333344334", "4333333333343334", "4333333333333334",
    "4333334433333334", "4333333433333334", "4333333333333334", "4333333333333334",
    "4333333333333434", "4333333333333444", "4333333333333334", "2222222222222222",
};
static const char *const T_SHROOM[] = {
    ".....000000.....", "...0022222200...", "..022224422220..", ".0224422224422..",
    ".0224422224422..", "022222222222220.", "022222222222220.", "000000000000000.",
    ".....033330.....", ".....034330.....", ".....033330.....", ".....034330.....",
    ".....033330.....", ".....033330.....", "....00333300....", "...0000000000...",
};
static const char *const T_CRATE[] = {
    "0000000000000000", "0333333333333330", "0322222222222230", "0320222222220230",
    "0322022222202230", "0322202222022230", "0322220220222230", "0322222002222230",
    "0322222002222230", "0322220220222230", "0322202222022230", "0322022222202230",
    "0320222222220230", "0322222222222230", "0333333333333330", "0000000000000000",
};
static const char *const T_DOOR[] = {
    ".....000000.....", "...0033333300...", "..033111111330..", ".03311111111330.",
    ".03111111111130.", "0311111111111130", "0311111111111130", "0311111111111130",
    "0311111111111130", "0311111111144130", "0311111111144130", "0311111111111130",
    "0311111111111130", "0311111111111130", "0311111111111130", "0333333333333330",
};
static const char *const T_GATE[] = {
    "0000000000000000", "0330330330330330", "0330330330330330", "0000000000000000",
    "0330330330330330", "0330330330330330", "0330330330330330", "0330330330330330",
    "0330330330330330", "0330330330330330", "0330330330330330", "0330330330330330",
    "0000000000000000", "0330330330330330", "0330330330330330", "0000000000000000",
};
static const char *const T_SIGN[] = {
    "................", ".00000000000000.", ".03333333333330.", ".03000303003030.",
    ".03333333333330.", ".03003000300330.", ".03333333333330.", ".00000000000000.",
    ".......00.......", ".......02.......", ".......02.......", ".......02.......",
    ".......02.......", ".......02.......", "......0220......", ".....000000.....",
};
static const char *const T_GRASS[] = {
    "................", "................", "................", "................",
    "................", "................", "................", "................",
    "................", "................", "....3......3....", "..3.3..3...33...",
    "..323.33..323.3.", ".32323323.32323.", ".22222222222222.", "................",
};
static const char *const T_FLOWER[] = {
    "................", "................", "................", "................",
    "................", "................", "......444.......", ".....43434......",
    "......444.......", ".......3........", ".......3..3.....", "....3..3.33.....",
    ".....3.333......", "......33........", ".....3333.......", "................",
};
static const char *const T_STONE[] = {
    "1111111011111111", "1111111011111111", "1111111011111111", "0000000000000000",
    "1111011111111101", "1111011111111101", "1111011111111101", "0000000000000000",
    "1111111110111111", "1111111110111111", "1111111110111111", "0000000000000000",
    "1101111111111011", "1101111111111011", "1101111111111011", "0000000000000000",
};


/* ------------------------------------------------------------------ the title and end pictures (64×48, drawn in code) */
#define PW 64
#define PH 48
static void pset(uint8_t *px, int x, int y, int c) { if (x >= 0 && y >= 0 && x < PW && y < PH) px[y * PW + x] = (uint8_t)c; }
static void disc(uint8_t *px, int cx, int cy, int r, int c) {
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++)
            if (x * x + y * y <= r * r + r / 2) pset(px, cx + x, cy + y, c);
}
/* a 16×16 sprite frame pasted in (see-through pixels skipped) */
static void paste(uint8_t *px, const char *const *rows, int x0, int y0) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            if (rows[y][x] != '.') pset(px, x0 + x, y0 + y, rows[y][x] - '0');
}
/* a lantern on a post: glow (two sizes, so the flame flickers), frame, light */
static void post_lantern(uint8_t *px, int x, int y, int glow) {
    if (glow) { disc(px, x, y, glow, 2); disc(px, x, y, glow - 2, 3); }
    for (int i = y + 3; i < PH - 6; i++) pset(px, x, i, 0);
    for (int j = -2; j <= 2; j++) { pset(px, x + j, y - 3, 0); pset(px, x + j, y + 3, 0); }
    for (int i = -2; i <= 2; i++) { pset(px, x - 2, y + i, 0); pset(px, x + 2, y + i, 0); }
    for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) pset(px, x + j, y + i, 4);
}
static void night(uint8_t *px, int frame) {
    memset(px, 0, PW * PH);
    static const int stars[][2] = { { 5, 4 }, { 14, 9 }, { 23, 3 }, { 37, 6 }, { 45, 12 }, { 58, 5 }, { 31, 14 }, { 8, 17 }, { 52, 19 } };
    for (size_t i = 0; i < sizeof stars / sizeof stars[0]; i++)
        pset(px, stars[i][0], stars[i][1], (int)(i + (size_t)frame) % 3 == 0 ? 3 : 4);
    disc(px, 50, 9, 5, 4);   /* the moon */
    disc(px, 52, 8, 4, 0);
    for (int x = 0; x < PW; x++) {   /* two hills, then the meadow */
        int h1 = 30 + (int)(5.0 * sin(x / 9.0)), h2 = 36 + (int)(3.0 * sin(x / 6.0 + 2));
        for (int y = h1; y < PH; y++) pset(px, x, y, 1);
        for (int y = h2; y < PH; y++) pset(px, x, y, 2);
    }
    for (int x = 0; x < PW; x += 3) pset(px, x + (x / 3) % 2, 40 + (x * 7) % 5, 3);   /* grass */
}
static void title_picture(uint8_t *px, int frame) {
    night(px, frame);
    post_lantern(px, 14, 27, frame ? 7 : 6);
    post_lantern(px, 50, 30, frame ? 5 : 6);
    paste(px, HERO + 16 * frame, 24, 30);   /* the hero, still (and blinking) */
    disc(px, 41, 37, frame ? 4 : 3, 3);     /* the lantern it carries */
    pset(px, 41, 37, 4);
    pset(px, 40, 36, 4);
}
static void ending_picture(uint8_t *px, int frame) {
    night(px, frame + 1);
    for (int i = 0; i < 5; i++) post_lantern(px, 6 + i * 13, 24 + (i % 2) * 3, (i + frame) % 2 ? 6 : 5);
    paste(px, HERO + 16 * (2 + frame), 24, 30);   /* the hero, running home */
}

/* ------------------------------------------------------------------ the scripts */
static const char HINT_LUA[] =
    "-- Custom tile flag \"hint\": signposts that show a message when the player walks past.\n"
    "-- A tile flag script can have on_touch, on_stand and on_leave; this one only needs on_touch.\n"
    "-- tile.x and tile.y are the sign's cell, so one script can say something different at each sign.\n"
    "\n"
    "local HINTS = {\n"
    "    [\"Meadow\"] = {\n"
    "        [3] = \"Arrows run. A jumps.\",\n"
    "        [21] = \"Planks hold you from above\",\n"
    "        [38] = \"Hold Up on a ladder to climb\",\n"
    "    },\n"
    "    [\"Moonlit Pond\"] = {\n"
    "        [3] = \"Water: tap A to swim up\",\n"
    "        [19] = \"Ice is slippery!\",\n"
    "        [32] = \"Bounce on the mushroom\",\n"
    "    },\n"
    "    [\"Lantern Tower\"] = {\n"
    "        [4] = \"Find every seed to open the gate\",\n"
    "    },\n"
    "    [\"Lantern Garden\"] = {\n"
    "        [4] = \"Seen from above: walk anywhere\",\n"
    "    },\n"
    "}\n"
    "\n"
    "function on_touch(actor, tile)\n"
    "    if actor ~= game.player then return end      -- enemies walk past signs too\n"
    "    local map = HINTS[game.map_name()]\n"
    "    local text = map and map[tile.x]\n"
    "    if text then game.message(text, 3) end\n"
    "end\n";

static const char LANTERN_LUA[] =
    "-- Lantern: dark until the player touches it, then lit for good (+5 points).\n"
    "-- Its sprite has a \"dark\" animation (chosen as Still) and a \"lit\" one (chosen as Moving). The game shows\n"
    "-- the Moving animation while self.moving is true, so the script just sets it.\n"
    "\n"
    "function on_start(self)\n"
    "    self.lit = false\n"
    "end\n"
    "\n"
    "function on_update(self)\n"
    "    self.moving = self.lit\n"
    "end\n"
    "\n"
    "function on_touch(self, player)\n"
    "    if self.lit then return end\n"
    "    self.lit = true\n"
    "    game.add_score(5)\n"
    "    game.add_var(\"lanterns\", 1)   -- a variable (Game tab, Variables): shown on screen and on the end screen\n"
    "    game.message(\"Lantern lit! +5\", 2)\n"
    "    game.sound(\"lantern\")   -- a sound effect made on the Sound tab\n"
    "end\n";

static const char NEST_LUA[] =
    "-- Bat nest: lets a bat out every few seconds while fewer than two are flying.\n"
    "-- game.objects(\"bat\") lists the bats still in the game; game.spawn makes a new one.\n"
    "\n"
    "local EVERY = 5 * 60        -- frames between bats (the game runs 60 frames a second)\n"
    "local MOST = 2              -- bats out at once\n"
    "\n"
    "function on_start(self)\n"
    "    self.timer = 2 * 60     -- the first one comes out after two seconds\n"
    "end\n"
    "\n"
    "function on_update(self)\n"
    "    self.timer = self.timer - 1\n"
    "    if self.timer > 0 then return end\n"
    "    self.timer = EVERY\n"
    "    if #game.objects(\"bat\") < MOST then\n"
    "        game.spawn(\"bat\", self.x, self.y - 4)\n"
    "    end\n"
    "end\n";

/* %d: the gate tile's number */
static const char TOTEM_LUA[] =
    "-- Totem: keeps the gate shut until every seed on this map has been picked up, then removes the gate tiles.\n"
    "\n"
    "local GATE = %d        -- the gate tile's number in the tile set (its number in the tile set editor)\n"
    "\n"
    "function on_update(self)\n"
    "    if self.opened or #game.objects(\"seed\") > 0 then return end\n"
    "    self.opened = true\n"
    "    -- game.find_tile gives the pixel at the bottom middle of a cell with that tile, or nothing\n"
    "    while true do\n"
    "        local x, y = game.find_tile(GATE)\n"
    "        if not x then break end\n"
    "        game.set_tile(x // 16, y // 16, -1)   -- -1: an empty cell\n"
    "    end\n"
    "    game.message(\"The gate is open!\", 3)\n"
    "    game.sound(\"gate\")\n"
    "end\n";

/* ------------------------------------------------------------------ the maps
 * One character per cell. Main layer: # ground (auto-tiles)  B brick  = plank (one-way)  H ladder  ~ water
 * ^ spikes  I ice  M mushroom  C crate  D door (goal)  G gate.  Back layer: S sign (hint)  " grass  * flower
 * (and every map can have a stone wall behind).  Objects: P player  s seed  L slime  b bat  n nest  l lantern
 * t thorn  k totem  v moving plank  c lamp post, a checkpoint (the player is the platformer hero, or the top-down one in the garden). */
static const char *const MEADOW[] = {
    "................................................",
    "................................................",
    "................................................",
    "................................................",
    "................................................",
    "................................................",
    ".....................................H.s.s......",
    ".....................................H#####.....",
    ".........................v...........H..........",
    "..................s.s.s..............H..........",
    ".................=======.............H..........",
    "............s.s......................H..........",
    ".P.S\"..l.\"*.......\"..S\"....L....\"..*.HS.\"...lD..",
    "############...###########################.#####",
    "############...###########################.#####",
};
static const char *const POND[] = {
    "..................................................",
    "..................................................",
    "..................................................",
    "..................................................",
    "..................................................",
    "..................................................",
    "..................................................",
    "...............s........................s.l.......",
    "..............CCC.....................#######.....",
    "............................b.....................",
    "..................................................",
    "..................................................",
    ".P.S.......\".t..\"*.S.s.s.s....c.S.M.....^^^.\"..D..",
    "###~~s.s.s~#######IIIIIIIIIIII######..############",
    "####################################..############",
};
static const char *const TOWER[] = {
    "....................",
    ".BBBBBBBBBBBBBBBBBB.",
    ".B.....G..........B.",
    ".B.D...G..k..l...HB.",
    ".B===============HB.",
    ".B...............HB.",
    ".B...............HB.",
    ".B............n..HB.",
    ".BH...s...s......HB.",
    ".BH===============B.",
    ".BH...............B.",
    ".BH...............B.",
    ".BH...............B.",
    ".BH...s....s....H.B.",
    ".B==============H.B.",
    ".B..............H.B.",
    ".B..............H.B.",
    ".B..............H.B.",
    ".B.PS..s...s.l..H.B.",
    ".BBBBBBBBBBBBBBBBBB.",
    "....................",
};

static const char *const GARDEN[] = {
    "BBBBBBBBBBBBBBB",
    "B.............B",
    "B.P.S.....s...B",
    "B..\"..........B",
    "B..BBBBBBB....B",
    "B......*..s...B",
    "B.~~~.........B",
    "B.~~~..l......B",
    "B.~~~.....*...B",
    "B......BBBBB..B",
    "B.s...........B",
    "B....\"........B",
    "B....b....s.D.B",
    "B.............B",
    "BBBBBBBBBBBBBBB",
};

typedef struct { int dirt, brick, plank, ladder, water, spikes, ice, shroom, crate, door, gate, sign, grass, flower, stone; } tiles_t;
typedef struct { int player, walker, seed, slime, bat, nest, lantern, thorn, totem, plank, post; } types_t;

/* a plank that moves (32×16, the lower half empty) and a lamp post: out, then burning (two frames) */
static const char *const PLANK[] = {
    ".000000000000000000000000000000.", "03333333333333333333333333333330", "02222222122222222222122222222220", "02221222222222122222222212222220",
    ".000000000000000000000000000000.", "................................", "................................", "................................",
    "................................", "................................", "................................", "................................",
    "................................", "................................", "................................", "................................" };
static const char *const POST[] = {
    "......2222......", ".....211112.....", ".....211112.....", ".....211112.....", "......2222......", ".......22.......", ".......22.......", ".......22.......",
    ".......22.......", ".......22.......", ".......22.......", ".......22.......", ".......22.......", ".......22.......", "......2222......", ".....222222.....",
    "......2222......", ".....233332.....", ".....234432.....", ".....233332.....", "......2222......", ".......22.......", ".......22.......", ".......22.......",
    ".......22.......", ".......22.......", ".......22.......", ".......22.......", ".......22.......", ".......22.......", "......2222......", ".....222222.....",
    "......2222......", ".....234332.....", ".....234432.....", ".....233432.....", "......2222......", ".......22.......", ".......22.......", ".......22.......",
    ".......22.......", ".......22.......", ".......22.......", ".......22.......", ".......22.......", ".......22.......", "......2222......", ".....222222....." };

static void build_map(st_project *p, const char *name, const char *const *rows, int h, int pal, int bg, bool wall,
                      const tiles_t *T, const types_t *O, int player) {
    int w = (int)strlen(rows[0]);
    int m = st_project_add_map(p, name, w, h, 0);
    if (m < 0) die("cannot add a map");
    st_map *mp = &p->map[m];
    mp->pal = pal;
    mp->bg = bg;
    st_tileset *t = &p->ts[0];
    for (int y = 0; y < h; y++) {
        if ((int)strlen(rows[y]) < w - 1) die("map row too short");
        for (int x = 0; x < w && rows[y][x]; x++) {
            char c = rows[y][x];
            int main = -1, back = -1, obj = -1;
            switch (c) {
            case '#': main = T->dirt; break;
            case 'B': main = T->brick; break;
            case '=': main = T->plank; break;
            case 'H': main = T->ladder; break;
            case '~': main = T->water; break;
            case '^': main = T->spikes; break;
            case 'I': main = T->ice; break;
            case 'M': main = T->shroom; break;
            case 'C': main = T->crate; break;
            case 'D': main = T->door; break;
            case 'G': main = T->gate; break;
            case 'S': back = T->sign; break;
            case '"': back = T->grass; break;
            case '*': back = T->flower; break;
            case 'P': obj = player; break;
            case 's': obj = O->seed; break;
            case 'L': obj = O->slime; break;
            case 'b': obj = O->bat; break;
            case 'n': obj = O->nest; break;
            case 'l': obj = O->lantern; break;
            case 't': obj = O->thorn; break;
            case 'k': obj = O->totem; break;
            case 'v': obj = O->plank; break;
            case 'c': obj = O->post; break;
            case '.': break;
            default: die("unknown map character");
            }
            if (main >= 0) st_map_paint(mp, t, 1, x, y, (uint16_t)(main + 1));
            if (back >= 0) st_map_paint(mp, t, 0, x, y, (uint16_t)(back + 1));
            else if (wall && main != T->brick) st_map_paint(mp, t, 0, x, y, (uint16_t)(T->stone + 1));   /* the wall behind */
            /* objects stand on the bottom of their cell, in its middle (as the map editor places them) */
            if (obj >= 0 && st_map_add_instance(mp, obj, x * 16 + 8, (y + 1) * 16 - 1) < 0) die("too many objects");
        }
    }
}

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "usage: kirabako-studio-example <folder.kbproj>\n"); return 2; }
    st_project p;
    st_project_init(&p, "Lantern Meadow");
    snprintf(p.id, sizeof p.id, "studio.lantern-meadow");
    snprintf(p.developer, sizeof p.developer, "Kirabako Studio example");
    snprintf(p.version, sizeof p.version, "1.0.0");

    /* palettes: one for each map */
    st_palette pal[3] = {
        { "Meadow", { 0x1b2a1f, 0x45663a, 0x8fb35a, 0xe2d68a, 0xfbf6e3 } },
        { "Moonlit Pond", { 0x14121f, 0x3b3561, 0x6f7fb0, 0xb9d3e0, 0xf4f1ff } },
        { "Lantern Tower", { 0x1a0f1f, 0x5a2a4a, 0xb5506a, 0xf0a868, 0xfff2d6 } },
    };
    p.pal[0] = pal[0];
    st_project_add_palette(&p, &pal[1]);
    st_project_add_palette(&p, &pal[2]);

    /* sprites */
    int s_hero = sprite(&p, "hero", 16, 16, 4, HERO);
    anim(&p.spr[s_hero], "still", 0, 2, 2, true);
    anim(&p.spr[s_hero], "run", 2, 2, 8, true);
    hitbox(&p.spr[s_hero], 4, 4, 8, 12);
    int s_slime = sprite(&p, "slime", 16, 16, 2, SLIME);
    anim(&p.spr[s_slime], "wobble", 0, 2, 4, true);
    hitbox(&p.spr[s_slime], 2, 7, 12, 9);
    int s_bat = sprite(&p, "bat", 16, 16, 2, BAT);
    anim(&p.spr[s_bat], "flap", 0, 2, 6, true);
    hitbox(&p.spr[s_bat], 3, 5, 10, 7);
    p.spr[s_bat].oy = 11;
    int s_seed = sprite(&p, "seed", 8, 8, 2, SEED);
    anim(&p.spr[s_seed], "glint", 0, 2, 3, true);
    int s_lantern = sprite(&p, "lantern", 16, 16, 3, LANTERN);
    anim(&p.spr[s_lantern], "dark", 0, 1, 1, true);
    anim(&p.spr[s_lantern], "lit", 1, 2, 6, true);
    hitbox(&p.spr[s_lantern], 4, 3, 8, 13);
    int s_thorn = sprite(&p, "thorn", 16, 16, 1, THORN);
    hitbox(&p.spr[s_thorn], 4, 8, 8, 8);
    int s_nest = sprite(&p, "nest", 16, 16, 1, NEST);
    int s_totem = sprite(&p, "totem", 16, 16, 1, TOTEM);
    int s_plank = sprite(&p, "plank", 32, 16, 1, PLANK);     /* (its lower half is empty: it lies level with a ledge) */
    hitbox(&p.spr[s_plank], 0, 0, 32, 5);
    int s_post = sprite(&p, "lamp post", 16, 16, 3, POST);
    anim(&p.spr[s_post], "out", 0, 1, 1, true);
    anim(&p.spr[s_post], "burning", 1, 2, 5, true);
    hitbox(&p.spr[s_post], 4, 0, 8, 16);
    for (int i = 0; i < p.nspr; i++)
        if (p.spr[i].nanims == 0) anim(&p.spr[i], "still", 0, 1, 1, true);

    /* the tile set: art, collision, built-in flags, auto-tiles */
    int ts = st_project_add_tileset(&p, "meadow", 16);
    if (ts != 0) die("cannot add the tile set");
    st_tileset *t = &p.ts[0];
    tiles_t T;
    struct { const char *const *art; int *id; int solid; const char *flag; } defs[] = {
        { T_DIRT, &T.dirt, 1, NULL },     { T_BRICK, &T.brick, 1, NULL },     { T_PLANK, &T.plank, 0, "one-way" },
        { T_LADDER, &T.ladder, 0, "ladder" }, { T_WATER, &T.water, 0, "water" }, { T_SPIKES, &T.spikes, 0, "hazard" },
        { T_ICE, &T.ice, 1, "slippery" }, { T_SHROOM, &T.shroom, 1, "bouncy" }, { T_CRATE, &T.crate, 1, "breakable" },
        { T_DOOR, &T.door, 0, "goal" },   { T_GATE, &T.gate, 1, NULL },       { T_SIGN, &T.sign, 0, NULL },
        { T_GRASS, &T.grass, 0, NULL },   { T_FLOWER, &T.flower, 0, NULL },   { T_STONE, &T.stone, 0, NULL },
    };
    for (size_t i = 0; i < sizeof defs / sizeof defs[0]; i++) {
        int k = i == 0 ? 0 : st_tileset_add_tile(t, -1);
        if (k < 0) die("tile set full");
        art(st_tile(t, k), 16, 16, defs[i].art);
        t->solid[k] = (uint8_t)defs[i].solid;
        if (defs[i].flag) t->flags[k] = 1u << st_flag_bit(&p, defs[i].flag);
        *defs[i].id = k;
    }
    /* the water moves: an animated tile of two frames (Animate this tile) */
    int water2 = st_tileset_add_frame(t, T.water);
    if (water2 < 0) die("cannot animate the water");
    for (int y = 0; y < 16; y++)   /* the second frame: the same water, half a tile further on */
        for (int x = 0; x < 16; x++) st_tile(t, water2)[y * 16 + x] = st_tile(t, T.water)[y * 16 + (x + 8) % 16];
    t->anim[0].fps = 2;
    /* the ground is an auto-tile set: paint with it and every cell takes the shape of its neighbours */
    int auto_first = st_tileset_make_auto(t, T.dirt);
    if (auto_first < 0) die("cannot make auto-tiles");
    T.dirt = auto_first;

    /* scripts and the custom flag */
    int sc_hint = st_project_add_script(&p, "hint", HINT_LUA);
    if (st_project_add_flag(&p, "hint", p.script[sc_hint].name) < 0) die("cannot add the flag");
    t->flags[T.sign] |= 1u << st_flag_bit(&p, "hint");
    st_project_add_script(&p, "lantern", LANTERN_LUA);
    st_project_add_script(&p, "bat nest", NEST_LUA);
    char totem_code[sizeof TOTEM_LUA + 16];
    snprintf(totem_code, sizeof totem_code, TOTEM_LUA, T.gate);
    st_project_add_script(&p, "totem", totem_code);

    /* objects: the player first */
    types_t O;
    O.player = st_project_add_objtype(&p, "hero", ST_BEH_PLATFORMER);
    p.obj[O.player].sprite = s_hero;
    snprintf(p.obj[O.player].anim_idle, ST_NAME_MAX, "still");
    snprintf(p.obj[O.player].anim_move, ST_NAME_MAX, "run");
    p.obj[O.player].jump = 52;
    /* the last map is seen from above: the same hero, walking in eight directions */
    O.walker = st_project_add_objtype(&p, "hero (top-down)", ST_BEH_TOPDOWN);
    p.obj[O.walker].sprite = s_hero;
    snprintf(p.obj[O.walker].anim_idle, ST_NAME_MAX, "still");
    snprintf(p.obj[O.walker].anim_move, ST_NAME_MAX, "run");
    O.seed = st_project_add_objtype(&p, "seed", ST_BEH_COLLECTIBLE);
    p.obj[O.seed].sprite = s_seed;
    snprintf(p.obj[O.seed].anim_idle, ST_NAME_MAX, "glint");
    p.obj[O.seed].value = 1;
    O.slime = st_project_add_objtype(&p, "slime", ST_BEH_PATROL);
    p.obj[O.slime].sprite = s_slime;
    snprintf(p.obj[O.slime].anim_move, ST_NAME_MAX, "wobble");
    p.obj[O.slime].speed = 24;
    O.bat = st_project_add_objtype(&p, "bat", ST_BEH_CHASER);
    p.obj[O.bat].sprite = s_bat;
    snprintf(p.obj[O.bat].anim_idle, ST_NAME_MAX, "flap");
    snprintf(p.obj[O.bat].anim_move, ST_NAME_MAX, "flap");
    p.obj[O.bat].speed = 22;
    p.obj[O.bat].range = 56;
    O.nest = st_project_add_objtype(&p, "bat nest", ST_BEH_NONE);
    p.obj[O.nest].sprite = s_nest;
    snprintf(p.obj[O.nest].script, ST_NAME_MAX, "bat nest");
    O.lantern = st_project_add_objtype(&p, "lantern", ST_BEH_NONE);
    p.obj[O.lantern].sprite = s_lantern;
    snprintf(p.obj[O.lantern].anim_idle, ST_NAME_MAX, "dark");
    snprintf(p.obj[O.lantern].anim_move, ST_NAME_MAX, "lit");
    snprintf(p.obj[O.lantern].script, ST_NAME_MAX, "lantern");
    O.thorn = st_project_add_objtype(&p, "thorn", ST_BEH_HAZARD);
    p.obj[O.thorn].sprite = s_thorn;
    O.totem = st_project_add_objtype(&p, "totem", ST_BEH_NONE);
    p.obj[O.totem].sprite = s_totem;
    snprintf(p.obj[O.totem].script, ST_NAME_MAX, "totem");
    O.plank = st_project_add_objtype(&p, "plank", ST_BEH_LIFT);
    p.obj[O.plank].sprite = s_plank;
    p.obj[O.plank].range = 136;
    O.post = st_project_add_objtype(&p, "lamp post", ST_BEH_CHECKPOINT);
    p.obj[O.post].sprite = s_post;
    snprintf(p.obj[O.post].anim_idle, ST_NAME_MAX, "out");
    snprintf(p.obj[O.post].anim_move, ST_NAME_MAX, "burning");

    /* maps, in play order */
    build_map(&p, "Meadow", MEADOW, (int)(sizeof MEADOW / sizeof MEADOW[0]), 0, 4, false, &T, &O, O.player);
    build_map(&p, "Moonlit Pond", POND, (int)(sizeof POND / sizeof POND[0]), 1, 0, false, &T, &O, O.player);
    build_map(&p, "Lantern Tower", TOWER, (int)(sizeof TOWER / sizeof TOWER[0]), 2, 0, true, &T, &O, O.player);
    build_map(&p, "Lantern Garden", GARDEN, (int)(sizeof GARDEN / sizeof GARDEN[0]), 1, 1, false, &T, &O, O.walker);

    /* moving backgrounds (Map settings): clouds drift over the meadow, stars stand far behind the pond */
    if (!st_project_back_preset(&p, 0, ST_BACKP_CLOUDS) || !st_project_back_preset(&p, 1, ST_BACKP_STARS)) die("no room for the backgrounds");

    /* sounds and music (Sound tab); each map loops its music, and one with the same music carries it on */
    make_sounds(&p);
    snprintf(p.map[0].music, ST_NAME_MAX, "Meadow Song");
    snprintf(p.map[1].music, ST_NAME_MAX, "Meadow Song");
    snprintf(p.map[2].music, ST_NAME_MAX, "Night Tower");
    snprintf(p.map[3].music, ST_NAME_MAX, "Meadow Song");
    t->pal = 0;

    /* the title and end screens, with their own pictures */
    int s_title = st_project_add_sprite(&p, "title picture", PW, PH);
    int s_end = st_project_add_sprite(&p, "end picture", PW, PH);
    if (s_title < 0 || s_end < 0) die("cannot add the pictures");
    for (int f = 0; f < 2; f++) {
        if (f) { st_sprite_add_frame(&p.spr[s_title], -1); st_sprite_add_frame(&p.spr[s_end], -1); }
        title_picture(st_sprite_frame(&p.spr[s_title], f), f);
        ending_picture(st_sprite_frame(&p.spr[s_end], f), f);
    }
    p.spr[s_title].nanims = p.spr[s_end].nanims = 0;
    anim(&p.spr[s_title], "flicker", 0, 2, 3, true);
    anim(&p.spr[s_end], "flicker", 0, 2, 3, true);
    p.spr[s_title].pal = 2;
    p.spr[s_end].pal = 1;
    st_card *c = &p.title;
    c->on = true;
    snprintf(c->title, sizeof c->title, "LANTERN MEADOW");
    snprintf(c->line, sizeof c->line, "Light the way home");
    snprintf(c->prompt, sizeof c->prompt, "Press A to start");
    c->sprite = s_title;
    snprintf(c->anim, sizeof c->anim, "flicker");
    c->scale = 3;
    c->size = 2;
    c->pal = 2;
    c->bg = 0;
    c->ink = 4;
    c = &p.ending;
    c->on = true;
    snprintf(c->title, sizeof c->title, "HOME AT LAST!");
    snprintf(c->line, sizeof c->line, "You lit {lanterns} lanterns");
    snprintf(c->prompt, sizeof c->prompt, "Press A to play again");
    c->sprite = s_end;
    snprintf(c->anim, sizeof c->anim, "flicker");
    c->scale = 3;
    c->size = 2;
    c->pal = 1;
    c->bg = 0;
    c->ink = 4;
    c->score = true;
    c->scores = true;                   /* the five best scores after it */
    snprintf(p.title.music, ST_NAME_MAX, "Lantern Theme");
    snprintf(p.ending.music, ST_NAME_MAX, "Home at Last");

    /* a variable and some events: rules made without code (Game tab: Variables and Game events; a map's events
     * are in its Map settings, an object's on its page) */
    int v = st_project_add_var(&p, "lanterns", 0);
    p.var[v].show = true;
    st_event *e;
    st_action *ac;
    int ei, ai;
#define EVENT(kind, owner, trig) do { ei = st_project_add_event(&p, kind, owner, trig); if (ei < 0) die("cannot add an event"); e = &p.ev[ei]; } while (0)
#define ACTION(k) do { ai = st_event_add_action(e, k); if (ai < 0) die("cannot add an action"); ac = &e->act[ai]; } while (0)
    EVENT(ST_OWN_GAME, 0, ST_TRIG_START);                       /* when the game starts: say what to do */
    ACTION(ST_ACT_MESSAGE);
    snprintf(ac->text, sizeof ac->text, "Light every lantern!");
    ac->a = 30;
    EVENT(ST_OWN_GAME, 0, ST_TRIG_BUTTON);                      /* SELECT, at any time: how it is going */
    e->param = 7;
    ACTION(ST_ACT_MESSAGE);
    snprintf(ac->text, sizeof ac->text, "So far: {score} points, {lanterns} lanterns");
    ac->a = 20;                                                 /* (no sound: it is not something won) */
    EVENT(ST_OWN_MAP, 1, ST_TRIG_TIMER);                        /* the pond: distant thunder every 7 seconds */
    e->param = 70;
    ACTION(ST_ACT_SHAKE);
    ac->a = 4;
    ACTION(ST_ACT_SOUND);
    snprintf(ac->ref, ST_NAME_MAX, "thunder");
    EVENT(ST_OWN_MAP, 2, ST_TRIG_START);                        /* the tower: a warning after a moment */
    ACTION(ST_ACT_WAIT);
    ac->a = 25;
    ACTION(ST_ACT_MESSAGE);
    snprintf(ac->text, sizeof ac->text, "Bats! Keep moving");
    ac->a = 20;
    EVENT(ST_OWN_MAP, 3, ST_TRIG_START);                        /* the garden: how many lanterns so far */
    ACTION(ST_ACT_MESSAGE);
    snprintf(ac->text, sizeof ac->text, "{lanterns} lanterns lit");
    ac->a = 30;
    EVENT(ST_OWN_MAP, 3, ST_TRIG_START);                        /* ... and a bonus, only for five or more */
    snprintf(e->cond_var, sizeof e->cond_var, "lanterns");
    e->cond_op = ST_OP_GE;
    e->cond_val = 5;
    ACTION(ST_ACT_SCORE);
    ac->a = 10;
    ACTION(ST_ACT_SOUND);
    snprintf(ac->ref, ST_NAME_MAX, "win");
    ACTION(ST_ACT_MUSIC);                                       /* ... and the theme for the last map */
    snprintf(ac->ref, ST_NAME_MAX, "Lantern Theme");
    EVENT(ST_OWN_OBJECT, O.slime, ST_TRIG_TOUCH);               /* an object's event: the slime squelches */
    ACTION(ST_ACT_SOUND);
    snprintf(ac->ref, ST_NAME_MAX, "squelch");
    /* dialogue: the totem in the garden talks (A next to it); its choices branch, and one sets a variable */
    effect(&p, "letter", ST_WAVE_SQUARE, 880, 880, 0, 10, 20, 50, 0, 0, 0, 0, 20);   /* a soft tick as letters appear */
    int listened = st_project_add_var(&p, "listened", 0);
    if (listened < 0) die("cannot add a variable");
    int d = st_project_add_dialogue(&p, "Totem");
    if (d < 0) die("cannot add a dialogue");
    st_dialogue *dl = &p.dlg[d];
    snprintf(dl->line[0].who, ST_NAME_MAX, "Totem");
    dl->line[0].portrait = s_totem;
    snprintf(dl->line[0].text, ST_DLG_TEXT, "Hmm? A little light-bringer, all the way out here in the garden.");
    st_dialogue_add_line(dl, 0);
    snprintf(dl->line[1].text, ST_DLG_TEXT, "You have lit {lanterns} lanterns so far. Shall I tell you how the gate opens?");
    st_dialogue_add_choice(dl);
    snprintf(dl->choice[0].text, ST_TEXT_MAX, "Yes, please");
    snprintf(dl->choice[0].next, ST_NAME_MAX, "Totem secret");
    snprintf(dl->choice[0].var, ST_NAME_MAX, "listened");
    dl->choice[0].value = 1;
    st_dialogue_add_choice(dl);
    snprintf(dl->choice[1].text, ST_TEXT_MAX, "Not now");
    d = st_project_add_dialogue(&p, "Totem secret");
    if (d < 0) die("cannot add a dialogue");
    dl = &p.dlg[d];
    snprintf(dl->line[0].who, ST_NAME_MAX, "Totem");
    dl->line[0].portrait = s_totem;
    snprintf(dl->line[0].text, ST_DLG_TEXT, "Gather every seed in this garden. When the last one is picked, I let the gate fall.");
    st_dialogue_add_line(dl, 0);
    snprintf(dl->line[1].who, ST_NAME_MAX, "Hero");
    dl->line[1].portrait = s_hero;
    snprintf(dl->line[1].text, ST_DLG_TEXT, "Every seed. Got it!");
    d = st_project_add_dialogue(&p, "How to play");
    if (d < 0) die("cannot add a dialogue");
    dl = &p.dlg[d];
    dl->line[0].portrait = s_lantern;
    snprintf(dl->line[0].text, ST_DLG_TEXT, "Left and Right run, A jumps (hold it to jump higher). Up and Down climb ladders.");
    st_dialogue_add_line(dl, 0);
    snprintf(dl->line[1].text, ST_DLG_TEXT, "Light the lanterns and pick up the seeds. Stomp on slimes, keep away from thorns and bats.");
    st_dialogue_add_line(dl, 1);
    snprintf(dl->line[2].text, ST_DLG_TEXT, "In the garden, talk to the totem with A. START pauses the game.");
    EVENT(ST_OWN_OBJECT, O.totem, ST_TRIG_TALK);                /* talking to the totem: its dialogue */
    ACTION(ST_ACT_DIALOGUE);
    snprintf(ac->ref, ST_NAME_MAX, "Totem");
    EVENT(ST_OWN_OBJECT, O.totem, ST_TRIG_TALK);                /* ... and after it, only if the player listened */
    snprintf(e->cond_var, sizeof e->cond_var, "listened");
    e->cond_op = ST_OP_EQ;
    e->cond_val = 1;
    ACTION(ST_ACT_WAIT);
    ac->a = 1;
    ACTION(ST_ACT_MESSAGE);
    snprintf(ac->text, sizeof ac->text, "The totem hums softly");
    ac->a = 20;
    /* how dialogue and menus look, and the ready-made menus */
    p.look.font = ST_FONT_SANS;
    p.look.box = ST_BOX_ROUND;
    p.look.bg = 0;
    p.look.border = 3;
    p.look.ink = 4;
    p.look.accent = 3;
    p.look.speed = 45;
    snprintf(p.look.blip, ST_NAME_MAX, "letter");
    p.menus.pause = true;
    p.menus.lives = 0;
    p.menus.title_menu = true;
    /* the title menu: a new game, carrying on the saved one (once there is one), and How to play */
    p.menus.saves = 1;
    p.menus.autosave = true;            /* saved as each map starts; the pause menu can save too */
    snprintf(p.menus.item[0].text, ST_TEXT_MAX, "New game");
    int ti = st_menus_add_item(&p.menus, ST_ITEM_CONTINUE);
    if (ti < 0) die("cannot add a menu item");
    ti = st_menus_add_item(&p.menus, ST_ITEM_DIALOGUE);
    if (ti < 0) die("cannot add a menu item");
    snprintf(p.menus.item[ti].ref, ST_NAME_MAX, "How to play");
    for (int m = 0; m < p.nmap; m++) p.map[m].show_name = true;   /* each map's name as it starts */
#undef EVENT
#undef ACTION

    char err[300];
    /* what the console's Library shows: a description and an icon (a lit lantern) */
    snprintf(p.description, sizeof p.description, "A four-level platformer: light the lanterns, find the seeds, open the tower's gate. The complete Kirabako Studio example.");
    st_project_icon_from_sprite(&p, s_lantern, 1);
    if (!st_project_save(&p, argv[1], err, sizeof err)) die(err);
    st_project_free(&p);
    printf("wrote %s\n", argv[1]);
    return 0;
}
