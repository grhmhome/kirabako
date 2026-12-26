/* Kirabako Studio: visual events turned into Lua (see st_project.h). The game runs this Lua (events.lua in the
 * exported cartridge, read by studio/runtime/main.lua), and the Studio shows it with "Show as Lua", so every event is
 * also a small lesson in Lua. */
#define _POSIX_C_SOURCE 200809L
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_project.h"

typedef struct { char *s; size_t n, cap; bool bad; } buf;

static void put(buf *b, const char *fmt, ...) {
    if (b->bad) return;
    va_list ap;
    va_start(ap, fmt);
    char tmp[512];
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < 0) { b->bad = true; return; }
    const char *src = tmp;
    char *big = NULL;
    if ((size_t)n >= sizeof tmp) {   /* rare: a long line */
        big = malloc((size_t)n + 1);
        if (!big) { b->bad = true; return; }
        va_start(ap, fmt);
        vsnprintf(big, (size_t)n + 1, fmt, ap);
        va_end(ap);
        src = big;
    }
    if (b->n + (size_t)n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 4096;
        while (cap < b->n + (size_t)n + 1) cap *= 2;
        char *ns = realloc(b->s, cap);
        if (!ns) { b->bad = true; free(big); return; }
        b->s = ns;
        b->cap = cap;
    }
    memcpy(b->s + b->n, src, (size_t)n + 1);
    b->n += (size_t)n;
    free(big);
}

/* a Lua string literal */
static void lstr(buf *b, const char *s) {
    put(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') put(b, "\\%c", c);
        else if (c == '\n') put(b, "\\n");
        else if (c < 32) put(b, "\\%d", c);
        else put(b, "%c", c);
    }
    put(b, "\"");
}

#define OP_WORDS st_op_names

static bool has_object(const st_project *p, const char *name) {
    for (int i = 0; i < p->nobj; i++)
        if (!strcmp(p->obj[i].name, name)) return true;
    return false;
}

static bool has_map(const st_project *p, const char *name) {
    for (int i = 0; i < p->nmap; i++)
        if (!strcmp(p->map[i].name, name)) return true;
    return false;
}

static bool has_var(const st_project *p, const char *name) { return !strcmp(name, "score") || st_project_find_var(p, name) >= 0; }

/* in 3D (a 3D map's events and its things'): places are blocks, across (x), up (y) and deep (z) */
static bool in_3d(const st_project *p, const st_event *e) {
    return e->owner_kind == ST_OWN_THING || (e->owner_kind == ST_OWN_MAP && e->owner >= 0 && e->owner < p->nmap && p->map[e->owner].w3);
}
static bool any_3d(const st_project *p) {
    for (int i = 0; i < p->nmap; i++)
        if (p->map[i].w3) return true;
    return false;
}
/* tenths as a decimal number */
static const char *dec(int tenths, char out[16]) {
    int v = tenths < 0 ? -tenths : tenths;
    snprintf(out, 16, "%s%d.%d", tenths < 0 ? "-" : "", v / 10, v % 10);
    return out;
}

