/* The Studio's templates: four complete small games to start a new project from (Start screen → New project).
 * Each is made the way you would make it in the Studio, kept small and plain so it is easy to change:
 *   Platformer          two levels: run, jump, stomp, coins, spikes, a flag at the end
 *   Top-down adventure  a village and a cave: talk to the elder, find the key, open the gate, take the treasure
 *   Shoot-'em-up        a ship, lasers and waves of enemies that come faster (four short scripts)
 *   Puzzle              push the crates onto the spots, three puzzles (one script)
 *   3D garden           a walled garden of blocks in 3D: gems to find, trees, thorns, a tower to climb
 * Written by kirabako-studio-templates into studio/assets/templates (test: template_projects). */
#include "ex_kit.h"
#include "templates.h"
#include "tpl_art.h"
#include "kirabako/kb_palette.h"

/* ------------------------------------------------------------------ things every template has */
static void basics(st_project *p, const char *title, const char *line, int hero_sprite, const char *a_does, const char *b_does) {
    ex_card(&p->title, title, line, "", hero_sprite, "idle", 4, 0, 0, 4, false, "Theme");
    ex_card(&p->ending, "YOU WIN!", "Thanks for playing", "Press A to play again", hero_sprite, "walk", 4, 0, 0, 4, true, "");
    p->menus.pause = true;
    p->menus.title_menu = true;
    p->menus.saves = 1;
    p->menus.autosave = true;
    p->menus.nitems = 0;
    snprintf(p->menus.item[st_menus_add_item(&p->menus, ST_ITEM_NEW)].text, ST_TEXT_MAX, "New game");
    st_menus_add_item(&p->menus, ST_ITEM_CONTINUE);
    int h = st_menus_add_item(&p->menus, ST_ITEM_DIALOGUE);
    snprintf(p->menus.item[h].ref, ST_NAME_MAX, "How to play");
    st_menus_add_item(&p->menus, ST_ITEM_SETTINGS);
    snprintf(p->opt.does[0], ST_NAME_MAX, "%s", a_does);   /* the words of the Controls menu (Player settings) */
    snprintf(p->opt.does[1], ST_NAME_MAX, "%s", b_does);
    snprintf(p->opt.does[5], ST_NAME_MAX, "Pause");
    p->look.font = ST_FONT_SANS;
    p->look.box = ST_BOX_ROUND;
    p->look.bg = 0;
    p->look.border = 3;
    p->look.ink = 4;
    p->look.accent = 3;
    p->look.speed = 45;
    snprintf(p->look.blip, ST_NAME_MAX, "letter");
}

static void sounds(st_project *p) {
    ex_effect(p, "letter", ST_WAVE_SQUARE, 880, 880, 0, 10, 20, 50, 0, 0, 0, 0, 20);
    ex_effect(p, "jump", ST_WAVE_SQUARE, 300, 620, 0, 40, 80, 40, 0, 0, 0, 0, 45);
    ex_effect(p, "collect", ST_WAVE_TRIANGLE, 988, 1976, 0, 30, 90, 50, 0, 0, 12, 40, 50);
    ex_effect(p, "hurt", ST_WAVE_NOISE, 300, 80, 0, 60, 200, 50, 0, 0, 0, 0, 55);
    ex_effect(p, "stomp", ST_WAVE_SQUARE, 500, 150, 0, 30, 90, 30, 0, 0, 0, 0, 45);
    ex_effect(p, "win", ST_WAVE_SQUARE, 523, 1046, 0, 200, 300, 50, 0, 0, 7, 80, 45);
}

/* a cheerful 32-step loop on two channels */
static void theme(st_project *p, int bpm) {
    st_tune *t = ex_tune(p, "Theme", bpm);
    ex_channel(t, 0, "C5 - E5 - G5 - E5 - F5 - A5 - G5 - - - | E5 - G5 - C6 - B5 - A5 - G5 - E5 - - -");
    ex_channel(t, 1, "C3 . G3 . C3 . G3 . F3 . C4 . G3 . B2 . | A2 . E3 . A2 . E3 . F3 . G3 . C3 . G3 .");
    t->wave[0] = ST_WAVE_SQUARE;
    t->wave[1] = ST_WAVE_TRIANGLE;
}

static int dialogue(st_project *p, const char *name, const char *who, int portrait, const char *const *lines, int n) {
    int d = st_project_add_dialogue(p, name);
    if (d < 0) ex_die("cannot add a dialogue");
    st_dialogue *dl = &p->dlg[d];
    for (int i = 0; i < n; i++) {
        if (i > 0 && st_dialogue_add_line(dl, i - 1) < 0) ex_die("dialogue too long");
        snprintf(dl->line[i].who, ST_NAME_MAX, "%s", who);
        dl->line[i].portrait = portrait;
        snprintf(dl->line[i].text, ST_DLG_TEXT, "%s", lines[i]);
    }
    return d;
}

static st_event *event(st_project *p, int owner_kind, int owner, int trigger) {
    int e = st_project_add_event(p, owner_kind, owner, trigger);
    if (e < 0) ex_die("cannot add an event");
    return &p->ev[e];
}
static st_action *action(st_event *e, int kind) {
    int k = st_event_add_action(e, kind);
    if (k < 0) ex_die("cannot add an action");
    return &e->act[k];
}

static int hero_sprite(st_project *p) {
    int s = ex_sprite(p, "hero", 16, 16, 3, 8, TPL_HERO);
    p->spr[s].nanims = 0;
    ex_anim(&p->spr[s], "idle", 0, 1, 1, true);
    ex_anim(&p->spr[s], "walk", 1, 2, 8, true);
    ex_hitbox(&p->spr[s], 4, 2, 8, 14);
    return s;
}

static void describe(st_project *p, const char *text) { snprintf(p->description, sizeof p->description, "%s", text); }


/* a song for the levels, made in the music editor's terms: four tracks, eight bars (C, A minor, F, G, twice) */
static void level_song(st_project *p, const char *name, int bpm) {
    int si = st_project_add_song(p, name);
    if (si < 0) ex_die("cannot add a song");
    st_song *s = &p->song[si];
    s->bpm = bpm;
    s->bars = 8;
    st_strack *lead = &s->track[0];
    lead->inst.pulse = 25;
    lead->inst.vib_depth = 3;
    lead->inst.vib_delay = 200;
    lead->volume = 55;
    int b = st_song_add_track(s, "Bass", ST_SRC_TRIANGLE), c = st_song_add_track(s, "Arp", ST_SRC_SAW), d = st_song_add_track(s, "Drums", ST_SRC_NOISE);
    if (b < 0 || c < 0 || d < 0) ex_die("cannot add tracks");
    s->track[c].volume = 25;
    s->track[c].inst.decay = 90;
    s->track[c].inst.sustain = 20;
    s->track[d].volume = 45;
    const int Q = ST_SONG_PPQ, E = Q / 2, S16 = Q / 4, BAR = 4 * Q;
    static const int roots[8] = { 48, 45, 41, 43, 48, 45, 41, 43 };              /* C A F G */
    static const int third[8] = { 4, 3, 4, 4, 4, 3, 4, 4 };
    /* the tune: two bars that answer each other, four times, the last ending home */
    static const int melody[4][8][2] = {   /* note (0 rest), eighths long */
        { { 72, 2 }, { 76, 1 }, { 79, 1 }, { 76, 2 }, { 74, 2 }, { 72, 2 }, { 69, 2 }, { 0, 4 } },
        { { 69, 2 }, { 72, 1 }, { 77, 1 }, { 76, 2 }, { 74, 2 }, { 71, 4 }, { 0, 4 }, { 0, 0 } },
        { { 72, 2 }, { 76, 1 }, { 79, 1 }, { 81, 2 }, { 79, 2 }, { 77, 2 }, { 76, 2 }, { 0, 4 } },
        { { 77, 2 }, { 76, 1 }, { 74, 1 }, { 72, 2 }, { 74, 2 }, { 72, 8 }, { 0, 0 }, { 0, 0 } },
    };
    for (int phrase = 0; phrase < 4; phrase++) {
        int at = phrase * 2 * BAR;
        for (int i = 0; i < 8 && melody[phrase][i][1]; i++) {
            int len = melody[phrase][i][1] * E;
            if (melody[phrase][i][0]) st_song_add_note(lead, at, len - 4, melody[phrase][i][0], 100);
            at += len;
        }
    }
    for (int bar = 0; bar < 8; bar++) {
        int at = bar * BAR, r = roots[bar];
        static const int bass[8] = { 0, 0, 7, 0, 12, 0, 7, 0 };   /* root, root, fifth, root, octave ... in eighths */
        for (int i = 0; i < 8; i++) st_song_add_note(&s->track[b], at + i * E, E - 6, r + bass[i] - 12, i % 2 ? 80 : 110);
        const int chord[4] = { r + 12, r + 12 + third[bar], r + 19, r + 24 };
        for (int i = 0; i < 16; i++) st_song_add_note(&s->track[c], at + i * S16, S16, chord[i % 4], i % 4 ? 70 : 100);
        for (int i = 0; i < 8; i++) st_song_add_note(&s->track[d], at + i * E, E / 2, 96, i % 2 ? 50 : 70);    /* hi-hat */
        st_song_add_note(&s->track[d], at, E, 40, 120);                                                      /* kick */
        st_song_add_note(&s->track[d], at + 2 * Q, E, 40, 120);
        st_song_add_note(&s->track[d], at + Q, E, 64, 110);                                                  /* snare */
        st_song_add_note(&s->track[d], at + 3 * Q, E, 64, 110);
    }
    s->nmarkers = 2;
    snprintf(s->marker[0].name, ST_NAME_MAX, "verse");
    snprintf(s->marker[1].name, ST_NAME_MAX, "again");
    s->marker[1].tick = 4 * BAR;
}

