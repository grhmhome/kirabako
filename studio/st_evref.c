/* Kirabako Studio: the event reference (see st_evref.h). */
#define _POSIX_C_SOURCE 200809L
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_evref.h"
#include "st_project.h"

const char ST_EVREF_INTRO[] =
    "An event is a rule: **when** something happens, **do** a list of actions, one after the other. Events need no code: "
    "you choose from menus and type numbers and words.\n"
    "Each event belongs to the game, to one map or to one kind of object. An optional **Only if** makes the event run "
    "only while a variable (or the score) is at some value.\n"
    "The Studio turns events into Lua (Show as Lua on the Events page, and events.lua in an exported cartridge). This "
    "reference shows that Lua for each part, so events are also a way to learn Lua.";

const char ST_EVREF_OWNERS[] =
    "**Game events** (Game tab → Game events) work on every map, for the whole game.\n"
    "**Map events** (World tab → a map → Map events) work only while that map is being played.\n"
    "**Object events** (Objects tab → an object → Edit events) belong to a kind of object: every copy of it on a map "
    "follows them by itself. In an object's events, \"it\" and \"this object\" mean that copy; in game and map events "
    "they mean the player.\n"
    "**Things' events** (World tab → a 3D map → choose a thing → Events for this thing) belong to that one thing on a 3D "
    "map. They work as an object's do; places and speeds are in blocks (across, deep and up) instead of pixels.";

const char ST_EVREF_CONDITION[] =
    "Every event can have one condition: **Only if** a variable (or the score) *is*, *is not*, *is less than*, *is more "
    "than*, *is at most* or *is at least* a number. When the condition is not true, the event does nothing that time. "
    "To do something else then, add the action **Otherwise**: the actions before it run when the condition is true, "
    "those after it when it is not (\"has the key\": open the door; otherwise: say it is locked).";

/* ------------------------------------------------------------------ triggers */
static const st_evdoc TRIGGERS[ST_TRIG_COUNT] = {
    [ST_TRIG_START] = {
        "Runs once: for the game when a new game starts, for a map each time the map starts (going to it, or "
        "Restart this map in the pause menu), for an object when it appears (placed on the map, or made by an action "
        "or a script).",
        "",
        "A map that shows \"Find the three keys!\" when it starts; a game that sets the variable lives to 3." },
    [ST_TRIG_FRAME] = {
        "Runs 60 times every second, while the game is being played (not on the title screen, in a menu or during "
        "a talk). Use it with Only if, or it does its actions all the time.",
        "",
        "Only if coins is at least 10: go to the next map." },
    [ST_TRIG_TIMER] = {
        "Runs again and again, with the time you choose in between. The first time is after one wait.",
        "**every** — seconds between two runs (tenths allowed: 0.5 is half a second).",
        "A cannon object that makes a cannonball every 2 seconds; a map that adds 1 to the score every second." },
    [ST_TRIG_BUTTON] = {
        "Runs when a button is pressed (once a press, not while it is held).",
        "**button** — A, B, Up, Down, Left, Right, Start or Select. Start opens the pause menu when the project has "
        "one, so it is better left alone then.",
        "B plays a sound and shows a message; Up near a door object goes to another map (with Only if)." },
    [ST_TRIG_TOUCH] = {
        "Objects and 3D things only. Runs when the player starts touching this object (their hit boxes overlap; on a 3D "
        "map, when the player comes up against the thing), once each time they meet.",
        "",
        "A coin: add 1 to coins, play a sound, remove this object. A door: go to the map \"Cave\"." },
    [ST_TRIG_TALK] = {
        "Objects and 3D things only. Runs when the player stands next to this object (within 6 pixels; on a 3D map, close "
        "to the thing and facing it) and presses A. That A does nothing else (the player does not jump).",
        "",
        "A villager: show the dialogue \"Hello\". A sign: show a message." },
    [ST_TRIG_REACH] = {
        "Maps only. Runs when the player gets to a place on the map, once each time they come in: on a 2D map one of its "
        "areas (World tab → the map → the Areas layer: drag to mark one), on a 3D map one of its trigger things (placed with "
        "the role Trigger). Players do not see either.",
        "**area** or **trigger** — which of the map's.",
        "The doorway of a cave: go to the map \"Cave\". The boss's room: play other music and shake the screen." },
    [ST_TRIG_BECOMES] = {
        "Runs once, at the moment something becomes true: a variable (or the score) reaches a value. It can run again after "
        "it has not been true for a while. (Every frame with Only if would do its actions 60 times a second.)",
        "**What** — a variable or score, and what it has to be.",
        "The moment keys is 3: play a sound, Change a tile (the gate opens), show \"The gate is open!\"." },
    [ST_TRIG_REMOVED] = {
        "Objects only. Runs when this object is gone from the map: an enemy defeated, a coin collected, anything removed by "
        "an action or a script. Not when the player leaves the map.",
        "",
        "An enemy that leaves a coin behind: Make an object coin at +x 0, +y 0." },
    [ST_TRIG_NONE_LEFT] = {
        "Maps and the game. Runs when the last object of a kind is gone from the map (there has to be one first).",
        "**of** — which object.",
        "When the last enemy is gone: open the way to the next map." },
};