/* one action as Lua, indented; returns true if nothing after it runs (the map changes or the game is won) */
static bool action(buf *b, const st_project *p, const st_event *e, const st_action *a) {
    bool obj = e->owner_kind == ST_OWN_OBJECT || e->owner_kind == ST_OWN_THING;
    const char *it = obj ? "self" : "game.player";
    if (in_3d(p, e)) {
        char x[16], y[16], z[16];
        dec(a->a, x); dec(a->b, z); dec(a->c, y);
        switch (a->kind) {
        case ST_ACT_MOVE: put(b, "  if %s then %s.x, %s.y, %s.z = %s.x + %s, %s.y + %s, %s.z + %s end\n", it, it, it, it, it, x, it, y, it, z); return false;
        case ST_ACT_SPEED: put(b, "  if %s then %s.vx, %s.vy, %s.vz = %s, %s, %s end\n", it, it, it, it, x, y, z); return false;
        case ST_ACT_TELEPORT: put(b, "  if %s then %s.x, %s.y, %s.z = %s, %s, %s end\n", it, it, it, it, x, y, z); return false;
        case ST_ACT_SPAWN: put(b, "  -- Make an object: on 2D maps only\n"); return false;
        case ST_ACT_SET_TILE: put(b, "  -- Change a tile: on 2D maps only\n"); return false;
        default: break;
        }
    } else if (e->owner_kind == ST_OWN_GAME && any_3d(p) && (a->kind == ST_ACT_MOVE || a->kind == ST_ACT_SPEED || a->kind == ST_ACT_TELEPORT)) {
        /* the game's events run on every map: these places are pixels, so not on the 3D ones */
        const char *op = a->kind == ST_ACT_MOVE ? "game.player.x + %d, game.player.y + %d" : "%d, %d";
        const char *f = a->kind == ST_ACT_SPEED ? "v" : "";
        put(b, "  if game.player and game.flat() then game.player.%sx, game.player.%sy = ", f, f);
        put(b, op, a->a, a->b);
        put(b, " end\n");
        return false;
    }
    switch (a->kind) {
    case ST_ACT_SCORE: put(b, "  game.add_score(%d)\n", a->a); break;
    case ST_ACT_SET_VAR: case ST_ACT_ADD_VAR:
        if (!a->ref[0] || !has_var(p, a->ref)) { put(b, "  -- %s: choose a variable\n", st_action_names[a->kind]); break; }
        put(b, "  game.%s(", a->kind == ST_ACT_SET_VAR ? "set_var" : "add_var");
        lstr(b, a->ref);
        put(b, ", %d)\n", a->a);
        break;
    case ST_ACT_MESSAGE:
        put(b, "  game.message(game.fill(");
        lstr(b, a->text);
        put(b, "), %d.%d)\n", a->a / 10, a->a % 10);
        break;
    case ST_ACT_SOUND:   /* one of the project's sounds by name, or a built-in one */
        if (a->ref[0] && !st_project_sound_kind(p, a->ref, NULL)) { put(b, "  -- Play a sound: \"%s\" is not in the project any more\n", a->ref); break; }
        put(b, "  game.sound(");
        lstr(b, a->ref[0] ? a->ref : st_sound_ids[a->a >= 0 && a->a < ST_SOUND_COUNT ? a->a : 0]);
        put(b, ")\n");
        break;
    case ST_ACT_MUSIC:
        if (!a->ref[0]) { put(b, "  game.music(nil)   -- no music\n"); break; }
        if (!st_project_sound_kind(p, a->ref, NULL)) { put(b, "  -- Play music: \"%s\" is not in the project any more\n", a->ref); break; }
        put(b, "  game.music(");
        lstr(b, a->ref);
        put(b, ")\n");
        break;
    case ST_ACT_MOVE: put(b, "  if %s then %s.x, %s.y = %s.x + %d, %s.y + %d end\n", it, it, it, it, a->a, it, a->b); break;
    case ST_ACT_SPEED: put(b, "  if %s then %s.vx, %s.vy = %d, %d end\n", it, it, it, a->a, a->b); break;
    case ST_ACT_TELEPORT: put(b, "  if %s then %s.x, %s.y = %d, %d end\n", it, it, it, a->a, a->b); break;
    case ST_ACT_SPAWN:
        if (!a->ref[0] || !has_object(p, a->ref)) { put(b, "  -- Make an object: choose which\n"); break; }
        put(b, "  game.spawn(");
        lstr(b, a->ref);
        if (obj) put(b, ", self.x + %d, self.y + %d)\n", a->a, a->b);
        else put(b, ", %d, %d)\n", a->a, a->b);
        break;
    case ST_ACT_REMOVE: put(b, obj ? "  self.alive = false\n" : "  -- Remove this object: only objects can remove themselves\n"); break;
    case ST_ACT_HURT: put(b, "  game.hurt(game.player)\n"); break;
    case ST_ACT_NEXT_MAP: put(b, "  game.next_map()\n  do return end\n"); return true;
    case ST_ACT_GO_MAP:
        if (!a->ref[0] || !has_map(p, a->ref)) { put(b, "  -- Go to a map: choose which\n"); break; }
        put(b, "  game.go_map(");
        lstr(b, a->ref);
        put(b, ")\n  do return end\n");
        return true;
    case ST_ACT_WIN: put(b, "  game.win()\n  do return end\n"); return true;
    case ST_ACT_SET_TILE: put(b, "  game.set_tile(%d, %d, %d)\n", a->a, a->b, a->c); break;
    case ST_ACT_WAIT: put(b, "  game.wait(%d.%d)\n", a->a / 10, a->a % 10); break;
    case ST_ACT_SHAKE: put(b, "  game.shake(%d.%d)\n", a->a / 10, a->a % 10); break;
    case ST_ACT_LUA: put(b, "  %s\n", a->text); break;
    case ST_ACT_SAVE: put(b, "  game.save()   -- the slot being played (the project needs save slots)\n"); break;
    case ST_ACT_PARTICLES:
        if (!a->ref[0] || st_project_find_pfx(p, a->ref) < 0) { put(b, "  -- Show particles: choose which\n"); break; }
        if (p->pfx[st_project_find_pfx(p, a->ref)].kind == ST_PFX_WEATHER) {   /* the whole screen: no place */
            put(b, "  game.particles(");
            lstr(b, a->ref);
            put(b, ")   -- weather\n");
        } else if (obj || a->c == 1) {
            put(b, "  game.particles(");
            lstr(b, a->ref);
            if (obj) put(b, ", self, %d, %d)\n", a->a, a->b);
            else put(b, ", %d, %d)\n", a->a, a->b);
        } else {
            put(b, "  if game.player then game.particles(");
            lstr(b, a->ref);
            put(b, ", game.player, %d, %d) end\n", a->a, a->b);
        }
        break;
    case ST_ACT_STOP_PARTICLES:
        if (!a->ref[0]) { put(b, "  game.stop_particles()   -- all of them\n"); break; }
        if (st_project_find_pfx(p, a->ref) < 0) { put(b, "  -- Stop particles: \"%s\" are not in the project any more\n", a->ref); break; }
        put(b, "  game.stop_particles(");
        lstr(b, a->ref);
        put(b, ")\n");
        break;
    case ST_ACT_FLASH: put(b, "  game.flash(%d, %d.%d)\n", a->a < 0 || a->a > 4 ? 4 : a->a, a->b / 10, a->b % 10); break;
    case ST_ACT_FADE:
        if (a->a == 1) put(b, "  game.fade_in(%d.%d)\n", a->c / 10, a->c % 10);
        else put(b, "  game.fade_out(%d.%d, %d)\n", a->c / 10, a->c % 10, a->b < 0 || a->b > 4 ? 0 : a->b);
        break;
    case ST_ACT_CYCLE:
        if (a->c <= 0) put(b, "  game.cycle_stop()\n");
        else put(b, "  game.cycle(%d, %d, %d)\n", a->a < 0 || a->a > 4 ? 0 : a->a, a->b < 0 || a->b > 4 ? 4 : a->b, a->c);
        break;
    case ST_ACT_CUTSCENE:   /* waits until it is over */
        if (!a->ref[0] || st_project_find_scene(p, a->ref) < 0) { put(b, "  -- Play a cutscene: choose which\n"); break; }
        put(b, "  game.cutscene(");
        lstr(b, a->ref);
        put(b, ")\n");
        break;
    case ST_ACT_ELSE: put(b, "  -- Otherwise: needs an \"Only if\", and works once in an event\n"); break;
    case ST_ACT_SHOOT:
        if (!a->ref[0] || !has_object(p, a->ref)) { put(b, "  -- Shoot: choose what\n"); break; }
        if (!obj) put(b, "  if game.player then ");
        else put(b, "  ");
        put(b, "game.shoot(");
        lstr(b, a->ref);
        put(b, ", %s, \"%s\"", obj ? "self" : "game.player", st_aim_ids[a->a >= 0 && a->a < ST_AIM_COUNT ? a->a : 0]);
        if (a->b > 0) put(b, ", %d", a->b);
        put(b, obj ? ")\n" : ") end\n");
        break;
    case ST_ACT_CHECKPOINT: put(b, "  game.checkpoint()   -- the player starts again from here\n"); break;
    case ST_ACT_DIALOGUE:   /* waits until the talk is over */
        if (!a->ref[0] || st_project_find_dialogue(p, a->ref) < 0) { put(b, "  -- Show dialogue: choose which\n"); break; }
        put(b, "  game.dialogue(");
        lstr(b, a->ref);
        put(b, ")\n");
        break;
    default: break;
    }
    return false;
}