/* ------------------------------------------------------------------ tiles */
static const char *const T_GROUND[] = {
    "3333333333333333", "3343333334333343", "2232222322223222", "1111111111111111", "1121111111211111", "1111111111111111",
    "1111121111111211", "1111111111111111", "1211111112111111", "1111111111111111", "1111111211111111", "1111111111111121",
    "1121111111111111", "1111111111211111", "1111112111111111", "1111111111111111" };
static const char *const T_BRICK[] = {
    "0000000000000000", "0222222202222220", "0233333202333320", "0222222202222220", "0000000000000000", "2220222222202222",
    "3320233333202333", "2220222222202222", "0000000000000000", "0222222202222220", "0233333202333320", "0222222202222220",
    "0000000000000000", "2220222222202222", "3320233333202333", "2220222222202222" };
static const char *const T_SPIKES[] = {
    "................", "................", "................", "................", "................", "................",
    "................", "...4.......4....", "..434.....434...", "..434.....434...", ".43334...43334..", ".43334...43334..",
    "4333334.4333334.", "4333334.4333334.", "0000000000000000", "0000000000000000" };
static const char *const T_FLAG[] = {
    "..00............", "..0400000.......", "..04333330......", "..043333330.....", "..0433333330....", "..04333330......",
    "..0400000.......", "..04............", "..04............", "..04............", "..04............", "..04............",
    "..04............", "..04............", ".0000...........", "0000000........." };
static const char *const T_LADDER[] = {
    ".02..........20.", ".02222222222220.", ".02..........20.", ".02..........20.", ".02..........20.", ".02222222222220.",
    ".02..........20.", ".02..........20.", ".02..........20.", ".02222222222220.", ".02..........20.", ".02..........20.",
    ".02..........20.", ".02222222222220.", ".02..........20.", ".02..........20." };
static const char *const T_BUSH[] = {
    "................", "................", "................", "................", "................", "................",
    "................", "......2222......", "....22333322....", "...2333333332...", "..233334333332..", "..233333333432..",
    ".23343333333332.", ".23333333333332.", ".22222222222222.", "................" };
static const char *const T_CLOUD[] = {
    "................", "................", "................", "......4444......", "....44444444....", "...4444444444...",
    "..444444444444..", ".44444444444444.", ".44444444444444.", "..444444444444..", "................", "................",
    "................", "................", "................", "................" };

/* ------------------------------------------------------------------ Platformer */
static const char *const P_LEVEL1[15] = {
    "........................................",
    ".....oo...............oo.........oo.....",
    "....oooo.............oooo.......oooo....",
    "........................................",
    "............................ccc.........",
    "........................................",
    "................ccc................ccc..",
    "...............BBBBB..............HBBBB.",
    "..................................H.....",
    ".........ccc......................H.....",
    ".........BBBB.....................H.....",
    "..P..i........s....*.......s.U....H....F",
    "#######.###############..######.########",
    "#######^###############^^######^########",
    "########################################",
};
static const char *const P_LEVEL2[15] = {
    "........................................",
    "....oo..........oo...............oo.....",
    "...oooo........oooo........b....oooo....",
    "........................................",
    "............b...........................",
    ".......................cccc.............",
    "......................HBBBBB............",
    "......................H.................",
    "..........ccc.........H.................",
    "..........BBBB........H.................",
    "......................H.................",
    "..P..*...........k.s..H..........s..*..F",
    "########.#####...#######L.....##########",
    "########^#####^^^#######^^^^^^##########",
    "########################################",
};

/* a plank that moves (its lower half is empty, so that it lies level with the ground around it), a flag that goes up
 * at a checkpoint, a star to throw */
static const char *const S_PLANK[] = {
    ".000000000000000000000000000000.", "04444444444444444444444444444440", "03333333333333333333333333333330", "02223222222232222222322222223220",
    "02222222222222222222222222222220", ".000000000000000000000000000000.", "....00..................00......", "................................",
    "................................", "................................", "................................", "................................",
    "................................", "................................", "................................", "................................" };
static const char *const S_CHECK[] = {
    "................", "................", "................", "................", "................", "................",
    "................", ".......00.......", ".......0220.....", ".......022220...", ".......02222220.", ".......04.00000.",
    ".......04.......", ".......04.......", "......0000......", ".....000000.....",
    ".......000......", ".......0440.....", ".......044440...", ".......04444440.", ".......0444440..", ".......04440....",
    ".......040......", ".......04.......", ".......04.......", ".......04.......", ".......04.......", ".......04.......",
    ".......04.......", ".......04.......", "......0000......", ".....000000.....",
    ".......000......", ".......04440....", ".......0444440..", ".......0444440..", ".......044444440", ".......0444440..",
    ".......0000.....", ".......04.......", ".......04.......", ".......04.......", ".......04.......", ".......04.......",
    ".......04.......", ".......04.......", "......0000......", ".....000000....." };
static const char *const S_STAR[] = { "...44...", "...44...", "44444444", ".444444.", "..4444..", ".444444.", ".44..44.", ".4....4.",
                                      "4..44..4", ".444444.", ".444444.", "44444444", "44444444", ".444444.", ".444444.", "4..44..4" };
/* the flag at the end, waving */
static const char *const T_FLAG2[] = {
    "..00............", "..0400..........", "..043330000.....", "..04333333300...", "..0433333330....", "..043333330.....",
    "..04000330......", "..04...00.......", "..04............", "..04............", "..04............", "..04............",
    "..04............", "..04............", ".0000...........", "0000000........." };

/* the HUD's hearts: a full one and an empty one */
static const char *const S_HEART[] = { ".00.00.", "0440440", "0444440", ".04440.", "..040..", "...0..." };
static const char *const S_HEART_EMPTY[] = { ".00.00.", "0110110", "0111110", ".01110.", "..010..", "...0..." };

static const char PLATFORM_NOTES[] =
"A platformer template: two levels with coins, slimes, stars to throw, moving planks, a checkpoint, spikes, hills that "
"move behind, a song and best scores. Change the art (Art), levels (World), speeds (Objects), music (Sound) and words (Game).";