/* ------------------------------------------------------------------ actions */
static const st_evdoc ACTIONS[ST_ACT_COUNT] = {
    [ST_ACT_SCORE] = {
        "Adds a number to the score. A negative number takes some away.",
        "**amount** — how much to add.",
        "A gem worth 50: Add to the score 50." },
    [ST_ACT_SET_VAR] = {
        "Gives a variable a new value, whatever it was before.",
        "**variable** — one of the project's variables (Game tab → Variables) or score. **to** — the new value.",
        "Picking up the key: Set a variable key to 1." },
    [ST_ACT_ADD_VAR] = {
        "Adds a number to a variable. A negative number takes some away.",
        "**variable** — one of the project's variables or score. **add** — how much.",
        "Each berry: Add to a variable berries 1. A trap: Add to a variable health -1." },
    [ST_ACT_MESSAGE] = {
        "Shows a line of words in the middle of the screen for a while. The game goes on. Variables in curly "
        "brackets are filled in: {coins} shows the value of coins, {score} the score.",
        "**words** — what to show. **for** — how many seconds.",
        "\"You have {coins} of 5 coins\" for 2 seconds." },
    [ST_ACT_SOUND] = {
        "Plays a sound once: one of the project's sounds (Sound tab) or one of the eight built-in ones. A song plays as the "
        "music instead.",
        "**sound** — which one.",
        "A door that plays \"door\" when it opens." },
    [ST_ACT_MOVE] = {
        "Moves this object (in object events) or the player (in game and map events) by some pixels, at once. x "
        "goes right, y goes down; negative numbers go left and up. Walls do not stop it. On a 3D map: blocks across, deep "
        "and up.",
        "**x**, **y** — how many pixels.",
        "A spring: Move x 0, y -48." },
    [ST_ACT_SPEED] = {
        "Sets the speed of this object (or of the player): pixels a second, x to the right, y down. Its behaviour "
        "goes on from there (gravity pulls a platformer back down, for example). On a 3D map: blocks a second across, deep "
        "and up; a thing goes on until a block or the player is in its way (someone standing on it goes with it), and the "
        "player is pushed, or thrown up in the air.",
        "**x**, **y** — pixels a second.",
        "A bouncy mushroom for a platformer: Set speed x 0, y -300." },
    [ST_ACT_TELEPORT] = {
        "Puts this object (or the player) at a place on the map, in map pixels from its top-left corner (16 pixels "
        "is one 16-pixel tile). On a 3D map: in blocks across, deep and up from its corner.",
        "**x**, **y** — the place, in map pixels.",
        "A pipe that brings the player back to the start: Put at x 24, y 200." },
    [ST_ACT_SPAWN] = {
        "Makes a new object of a kind you choose. In object events the place is counted from this object (+x, +y); "
        "in game and map events it is a place on the map. 2D maps only.",
        "**object** — which kind. **x**, **y** — where.",
        "A cannon: every 2 seconds, Make an object cannonball at +x 8, +y 0." },
    [ST_ACT_REMOVE] = {
        "Objects and 3D things only. This object disappears from the map (until the map starts again).",
        "",
        "A coin removes itself when the player touches it." },
    [ST_ACT_HURT] = {
        "Hurts the player, as an enemy would: the player goes back to where it started on the map (nothing else on "
        "the map changes) and loses a life when the project has lives. For a second after, it cannot be hurt again.",
        "",
        "Lava that is an object: when the player touches it, Hurt the player." },
    [ST_ACT_NEXT_MAP] = {
        "Goes to the next map in the World tab's list, or to the end screen after the last one. The actions after it "
        "do not run.",
        "",
        "Only if coins is at least 10, every frame: Go to the next map." },
    [ST_ACT_GO_MAP] = {
        "Goes to the map you choose (its player starts where it is placed on that map). The actions after it do not "
        "run.",
        "**map** — which one.",
        "Stairs: Go to a map \"Cave\"; and in the cave, stairs back up." },
    [ST_ACT_WIN] = {
        "The game is won: the end screen (or a \"YOU WIN!\" box when the project has none). The actions after it do "
        "not run.",
        "",
        "A treasure chest: when the player touches it, Win the game." },
    [ST_ACT_SET_TILE] = {
        "Changes one tile of the map being played (the main layer, the one things stand on). Tile -1 makes the cell "
        "empty. Only this time through the map: it is back when the map starts again. 2D maps only.",
        "**x**, **y** — the cell, in tiles from the top-left (0, 0). **tile** — the tile's number in the tile set, or "
        "-1 for none.",
        "A switch that opens a gate: Change a tile x 14, y 13 to -1." },
    [ST_ACT_WAIT] = {
        "Waits before the next action. The game goes on meanwhile; only this event waits.",
        "**seconds** — how long.",
        "Show a message, Wait 2 seconds, Go to the next map." },
    [ST_ACT_SHAKE] = {
        "Shakes the screen for a moment.",
        "**seconds** — how long.",
        "A boulder landing: Shake the screen 0.5 seconds." },
    [ST_ACT_LUA] = {
        "Runs one line of Lua, for anything the other actions cannot do. Scripts can do much more; this is for "
        "small things. The line is checked when the game is exported.",
        "**Lua** — one line.",
        "game.data.opened = true (something every script can read later)." },
    [ST_ACT_MUSIC] = {
        "Starts a song, tune or audio file as the music, in place of the music playing; none stops the music.",
        "**music** — which one, or none.",
        "A boss room: when the map starts, Play music \"Boss\"." },
    [ST_ACT_DIALOGUE] = {
        "Shows a dialogue (Game tab → Dialogue): the boxes of words, one after another, and its choices. The game "
        "waits, and so does this event: the actions after it run when the talk is over, so they can check a variable "
        "a choice has set.",
        "**dialogue** — which one.",
        "A villager: when the player talks to it, Show dialogue \"Hello\"." },
    [ST_ACT_SAVE] = {
        "Saves the game into the save slot being played (Game tab → Menus & text → Save slots must be 1 or more): "
        "the map, the player's place, the score, the variables.",
        "",
        "A save point object: when the player talks to it, Save the game and Show a message \"Saved!\"." },
    [ST_ACT_PARTICLES] = {
        "Starts particles designed on Art → Particles. A burst goes off once; a stream keeps going (for its time, or "
        "until Stop particles or the map changes) and follows the object it was started on; weather fills the whole "
        "screen wherever it is started.",
        "**particles** — which. **+x**, **+y** — how far from this object (or the player) they start. In game and map "
        "events, **at the player** can be changed to **at a place**: **x**, **y** in map pixels.",
        "A coin: when the player touches it, Show particles \"sparkle\" and Remove this object." },
    [ST_ACT_STOP_PARTICLES] = {
        "Stops streams and weather from making more particles (those already flying finish their lives).",
        "**particles** — which, or all of them.",
        "A tap: when the player talks to it, Stop particles \"water\"." },
    [ST_ACT_FLASH] = {
        "Flashes the whole screen in one colour, fading away quickly: a hit, lightning, a power-up.",
        "**colour** — one of the palette's five. **seconds** — how long the flash takes to fade.",
        "Lightning: every 6 seconds, Flash the screen in the lightest colour for 0.3 seconds and Shake the screen." },
    [ST_ACT_FADE] = {
        "Fades the palette to one colour, or back from it. The screen stays faded until faded back in, even on "
        "another map, so Fade out, Go to a map, Fade back in makes a slow scene change.",
        "**out to** a colour, or **back in**. **seconds** — how long.",
        "Falling asleep: Fade the screen out to the darkest colour for 1 second, Wait 1 second, Fade the screen back in." },
    [ST_ACT_CYCLE] = {
        "Turns some of the palette's colours round, one step every few frames, so things painted in them seem to move: "
        "water, lava, lights. Up to four cycles at once; they stop when the map changes.",
        "**slots** — the first and last colour slot turned round. **every** — frames a step (60 is a second); 0 stops "
        "every cycle.",
        "A lava cave: when the map starts, Cycle colours slots 1 to 3 every 8 frames." },
    [ST_ACT_CUTSCENE] = {
        "Plays a cutscene made on Game → Cutscenes: the game stands still while the camera and objects move and its "
        "dialogue, sounds and other cues happen. The event waits until it is over (or skipped with START, if it allows).",
        "**cutscene** — which.",
        "A king's welcome: when the map starts, Play a cutscene \"Arrival\" (the camera pans to the throne, the king "
        "walks down and speaks), then Set a variable met_king to 1." },
    [ST_ACT_ELSE] = {
        "Splits the event in two. The actions before it run when the event's Only if is true, the actions after it when it is "
        "not. The event needs an Only if; use Otherwise once in it.",
        "",
        "A locked door, Only if keys is at least 1: Go to a map. Otherwise: Show a message \"It is locked.\"" },
    [ST_ACT_SHOOT] = {
        "2D maps only. This object (or the player) shoots: a new object leaves it and flies on. Make the shot on the Objects "
        "tab first, with the behaviour Shot: there you say how fast it is, how far it flies and whom it hits.",
        "**object** — the shot. **where to** — the way it faces, at the player, up, down, left or right. **at most** — so many of "
        "them in the air at once from this one (0: any number).",
        "The player's event, when B is pressed: Shoot star, the way it faces, at most 3. A cannon, every 2 seconds: Shoot "
        "ball, at the player." },
    [ST_ACT_CHECKPOINT] = {
        "2D maps only. From now on, the player starts again from where they are now when they are hurt (until they leave the "
        "map). An object with the behaviour Checkpoint does the same when it is touched.",
        "",
        "When the player gets to the area \"second half\": Start again from here." },
};

