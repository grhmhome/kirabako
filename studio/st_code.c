/* Kirabako Studio: the Lua code editor (see st_code.h). */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"
#include "st_code.h"
#include "st_api.h"
#include "st_play.h"

static const char *const KEYWORDS[] = { "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if",
                                        "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while" };

static unsigned hash_text(const char *s) {
    unsigned h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

/* line starts of the text; returns the line count (at least 1) */
static int line_starts(const char *t, int **out, int *cap) {
    int n = 0;
    for (int i = 0;; i++) {
        if (i == 0 || t[i - 1] == '\n') {
            if (n >= *cap) {
                int nc = *cap ? *cap * 2 : 256;
                int *p = realloc(*out, (size_t)nc * sizeof *p);
                if (!p) return n ? n : 1;
                *out = p;
                *cap = nc;
            }
            (*out)[n++] = i;
        }
        if (!t[i]) break;
    }
    return n;
}

static int line_of(const int *starts, int n, int pos) {
    int lo = 0, hi = n - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (starts[mid] <= pos) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

static int line_end(const char *t, int start) {
    int i = start;
    while (t[i] && t[i] != '\n') i++;
    return i;
}

/* columns count code points; a byte offset for column col of a line */
static int col_to_pos(const char *t, int start, int end, int col) {
    int i = start;
    for (int c = 0; c < col && i < end; c++) {
        i++;
        while (i < end && (t[i] & 0xC0) == 0x80) i++;
    }
    return i;
}
static int pos_to_col(const char *t, int start, int pos) {
    int c = 0;
    for (int i = start; i < pos; i++)
        if ((t[i] & 0xC0) != 0x80) c++;
    return c;
}

/* the text being edited: a project script (script >= 0), or Learn Lua's copy of a lesson's example (-2 - lesson) */
static char **text_ref(st_app *a, int script) { return script >= 0 ? &a->proj.script[script].code : &a->learn_edits[-2 - script]; }
static const char *text_name(st_app *a, int script) { return script >= 0 ? a->proj.script[script].name : "example"; }

/* replaces [from, to) with ins; one undo step per burst of typing (lesson examples have Reset code instead) */
static void edit(st_app *a, int from, int to, const char *ins) {
    char **tx = text_ref(a, a->code.script);
    size_t len = strlen(*tx), il = strlen(ins);
    if (from < 0) from = 0;
    if (to > (int)len) to = (int)len;
    if (from > to) { int t = from; from = to; to = t; }
    if (len - (size_t)(to - from) + il > ST_SCRIPT_MAX) { st_app_message(a, true, "A script can be at most 256 KB"); return; }
    if (a->code.script >= 0) {
        if (a->now - a->code.last_edit > 1.0 || strchr(ins, '\n') || from != to || !il) st_app_change(a);
        else st_app_change_grouped(a);
    }
    a->code.last_edit = a->now;
    tx = text_ref(a, a->code.script);
    char *n = malloc(len - (size_t)(to - from) + il + 1);
    if (!n) return;
    memcpy(n, *tx, (size_t)from);
    memcpy(n + from, ins, il);
    memcpy(n + from + il, *tx + to, len - (size_t)to + 1);
    free(*tx);
    *tx = n;
    a->code.cursor = a->code.anchor = from + (int)il;
}

static bool is_ident(int c) { return isalnum(c) || c == '_'; }

/* ------------------------------------------------------------------ autocomplete and help (st_api.h) */
/* the list for what is being typed at the cursor (closed when nothing matches) */
static void ac_update(st_code_state *cs, const char *t) {
    if (!cs->ac_open) cs->ac_sel = 0;   /* a new list starts at the top */
    cs->ac_open = false;
    if (st_api_in_text(t, cs->cursor) || cs->cursor != cs->anchor) return;
    char word[64];
    st_api_word_before(t, cs->cursor, word, sizeof word);
    const char *colon = strchr(word, ':');
    const char *prefix = colon ? colon : word;
    size_t pl = strlen(prefix);
    bool dotted = strchr(word, '.') != NULL;
    if (pl < 2 && !dotted && !colon) return;
    if (!pl || isdigit((unsigned char)prefix[0])) return;
    int n = st_api_complete(prefix, cs->ac_item, 8);
    if (n <= 0) return;
    snprintf(cs->ac_prefix, sizeof cs->ac_prefix, "%s", prefix);
    cs->ac_n = n;
    if (cs->ac_sel >= n) cs->ac_sel = 0;
    cs->ac_open = true;
}

/* the rest of the chosen name (and "(" for a function, unless one follows) */
static void ac_accept(st_app *a, st_code_state *cs, const char *t) {
    const st_api_entry *e = st_api_get(cs->ac_item[cs->ac_sel]);
    if (!e) return;
    const char *full = cs->ac_prefix[0] == ':' ? strchr(e->name, ':') : e->name;
    size_t pl = strlen(cs->ac_prefix);
    if (!full || strlen(full) < pl) return;
    char ins[96];
    bool call = strchr(e->sig, '(') != NULL && t[cs->cursor] != '(';
    snprintf(ins, sizeof ins, "%s%s", full + pl, call ? "(" : "");
    edit(a, cs->cursor, cs->cursor, ins);
    cs->ac_open = false;
}

/* warnings and errors: the names that are not Kirabako's; the last play's errors in this script */
static void check_names(st_code_state *cs, const char *t) {
    st_api_warning w[16];
    cs->nwarn = st_api_lint(t, w, 16);
    for (int i = 0; i < cs->nwarn; i++) {
        cs->warn_line[i] = w[i].line;
        snprintf(cs->warn[i], sizeof cs->warn[i], "%s", w[i].msg);
    }
}

static void play_errors(st_app *a, st_code_state *cs) {
    cs->nrt = 0;
    if (cs->script < 0 || !a->play) return;
    char file[64], key[96];
    st_script_file_name(&a->proj, cs->script, file, sizeof file);
    int kl = snprintf(key, sizeof key, "scripts/%s.lua:", file);
    for (int i = 0; i < a->play->nlog && cs->nrt < 8; i++) {
        const char *at = strstr(a->play->log[i], key);
        if (!at) continue;
        int line = atoi(at + kl);
        if (line <= 0) continue;
        bool dup = false;
        for (int k = 0; k < cs->nrt; k++) dup |= cs->rt_line[k] == line;
        if (dup) continue;
        cs->rt_line[cs->nrt] = line;
        const char *msg = strchr(at + kl, ':');
        snprintf(cs->rt[cs->nrt], sizeof cs->rt[0], "%s", msg ? msg + 2 : at);
        cs->nrt++;
    }
}

/* the help line: a mistake on the cursor's line, or what the call the cursor is in takes, or the name under it */
static void make_help(st_code_state *cs, const char *t, int cline) {
    cs->help[0] = 0;
    int arg = 0, e = st_api_call_at(t, cs->cursor, &arg);   /* writing a call: what it takes comes first */
    if (e >= 0) {
        const st_api_entry *en = st_api_get(e);
        snprintf(cs->help, sizeof cs->help, "%s  —  %s", en->sig, en->doc);
        return;
    }
    if (!cs->ok && cs->err_line == cline + 1) { snprintf(cs->help, sizeof cs->help, "Line %d: %s", cline + 1, cs->err); return; }
    for (int i = 0; i < cs->nrt; i++)
        if (cs->rt_line[i] == cline + 1) { snprintf(cs->help, sizeof cs->help, "When it ran: %s", cs->rt[i]); return; }
    for (int i = 0; i < cs->nwarn; i++)
        if (cs->warn_line[i] == cline + 1) { snprintf(cs->help, sizeof cs->help, "%s", cs->warn[i]); return; }
    {   /* the name under the cursor */
        int end = cs->cursor;
        while (is_ident((unsigned char)t[end]) || t[end] == '.') end++;
        char word[64];
        st_api_word_before(t, end, word, sizeof word);
        if (word[0]) e = st_api_find(word);
    }
    const st_api_entry *en = st_api_get(e);
    if (en) snprintf(cs->help, sizeof cs->help, "%s  —  %s", en->sig, en->doc);
}

/* draws one line with Lua colours; *in_long: inside a --[[ ]] comment or [[ ]] string that began earlier */
static void draw_line(mu_Context *ctx, st_font *f, int cw, const char *t, int s, int e, int x, int y, int *in_long) {
    static const mu_Color TEXT = { 230, 228, 240, 255 }, KEY = { 255, 130, 200, 255 }, STR = { 150, 220, 140, 255 },
                          COM = { 130, 128, 150, 255 }, NUM = { 255, 180, 110, 255 }, KB = { 120, 210, 255, 255 };
    int i = s, col = 0;
    while (i < e) {
        int j = i;
        mu_Color c = TEXT;
        if (*in_long) {
            const char *close = strstr(t + i, "]]");
            j = close && close - t < e ? (int)(close - t) + 2 : e;
            if (close && close - t < e) *in_long = 0;
            c = *in_long == 2 ? STR : COM;
            if (!*in_long) c = COM;
        } else if (t[i] == '-' && i + 1 < e && t[i + 1] == '-') {
            if (i + 3 < e && t[i + 2] == '[' && t[i + 3] == '[') {
                const char *close = strstr(t + i + 4, "]]");
                if (close && close - t < e) j = (int)(close - t) + 2;
                else { j = e; *in_long = 1; }
            } else {
                j = e;
            }
            c = COM;
        } else if (t[i] == '[' && i + 1 < e && t[i + 1] == '[') {
            const char *close = strstr(t + i + 2, "]]");
            if (close && close - t < e) j = (int)(close - t) + 2;
            else { j = e; *in_long = 2; }
            c = STR;
        } else if (t[i] == '"' || t[i] == '\'') {
            char q = t[i];
            j = i + 1;
            while (j < e && t[j] != q) j += t[j] == '\\' && j + 1 < e ? 2 : 1;
            if (j < e) j++;
            c = STR;
        } else if (isdigit((unsigned char)t[i])) {
            while (j < e && (isalnum((unsigned char)t[j]) || t[j] == '.')) j++;
            c = NUM;
        } else if (is_ident((unsigned char)t[i])) {
            while (j < e && is_ident((unsigned char)t[j])) j++;
            for (size_t k = 0; k < sizeof KEYWORDS / sizeof KEYWORDS[0]; k++)
                if ((int)strlen(KEYWORDS[k]) == j - i && !strncmp(t + i, KEYWORDS[k], (size_t)(j - i))) c = KEY;
            if (j - i == 2 && !strncmp(t + i, "kb", 2)) c = KB;
        } else {
            j = i + 1;
            while (j < e && (t[j] & 0xC0) == 0x80) j++;
        }
        mu_draw_text(ctx, f, t + i, j - i, mu_vec2(x + col * cw, y), c);
        for (int k = i; k < j; k++)
            if ((t[k] & 0xC0) != 0x80) col++;
        i = j;
    }
}

void st_code_editor(st_app *a, int script, mu_Rect r) {
    mu_Context *ctx = &a->ui->mu;
    st_font *f = a->ui->font_mono;
    if (a->code.script != script) {
        memset(&a->code, 0, sizeof a->code);
        a->code.script = script;
        a->code.last_edit = -10;
    }
    st_code_state *cs = &a->code;
    int cw = st_font_width(f, "M", 1), lh = st_font_height(f) + st_ui_px(a->ui, 2);
    int gutter = 5 * cw + st_ui_px(a->ui, 10);
    int help_h = 2 * lh + st_ui_px(a->ui, 4);   /* the help line(s) under the code */
    mu_Rect code_r = mu_rect(r.x, r.y, r.w, r.h - help_h > lh ? r.h - help_h : lh);
    int rows = code_r.h / lh;
    if (rows < 1) rows = 1;
    mu_Id id = mu_get_id(ctx, "Code editor", 11);
    mu_update_control(ctx, id, r, MU_OPT_HOLDFOCUS);
    st_ui_register(a->ui, "Code editor", r);
    cs->id = id;
    bool focused = ctx->focus == id;
    const char *t = *text_ref(a, script);
    int len = (int)strlen(t);
    if (cs->cursor > len) cs->cursor = len;
    if (cs->anchor > len) cs->anchor = len;
    int n = line_starts(t, &a->code_lines, &a->code_lines_cap);
    const int *ls = a->code_lines;

    /* mouse: click places the cursor, drag selects, wheel scrolls */
    if (mu_mouse_over(ctx, r) && ctx->scroll_delta.y) {
        cs->scroll += ctx->scroll_delta.y / lh + (ctx->scroll_delta.y > 0 ? 1 : -1);
        ctx->scroll_delta = mu_vec2(0, 0);
        ctx->scroll_target = NULL;
    }
    if (focused && (ctx->mouse_pressed & MU_MOUSE_LEFT)) cs->ac_open = false;
    if (focused && (ctx->mouse_down & MU_MOUSE_LEFT)) {
        int line = cs->scroll + (ctx->mouse_pos.y - r.y) / lh;
        if (line < 0) line = 0;
        if (line >= n) line = n - 1;
        int col = (ctx->mouse_pos.x - r.x - gutter + cw / 2) / cw;
        if (col < 0) col = 0;
        cs->cursor = col_to_pos(t, ls[line], line_end(t, ls[line]), col);
        if (ctx->mouse_pressed & MU_MOUSE_LEFT) cs->anchor = cs->cursor;
    }
    /* typing and keys */
    bool typed = false;
    if (focused) {
        if (ctx->input_text[0]) {
            edit(a, cs->anchor, cs->cursor, ctx->input_text);
            ctx->input_text[0] = 0;   /* nothing else gets it */
            typed = true;
        }
        for (int k = 0; k < a->nkeys; k++) {
            t = *text_ref(a, script);
            int akey = a->keys[k] & 0xFF;
            if (cs->ac_open) {   /* the list has these keys */
                if (akey == ST_KEY_UP) { cs->ac_sel = (cs->ac_sel + cs->ac_n - 1) % cs->ac_n; continue; }
                if (akey == ST_KEY_DOWN) { cs->ac_sel = (cs->ac_sel + 1) % cs->ac_n; continue; }
                if (akey == ST_KEY_TAB || akey == ST_KEY_RETURN) { ac_accept(a, cs, t); typed = false; continue; }
                if (akey == ST_KEY_ESCAPE) { cs->ac_open = false; continue; }
                if (akey != ST_KEY_BACKSPACE) cs->ac_open = false;
            }
            if (akey == ST_KEY_ESCAPE) continue;
            if (akey == ST_KEY_BACKSPACE && cs->ac_open) typed = true;
            len = (int)strlen(t);
            n = line_starts(t, &a->code_lines, &a->code_lines_cap);
            ls = a->code_lines;
            int key = a->keys[k] & 0xFF;
            bool shift = (a->keys[k] & ST_KEY_SHIFT) != 0;
            int line = line_of(ls, n, cs->cursor), col = pos_to_col(t, ls[line], cs->cursor);
            int sel0 = cs->anchor < cs->cursor ? cs->anchor : cs->cursor, sel1 = cs->anchor < cs->cursor ? cs->cursor : cs->anchor;
            int target = -1;
            switch (key) {
            case ST_KEY_LEFT: target = cs->cursor > 0 ? cs->cursor - 1 : 0; while (target > 0 && (t[target] & 0xC0) == 0x80) target--; break;
            case ST_KEY_RIGHT: target = cs->cursor < len ? cs->cursor + 1 : len; while (target < len && (t[target] & 0xC0) == 0x80) target++; break;
            case ST_KEY_UP: target = line > 0 ? col_to_pos(t, ls[line - 1], line_end(t, ls[line - 1]), col) : 0; break;
            case ST_KEY_DOWN: target = line < n - 1 ? col_to_pos(t, ls[line + 1], line_end(t, ls[line + 1]), col) : len; break;
            case ST_KEY_PGUP: { int l = line - rows > 0 ? line - rows : 0; target = col_to_pos(t, ls[l], line_end(t, ls[l]), col); cs->scroll -= rows; break; }
            case ST_KEY_PGDN: { int l = line + rows < n ? line + rows : n - 1; target = col_to_pos(t, ls[l], line_end(t, ls[l]), col); cs->scroll += rows; break; }
            case ST_KEY_HOME: {   /* first non-space, then the line start */
                int first = ls[line];
                while (t[first] == ' ') first++;
                target = cs->cursor == first ? ls[line] : first;
                break;
            }
            case ST_KEY_END: target = line_end(t, ls[line]); break;
            case ST_KEY_BACKSPACE:
                if (sel0 != sel1) edit(a, sel0, sel1, "");
                else if (cs->cursor > 0) { int p = cs->cursor - 1; while (p > 0 && (t[p] & 0xC0) == 0x80) p--; edit(a, p, cs->cursor, ""); }
                break;
            case ST_KEY_DELETE:
                if (sel0 != sel1) edit(a, sel0, sel1, "");
                else if (cs->cursor < len) { int p = cs->cursor + 1; while (p < len && (t[p] & 0xC0) == 0x80) p++; edit(a, cs->cursor, p, ""); }
                break;
            case ST_KEY_RETURN: {   /* keep the indentation */
                char ins[130] = "\n";
                int sp = 0;
                while (t[ls[line] + sp] == ' ' && sp < 120) sp++;
                memset(ins + 1, ' ', (size_t)sp);
                ins[1 + sp] = 0;
                edit(a, sel0, sel1, ins);
                break;
            }
            case ST_KEY_TAB: edit(a, sel0, sel1, "    "); break;
            case ST_KEY_SELECT_ALL: cs->anchor = 0; cs->cursor = len; break;
            case ST_KEY_COPY:
            case ST_KEY_CUT:
                if (sel0 != sel1 && a->clip_set) {
                    char *c = malloc((size_t)(sel1 - sel0) + 1);
                    if (c) { memcpy(c, t + sel0, (size_t)(sel1 - sel0)); c[sel1 - sel0] = 0; a->clip_set(c); free(c); }
                    if (key == ST_KEY_CUT) edit(a, sel0, sel1, "");
                }
                break;
            case ST_KEY_PASTE:
                if (a->clip_get) {
                    char *c = a->clip_get();
                    if (c) {
                        /* tabs become four spaces, \r goes */
                        size_t cl = strlen(c), o = 0;
                        char *clean = malloc(cl * 4 + 1);
                        if (clean) {
                            for (size_t q = 0; q < cl; q++) {
                                if (c[q] == '\r') continue;
                                if (c[q] == '\t') { memcpy(clean + o, "    ", 4); o += 4; }
                                else clean[o++] = c[q];
                            }
                            clean[o] = 0;
                            edit(a, sel0, sel1, clean);
                            free(clean);
                        }
                        free(c);
                    }
                }
                break;
            default: break;
            }
            if (target >= 0) {
                cs->cursor = target;
                if (!shift) cs->anchor = target;
            }
        }
        a->nkeys = 0;
    }
    t = *text_ref(a, script);
    len = (int)strlen(t);
    if (typed) ac_update(cs, t);
    n = line_starts(t, &a->code_lines, &a->code_lines_cap);
    ls = a->code_lines;
    /* keep the cursor in view */
    int cline = line_of(ls, n, cs->cursor);
    if (focused && a->nkeys == 0) {
        if (cline < cs->scroll) cs->scroll = cline;
        if (cline >= cs->scroll + rows) cs->scroll = cline - rows + 1;
    }
    if (cs->scroll > n - 1) cs->scroll = n - 1;
    if (cs->scroll < 0) cs->scroll = 0;
    /* syntax check when the text changed */
    unsigned h = hash_text(t);
    if (h != cs->checked || cs->checked == 0) {
        cs->ok = st_lua_check(t, (size_t)len, text_name(a, script), cs->err, sizeof cs->err, &cs->err_line);
        check_names(cs, t);
        cs->checked = h ? h : 1;
    }
    play_errors(a, cs);
    make_help(cs, t, cline);

    /* draw */
    mu_draw_rect(ctx, r, mu_color(24, 23, 31, 255));
    mu_draw_rect(ctx, mu_rect(r.x, r.y, gutter - st_ui_px(a->ui, 4), code_r.h), mu_color(32, 31, 41, 255));
    if (focused) mu_draw_box(ctx, r, mu_color(107, 79, 168, 255));
    mu_push_clip_rect(ctx, code_r);
    int sel0 = cs->anchor < cs->cursor ? cs->anchor : cs->cursor, sel1 = cs->anchor < cs->cursor ? cs->cursor : cs->anchor;
    /* long comments and strings that start above the view */
    int in_long = 0;
    for (int l = 0; l < cs->scroll && l < n; l++) {
        int s = ls[l], e = line_end(t, s);
        /* scan the line for long-bracket openings and closings */
        for (int i = s; i < e; i++) {
            if (in_long) {
                if (t[i] == ']' && i + 1 < e && t[i + 1] == ']') { in_long = 0; i++; }
            } else if (t[i] == '-' && i + 1 < e && t[i + 1] == '-') {
                if (i + 3 < e && t[i + 2] == '[' && t[i + 3] == '[') { in_long = 1; i += 3; }
                else break;
            } else if (t[i] == '[' && i + 1 < e && t[i + 1] == '[') { in_long = 2; i++; }
            else if (t[i] == '"' || t[i] == '\'') {
                char q = t[i];
                for (i++; i < e && t[i] != q; i++)
                    if (t[i] == '\\') i++;
            }
        }
    }
    for (int row = 0; row < rows + 1; row++) {
        int l = cs->scroll + row;
        if (l >= n) break;
        int s = ls[l], e = line_end(t, s), y = r.y + row * lh;
        if (!cs->ok && cs->err_line == l + 1) mu_draw_rect(ctx, mu_rect(r.x + gutter - st_ui_px(a->ui, 4), y, r.w, lh), mu_color(110, 30, 40, 255));
        {   /* markers in the gutter: red a mistake (or an error when it ran), yellow a name that is not Kirabako's */
            bool red = !cs->ok && cs->err_line == l + 1, yellow = false;
            for (int i = 0; i < cs->nrt; i++) red |= cs->rt_line[i] == l + 1;
            for (int i = 0; i < cs->nwarn; i++) yellow |= cs->warn_line[i] == l + 1;
            if (red || yellow) {
                mu_Rect m = mu_rect(r.x + 1, y + lh / 2 - st_ui_px(a->ui, 3), st_ui_px(a->ui, 6), st_ui_px(a->ui, 6));
                mu_draw_rect(ctx, m, red ? mu_color(255, 90, 90, 255) : mu_color(250, 210, 90, 255));
                char mk[40];
                snprintf(mk, sizeof mk, "Code marker %d", l + 1);
                st_ui_register(a->ui, mk, m);
            }
        }
        if (sel0 != sel1 && sel1 >= s && sel0 <= e) {   /* selection on this line */
            int c0 = pos_to_col(t, s, sel0 > s ? sel0 : s), c1 = pos_to_col(t, s, sel1 < e ? sel1 : e) + (sel1 > e ? 1 : 0);
            mu_draw_rect(ctx, mu_rect(r.x + gutter + c0 * cw, y, (c1 - c0) * cw, lh), mu_color(80, 64, 140, 255));
        }
        char num[16];
        snprintf(num, sizeof num, "%4d", l + 1);
        mu_draw_text(ctx, f, num, -1, mu_vec2(r.x + st_ui_px(a->ui, 3), y + 1), mu_color(110, 108, 130, 255));
        draw_line(ctx, f, cw, t, s, e, r.x + gutter, y + 1, &in_long);
        if (focused && l == cline)
            mu_draw_rect(ctx, mu_rect(r.x + gutter + pos_to_col(t, s, cs->cursor) * cw, y, st_ui_px(a->ui, 2), lh), mu_color(255, 255, 255, 230));
    }
    mu_pop_clip_rect(ctx);
    /* the help line(s) */
    {
        mu_Rect hr = mu_rect(r.x, r.y + code_r.h, r.w, r.h - code_r.h);
        mu_draw_rect(ctx, hr, mu_color(34, 32, 46, 255));
        st_ui_register(a->ui, "Code help", hr);
        const char *text = cs->help[0] ? cs->help : "Type kb. or game. for a list of what you can use (Tab or Return picks one).";
        mu_Color col = !cs->help[0] ? mu_color(120, 116, 140, 255) : !strncmp(text, "Line ", 5) || !strncmp(text, "When it ran", 11)
                       ? mu_color(255, 140, 120, 255) : strstr(text, "is not part of Kirabako") ? mu_color(250, 210, 90, 255) : mu_color(200, 196, 220, 255);
        /* two lines at most, cut at a space */
        st_font *uf = a->ui->font;
        int maxw = hr.w - st_ui_px(a->ui, 12), y = hr.y + st_ui_px(a->ui, 3);
        const char *p = text;
        mu_push_clip_rect(ctx, hr);
        for (int ln = 0; ln < 2 && *p; ln++) {
            int cut = (int)strlen(p);
            while (cut > 0 && st_font_width(uf, p, cut) > maxw) {
                int b = cut - 1;
                while (b > 0 && p[b] != ' ') b--;
                cut = b > 0 ? b : cut - 1;
            }
            mu_draw_text(ctx, uf, p, cut, mu_vec2(hr.x + st_ui_px(a->ui, 6), y), col);
            p += cut;
            while (*p == ' ') p++;
            y += lh;
        }
        mu_pop_clip_rect(ctx);
    }
    /* the list, under the word being typed (above it near the bottom) */
    if (focused && cs->ac_open && cs->ac_n > 0) {
        int col = pos_to_col(t, ls[cline], cs->cursor) - (int)strlen(cs->ac_prefix);
        if (col < 0) col = 0;
        int x = r.x + gutter + col * cw, w = st_ui_px(a->ui, 260);
        for (int i = 0; i < cs->ac_n; i++) {
            const st_api_entry *e = st_api_get(cs->ac_item[i]);
            int ew = st_font_width(f, e->name, -1) + st_ui_px(a->ui, 16);
            if (ew > w) w = ew;
        }
        int dw = st_ui_px(a->ui, 420), dh = 3 * lh;
        int bh = cs->ac_n * lh + dh + st_ui_px(a->ui, 6);
        int y = r.y + (cline - cs->scroll + 1) * lh;
        if (y + bh > r.y + r.h) y = r.y + (cline - cs->scroll) * lh - bh;
        if (x + (w > dw ? w : dw) > r.x + r.w) x = r.x + r.w - (w > dw ? w : dw);
        int bw = w > dw ? w : dw;
        mu_Rect box = mu_rect(x, y, bw, bh);
        mu_draw_rect(ctx, box, mu_color(44, 40, 64, 255));
        mu_draw_box(ctx, box, mu_color(150, 120, 230, 255));
        st_ui_register(a->ui, "Code completions", box);
        for (int i = 0; i < cs->ac_n; i++) {
            const st_api_entry *e = st_api_get(cs->ac_item[i]);
            mu_Rect row = mu_rect(x + 1, y + 1 + i * lh, bw - 2, lh);
            if (i == cs->ac_sel) mu_draw_rect(ctx, row, mu_color(90, 70, 160, 255));
            mu_draw_text(ctx, f, e->name, -1, mu_vec2(row.x + st_ui_px(a->ui, 6), row.y + 1), mu_color(230, 228, 240, 255));
            char key[80];
            snprintf(key, sizeof key, "Complete %s", e->name);
            st_ui_register(a->ui, key, row);
        }
        /* the chosen one: how it is written, what it does */
        const st_api_entry *e = st_api_get(cs->ac_item[cs->ac_sel]);
        int dy = y + cs->ac_n * lh + st_ui_px(a->ui, 4);
        mu_draw_rect(ctx, mu_rect(x + 1, dy - 2, bw - 2, 1), mu_color(90, 80, 130, 255));
        mu_push_clip_rect(ctx, box);
        mu_draw_text(ctx, f, e->sig, -1, mu_vec2(x + st_ui_px(a->ui, 6), dy), mu_color(120, 210, 255, 255));
        st_font *uf = a->ui->font;
        const char *p = e->doc;
        int maxw = bw - st_ui_px(a->ui, 12), yy = dy + lh;
        for (int ln = 0; ln < 2 && *p; ln++) {
            int cut = (int)strlen(p);
            while (cut > 0 && st_font_width(uf, p, cut) > maxw) {
                int b = cut - 1;
                while (b > 0 && p[b] != ' ') b--;
                cut = b > 0 ? b : cut - 1;
            }
            mu_draw_text(ctx, uf, p, cut, mu_vec2(x + st_ui_px(a->ui, 6), yy), mu_color(200, 196, 220, 255));
            p += cut;
            while (*p == ' ') p++;
            yy += lh;
        }
        mu_pop_clip_rect(ctx);
    }
}

void st_code_goto(st_app *a, int script, int line) {
    if (script < 0 || script >= a->proj.nscript) return;
    const char *t = a->proj.script[script].code;
    int at = 0;
    for (int l = 1; l < line && t[at];) if (t[at++] == '\n') l++;
    memset(&a->code, 0, sizeof a->code);
    a->code.script = script;
    a->code.cursor = a->code.anchor = at;
    a->code.scroll = line > 6 ? line - 6 : 0;
}