void make_tpl_platformer(const char *dir) {
    st_project p;
    st_project_init(&p, "Platformer");
    ex_tiles_reset();
    if (st_project_add_tileset(&p, "ground", 16) != 0) ex_die("cannot add the tile set");
    describe(&p, PLATFORM_NOTES);
    sounds(&p);
    theme(&p, 132);
    int hero = hero_sprite(&p);
    int coin = ex_sprite(&p, "coin", 16, 16, 2, 4, TPL_COIN);
    ex_hitbox(&p.spr[coin], 4, 4, 8, 8);
    int slime = ex_sprite(&p, "slime", 16, 16, 2, 3, TPL_SLIME);
    ex_hitbox(&p.spr[slime], 2, 8, 12, 7);
    int bat = ex_sprite(&p, "bat", 16, 16, 2, 6, TPL_BAT);
    ex_hitbox(&p.spr[bat], 3, 4, 10, 8);
    int sign = ex_sprite(&p, "sign", 16, 16, 1, 1, TPL_SIGN);
    int ground = ex_tile(&p, T_GROUND, true, NULL);
    int brick = ex_tile(&p, T_BRICK, true, NULL);
    int spikes = ex_tile(&p, T_SPIKES, false, "hazard");
    int flag = ex_tile(&p, T_FLAG, false, "goal");
    int ladder = ex_tile(&p, T_LADDER, false, "ladder");
    int bush = ex_tile(&p, T_BUSH, false, NULL);
    int cloud = ex_tile(&p, T_CLOUD, false, NULL);
    int o_hero = ex_object(&p, "hero", ST_BEH_PLATFORMER, hero, "idle", "walk", NULL);
    p.obj[o_hero].jump = 56;   /* pixels: a bit more than three tiles, so every platform can be reached */
    int o_coin = ex_object(&p, "coin", ST_BEH_COLLECTIBLE, coin, "play", NULL, NULL);
    p.obj[o_coin].value = 10;
    int o_slime = ex_object(&p, "slime", ST_BEH_PATROL, slime, "play", "play", NULL);
    p.obj[o_slime].speed = 30;
    int o_bat = ex_object(&p, "bat", ST_BEH_CHASER, bat, "play", "play", NULL);
    p.obj[o_bat].speed = 35;
    p.obj[o_bat].range = 90;
    int o_sign = ex_object(&p, "sign", ST_BEH_NONE, sign, NULL, NULL, NULL);
    /* moving platforms: one goes across, one up and down */
    int plank = ex_sprite(&p, "plank", 32, 16, 1, 1, S_PLANK);
    ex_hitbox(&p.spr[plank], 0, 0, 32, 6);
    int o_plank = ex_object(&p, "plank", ST_BEH_LIFT, plank, NULL, NULL, NULL);
    p.obj[o_plank].range = 72;
    int o_up = ex_object(&p, "plank going up", ST_BEH_LIFT, plank, NULL, NULL, NULL);
    p.obj[o_up].way = ST_WAY_UPDOWN;
    p.obj[o_up].range = 88;
    /* a checkpoint: its flag goes up (the Moving animation) once the player has been there */
    int check = ex_sprite(&p, "checkpoint", 16, 16, 3, 4, S_CHECK);
    p.spr[check].nanims = 0;
    ex_anim(&p.spr[check], "down", 0, 1, 1, true);
    ex_anim(&p.spr[check], "up", 1, 2, 4, true);
    ex_hitbox(&p.spr[check], 4, 0, 8, 16);
    int o_check = ex_object(&p, "checkpoint", ST_BEH_CHECKPOINT, check, "down", "up", NULL);
    /* the hero throws stars with B: a shot (Objects) and an event of the hero (its page → Edit events) */
    int star = ex_sprite(&p, "star", 8, 8, 2, 10, S_STAR);
    int o_star = ex_object(&p, "star", ST_BEH_SHOT, star, "play", "play", NULL);
    p.obj[o_star].speed = 150;
    p.obj[o_star].range = 110;
    /* the flag waves: an animated tile (Art → the tile set → Animate this tile) */
    int flag2 = st_tileset_add_frame(&p.ts[0], flag);
    if (flag2 < 0) ex_die("cannot animate the flag");
    ex_art(st_tile(&p.ts[0], flag2), 16, 16, T_FLAG2);
    p.ts[0].anim[0].fps = 3;
    const ex_key keys[] = {
        { '.', -1, -1, -1 }, { '#', ground, -1, -1 }, { 'B', brick, -1, -1 }, { '^', -1, spikes, -1 }, { 'F', -1, flag, -1 },
        { 'H', -1, ladder, -1 }, { '*', -1, bush, -1 }, { 'o', -1, cloud, -1 }, { 'P', -1, -1, o_hero }, { 'c', -1, -1, o_coin },
        { 's', -1, -1, o_slime }, { 'b', -1, -1, o_bat }, { 'i', -1, -1, o_sign },
        { 'L', -1, -1, o_plank }, { 'U', -1, -1, o_up }, { 'k', -1, -1, o_check },
    };
    int m1 = ex_map(&p, "Level 1", P_LEVEL1, 15, keys, (int)(sizeof keys / sizeof keys[0]), 0, 0, -1);
    int m2 = ex_map(&p, "Level 2", P_LEVEL2, 15, keys, (int)(sizeof keys / sizeof keys[0]), 0, 0, -1);
    /* spikes and the flag sit on the back layer: they are not solid, the runtime checks their flags */
    /* hills behind the levels that move more slowly than the ground (Map settings → Moving backgrounds): the
     * ready-made ones, without the near row, and darker */
    if (!st_project_back_preset(&p, m1, ST_BACKP_HILLS)) ex_die("no room for the hills");
    st_project_delete_sprite(&p, p.map[m1].back[1].sprite);
    st_sprite *hills = &p.spr[p.map[m1].back[0].sprite];
    snprintf(hills->name, ST_NAME_MAX, "hills");
    for (int y = 0; y < hills->h; y++)
        for (int x = 0; x < hills->w; x++) {
            uint8_t *q = &hills->px[y * hills->w + x];
            if (*q < 5) *q = *q == 3 || (x + y) % 2 == 0 ? 1 : 0;   /* a mix with the dark: the ground and its pits stand out */
        }
    p.map[m1].back[0].y = 120;
    p.map[m2].back[p.map[m2].nback++] = p.map[m1].back[0];
    level_song(&p, "Level song", 132);   /* a song (Sound tab → Songs): the console plays its notes */
    for (int m = m1; m <= m2; m++) { p.map[m].show_name = true; snprintf(p.map[m].music, ST_NAME_MAX, "Level song"); }
    p.menus.lives = 3;
    static const char *const help[] = {
        "Left and Right run. A jumps: hold it to jump higher. Up and Down climb ladders.",
        "Pick up coins. Stomp on slimes from above, or throw stars with B. Keep away from the bat and the spikes.",
        "Reach the flag at the end of each level. START pauses; the game saves at every level.",
    };
    dialogue(&p, "How to play", "", coin, help, 3);
    static const char *const tip[] = { "Jump on a slime to stomp it. Bats chase you when you come close: throw a star with B!" };
    dialogue(&p, "Sign", "Sign", -1, tip, 1);
    st_event *e = event(&p, ST_OWN_OBJECT, o_sign, ST_TRIG_TALK);
    snprintf(action(e, ST_ACT_DIALOGUE)->ref, ST_NAME_MAX, "Sign");
    e = event(&p, ST_OWN_GAME, 0, ST_TRIG_START);
    st_action *ac = action(e, ST_ACT_MESSAGE);
    snprintf(ac->text, sizeof ac->text, "Run to the flag!");
    ac->a = 20;
    /* effects: a sparkle for each coin (Art tab → Particles), and level 2 opens in a circle */
    int sparkle = st_project_add_pfx(&p, "sparkle", ST_PFXP_SPARKLE);
    p.pfx[sparkle].count = 12;
    e = event(&p, ST_OWN_OBJECT, o_coin, ST_TRIG_TOUCH);
    snprintf(action(e, ST_ACT_PARTICLES)->ref, ST_NAME_MAX, "sparkle");
    /* B: throw a star, at most two at once; a slime or a bat that is gone leaves a puff of sparkles */
    e = event(&p, ST_OWN_OBJECT, o_hero, ST_TRIG_BUTTON);
    e->param = 1;
    ac = action(e, ST_ACT_SHOOT);
    snprintf(ac->ref, ST_NAME_MAX, "star");
    ac->b = 2;
    for (int k = 0; k < 2; k++) {
        e = event(&p, ST_OWN_OBJECT, k ? o_bat : o_slime, ST_TRIG_REMOVED);
        snprintf(action(e, ST_ACT_PARTICLES)->ref, ST_NAME_MAX, "sparkle");
        action(e, ST_ACT_SCORE)->a = 20;
    }
    /* every coin of a level: a bonus */
    for (int m = m1; m <= m2; m++) {
        e = event(&p, ST_OWN_MAP, m, ST_TRIG_NONE_LEFT);
        e->param = o_coin;
        action(e, ST_ACT_SCORE)->a = 100;
        ac = action(e, ST_ACT_MESSAGE);
        snprintf(ac->text, sizeof ac->text, "Every coin! +100");
        snprintf(action(e, ST_ACT_SOUND)->ref, ST_NAME_MAX, "win");
    }
    p.map[m2].trans = ST_TRANS_IRIS;
    p.map[m2].trans_colour = 0;
    p.map[m2].trans_time = 4;
    /* its own HUD (Game tab → HUD): a heart for each life, the score in six digits, the coins left on the level */
    int heart = ex_sprite(&p, "heart", 7, 6, 1, 1, S_HEART);
    int heart_empty = ex_sprite(&p, "heart empty", 7, 6, 1, 1, S_HEART_EMPTY);
    p.hud.custom = true;
    int hi = st_hud_add(&p, ST_HUD_ICONS);
    snprintf(p.hud.item[hi].name, ST_NAME_MAX, "hearts");
    p.hud.item[hi].sprite = heart;
    p.hud.item[hi].sprite2 = heart_empty;
    p.hud.item[hi].max = 3;
    p.hud.item[hi].x = 5;
    p.hud.item[hi].y = 5;
    hi = st_hud_add(&p, ST_HUD_NUMBER);
    snprintf(p.hud.item[hi].name, ST_NAME_MAX, "score");
    snprintf(p.hud.item[hi].text, ST_TEXT_MAX, "%s", "");
    p.hud.item[hi].digits = 6;
    p.hud.item[hi].x = 199;
    p.hud.item[hi].y = 5;
    p.hud.item[hi].edge = 0;
    hi = st_hud_add(&p, ST_HUD_NUMBER);
    snprintf(p.hud.item[hi].name, ST_NAME_MAX, "coins left");
    snprintf(p.hud.item[hi].text, ST_TEXT_MAX, "COINS ");
    p.hud.item[hi].value = ST_HV_LEFT;
    p.hud.item[hi].x = 5;
    p.hud.item[hi].y = 15;
    p.hud.item[hi].edge = 0;
    basics(&p, "PLATFORMER", "A Kirabako Studio template", hero, "Jump", "Throw a star");
    p.title.trans = p.ending.trans = ST_TRANS_FADE;
    p.title.trans_time = p.ending.trans_time = 4;
    p.ending.scores = true;   /* the best scores after the end screen */
    st_project_icon_from_sprite(&p, hero, 0);
    ex_save(&p, dir);
}

/* ------------------------------------------------------------------ Top-down adventure */
static const char *const T_GRASS[] = {
    "2222222222222222", "2222232222222222", "2222222222222232", "2322222222222222", "2222222223222222", "2222222222222222",
    "2222222222222222", "2222322222222322", "2222222222222222", "2222222222222222", "2232222222322222", "2222222222222222",
    "2222222222222222", "2222222322222222", "3222222222222222", "2222222222222223" };
static const char *const T_PATH[] = {
    "3333333333333333", "3334333333333333", "3333333333343333", "3333333333333333", "3333343333333333", "3333333333333343",
    "3333333333333333", "3433333333333333", "3333333334333333", "3333333333333333", "3333333333333333", "3333433333333433",
    "3333333333333333", "3333333333333333", "3333333343333333", "3333333333333333" };