const st_evdoc *st_evref_trigger(int t) { return t >= 0 && t < ST_TRIG_COUNT ? &TRIGGERS[t] : NULL; }
const st_evdoc *st_evref_action(int k) { return k >= 0 && k < ST_ACT_COUNT ? &ACTIONS[k] : NULL; }

/* ------------------------------------------------------------------ the example project and its Lua */
static st_project *example_project(void) {
    st_project *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    st_project_init(p, "Example");
    st_project_add_var(p, "coins", 0);
    st_project_add_objtype(p, "coin", ST_BEH_COLLECTIBLE);
    int ts = st_project_add_tileset(p, "tiles", 16);
    st_project_add_map(p, "Meadow", 15, 15, ts);
    st_project_add_map(p, "Cave", 15, 15, ts);
    st_project_add_dialogue(p, "Hello");
    st_project_add_sfx(p, "collect");
    st_project_add_tune(p, "Theme");
    st_project_add_pfx(p, "sparkle", ST_PFXP_SPARKLE);
    st_project_add_scene(p, "Arrival", 0);
    st_project_add_objtype(p, "star", ST_BEH_SHOT);
    int area = st_map_add_area(&p->map[0], 12, 8, 3, 4);
    if (area >= 0) snprintf(p->map[0].area[area].name, ST_NAME_MAX, "cave door");
    return p;
}