static void event_lua(buf *b, const st_project *p, const st_event *e) {
    /* the comment says it in words */
    put(b, "-- %s", st_trigger_label(e->owner_kind, e->trigger));
    if (e->trigger == ST_TRIG_TIMER) put(b, " (every %d.%d seconds)", e->param / 10, e->param % 10);
    if (e->trigger == ST_TRIG_BUTTON) put(b, " (%s)", st_button_ids[e->param >= 0 && e->param < ST_BUTTON_COUNT ? e->param : 0]);
    if (e->trigger == ST_TRIG_REACH) {
        const st_world *w = e->owner >= 0 && e->owner < p->nmap ? p->map[e->owner].w3 : NULL;
        const st_map *m2 = !w && e->owner >= 0 && e->owner < p->nmap ? &p->map[e->owner] : NULL;
        if (m2 && e->param >= 0 && e->param < m2->narea) put(b, " (%s)", m2->area[e->param].name);
        else if (w && e->param >= 0 && e->param < w->nthing && w->thing[e->param].name[0]) put(b, " (%s)", w->thing[e->param].name);
        else if (e->param >= 0) put(b, " (trigger %d)", e->param + 1);
        else put(b, " (none chosen)");
    }
    bool one = e->trigger == ST_TRIG_NONE_LEFT, becomes = e->trigger == ST_TRIG_BECOMES;
    if (one) put(b, " (%s)", e->param >= 0 && e->param < p->nobj ? p->obj[e->param].name : "none chosen");
    if (becomes) put(b, e->cond_var[0] ? ": %s %s %d" : " (choose what: its \"Only if\")", e->cond_var, OP_WORDS[e->cond_op], e->cond_val);
    else if (e->cond_var[0]) put(b, ", only if %s %s %d", e->cond_var, OP_WORDS[e->cond_op], e->cond_val);
    int otherwise = -1;
    for (int i = 0; i < e->nact && otherwise < 0; i++) if (e->act[i].kind == ST_ACT_ELSE) otherwise = i;
    if (!e->cond_var[0] || becomes) otherwise = -1;   /* nothing to be otherwise */
    static const char *const LUA_OPS[ST_OP_COUNT] = { "==", "~=", "<", ">", "<=", ">=" };   /* "is" is == in Lua */
    const char *lop = LUA_OPS[e->cond_op >= 0 && e->cond_op < ST_OP_COUNT ? e->cond_op : ST_OP_GE];
    put(b, "\n{ when = \"%s\"", st_trigger_ids[e->trigger]);
    if (e->trigger == ST_TRIG_TIMER) put(b, ", every = %d.%d", (e->param < 1 ? 1 : e->param) / 10, (e->param < 1 ? 1 : e->param) % 10);
    if (e->trigger == ST_TRIG_BUTTON) put(b, ", button = \"%s\"", st_button_ids[e->param >= 0 && e->param < ST_BUTTON_COUNT ? e->param : 0]);
    if (e->trigger == ST_TRIG_REACH) put(b, ", thing = %d", e->param >= 0 ? e->param + 1 : 0);   /* 0: no trigger chosen (never runs) */
    if (one) {
        put(b, ", object = ");
        lstr(b, e->param >= 0 && e->param < p->nobj ? p->obj[e->param].name : "");
    }
    if (becomes && e->cond_var[0]) {   /* looked at every frame; run the first time it holds, and again after it has not */
        put(b, ", test = function() return game.var(");
        lstr(b, e->cond_var);
        put(b, ") %s %d end", lop, e->cond_val);
    }
    put(b, ", run = function(self)\n");
    if (otherwise >= 0) {
        put(b, "  if game.var(");
        lstr(b, e->cond_var);
        put(b, ") %s %d then\n", lop, e->cond_val);
        for (int half = 0; half < 2; half++) {   /* each half on its own: one may end by leaving the map */
            if (half) put(b, "  else\n");
            for (int i = half ? otherwise + 1 : 0, to = half ? e->nact : otherwise; i < to; i++) {
                put(b, "  ");
                if (action(b, p, e, &e->act[i])) {
                    if (i + 1 < to) put(b, "  -- (the rest does not run: the game has moved on)\n");
                    break;
                }
            }
        }
        put(b, "  end\nend },\n");
        return;
    }
    if (e->cond_var[0] && !becomes) {
        put(b, "  if not (game.var(");
        lstr(b, e->cond_var);
        put(b, ") %s %d) then return end\n", lop, e->cond_val);
    }
    if (e->nact == 0) put(b, "  -- (nothing to do yet)\n");
    for (int i = 0; i < e->nact; i++)
        if (action(b, p, e, &e->act[i]) && i + 1 < e->nact) {
            put(b, "  -- (the rest does not run: the game has moved on)\n");
            break;
        }
    put(b, "end },\n");
}