static const char *const T_TREE[] = {
    "......0000......", "....00333300....", "...0333333330...", "..033334333330..", "..033333333430..", ".03343333333330.",
    ".03333333333330.", ".03333334333330.", "..033333333330..", "...0033333300...", ".....000000.....", "......0110......",
    "......0110......", "......0110......", ".....001100.....", "................" };
static const char *const T_WALL[] = {
    "0000000000000000", "0111111101111110", "0111111101111110", "0000000000000000", "1110111111101111", "1110111111101111",
    "0000000000000000", "0111111101111110", "0111111101111110", "0000000000000000", "1110111111101111", "1110111111101111",
    "0000000000000000", "0111111101111110", "0111111101111110", "0000000000000000" };
static const char *const T_GATE[] = {
    "0000000000000000", "0220220220220220", "0220220220220220", "0000000000000000", "0220220220220220", "0220220220220220",
    "0220224444220220", "0220224004220220", "0220224444220220", "0220220220220220", "0000000000000000", "0220220220220220",
    "0220220220220220", "0220220220220220", "0000000000000000", "0000000000000000" };
static const char *const T_FLOOR[] = {
    "1111111111111111", "1101111111111111", "1111111111110111", "1111111111111111", "1111110111111111", "1111111111111111",
    "1111111111111101", "1011111111111111", "1111111111111111", "1111111101111111", "1111111111111111", "1111111111111111",
    "1111011111111011", "1111111111111111", "1111111111111111", "1111111110111111" };
static const char *const T_ROCK[] = {
    "0000000000000000", "0011100000111000", "0122210001222100", "0122221012222100", "0012221012221000", "0001110001110000",
    "0000000000000000", "0000111110000000", "0001222221000000", "0012222222100000", "0012222222100000", "0001222221000000",
    "0000111110000110", "0000000000001221", "0000000000001221", "0000000000000110" };
static const char *const S_ELDER[] = {
    "......0000......", ".....044440.....", "....04444440....", "....04040440....", "....04444440....", ".....044440.....",
    "....00444400....", "...0333333330...", "...0333333330..0", "...0303333030.02", "...0303333030.02", "....03333330..02",
    "....03333330..02", "....03333330..02", "....00000000..00", "................" };
static const char *const S_KEY[] = {
    "................", "................", "................", "....0000........", "...044440.......", "..04400440......",
    "..04000040......", "..04400440000000", "...0444404444440", "....0000.0400400", ".........0400400", "..........00.00.",
    "................", "................", "................", "................" };
static const char *const S_LOCK[] = {
    "................", "................", ".....000000.....", "....04444440....", "....040..040....", "....040..040....",
    "...0000000000...", "...0333333330...", "...0333003330...", "...0333003330...", "...0333303330...", "...0333333330...",
    "...0000000000...", "................", "................", "................" };
static const char *const S_STAIRS[] = {
    "0000000000000000", "0111111111111110", "0100000000000010", "0100000000000010", "0122222222222210", "0100000000000010",
    "0100000000000010", "0133333333333310", "0100000000000010", "0100000000000010", "0144444444444410", "0100000000000010",
    "0100000000000010", "0111111111111110", "0000000000000000", "................" };
static const char *const S_GEM[] = {
    "................", "................", "................", "................", ".....000000.....", "....04444440....",
    "...0443333440...", "..044333333440..", "...0433333340...", "....04333340....", ".....043340.....", "......0440......",
    ".......00.......", "................", "................", "................",
    "................", "................", "................", "................", ".....000000.....", "....04444440....",
    "...0444444440...", "..044443344440..", "...0443333440...", "....04433440....", ".....044440.....", "......0440......",
    ".......00.......", "................", "................", "................" };
static const char *const S_BEETLE[] = {
    "................", "................", "................", "...0........0...", "....0......0....", ".....000000.....",
    "....01111110....", "...0122112210...", "..011221122110..", "..011111111110..", "..012211112210..", "...0122112210...",
    "....01111110....", "...0.000000.0...", "..0..........0..", "................",
    "................", "................", "................", "....0......0....", ".....0....0.....", ".....000000.....",
    "....01111110....", "...0122112210...", "..011221122110..", "..011111111110..", "..012211112210..", "...0122112210...",
    "....01111110....", "....0000000.....", "...0........0...", "................" };
static const char *const S_CHEST[] = {
    "................", "................", "................", "..000000000000..", ".02222222222220.", ".02333333333320.",
    ".02333333333320.", ".00000044000000.", ".02222044022220.", ".02333300333320.", ".02333333333320.", ".02333333333320.",
    ".02222222222220.", ".00000000000000.", "................", "................" };

static const char *const V_MAP[15] = {
    "TTTTTTTTTTTTTTTTTTTTTTTTT",
    "T.......T.........T.....T",
    "T..T..........T.........T",
    "T......====.........T...T",
    "T......=..=......T......T",
    "T..P...=.E=.............T",
    "T......=..=====.........T",
    "T.T....=......=....T....T",
    "T......========.........T",
    "T.............=.........T",
    "TT..T.....T...=...T...k.T",
    "T.............=.........T",
    "TWWWWWWWWWWWWWLWWWWWWWWWT",
    "TW...g.....g..G..g...SW.T",
    "TWWWWWWWWWWWWWWWWWWWWWWTT",
};
static const char *const C_MAP[15] = {
    "RRRRRRRRRRRRRRR",
    "R.............R",
    "R.g...RR....g.R",
    "R.....RR......R",
    "R..b.......b..R",
    "R....RRRRR....R",
    "R.g..R...R..g.R",
    "R....R.C.R....R",
    "R....R...R....R",
    "R.............R",
    "R..b.......b..R",
    "R.............R",
    "R..RR..P...RR.R",
    "Ru............R",
    "RRRRRRRRRRRRRRR",
};

static const char TOPDOWN_NOTES[] =
"A top-down adventure template: a village and a cave. Talk to the elder, find the key, open the gate, take the stairs "
"down, collect gems and reach the treasure while beetles chase you. All of it is behaviours and events: no code.";