/* the example's settings for each action */
static void example_action(st_action *a, int kind) {
    switch (kind) {
    case ST_ACT_SCORE: a->a = 10; break;
    case ST_ACT_SET_VAR: snprintf(a->ref, sizeof a->ref, "coins"); a->a = 0; break;
    case ST_ACT_ADD_VAR: snprintf(a->ref, sizeof a->ref, "coins"); a->a = 1; break;
    case ST_ACT_MESSAGE: snprintf(a->text, sizeof a->text, "You have {coins} coins!"); a->a = 20; break;
    case ST_ACT_SOUND: snprintf(a->ref, sizeof a->ref, "collect"); break;
    case ST_ACT_MOVE: a->a = 0; a->b = -16; break;
    case ST_ACT_SPEED: a->a = 0; a->b = -300; break;
    case ST_ACT_TELEPORT: a->a = 24; a->b = 200; break;
    case ST_ACT_SPAWN: snprintf(a->ref, sizeof a->ref, "coin"); a->a = 0; a->b = -16; break;
    case ST_ACT_GO_MAP: snprintf(a->ref, sizeof a->ref, "Cave"); break;
    case ST_ACT_SET_TILE: a->a = 14; a->b = 13; a->c = -1; break;
    case ST_ACT_WAIT: a->a = 20; break;
    case ST_ACT_SHAKE: a->a = 5; break;
    case ST_ACT_LUA: snprintf(a->text, sizeof a->text, "game.data.opened = true"); break;
    case ST_ACT_MUSIC: snprintf(a->ref, sizeof a->ref, "Theme"); break;
    case ST_ACT_DIALOGUE: snprintf(a->ref, sizeof a->ref, "Hello"); break;
    case ST_ACT_PARTICLES: snprintf(a->ref, sizeof a->ref, "sparkle"); a->b = -8; break;
    case ST_ACT_STOP_PARTICLES: snprintf(a->ref, sizeof a->ref, "sparkle"); break;
    case ST_ACT_FLASH: a->a = 4; a->b = 3; break;
    case ST_ACT_FADE: a->b = 0; a->c = 10; break;
    case ST_ACT_CYCLE: a->a = 1; a->b = 3; a->c = 8; break;
    case ST_ACT_CUTSCENE: snprintf(a->ref, sizeof a->ref, "Arrival"); break;
    case ST_ACT_SHOOT: snprintf(a->ref, sizeof a->ref, "star"); a->a = ST_AIM_FACING; a->b = 3; break;
    default: break;
    }
}