static void owner_events(buf *b, const st_project *p, int kind, int owner) {
    for (int i = 0; i < p->nev; i++) {
        const st_event *e = &p->ev[i];
        if (e->owner_kind == kind && (kind == ST_OWN_GAME || e->owner == owner)) event_lua(b, p, e);
    }
}

char *st_events_lua(const st_project *p, int owner_kind, int owner) {
    buf b = { 0 };
    if (owner_kind >= 0) {
        owner_events(&b, p, owner_kind, owner);
        if (!b.s && !b.bad) put(&b, "-- (no events yet)\n");
        if (b.bad) { free(b.s); return NULL; }
        return b.s;
    }
    put(&b, "-- The project's events, written by Kirabako Studio as Lua. The Studio writes this file again on every\n"
            "-- export, so change the events in the Studio (or move the logic into a script). The game runtime\n"
            "-- (main.lua) runs these functions: `self` is the object for objects' events, nil for the game's and maps'.\n"
            "-- `game` is the same API scripts use (game.var, game.add_score, game.message, game.wait, ...).\n\n"
            "local E = { game = {}, maps = {}, objects = {} }\n");
    if (st_project_count_events(p, ST_OWN_GAME, 0)) {
        put(&b, "\n-- ---------------------------------------------------------------- the game\nE.game = {\n");
        owner_events(&b, p, ST_OWN_GAME, 0);
        put(&b, "}\n");
    }
    for (int m = 0; m < p->nmap; m++)
        if (st_project_count_events(p, ST_OWN_MAP, m)) {
            put(&b, "\n-- ---------------------------------------------------------------- map %d: ", m + 1);
            put(&b, "%s\nE.maps[%d] = {\n", p->map[m].name, m + 1);
            owner_events(&b, p, ST_OWN_MAP, m);
            put(&b, "}\n");
        }
    for (int o = 0; o < p->nobj; o++)
        if (st_project_count_events(p, ST_OWN_OBJECT, o)) {
            put(&b, "\n-- ---------------------------------------------------------------- object %d: ", o + 1);
            put(&b, "%s\nE.objects[%d] = {\n", p->obj[o].name, o + 1);
            owner_events(&b, p, ST_OWN_OBJECT, o);
            put(&b, "}\n");
        }
    for (int m = 0, head = -1; m < p->nmap; m++)
        for (int t = 0; p->map[m].w3 && t < p->map[m].w3->nthing; t++) {
            if (!st_project_count_events(p, ST_OWN_THING, ST_THING_OWNER(m, t))) continue;
            if (head != m) {
                put(&b, "\n-- ---------------------------------------------------------------- things of map %d: ", m + 1);
                put(&b, "%s\n%sE.things[%d] = {}\n", p->map[m].name, head < 0 ? "E.things = {}\n" : "", m + 1);
                head = m;
            }
            put(&b, "-- thing %d: ", t + 1);
            put(&b, "%s\nE.things[%d][%d] = {\n", p->map[m].w3->thing[t].name, m + 1, t + 1);
            owner_events(&b, p, ST_OWN_THING, ST_THING_OWNER(m, t));
            put(&b, "}\n");
        }
    put(&b, "\nreturn E\n");
    if (b.bad) { free(b.s); return NULL; }
    return b.s;
}