void make_tpl_topdown(const char *dir) {
    st_project p;
    st_project_init(&p, "Top-down adventure");
    ex_tiles_reset();
    if (st_project_add_tileset(&p, "land", 16) != 0) ex_die("cannot add the tile set");
    describe(&p, TOPDOWN_NOTES);
    sounds(&p);
    ex_effect(&p, "door", ST_WAVE_SQUARE, 200, 100, 0, 80, 160, 30, 0, 0, 5, 60, 45);
    theme(&p, 110);
    int hero = hero_sprite(&p);
    int elder = ex_sprite(&p, "elder", 16, 16, 1, 1, S_ELDER);
    int key = ex_sprite(&p, "key", 16, 16, 1, 1, S_KEY);
    int lock = ex_sprite(&p, "lock", 16, 16, 1, 1, S_LOCK);
    int stairs = ex_sprite(&p, "stairs", 16, 16, 1, 1, S_STAIRS);
    int gem = ex_sprite(&p, "gem", 16, 16, 2, 3, S_GEM);
    ex_hitbox(&p.spr[gem], 3, 4, 10, 9);
    int beetle = ex_sprite(&p, "beetle", 16, 16, 2, 6, S_BEETLE);
    ex_hitbox(&p.spr[beetle], 3, 5, 10, 9);
    int chest = ex_sprite(&p, "chest", 16, 16, 1, 1, S_CHEST);
    int grass = ex_tile(&p, T_GRASS, false, NULL);
    int path = ex_tile(&p, T_PATH, false, NULL);
    int tree = ex_tile(&p, T_TREE, true, NULL);
    int wall = ex_tile(&p, T_WALL, true, NULL);
    int gate = ex_tile(&p, T_GATE, true, NULL);
    int floor_ = ex_tile(&p, T_FLOOR, false, NULL);
    int rock = ex_tile(&p, T_ROCK, true, NULL);
    int o_hero = ex_object(&p, "hero", ST_BEH_TOPDOWN, hero, "idle", "walk", NULL);
    int o_elder = ex_object(&p, "elder", ST_BEH_NONE, elder, NULL, NULL, NULL);
    int o_key = ex_object(&p, "key", ST_BEH_NONE, key, NULL, NULL, NULL);
    int o_lock = ex_object(&p, "lock", ST_BEH_NONE, lock, NULL, NULL, NULL);
    int o_down = ex_object(&p, "stairs down", ST_BEH_NONE, stairs, NULL, NULL, NULL);
    int o_up = ex_object(&p, "stairs up", ST_BEH_NONE, stairs, NULL, NULL, NULL);
    int o_gem = ex_object(&p, "gem", ST_BEH_COLLECTIBLE, gem, "play", NULL, NULL);
    p.obj[o_gem].value = 5;
    int o_beetle = ex_object(&p, "beetle", ST_BEH_CHASER, beetle, "play", "play", NULL);
    p.obj[o_beetle].speed = 30;
    p.obj[o_beetle].range = 70;
    int o_chest = ex_object(&p, "treasure", ST_BEH_NONE, chest, NULL, NULL, NULL);
    const ex_key vk[] = {
        { '.', -1, grass, -1 }, { '=', -1, path, -1 }, { 'T', tree, grass, -1 }, { 'W', wall, path, -1 }, { 'G', gate, path, -1 },
        { 'L', -1, path, o_lock }, { 'P', -1, grass, o_hero }, { 'E', -1, path, o_elder }, { 'k', -1, grass, o_key },
        { 'g', -1, path, o_gem }, { 'S', -1, path, o_down },
    };
    int village = ex_map(&p, "Village", V_MAP, 15, vk, (int)(sizeof vk / sizeof vk[0]), 0, 2, -1);
    const ex_key ck[] = {
        { '.', -1, floor_, -1 }, { 'R', rock, floor_, -1 }, { 'g', -1, floor_, o_gem }, { 'b', -1, floor_, o_beetle },
        { 'C', -1, floor_, o_chest }, { 'P', -1, floor_, o_hero }, { 'u', -1, floor_, o_up },
    };
    int cave = ex_map(&p, "Cave", C_MAP, 15, ck, (int)(sizeof ck / sizeof ck[0]), 0, 1, -1);
    p.map[village].show_name = p.map[cave].show_name = true;
    snprintf(p.map[village].music, ST_NAME_MAX, "Theme");
    st_project_add_var(&p, "key", 0);
    p.menus.lives = 3;
    /* the gate's cell in the village (the G in the map above) */
    int gate_x = -1, gate_y = -1;
    for (int y = 0; y < 15; y++) { const char *g = strchr(V_MAP[y], 'G'); if (g) { gate_x = (int)(g - V_MAP[y]); gate_y = y; } }
    static const char *const help[] = {
        "The arrows walk. Stand next to someone and press A to talk.",
        "Find the key to open the gate, then take the stairs down. Beetles chase you: three touches and the game is over.",
        "START pauses. The game saves whenever you go to the village or the cave.",
    };
    dialogue(&p, "How to play", "", key, help, 3);
    static const char *const hello[] = {
        "Ah, a traveller! Our treasure is hidden in the cave under the village.",
        "The gate to the stairs is locked, and I dropped the key somewhere east of here.",
    };
    int d = dialogue(&p, "Elder", "Elder", elder, hello, 2);
    st_dialogue_add_choice(&p.dlg[d]);
    snprintf(p.dlg[d].choice[0].text, ST_TEXT_MAX, "I will find it");
    st_dialogue_add_choice(&p.dlg[d]);
    snprintf(p.dlg[d].choice[1].text, ST_TEXT_MAX, "Where exactly?");
    snprintf(p.dlg[d].choice[1].next, ST_NAME_MAX, "Elder hint");
    static const char *const hint[] = { "Past the trees on the right, near the big wall. Good luck!" };
    dialogue(&p, "Elder hint", "Elder", elder, hint, 1);
    st_event *e = event(&p, ST_OWN_OBJECT, o_elder, ST_TRIG_TALK);
    snprintf(action(e, ST_ACT_DIALOGUE)->ref, ST_NAME_MAX, "Elder");
    /* the key: picked up */
    e = event(&p, ST_OWN_OBJECT, o_key, ST_TRIG_TOUCH);
    st_action *ac = action(e, ST_ACT_SET_VAR);
    snprintf(ac->ref, ST_NAME_MAX, "key");
    ac->a = 1;
    snprintf(action(e, ST_ACT_SOUND)->ref, ST_NAME_MAX, "collect");
    ac = action(e, ST_ACT_MESSAGE);
    snprintf(ac->text, sizeof ac->text, "You found the key!");
    ac->a = 20;
    action(e, ST_ACT_REMOVE);
    /* a cutscene (Game tab → Cutscenes): the camera glides to the gate and back (START skips it) */
    {
        int key_x = -1, key_y = -1;
        for (int y = 0; y < 15; y++) { const char *k = strchr(V_MAP[y], 'k'); if (k) { key_x = (int)(k - V_MAP[y]); key_y = y; } }
        int sc = st_project_add_scene(&p, "The gate", village);
        st_scene *s = &p.scene[sc];
        s->length = 30;
        s->hide_hud = true;
        st_scene_add_key(s->cam, &s->ncam, 0, key_x * 16 + 8, key_y * 16 + 8);
        int k = st_scene_add_key(s->cam, &s->ncam, 10, gate_x * 16 + 8, gate_y * 16 + 8);
        s->cam[k].smooth = true;
        st_scene_add_key(s->cam, &s->ncam, 20, gate_x * 16 + 8, gate_y * 16 + 8);
        k = st_scene_add_key(s->cam, &s->ncam, 30, key_x * 16 + 8, key_y * 16 + 8);
        s->cam[k].smooth = true;
        int c = st_scene_add_cue(s, 10, ST_CUE_MESSAGE);
        snprintf(s->cue[c].text, ST_TEXT_MAX, "The gate can open now.");
        s->cue[c].a = 15;
        snprintf(action(e, ST_ACT_CUTSCENE)->ref, ST_NAME_MAX, "The gate");
    }
    /* the lock in front of the gate: locked without the key; with it, the gate's tile goes */
    e = event(&p, ST_OWN_OBJECT, o_lock, ST_TRIG_TOUCH);
    snprintf(e->cond_var, ST_NAME_MAX, "key");
    e->cond_op = ST_OP_EQ;
    e->cond_val = 0;
    ac = action(e, ST_ACT_MESSAGE);
    snprintf(ac->text, sizeof ac->text, "The gate is locked.");
    ac->a = 20;
    e = event(&p, ST_OWN_OBJECT, o_lock, ST_TRIG_TOUCH);
    snprintf(e->cond_var, ST_NAME_MAX, "key");
    e->cond_op = ST_OP_GE;
    e->cond_val = 1;
    ac = action(e, ST_ACT_SET_TILE);
    ac->a = gate_x;
    ac->b = gate_y;
    ac->c = -1;
    snprintf(action(e, ST_ACT_SOUND)->ref, ST_NAME_MAX, "door");
    ac = action(e, ST_ACT_MESSAGE);
    snprintf(ac->text, sizeof ac->text, "The gate opens.");
    ac->a = 20;
    int dust = st_project_add_pfx(&p, "dust", ST_PFXP_DUST);
    p.pfx[dust].count = 24;
    p.pfx[dust].jitter = 8;
    snprintf(action(e, ST_ACT_PARTICLES)->ref, ST_NAME_MAX, "dust");
    action(e, ST_ACT_SHAKE)->a = 3;
    action(e, ST_ACT_REMOVE);
    /* the stairs, both ways; the treasure wins */
    e = event(&p, ST_OWN_OBJECT, o_down, ST_TRIG_TOUCH);
    snprintf(action(e, ST_ACT_GO_MAP)->ref, ST_NAME_MAX, "Cave");
    e = event(&p, ST_OWN_OBJECT, o_up, ST_TRIG_TOUCH);
    snprintf(action(e, ST_ACT_GO_MAP)->ref, ST_NAME_MAX, "Village");
    e = event(&p, ST_OWN_OBJECT, o_chest, ST_TRIG_TOUCH);
    snprintf(action(e, ST_ACT_SOUND)->ref, ST_NAME_MAX, "win");
    action(e, ST_ACT_WIN);
    /* effects: the stairs fade through black, and specks of dust drift up in the cave */
    p.map[village].trans = p.map[cave].trans = ST_TRANS_FADE;
    p.map[village].trans_time = p.map[cave].trans_time = 4;
    int motes = st_project_add_pfx(&p, "cave dust", ST_PFXP_BUBBLES);
    p.pfx[motes].rate = 3;
    p.pfx[motes].size = 1;
    p.pfx[motes].speed_min = 6;
    p.pfx[motes].speed_max = 14;
    p.pfx[motes].spread = 30;
    p.pfx[motes].ncolors = 2;
    p.pfx[motes].colors[0] = 3;
    p.pfx[motes].colors[1] = 2;
    snprintf(p.map[cave].weather, ST_NAME_MAX, "cave dust");
    basics(&p, "ADVENTURE", "A Kirabako Studio template", hero, "Talk", "");
    st_project_icon_from_sprite(&p, chest, 0);
    ex_save(&p, dir);
}

/* ------------------------------------------------------------------ Shoot-'em-up */
static const char *const S_SHIP[] = {
    ".......00.......", "......0440......", "......0440......", ".....043340.....", ".....043340.....", "....04333340....",
    "....04322340....", "...0433223340...", "..043333333340..", ".04333333333340.", "0433343333433340", "0433300330033340",
    "0440.000000.0440", ".00..022220..00.", ".....002200.....", "......0000......" };
static const char *const S_LASER[] = {
    ".......44.......", ".......44.......", ".......44.......", ".......44.......", ".......33.......", ".......33.......",
    "................", "................", "................", "................", "................", "................",
    "................", "................", "................", "................" };
static const char *const S_SAUCER[] = {
    "................", "................", "................", ".....000000.....", "....04444440....", "...0444444440...",
    ".00000000000000.", "0222222222222220", "0212212212212210", "0222222222222220", ".00000000000000.", "...0.0....0.0...",
    "................", "................", "................", "................",
    "................", "................", "................", ".....000000.....", "....04444440....", "...0444444440...",
    ".00000000000000.", "0222222222222220", "0221221221221220", "0222222222222220", ".00000000000000.", "....0.0..0.0....",
    "................", "................", "................", "................" };
static const char *const S_SPARK[] = {
    "................", "................", "....4.......4...", ".....4.....4....", "......4...4.....", ".......4.4......",
    "..444..434..444.", ".......434......", ".......4.4......", "......4...4.....", ".....4.....4....", "....4.......4...",
    "................", "................", "................", "................" };