/* an object event (the coin's) with the given trigger and actions, as the events compiler writes it */
static char *compile(int trigger, int param, const int *kinds, int nkinds) {
    st_project *p = example_project();
    if (!p) return NULL;
    char *lua = NULL;
    int owner = st_trigger_allowed(ST_OWN_OBJECT, trigger) ? ST_OWN_OBJECT : ST_OWN_MAP;   /* (reach: maps' events only) */
    int e = st_project_add_event(p, owner, 0, trigger);
    if (e >= 0) {
        p->ev[e].param = param;
        if (trigger == ST_TRIG_BECOMES || (nkinds > 1 && kinds[1] == ST_ACT_ELSE)) {
            snprintf(p->ev[e].cond_var, ST_NAME_MAX, "coins");
            p->ev[e].cond_op = ST_OP_GE;
            p->ev[e].cond_val = 3;
        }
        for (int i = 0; i < nkinds; i++) {
            int k = st_event_add_action(&p->ev[e], kinds[i]);
            if (k >= 0) example_action(&p->ev[e].act[k], kinds[i]);
        }
        lua = st_events_lua(p, owner, 0);
    }
    st_project_free(p);
    free(p);
    return lua;
}

char *st_evref_trigger_lua(int trigger) {
    if (trigger < 0 || trigger >= ST_TRIG_COUNT) return NULL;
    int kinds[1] = { ST_ACT_SCORE };
    return compile(trigger, trigger == ST_TRIG_TIMER ? 20 : trigger == ST_TRIG_BUTTON ? 1 : 0, kinds, 1);
}