static const char *const T_SPACE[] = {
    "0000000000000000", "0000000000000000", "0000000000004000", "0000000000000000", "0000000000000000", "0000020000000000",
    "0000000000000000", "0000000000000000", "0000000000000000", "0000000000000000", "0000000000000200", "0000000000000000",
    "0040000000000000", "0000000000000000", "0000000000000000", "0000000000000000" };
static const char *const T_EDGE[] = {
    "................", "................", "................", "................", "................", "................",
    "................", "................", "................", "................", "................", "................",
    "................", "................", "................", "................" };

static const char SHIP_LUA[] =
"-- The player's ship. It moves by itself (top-down player: the arrows).\n"
"-- A fires a laser: a new \"laser\" object just above the ship. A short wait between shots.\n"
"local wait = 0\n"
"\n"
"function on_update(self)\n"
"  wait = wait - 1 / 60\n"
"  if kb.btn(\"A\") and wait <= 0 then\n"
"    game.spawn(\"laser\", self.x, self.y - 14)\n"
"    game.sound(\"shot\")\n"
"    wait = 0.18            -- seconds between shots: smaller fires faster\n"
"  end\n"
"end\n";

static const char LASER_LUA[] =
"-- A laser flies up. If it touches an enemy, both go, a spark shows and the score goes up.\n"
"function on_update(self)\n"
"  self.y = self.y - 5      -- pixels each frame\n"
"  if self.y < 0 then game.remove(self) return end\n"
"  for _, e in ipairs(game.objects(\"saucer\")) do\n"
"    if game.touching(self, e) then\n"
"      game.remove(e)\n"
"      game.remove(self)\n"
"      game.spawn(\"spark\", e.x, e.y)\n"
"      game.particles(\"explosion\", e.x, e.y)   -- Art tab → Particles\n"
"      game.add_score(10)\n"
"      game.sound(\"boom\")\n"
"      game.log(\"shmup: hit\")\n"
"      return\n"
"    end\n"
"  end\n"
"end\n";

static const char SAUCER_LUA[] =
"-- An enemy. It hurts the player on touch (its behaviour: Hazard) and drifts down in a wave.\n"
"function on_start(self)\n"
"  self.home_x = self.x\n"
"  self.t = kb.rnd(6)        -- each one starts its wave at a different place\n"
"  self.fall = 0.6 + kb.rnd(0.8) + game.score() / 400   -- faster as the score grows\n"
"end\n"
"\n"
"function on_update(self)\n"
"  self.t = self.t + 1 / 60\n"
"  self.y = self.y + self.fall\n"
"  self.x = self.home_x + math.sin(self.t * 2) * 30\n"
"  if self.y > 260 then game.remove(self) end\n"
"end\n";

static const char SPARK_LUA[] =
"-- A spark where an enemy was hit: it shows for a moment, then goes.\n"
"function on_start(self) self.left = 0.25 end\n"
"function on_update(self)\n"
"  self.left = self.left - 1 / 60\n"
"  if self.left <= 0 then game.remove(self) end\n"
"end\n";

static const char WAVES_LUA[] =
"-- The waves: an invisible object that sends enemies from the top, more often as the\n"
"-- score grows. (The score and lives at the top are drawn by the Studio for you.)\n"
"function on_start(self)\n"
"  self.hidden = true        -- not drawn: it only sends the enemies\n"
"  self.next = kb.time() + 1.5\n"
"end\n"
"\n"
"function on_update(self)\n"
"  if kb.time() >= self.next then\n"
"    game.spawn(\"saucer\", kb.rndi(40, 200), -10)\n"
"    local every = math.max(0.35, 1.2 - game.score() / 300)   -- seconds between enemies\n"
"    self.next = kb.time() + every\n"
"  end\n"
"end\n";

static const char *const SH_MAP[15] = {
    "###############",
    "#.............#",
    "#.............#",
    "#.............#",
    "#.............#",
    "#.............#",
    "#.............#",
    "#.............#",
    "#.............#",
    "#.............#",
    "#.............#",
    "#.............#",
    "#......P......#",
    "#.....w.......#",
    "###############",
};

static const char SHMUP_NOTES[] =
"A shoot-'em-up template: a ship that fires lasers, enemies that come in waves, faster as the score grows, three "
"lives. Four short scripts (Scripts tab) do the work: ship, laser, saucer and waves; each line is explained.";

void make_tpl_shmup(const char *dir) {
    st_project p;
    st_project_init(&p, "Shoot-'em-up");
    ex_tiles_reset();
    if (st_project_add_tileset(&p, "space", 16) != 0) ex_die("cannot add the tile set");
    describe(&p, SHMUP_NOTES);
    sounds(&p);
    ex_effect(&p, "shot", ST_WAVE_SQUARE, 1400, 600, 0, 20, 60, 25, 0, 0, 0, 0, 30);
    ex_effect(&p, "boom", ST_WAVE_NOISE, 500, 60, 0, 60, 250, 50, 0, 0, 0, 0, 55);
    st_tune *t = ex_tune(&p, "Theme", 150);
    ex_channel(t, 0, "A4 . A4 C5 . A4 E5 . | G4 . G4 B4 . G4 D5 . | F4 . F4 A4 . F4 C5 . | E4 . E4 G#4 . B4 E5 .");
    ex_channel(t, 1, "A2 A2 . A2 A2 . A2 . | G2 G2 . G2 G2 . G2 . | F2 F2 . F2 F2 . F2 . | E2 E2 . E2 E2 . E2 .");
    t->wave[0] = ST_WAVE_SQUARE;
    t->wave[1] = ST_WAVE_TRIANGLE;
    int ship = ex_sprite(&p, "ship", 16, 16, 1, 1, S_SHIP);
    ex_hitbox(&p.spr[ship], 4, 4, 8, 10);
    p.spr[ship].nanims = 0;
    ex_anim(&p.spr[ship], "idle", 0, 1, 1, true);
    ex_anim(&p.spr[ship], "walk", 0, 1, 1, true);
    int laser = ex_sprite(&p, "laser", 16, 16, 1, 1, S_LASER);
    ex_hitbox(&p.spr[laser], 6, 0, 4, 6);
    int saucer = ex_sprite(&p, "saucer", 16, 16, 2, 6, S_SAUCER);
    ex_hitbox(&p.spr[saucer], 1, 4, 14, 8);
    int spark = ex_sprite(&p, "spark", 16, 16, 1, 1, S_SPARK);
    int space = ex_tile(&p, T_SPACE, false, NULL);
    int edge = ex_tile(&p, T_EDGE, true, NULL);   /* see-through walls that keep the ship on the screen */
    ex_script(&p, "ship", SHIP_LUA);
    ex_script(&p, "laser", LASER_LUA);
    ex_script(&p, "saucer", SAUCER_LUA);
    ex_script(&p, "spark", SPARK_LUA);
    ex_script(&p, "waves", WAVES_LUA);
    int o_ship = ex_object(&p, "ship", ST_BEH_TOPDOWN, ship, "idle", "walk", "ship");
    p.obj[o_ship].speed = 110;
    ex_object(&p, "laser", ST_BEH_NONE, laser, NULL, NULL, "laser");
    ex_object(&p, "saucer", ST_BEH_HAZARD, saucer, "play", "play", "saucer");
    ex_object(&p, "spark", ST_BEH_NONE, spark, NULL, NULL, "spark");
    int o_waves = ex_object(&p, "waves", ST_BEH_NONE, -1, NULL, NULL, "waves");
    const ex_key keys[] = { { '.', -1, space, -1 }, { '#', edge, space, -1 }, { 'P', -1, space, o_ship }, { 'w', -1, space, o_waves } };
    int m = ex_map(&p, "Space", SH_MAP, 15, keys, (int)(sizeof keys / sizeof keys[0]), 0, 0, -1);
    snprintf(p.map[m].music, ST_NAME_MAX, "Theme");
    /* effects: stars rushing past (the map's particles), and an explosion for each saucer hit (in the laser's script) */
    int stars = st_project_add_pfx(&p, "stars", ST_PFXP_RAIN);
    p.pfx[stars].rate = 12;
    p.pfx[stars].angle = 90;
    p.pfx[stars].spread = 0;
    p.pfx[stars].speed_min = 60;
    p.pfx[stars].speed_max = 150;
    p.pfx[stars].life_min = 20;
    p.pfx[stars].life_max = 40;
    p.pfx[stars].colors[0] = 2;
    snprintf(p.map[m].weather, ST_NAME_MAX, "stars");
    int boom = st_project_add_pfx(&p, "explosion", ST_PFXP_EXPLOSION);
    p.pfx[boom].count = 24;
    p.pfx[boom].life_max = 6;
    p.menus.lives = 3;
    static const char *const help[] = {
        "The arrows fly the ship. Hold A to fire.",
        "Every saucer you hit is 10 points. They come faster as your score grows. Three hits and the game is over.",
    };
    dialogue(&p, "How to play", "", ship, help, 2);
    basics(&p, "SHOOT-'EM-UP", "A Kirabako Studio template", ship, "Fire", "");
    p.title.anim[0] = p.ending.anim[0] = 0;
    p.menus.saves = 0;           /* a game in one go: no saving, so no Continue */
    p.menus.autosave = false;
    st_menus_delete_item(&p.menus, 1);
    st_project_icon_from_sprite(&p, ship, 0);
    ex_save(&p, dir);
}

/* ------------------------------------------------------------------ Puzzle */
static const char *const S_PUSHER[] = {
    "................", ".....000000.....", "....04444440....", "...0444444440...", "...0410440140...", "...0444444440...",
    "...0440000440...", "....04444440....", ".....000000.....", "....02222220....", "...0222222220...", "...0222222220...",
    "....02222220....", ".....02..20.....", "....002..200....", "................" };
static const char *const S_CRATE[] = {
    "0000000000000000", "0222222222222220", "0233333333333320", "0230000000000320", "0230200000020320", "0230020000200320",
    "0230002002000320", "0230000220000320", "0230000220000320", "0230002002000320", "0230020000200320", "0230200000020320",
    "0230000000000320", "0233333333333320", "0222222222222220", "0000000000000000" };
static const char *const S_SPOT[] = {
    "................", "................", "................", ".....444444.....", "....4......4....", "...4........4...",
    "...4..3..3..4...", "...4...33...4...", "...4...33...4...", "...4..3..3..4...", "...4........4...", "....4......4....",
    ".....444444.....", "................", "................", "................" };
static const char *const T_TILES[] = {
    "1111111111111110", "1111111111111110", "1111111111111110", "1111111111111110", "1111111111111110", "1111111111111110",
    "1111111111111110", "1111111111111110", "1111111111111110", "1111111111111110", "1111111111111110", "1111111111111110",
    "1111111111111110", "1111111111111110", "1111111111111110", "0000000000000000" };
static const char *const T_BLOCK[] = {
    "3333333333333332", "3444444444444402", "3444444444444402", "3444444444444402", "3444444444444402", "3444444444444402",
    "3444444444444402", "3444444444444402", "3444444444444402", "3444444444444402", "3444444444444402", "3444444444444402",
    "3444444444444402", "3444444444444402", "3000000000000002", "2222222222222222" };

static const char PUSHER_LUA[] =
"-- The puzzle: push every crate onto a spot. All of it is here, in the player's script.\n"
"-- The player moves one square for each press; walking into a crate pushes it, unless\n"
"-- a wall or another crate is behind it. B starts the puzzle again.\n"
"local SIZE = 16                 -- one square, in pixels (the tile size)\n"
"local done_at = nil             -- when the puzzle was solved\n"
"\n"
"-- which square an object is on (objects stand at the bottom middle of their square)\n"
"local function square(o) return (o.x - SIZE // 2) // SIZE, (o.y - SIZE + 1) // SIZE end\n"
"local function put(o, sx, sy) o.x, o.y = sx * SIZE + SIZE // 2, sy * SIZE + SIZE - 1 end\n"
"\n"
"local function wall(sx, sy) return game.get_tile(sx, sy) >= 0 end   -- anything on the main layer\n"
"local function crate_at(sx, sy)\n"
"  for _, c in ipairs(game.objects(\"crate\")) do\n"
"    local cx, cy = square(c)\n"
"    if cx == sx and cy == sy then return c end\n"
"  end\n"
"end\n"
"\n"
"local function solved()\n"
"  for _, s in ipairs(game.objects(\"spot\")) do\n"
"    if not crate_at(square(s)) then return false end\n"
"  end\n"
"  return true\n"
"end\n"
"\n"
"function on_start(self)\n"
"  game.set_var(\"moves\", 0)\n"
"  done_at = nil\n"
"end\n"
"\n"
"function on_update(self)\n"
"  if done_at then                           -- solved: a moment, then the next puzzle\n"
"    if kb.time() - done_at > 1.5 then game.next_map() end\n"
"    return\n"
"  end\n"
"  if kb.btnp(\"B\") then game.go_map(game.map_name()) return end   -- start again\n"
"  local dx, dy = 0, 0\n"
"  if kb.btnp(\"LEFT\") then dx = -1 elseif kb.btnp(\"RIGHT\") then dx = 1\n"
"  elseif kb.btnp(\"UP\") then dy = -1 elseif kb.btnp(\"DOWN\") then dy = 1 end\n"
"  if dx == 0 and dy == 0 then return end\n"
"  if dx ~= 0 then self.face = dx end\n"
"  local sx, sy = square(self)\n"
"  local tx, ty = sx + dx, sy + dy           -- where the player wants to go\n"
"  if wall(tx, ty) then return end\n"
"  local c = crate_at(tx, ty)\n"
"  if c then                                 -- a crate: push it if the square behind is free\n"
"    if wall(tx + dx, ty + dy) or crate_at(tx + dx, ty + dy) then return end\n"
"    put(c, tx + dx, ty + dy)\n"
"    game.sound(\"push\")\n"
"  else\n"
"    game.sound(\"step\")\n"
"  end\n"
"  put(self, tx, ty)\n"
"  game.add_var(\"moves\", 1)\n"
"  if solved() then\n"
"    done_at = kb.time()\n"
"    game.sound(\"win\")\n"
"    game.message(\"Solved in \" .. game.var(\"moves\") .. \" moves!\", 2)\n"
"    game.log(\"puzzle: solved \" .. game.map_name())\n"
"  end\n"
"end\n";

static const char *const PZ1[8] = {
    "##########",
    "#........#",
    "#..P.....#",
    "#...c..s.#",
    "#........#",
    "#...c..s.#",
    "#........#",
    "##########",
};
static const char *const PZ2[9] = {
    "##########",
    "#####....#",
    "#P..c..s.#",
    "#..###...#",
    "#..#.c.s.#",
    "#..#.....#",
    "#..c...s.#",
    "#........#",
    "##########",
};
static const char *const PZ3[9] = {
    "##########",
    "#s..#....#",
    "#...#.c..#",
    "#s.c...P.#",
    "#...#.c..#",
    "#s..#....#",
    "#...######",
    "#........#",
    "##########",
};

static const char PUZZLE_NOTES[] =
"A puzzle template: push the crates onto the spots, three puzzles that get harder. One script, \"pusher\", does it "
"all (Scripts tab), every line explained. Draw new puzzles on the World tab: walls, crates, spots and the player.";

void make_tpl_puzzle(const char *dir) {
    st_project p;
    st_project_init(&p, "Puzzle");
    ex_tiles_reset();
    if (st_project_add_tileset(&p, "room", 16) != 0) ex_die("cannot add the tile set");
    describe(&p, PUZZLE_NOTES);
    sounds(&p);
    ex_effect(&p, "step", ST_WAVE_TRIANGLE, 330, 330, 0, 10, 40, 50, 0, 0, 0, 0, 25);
    ex_effect(&p, "push", ST_WAVE_SQUARE, 150, 110, 0, 40, 60, 30, 0, 0, 0, 0, 40);
    st_tune *t = ex_tune(&p, "Theme", 96);
    ex_channel(t, 0, "E5 - G5 - A5 - - - G5 - E5 - D5 - - - | C5 - D5 - E5 - G5 - E5 - D5 - C5 - - -");
    ex_channel(t, 1, "C3 . . . G3 . . . A2 . . . G2 . . . | F2 . . . G2 . . . C3 . . . G2 . . .");
    t->wave[0] = ST_WAVE_TRIANGLE;
    t->wave[1] = ST_WAVE_SINE;
    int pusher = ex_sprite(&p, "pusher", 16, 16, 1, 1, S_PUSHER);
    p.spr[pusher].nanims = 0;
    ex_anim(&p.spr[pusher], "idle", 0, 1, 1, true);
    ex_anim(&p.spr[pusher], "walk", 0, 1, 1, true);
    ex_hitbox(&p.spr[pusher], 2, 2, 12, 12);
    int crate = ex_sprite(&p, "crate", 16, 16, 1, 1, S_CRATE);
    int spot = ex_sprite(&p, "spot", 16, 16, 1, 1, S_SPOT);
    int floor_ = ex_tile(&p, T_TILES, false, NULL);
    int block = ex_tile(&p, T_BLOCK, true, NULL);
    ex_script(&p, "pusher", PUSHER_LUA);
    /* the spots first, so crates and the player are drawn over them */
    int o_spot = ex_object(&p, "spot", ST_BEH_NONE, spot, NULL, NULL, NULL);
    int o_crate = ex_object(&p, "crate", ST_BEH_NONE, crate, NULL, NULL, NULL);
    int o_pusher = ex_object(&p, "pusher", ST_BEH_NONE, pusher, "idle", "walk", "pusher");
    const ex_key keys[] = { { '.', -1, floor_, -1 }, { '#', block, floor_, -1 }, { 'P', -1, floor_, o_pusher },
                            { 'c', -1, floor_, o_crate }, { 's', -1, floor_, o_spot } };
    int nk = (int)(sizeof keys / sizeof keys[0]);
    int m1 = ex_map(&p, "Puzzle 1", PZ1, 8, keys, nk, 0, 0, -1);
    ex_map(&p, "Puzzle 2", PZ2, 9, keys, nk, 0, 0, -1);
    int m3 = ex_map(&p, "Puzzle 3", PZ3, 9, keys, nk, 0, 0, -1);
    for (int m = m1; m <= m3; m++) {   /* spots drawn first: they go to the front of each map's list */
        st_map *mp = &p.map[m];
        int w = 0;
        for (int i = 0; i < mp->ninst; i++) if (mp->inst[i].type == o_spot) { st_instance tmp = mp->inst[i]; mp->inst[i] = mp->inst[w]; mp->inst[w++] = tmp; }
        mp->show_name = true;
        snprintf(mp->music, ST_NAME_MAX, "Theme");
    }
    int v = st_project_add_var(&p, "moves", 0);
    p.var[v].show = true;
    static const char *const help[] = {
        "The arrows walk one square. Walk into a crate to push it.",
        "Push every crate onto a spot to solve the puzzle. A crate cannot be pulled, so think before you push!",
        "Stuck? B starts the puzzle again. START pauses.",
    };
    dialogue(&p, "How to play", "", crate, help, 3);
    basics(&p, "PUZZLE", "A Kirabako Studio template", pusher, "", "Start again");
    p.title.anim[0] = p.ending.anim[0] = 0;
    st_project_icon_from_sprite(&p, crate, 0);
    ex_save(&p, dir);
}