char *st_evref_action_lua(int kind) {
    if (kind < 0 || kind >= ST_ACT_COUNT) return NULL;
    int kinds[3] = { kind, kind, ST_ACT_MESSAGE };
    if (kind == ST_ACT_ELSE) kinds[0] = ST_ACT_SCORE;   /* one action, Otherwise, another */
    char *all = compile(ST_TRIG_TOUCH, 0, kinds, kind == ST_ACT_ELSE ? 3 : 1);
    if (!all) return NULL;
    /* just the action's lines: between "run = function(self)" and "end }," (two spaces in from the event) */
    const char *from = strstr(all, "run = function(self)\n"), *to = from ? strstr(from, "\nend },") : NULL;
    if (!from || !to) return all;
    from += strlen("run = function(self)\n");
    size_t n = (size_t)(to - from) + 1;
    char *out = malloc(n + 1);
    if (!out) { free(all); return NULL; }
    size_t o = 0;
    for (const char *c = from; c < from + n; ) {   /* without the two spaces at the start of each line */
        if (c[0] == ' ' && c[1] == ' ') c += 2;
        while (c < from + n && *c != '\n') out[o++] = *c++;
        if (c < from + n) out[o++] = *c++;
    }
    out[o] = 0;
    free(all);
    return out;
}

/* ------------------------------------------------------------------ Markdown */
typedef struct { char *s; size_t n, cap; bool bad; } md;
static void put(md *b, const char *fmt, ...) {
    if (b->bad) return;
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) { va_end(ap2); b->bad = true; return; }
    if (b->n + (size_t)need + 1 > b->cap) {
        size_t cap = (b->cap ? b->cap * 2 : 8192) + (size_t)need;
        char *s = realloc(b->s, cap);
        if (!s) { va_end(ap2); b->bad = true; return; }
        b->s = s;
        b->cap = cap;
    }
    vsnprintf(b->s + b->n, b->cap - b->n, fmt, ap2);
    va_end(ap2);
    b->n += (size_t)need;
}
/* paragraphs separated by "\n" become Markdown paragraphs */
static void paragraphs(md *b, const char *text) {
    for (const char *c = text; *c; ) {
        const char *e = strchr(c, '\n');
        size_t n = e ? (size_t)(e - c) : strlen(c);
        put(b, "%.*s\n\n", (int)n, c);
        c += n;
        if (*c) c++;
    }
}
static void code(md *b, const char *lua) {
    if (!lua) return;
    size_t n = strlen(lua);
    while (n && lua[n - 1] == '\n') n--;
    put(b, "```lua\n%.*s\n```\n\n", (int)n, lua);
}
static void anchor_list(md *b, const char *name, const char *id) { put(b, "[%s](#%s)", name, id); }