/* ------------------------------------------------------------------ 3D garden */
static const char GARDEN_NOTES[] =
"A 3D template: a walled garden of blocks with gems to find, trees, thorns, a sign, a trigger that speaks at the "
"tower and a ring at its top that ends the game. Change it all in the World tab.";

/* a block of material m (1-based) at every cell of a box */
static void fill3(st_world *w, int x0, int y0, int z0, int x1, int y1, int z1, int m) {
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++) st_world_set(w, x, y, z, (uint8_t)m);
}

static int put3(st_world *w, int shape, int x, int y, int z, int role, int mat) {
    int i = st_world_add_thing(w, shape, -1, x, y, z);
    if (i < 0) ex_die("cannot add a thing");
    w->thing[i].role = role;
    w->thing[i].mat = mat;
    w->thing[i].solid = role == ST_ROLE_SCENERY;
    w->thing[i].spin = role == ST_ROLE_PICKUP || role == ST_ROLE_GOAL;
    return i;
}

void make_tpl_garden3d(const char *dir) {
    st_project p;
    st_project_init(&p, "3D garden");
    describe(&p, GARDEN_NOTES);
    for (int i = 0; i < kb_theme_count(); i++) {   /* the Forest palette: greens and a cream sky */
        const kb_palette *t = kb_theme_get(i);
        if (!t || strcmp(t->name, "Forest")) continue;
        snprintf(p.pal[0].name, sizeof p.pal[0].name, "Forest");
        for (int k = 0; k < 5; k++) p.pal[0].c[k] = (uint32_t)t->colors[k].r << 16 | (uint32_t)t->colors[k].g << 8 | t->colors[k].b;
    }
    sounds(&p);
    theme(&p, 112);
    int hero = hero_sprite(&p);
    int m = st_project_add_map3d(&p, "Garden", 20, 20, 8);
    if (m < 0) ex_die("cannot add the 3D map");
    st_world *w = p.map[m].w3;
    snprintf(p.map[m].music, ST_NAME_MAX, "Theme");
    p.map[m].show_name = true;
    /* materials: the six a 3D map starts with, in the garden's colours, and leaves */
    static const struct { int lo, hi; } MATS[6] = { { 1, 3 }, { 0, 2 }, { 0, 3 }, { 3, 4 }, { 2, 4 }, { 1, 4 } };
    for (int i = 0; i < 6 && i < p.nmat3; i++) { p.mat3[i].lo = MATS[i].lo; p.mat3[i].hi = MATS[i].hi; }
    int leaves = st_project_add_mat3(&p, "Leaves", ST_MAT_TOON);
    p.mat3[leaves].lo = 1;
    p.mat3[leaves].hi = 3;
    p.mat3[leaves].flat = true;
    /* the garden: a stone wall round it, a path, a pond's edge, and a brick tower with steps round it */
    fill3(w, 0, 1, 0, 19, 2, 0, 2);
    fill3(w, 0, 1, 19, 19, 2, 19, 2);
    fill3(w, 0, 1, 0, 0, 2, 19, 2);
    fill3(w, 19, 1, 0, 19, 2, 19, 2);
    fill3(w, 13, 1, 12, 16, 4, 15, 3);       /* the tower, 4 high */
    fill3(w, 12, 1, 15, 12, 1, 15, 2);       /* its steps, one higher each */
    fill3(w, 12, 1, 14, 12, 2, 14, 2);
    fill3(w, 12, 1, 13, 12, 3, 13, 2);
    fill3(w, 3, 1, 12, 7, 1, 12, 2);         /* a low wall across the west of the garden, with a gap */
    fill3(w, 9, 1, 12, 9, 1, 12, 2);
    fill3(w, 2, 1, 8, 3, 1, 9, 4);           /* a glowing stone */
    w->spawn_x = 35; w->spawn_y = 10; w->spawn_z = 35; w->spawn_turn = 45;
    w->sky = ST_SKY_HILLS; w->sky_top = 2; w->sky_low = 3; w->ground = 2;
    w->fog_near = 10; w->fog_far = 26;
    w->cam_dist = 36; w->cam_height = 20;
    /* things */
    static const int GEMS[][2] = { { 25, 165 }, { 85, 165 }, { 165, 35 }, { 165, 85 }, { 105, 95 }, { 175, 175 }, { 45, 85 } };
    for (size_t i = 0; i < sizeof GEMS / sizeof GEMS[0]; i++) {
        int g = put3(w, ST_SHAPE_GEM, GEMS[i][0], 10, GEMS[i][1], ST_ROLE_PICKUP, 4);
        w->thing[g].size = 60;
        w->thing[g].value = 10;
    }
    static const int TREES[][2] = { { 25, 25 }, { 75, 35 }, { 125, 55 }, { 35, 145 }, { 105, 175 }, { 175, 115 }, { 155, 165 } };
    for (size_t i = 0; i < sizeof TREES / sizeof TREES[0]; i++) {
        int t = put3(w, ST_SHAPE_TREE, TREES[i][0], 10, TREES[i][1], ST_ROLE_SCENERY, leaves);
        w->thing[t].size = 150 + (int)i % 3 * 25;
        w->thing[t].turn = (int)i * 37;
    }
    for (int i = 0; i < 4; i++) put3(w, ST_SHAPE_SPIKE, 55 + i * 10, 10, 105, ST_ROLE_HAZARD, 1);   /* thorns */
    int sign = put3(w, ST_SHAPE_BLOCK, 65, 10, 45, ST_ROLE_SIGN, 2);
    w->thing[sign].size = 50;
    snprintf(w->thing[sign].text, sizeof w->thing[sign].text, "Find the gems, then climb the tower!");
    /* the ground: soft hills in the far corner instead of flat blocks (what stands there goes up with it) */
    if (!st_world_make_ground(w)) ex_die("cannot shape the ground");
    for (int i = 0; i < 5; i++) st_world_shape(w, ST_GROUND_RAISE, 15.5f, 6.0f, 7, 3);
    for (int i = 0; i < 3; i++) st_world_shape(w, ST_GROUND_RAISE, 6.0f, 15.5f, 5, 3);
    st_world_shape(w, ST_GROUND_SMOOTH, 15.5f, 6.0f, 9, 0);
    w->clouds = 2;
    w->cloud = 4;
    /* the gardener: talk to them (A) */
    int gardener = put3(w, ST_SHAPE_PERSON, 95, 10, 65, ST_ROLE_SCENERY, 5);
    snprintf(w->thing[gardener].name, sizeof w->thing[gardener].name, "gardener");
    w->thing[gardener].turn = 225;
    int ring = put3(w, ST_SHAPE_RING, 150, 50, 140, ST_ROLE_GOAL, 3);
    snprintf(w->thing[ring].name, sizeof w->thing[ring].name, "ring");
    int stair = put3(w, ST_SHAPE_BLOCK, 115, 10, 155, ST_ROLE_TRIGGER, -1);
    snprintf(w->thing[stair].name, sizeof w->thing[stair].name, "foot of the steps");
    /* events: the steps speak once */
    int v = st_project_add_var(&p, "told", 0);
    (void)v;
    st_event *e = event(&p, ST_OWN_MAP, m, ST_TRIG_REACH);
    e->param = stair;
    snprintf(e->cond_var, ST_NAME_MAX, "told");
    e->cond_op = ST_OP_EQ;
    e->cond_val = 0;
    st_action *a = action(e, ST_ACT_MESSAGE);
    snprintf(a->text, ST_TEXT_MAX, "Jump up the steps (A)!");
    a->a = 30;
    a = action(e, ST_ACT_SET_VAR);
    snprintf(a->ref, ST_NAME_MAX, "told");
    a->a = 1;
    e = event(&p, ST_OWN_THING, ST_THING_OWNER(m, gardener), ST_TRIG_TALK);
    a = action(e, ST_ACT_MESSAGE);
    snprintf(a->text, ST_TEXT_MAX, "Mind the thorns, dear!");
    a->a = 25;
    static const char *const help[] = {
        "Left and Right turn, Up and Down walk, A jumps.",
        "Walk into the gems to take them. Keep away from the thorns!",
        "The ring is at the top of the tower: climb the steps to reach it. START pauses.",
    };
    dialogue(&p, "How to play", "", hero, help, 3);
    basics(&p, "3D GARDEN", "A Kirabako Studio template", hero, "Jump, talk", "");
    p.title.bg = 1;
    p.ending.bg = 1;
    st_project_icon_from_sprite(&p, hero, 0);
    ex_save(&p, dir);
}