char *st_evref_markdown(void) {
    md b = { 0 };
    put(&b, "# Kirabako Studio: event reference\n\n"
            "Every trigger, the condition and every action of the Studio's events, with the Lua the Studio writes for "
            "each. Made by `kirabako-studio-guides` from the event definitions in `studio/st_evref.c`; the same text is "
            "on the Events page (Reference). Do not edit this file: edit those and run the tool again (the test "
            "`studio_guides` checks they match).\n\n");
    paragraphs(&b, ST_EVREF_INTRO);
    put(&b, "**Triggers:** ");
    for (int t = 0; t < ST_TRIG_COUNT; t++) {
        char id[40];
        snprintf(id, sizeof id, "trigger-%s", st_trigger_ids[t]);
        if (t) put(&b, " · ");
        anchor_list(&b, st_trigger_label(ST_OWN_OBJECT, t), id);
    }
    put(&b, "  \n**Actions:** ");
    for (int k = 0; k < ST_ACT_COUNT; k++) {
        char id[40];
        snprintf(id, sizeof id, "action-%s", st_action_ids[k]);
        for (char *c = id; *c; c++) if (*c == '_') *c = '-';
        if (k) put(&b, " · ");
        anchor_list(&b, st_action_names[k], id);
    }
    put(&b, "\n\n## Whose events\n\n");
    paragraphs(&b, ST_EVREF_OWNERS);
    put(&b, "## Triggers: when an event runs\n\n");
    for (int t = 0; t < ST_TRIG_COUNT; t++) {
        const st_evdoc *d = &TRIGGERS[t];
        put(&b, "<a id=\"trigger-%s\"></a>\n### %s\n\n", st_trigger_ids[t], st_trigger_label(ST_OWN_OBJECT, t));
        if (t == ST_TRIG_START) put(&b, "*Shown as \"%s\", \"%s\" or \"%s\".*\n\n", st_trigger_label(ST_OWN_GAME, t),
                                    st_trigger_label(ST_OWN_MAP, t), st_trigger_label(ST_OWN_OBJECT, t));
        put(&b, "%s\n\n", d->what);
        bool g = st_trigger_allowed(ST_OWN_GAME, t), m = st_trigger_allowed(ST_OWN_MAP, t);
        bool o = st_trigger_allowed(ST_OWN_OBJECT, t), th = st_trigger_allowed(ST_OWN_THING, t);
        put(&b, "**For:** %s.  \n", g && m && o ? "the game, maps and objects" : g && m ? "the game and maps" : m ? "maps" : th ? "objects and 3D things" : "objects");
        if (d->settings[0]) put(&b, "**Settings:** %s  \n", d->settings);
        put(&b, "**For example:** %s\n\n", d->example);
        char *lua = st_evref_trigger_lua(t);
        put(&b, "The Lua (in %s events, with one action, Add to the score 10):\n\n", st_trigger_allowed(ST_OWN_OBJECT, t) ? "an object's" : "a map's");
        code(&b, lua);
        free(lua);
    }
    put(&b, "## The condition: Only if\n\n");
    paragraphs(&b, ST_EVREF_CONDITION);
    put(&b, "| In the Studio | In Lua |\n|---|---|\n");
    static const char *const LUA_OPS[ST_OP_COUNT] = { "==", "~=", "<", ">", "<=", ">=" };
    for (int o = 0; o < ST_OP_COUNT; o++) put(&b, "| coins *%s* 3 | `game.var(\"coins\") %s 3` |\n", st_op_names[o], LUA_OPS[o]);
    put(&b, "\nThe event starts with `if not (...) then return end`: when the condition is not true, the rest is skipped.\n\n");
    put(&b, "## Actions: what an event does\n\n"
            "The actions run in order, top to bottom. The examples' Lua is for an object's event (in game and map "
            "events, `self` becomes `game.player`).\n\n");
    for (int k = 0; k < ST_ACT_COUNT; k++) {
        const st_evdoc *d = &ACTIONS[k];
        char id[40];
        snprintf(id, sizeof id, "action-%s", st_action_ids[k]);
        for (char *c = id; *c; c++) if (*c == '_') *c = '-';
        put(&b, "<a id=\"%s\"></a>\n### %s\n\n%s\n\n", id, st_action_names[k], d->what);
        if (!st_action_allowed(ST_OWN_GAME, k)) put(&b, "**For:** objects' and 3D things' events only.  \n");
        if (d->settings[0]) put(&b, "**Settings:** %s  \n", d->settings);
        put(&b, "**For example:** %s\n\n", d->example);
        char *lua = st_evref_action_lua(k);
        code(&b, lua);
        free(lua);
    }
    put(&b, "## See also\n\n"
            "- [studio/README.md](../studio/README.md): the whole Studio, including events and variables.\n"
            "- [STUDIO_TUTORIAL.md](STUDIO_TUTORIAL.md): your first game, step by step, with an event in it.\n"
            "- [LEARN_LUA.md](LEARN_LUA.md): Lua from the start, for doing more than events can.\n");
    if (b.bad) { free(b.s); return NULL; }
    return b.s;
}
