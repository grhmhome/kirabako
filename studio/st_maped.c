/* Kirabako Studio: the tile set editor and the map editor. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"
#include "kirabako/kb_image.h"

#define LAYER_AREAS (ST_LAYERS + 1)   /* a->layer: the tile layers, then the objects (ST_LAYERS), then the areas */

static const char *const MTOOL_NAMES[ST_MTOOL_COUNT] = { "Paint", "Erase##map", "Fill##map", "Box", "Pick##map" };
/* sets solid / flags of a tile, or of all its tiles when it belongs to an auto-tile set */
static void set_tile_props(st_tileset *t, int tile, int solid, uint32_t flags) {
    int as = st_tileset_auto_of(t, tile), from = as >= 0 ? t->autos[as] : tile, n = as >= 0 ? t->auto_n[as] : 1;
    for (int k = from; k < from + n; k++) {
        if (solid >= 0) t->solid[k] = (uint8_t)solid;
        t->flags[k] = flags;
    }
}

static int col_w(st_app *a) { return st_ui_px(a->ui, 300); }

/* the tiles of a tile set as a grid of clickable thumbnails; returns the clicked tile or -1 */
static int tile_grid(st_app *a, st_tileset *t, int selected, const char *prefix, int width) {
    mu_Context *ctx = &a->ui->mu;
    int th = st_ui_px(a->ui, 34), per = width / (th + ctx->style->spacing);
    if (per < 1) per = 1;
    if (per > 16) per = 16;
    int widths[16];
    for (int i = 0; i < per; i++) widths[i] = th;
    const uint32_t *pal = st_pal_colours(a, t->pal);
    int clicked = -1;
    for (int start = 0; start < t->ntiles; start += per) {
        int n = t->ntiles - start < per ? t->ntiles - start : per;
        mu_layout_row(ctx, n, widths, th);
        for (int i = start; i < start + n; i++) {
            mu_Rect r = mu_layout_next(ctx);
            char key[48];
            snprintf(key, sizeof key, "%s %d", prefix, i);
            mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
            mu_update_control(ctx, id, r, 0);
            if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id) clicked = i;
            bool in_auto = st_tileset_auto_of(t, i) >= 0;
            mu_draw_rect(ctx, r, i == selected ? mu_color(107, 79, 168, 255) : in_auto ? mu_color(52, 70, 62, 255) : ctx->style->colors[MU_COLOR_BASE]);
            int b = st_ui_px(a->ui, 2);
            st_image(a->ui, mu_rect(r.x + b, r.y + b, r.w - 2 * b, r.h - 2 * b), st_tile(t, i), t->size, t->size, pal, true);
            st_ui_register(a->ui, key, r);
        }
    }
    return clicked;
}

/* ------------------------------------------------------------------ tile set editor */
/* the picked tile's animation: its frames (each one a tile, or a whole auto-tile set) and speed */
static void tile_animation(st_app *a, st_tileset *t, int half) {
    mu_Context *ctx = &a->ui->mu;
    int frame, i = st_tileset_anim_with(t, a->sel_tile, &frame);
    char s[90];
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (i < 0) {
        if (st_button(a->ui, "Animate this tile")) {
            st_app_change(a);
            int first = st_tileset_add_frame(t, a->sel_tile), as = st_tileset_auto_of(t, a->sel_tile);
            if (first < 0) st_app_message(a, true, "No room for another %s", as >= 0 ? "set of tiles" : "tile, or too many animations");
            else {
                a->sel_tile = first + (as >= 0 ? a->sel_tile - t->autos[as] : 0);
                st_app_message(a, false, "Frame 2 added, a copy: change it, and the tile moves on every map that has it");
            }
        }
        return;
    }
    st_tanim *an = &t->anim[i];
    int in = a->sel_tile - an->frame[frame];   /* which tile of the set */
    snprintf(s, sizeof s, "Animated: frame %d of %d%s", frame + 1, an->nframes, an->width > 1 ? " (the whole set)" : "");
    mu_label(ctx, s);
    int bw = st_ui_px(a->ui, 30), w[ST_TANIM_FRAMES];
    for (int k = 0; k < an->nframes; k++) w[k] = bw;
    mu_layout_row(ctx, an->nframes, w, 0);
    for (int k = 0; k < an->nframes; k++) {
        snprintf(s, sizeof s, "%d##tframe", k + 1);
        if (st_button_on(a->ui, s, k == frame)) a->sel_tile = an->frame[k] + in;
    }
    mu_layout_row(ctx, 3, (int[]){ st_ui_px(a->ui, 60), st_ui_px(a->ui, 56), -1 }, 0);
    mu_label(ctx, "Speed");
    st_number_field(a, "Tile speed", &an->fps, 1, 30);
    mu_label(ctx, "frames a second");
    mu_layout_row(ctx, 2, (int[]){ half, half }, 0);
    if (st_button(a->ui, "+ Frame##tile")) {
        st_app_change(a);
        int first = st_tileset_add_frame(t, an->frame[0]);
        if (first < 0) st_app_message(a, true, "No room: up to %d frames, and the tile set must have space", ST_TANIM_FRAMES);
        else a->sel_tile = first + in;
    }
    if (st_button(a->ui, "Delete frame##tile")) {
        st_app_change(a);
        int gone = frame > 0 ? frame : an->nframes - 1;
        a->sel_tile = an->frame[0] + in;   /* (the first frame is the tile on the maps) */
        st_tileset_delete_frame(&a->proj, a->sel_ts, i, gone);
        if (a->sel_tile >= t->ntiles) a->sel_tile = t->ntiles - 1;
    }
}

void st_tileset_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_tileset *t = &a->proj.ts[a->sel_ts];
    char title[140];
    snprintf(title, sizeof title, "%s  (%d×%d pixel tiles, %d of %d)", t->name, t->size, t->size, t->ntiles, st_tileset_capacity(t->size));
    st_heading(a->ui, title);
    const uint32_t *pal = st_pal_colours(a, t->pal);
    st_pixel_tools(a, pal, 0, NULL);
    st_palette_menu(a, &t->pal, "tspal", st_ui_px(a->ui, 260));
    t = &a->proj.ts[a->sel_ts];
    pal = st_pal_colours(a, t->pal);

    mu_Container *cnt = mu_get_current_container(ctx);
    int right = col_w(a);
    int row = st_font_height(a->ui->font) + 2 * ctx->style->padding + ctx->style->spacing;
    int canvas_h = st_space_left(a, 0);
    (void)cnt; (void)row;
    if (canvas_h < st_ui_px(a->ui, 300)) canvas_h = st_ui_px(a->ui, 300);
    mu_layout_row(ctx, 2, (int[]){ -right - ctx->style->spacing, -1 }, canvas_h);
    mu_layout_begin_column(ctx);
    {
        int cw = mu_get_current_container(ctx)->body.w - right - 3 * ctx->style->padding;
        int rep = st_ui_px(a->ui, 96);
        int side = canvas_h - rep - 3 * ctx->style->spacing;
        if (side > cw) side = cw;
        mu_layout_row(ctx, 1, (int[]){ side }, side);
        st_sprite geom;
        memset(&geom, 0, sizeof geom);
        geom.w = geom.h = t->size;
        st_pixel_canvas(a, &geom, st_tile(t, a->sel_tile), NULL, pal, mu_layout_next(ctx), "Tile canvas");
        t = &a->proj.ts[a->sel_ts];
        /* the tile repeated 3×3, to see whether its edges meet */
        mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 120), rep }, rep);
        mu_label(ctx, "Repeated");
        mu_Rect r = mu_layout_next(ctx);
        int cell = rep / 3, fr, an = st_tileset_anim_with(t, a->sel_tile, &fr);   /* (an animated one moves, whichever frame is picked) */
        int shown = an < 0 ? a->sel_tile : st_tileset_shown(t, a->sel_tile - t->anim[an].frame[fr] + t->anim[an].frame[0], a->now);
        for (int k = 0; k < 9; k++)
            st_image(a->ui, mu_rect(r.x + (k % 3) * cell, r.y + (k / 3) * cell, cell, cell), st_tile(t, shown), t->size, t->size, pal, false);
    }
    mu_layout_end_column(ctx);
    mu_layout_begin_column(ctx);
    {
        st_text_field(a, "Tile set name", t->name, sizeof t->name);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, "Tiles (green: part of an auto-tile set)");
        int clicked = tile_grid(a, t, a->sel_tile, "Tile", right - 2 * ctx->style->padding);
        if (clicked >= 0) a->sel_tile = clicked;
        /* collision: on or off */
        int tile = a->sel_tile;
        char cl[60];
        snprintf(cl, sizeof cl, "Tile %d collision: %s##solid", tile, t->solid[tile] ? "on" : "off");
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button_on(a->ui, cl, t->solid[tile] != 0)) {
            st_app_change(a);
            set_tile_props(t, tile, !t->solid[tile], t->flags[tile]);
        }
        /* flags: optional, any number, built-in or the project's own */
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, t->flags[tile] ? "Flags" : "Flags: none");
        int fw = right - 3 * ctx->style->padding - st_ui_px(a->ui, 34);
        for (int bit = 0; bit < 32; bit++) {
            if (!((t->flags[tile] >> bit) & 1u)) continue;
            const char *nm = st_flag_name(&a->proj, bit);
            if (!nm) continue;
            mu_layout_row(ctx, 2, (int[]){ fw, st_ui_px(a->ui, 30) }, 0);
            char shown[80];
            snprintf(shown, sizeof shown, "%s%s", nm, bit >= ST_BUILTIN_FLAGS ? "  (Lua)" : "");
            mu_label(ctx, shown);
            char rm[80];
            snprintf(rm, sizeof rm, "×##rmflag %s", nm);
            if (st_button(a->ui, rm)) {
                st_app_change(a);
                set_tile_props(t, tile, -1, t->flags[tile] & ~(1u << bit));
            }
        }
        mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 120) }, 0);
        if (st_button(a->ui, "+ Flag")) mu_open_popup(ctx, "Add flag");
        if (mu_begin_popup(ctx, "Add flag")) {
            int pw = st_ui_px(a->ui, 220);
            for (int bit = 0; bit < ST_BUILTIN_FLAGS + a->proj.nflag; bit++) {
                if ((t->flags[tile] >> bit) & 1u) continue;
                char item[80];
                snprintf(item, sizeof item, "%s%s##addflag", st_flag_name(&a->proj, bit), bit >= ST_BUILTIN_FLAGS ? "  (Lua)" : "");
                mu_layout_row(ctx, 1, (int[]){ pw }, 0);
                if (st_button(a->ui, item)) {
                    st_app_change(a);
                    set_tile_props(t, tile, -1, t->flags[tile] | (1u << bit));
                    mu_get_current_container(ctx)->open = 0;
                }
            }
            mu_layout_row(ctx, 1, (int[]){ pw }, 0);
            if (st_button(a->ui, "New custom flag (Lua)…")) {
                int bit = st_app_new_flag(a);
                t = &a->proj.ts[a->sel_ts];
                if (bit >= 0) {
                    set_tile_props(t, tile, -1, t->flags[tile] | (1u << bit));
                    st_app_message(a, false, "Added \"%s\": name it on Game tab, Tile flags, and write what it does on the Scripts tab",
                                   st_flag_name(&a->proj, bit));
                }
                mu_get_current_container(ctx)->open = 0;
            }
            mu_end_popup(ctx);
        }
        int half = (right - 3 * ctx->style->padding) / 2;
        mu_layout_row(ctx, 2, (int[]){ half, half }, 0);
        if (st_button(a->ui, "+ Tile")) {
            st_app_change(a);
            int k = st_tileset_add_tile(t, -1);
            if (k >= 0) a->sel_tile = k;
            else st_app_message(a, true, "This tile set holds up to %d tiles of this size", st_tileset_capacity(t->size));
        }
        if (st_button(a->ui, "Duplicate tile")) {
            st_app_change(a);
            int k = st_tileset_add_tile(t, a->sel_tile);
            if (k >= 0) a->sel_tile = k;
            else st_app_message(a, true, "This tile set holds up to %d tiles of this size", st_tileset_capacity(t->size));
        }
        if (st_button(a->ui, "Delete tile")) {
            if (t->ntiles <= 1) st_app_message(a, true, "A tile set needs at least one tile");
            else {
                st_app_change(a);
                st_project_delete_tile(&a->proj, a->sel_ts, a->sel_tile);
                if (a->sel_tile >= t->ntiles) a->sel_tile = t->ntiles - 1;
            }
        }
        if (st_button(a->ui, "Make auto-tiles")) {
            st_app_change(a);
            int first = st_tileset_make_auto(t, a->sel_tile);
            if (first >= 0) {
                a->sel_tile = st_tileset_auto_middle(t, t->nautos - 1);   /* the middle piece: neighbours on all four sides */
                st_app_message(a, false, "16 auto-tiles added: paint with any of them and the edges draw themselves");
            } else {
                st_app_message(a, true, "No room: an auto-tile set needs 16 free tiles (and at most %d sets)", ST_MAX_AUTOS);
            }
        }
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button(a->ui, "Make 47 auto-tiles (with corners)")) {
            st_app_change(a);
            if (st_tileset_make_auto47(t, a->sel_tile) >= 0) {
                a->sel_tile = st_tileset_auto_middle(t, t->nautos - 1);
                st_app_message(a, false, "47 auto-tiles added: like the 16, and the insides of bends have corners too");
            } else {
                st_app_message(a, true, "No room: this kind of set needs 47 free tiles (and at most %d sets)", ST_MAX_AUTOS);
            }
        }
        tile_animation(a, t, half);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button(a->ui, "Add from sprite")) {
            if (a->proj.nspr == 0) st_app_message(a, true, "The project has no sprites yet");
            else mu_open_popup(ctx, "From sprite");
        }
        if (mu_begin_popup(ctx, "From sprite")) {
            for (int i = 0; i < a->proj.nspr; i++) {
                st_sprite *sp = &a->proj.spr[i];
                char item[100];
                snprintf(item, sizeof item, "%s (%d×%d)##fromspr%d", sp->name, sp->w, sp->h, i);
                mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 220) }, 0);
                if (st_button(a->ui, item)) {
                    int cols = (sp->w + t->size - 1) / t->size, rws = (sp->h + t->size - 1) / t->size;
                    st_app_change(a);
                    int first = st_tileset_add_sprite(t, sp, 0);
                    if (first >= 0) {
                        a->sel_tile = first;
                        st_app_message(a, false, "%s added as %d tile%s", sp->name, cols * rws, cols * rws == 1 ? "" : "s");
                    } else {
                        st_app_message(a, true, "No room for %d more tiles", cols * rws);
                    }
                    mu_get_current_container(ctx)->open = 0;
                }
            }
            mu_end_popup(ctx);
        }
        st_path_field(a, "Image file", a->import_path, sizeof a->import_path);
        mu_layout_row(ctx, 2, (int[]){ half, half }, 0);
        if (st_button(a->ui, "Import tiles")) {
            FILE *fp = a->import_path[0] ? fopen(a->import_path, "rb") : NULL;
            unsigned char *buf = NULL;
            long n = 0;
            if (fp && fseek(fp, 0, SEEK_END) == 0 && (n = ftell(fp)) > 0 && n < (16L << 20) && fseek(fp, 0, SEEK_SET) == 0) {
                buf = malloc((size_t)n);
                if (buf && fread(buf, 1, (size_t)n, fp) != (size_t)n) { free(buf); buf = NULL; }
            }
            if (fp) fclose(fp);
            uint32_t *argb = NULL;
            int w = 0, h = 0;
            char err[96] = "cannot read the file";
            if (buf && kb_png_decode(buf, (size_t)n, &argb, NULL, &w, &h, err, sizeof err)) {
                st_app_change(a);
                int added = st_tileset_import(t, argb, w, h, pal);
                st_app_message(a, added > 0 ? false : true, added > 0 ? "Imported %d tiles" : "No tiles found in the image (%d)", added);
            } else {
                st_app_message(a, true, "Could not import %s: %s", a->import_path[0] ? a->import_path : "(no file)", err);
            }
            free(argb);
            free(buf);
        }
        if (st_button(a->ui, "Delete tile set")) {
            st_app_change(a);
            st_project_delete_tileset(&a->proj, a->sel_ts);
            a->sel_ts = 0;
            a->sel_tile = 0;
        }
    }
    mu_layout_end_column(ctx);
}

/* ------------------------------------------------------------------ map editor */
static uint8_t *mapbuf(st_app *a, size_t n) {
    if (n > a->mapbuf_cap) {
        uint8_t *b = realloc(a->mapbuf, n);
        if (!b) return NULL;
        a->mapbuf = b;
        a->mapbuf_cap = n;
    }
    return a->mapbuf;
}

static void clamp_view(st_app *a, const st_map *m, int ts, int vw, int vh) {
    int maxx = m->w * ts - vw / 2, maxy = m->h * ts - vh / 2;
    if (a->view_x > maxx) a->view_x = maxx;
    if (a->view_y > maxy) a->view_y = maxy;
    if (a->view_x < -vw / 2) a->view_x = -vw / 2;
    if (a->view_y < -vh / 2) a->view_y = -vh / 2;
}

static void map_view(st_app *a, st_map *m, st_tileset *t, mu_Rect area) {
    mu_Context *ctx = &a->ui->mu;
    int z = a->map_zoom, ts = t->size;
    int vw = area.w / z, vh = area.h / z;
    clamp_view(a, m, ts, vw, vh);
    a->map_vw = vw;
    a->map_vh = vh;
    mu_Id id = mu_get_id(ctx, "Map view", 8);
    mu_update_control(ctx, id, area, MU_OPT_HOLDFOCUS);
    st_ui_register(a->ui, "Map view", area);
    bool over = mu_mouse_over(ctx, area);
    /* wheel scrolls the map, not the window; right-drag pans */
    if (over && (ctx->scroll_delta.x || ctx->scroll_delta.y)) {
        a->view_x += ctx->scroll_delta.x / z;
        a->view_y += ctx->scroll_delta.y / z;
        ctx->scroll_delta = mu_vec2(0, 0);
        ctx->scroll_target = NULL;
    }
    if (ctx->focus == id && (ctx->mouse_down & (MU_MOUSE_RIGHT | MU_MOUSE_MIDDLE))) {
        a->view_x -= ctx->mouse_delta.x / z;
        a->view_y -= ctx->mouse_delta.y / z;
    }
    clamp_view(a, m, ts, vw, vh);
    int cx = (a->view_x + (ctx->mouse_pos.x - area.x) / z), cy = (a->view_y + (ctx->mouse_pos.y - area.y) / z);
    cx = cx < 0 ? -1 : cx / ts;
    cy = cy < 0 ? -1 : cy / ts;
    /* tools */
    uint16_t cell = a->map_tool == ST_MTOOL_ERASE ? 0 : (uint16_t)a->brush;
    bool objects = a->layer == ST_LAYERS, areas = a->layer == LAYER_AREAS;
    if (areas && ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT && !a->map_stroking) {
        int hit = st_map_area_at(m, cx, cy);
        if (a->map_tool == ST_MTOOL_ERASE) {
            if (hit >= 0) { st_app_change(a); st_project_delete_area(&a->proj, a->sel_map, hit); m = &a->proj.map[a->sel_map]; a->sel_area = -1; }
            mu_set_focus(ctx, 0);
        } else if (cx >= 0 && cy >= 0 && cx < m->w && cy < m->h) {   /* a click picks one, a drag makes one */
            a->map_stroking = true;
            a->mx0 = a->mlx = cx;
            a->my0 = a->mly = cy;
        }
    }
    if (areas && a->map_stroking && !(ctx->mouse_down & MU_MOUSE_LEFT)) {
        int x0 = a->mx0 < cx ? a->mx0 : cx, x1 = a->mx0 < cx ? cx : a->mx0, y0 = a->my0 < cy ? a->my0 : cy, y1 = a->my0 < cy ? cy : a->my0;
        int hit = x0 == x1 && y0 == y1 ? st_map_area_at(m, x0, y0) : -1;
        if (hit >= 0) a->sel_area = hit;
        else {
            st_app_change(a);
            m = &a->proj.map[a->sel_map];
            int k = st_map_add_area(m, x0, y0, x1 - x0 + 1, y1 - y0 + 1);
            if (k >= 0) a->sel_area = k;
            else st_app_message(a, true, "A map has up to %d areas", ST_MAX_AREAS);
        }
        a->map_stroking = false;
        mu_set_focus(ctx, 0);
    }
    if (objects && ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT) {
        int px = a->view_x + (ctx->mouse_pos.x - area.x) / z, py = a->view_y + (ctx->mouse_pos.y - area.y) / z;
        int hit = st_map_instance_at(&a->proj, m, px, py);
        if (a->map_tool == ST_MTOOL_ERASE) {
            if (hit >= 0) { st_app_change(a); m = &a->proj.map[a->sel_map]; st_map_delete_instance(m, hit); }
        } else if (a->map_tool == ST_MTOOL_PICK) {
            if (hit >= 0) { a->obj_brush = m->inst[hit].type; a->map_tool = ST_MTOOL_PAINT; }
        } else if (a->proj.nobj == 0) {
            st_app_message(a, true, "Make an object first: Objects tab, + Object");
        } else if (cx >= 0 && cy >= 0 && cx < m->w && cy < m->h) {
            /* snapped to the cell: centred, standing on its bottom edge */
            st_app_change(a);
            m = &a->proj.map[a->sel_map];
            if (st_map_add_instance(m, a->obj_brush, cx * ts + ts / 2, (cy + 1) * ts - 1) < 0)
                st_app_message(a, true, "A map holds up to %d objects", ST_MAX_INSTANCES);
        }
        mu_set_focus(ctx, 0);
    }
    if (!objects && !areas && ctx->focus == id && ctx->mouse_pressed == MU_MOUSE_LEFT && !a->map_stroking) {
        if (a->map_tool == ST_MTOOL_PICK) {
            uint16_t got = st_map_get(m, a->layer, cx, cy);
            if (got) {
                a->brush = got;
                int as = st_tileset_auto_of(t, got - 1);
                if (as >= 0) a->brush = st_tileset_auto_middle(t, as) + 1;   /* picking an auto tile picks the whole set */
                a->map_tool = ST_MTOOL_PAINT;
            }
        } else if (cx >= 0 && cy >= 0 && cx < m->w && cy < m->h) {
            st_app_change(a);
            m = &a->proj.map[a->sel_map];
            if (a->map_tool == ST_MTOOL_FILL) {
                st_map_fill(m, t, a->layer, cx, cy, (uint16_t)a->brush);
            } else {
                a->map_stroking = true;
                a->mx0 = a->mlx = cx;
                a->my0 = a->mly = cy;
                if (a->map_tool != ST_MTOOL_RECT) st_map_paint(m, t, a->layer, cx, cy, cell);
            }
        }
    }
    if (a->map_stroking && !areas) {
        if (a->map_tool == ST_MTOOL_PAINT || a->map_tool == ST_MTOOL_ERASE) {
            /* every cell between the last position and this one, so fast strokes leave no gaps */
            int x0 = a->mlx, y0 = a->mly, dx = abs(cx - x0), sx = x0 < cx ? 1 : -1, dy = -abs(cy - y0), sy = y0 < cy ? 1 : -1, err = dx + dy;
            for (int guard = 0; guard < 2 * ST_MAP_MAX + 4; guard++) {
                st_map_paint(m, t, a->layer, x0, y0, cell);
                if (x0 == cx && y0 == cy) break;
                int e2 = 2 * err;
                if (e2 >= dy) { err += dy; x0 += sx; }
                if (e2 <= dx) { err += dx; y0 += sy; }
            }
        }
        a->mlx = cx;
        a->mly = cy;
        a->last_change = a->now;
        if (!(ctx->mouse_down & MU_MOUSE_LEFT)) {
            if (a->map_tool == ST_MTOOL_RECT) {
                int x0 = a->mx0 < cx ? a->mx0 : cx, x1 = a->mx0 < cx ? cx : a->mx0;
                int y0 = a->my0 < cy ? a->my0 : cy, y1 = a->my0 < cy ? cy : a->my0;
                for (int y = y0; y <= y1; y++)
                    for (int x = x0; x <= x1; x++) st_map_paint(m, t, a->layer, x, y, (uint16_t)a->brush);
            }
            a->map_stroking = false;
            mu_set_focus(ctx, 0);
        }
    }
    /* the visible part, composed back to front */
    uint8_t *buf = mapbuf(a, (size_t)vw * (size_t)vh);
    double secs = a->map_still ? 0 : a->now - a->view_t0;
    if (buf) {
        /* the console's screen in the middle of the view: what it would show there is exact; round it the pictures go on */
        int mw = m->w * ts, mh = m->h * ts;
        int camx = mw <= 240 ? (mw - 240) / 2 : a->view_x + vw / 2 - 120, camy = mh <= 240 ? (mh - 240) / 2 : a->view_y + vh / 2 - 120;
        if (mw > 240) camx = camx < 0 ? 0 : camx > mw - 240 ? mw - 240 : camx;
        if (mh > 240) camy = camy < 0 ? 0 : camy > mh - 240 ? mh - 240 : camy;
        memset(buf, m->bg, (size_t)vw * (size_t)vh);
        st_backs_draw(&a->proj, m, false, camx, camy, secs, buf, vw, vh, a->view_x - camx, a->view_y - camy);
        uint16_t show[ST_MAX_TILES];
        for (int k = 0; k < t->ntiles; k++) show[k] = (uint16_t)st_tileset_shown(t, k, secs);
        for (int y = 0; y < vh; y++) {
            int my = a->view_y + y;
            for (int x = 0; x < vw; x++) {
                int mx = a->view_x + x;
                uint8_t v = ST_CLEAR;
                if (mx >= 0 && my >= 0 && mx < m->w * ts && my < m->h * ts) {
                    v = buf[(size_t)y * (size_t)vw + (size_t)x];
                    size_t ci = (size_t)(my / ts) * (size_t)m->w + (size_t)(mx / ts);
                    for (int l = 0; l < ST_LAYERS; l++) {
                        uint16_t c = m->cells[l][ci];
                        if (!c || c > t->ntiles) continue;
                        uint8_t p = t->px[((size_t)show[c - 1] * (size_t)ts + (size_t)(my % ts)) * (size_t)ts + (size_t)(mx % ts)];
                        if (p < 5) v = p;
                    }
                }
                buf[(size_t)y * (size_t)vw + (size_t)x] = v;
            }
        }
        st_backs_draw(&a->proj, m, true, camx, camy, secs, buf, vw, vh, a->view_x - camx, a->view_y - camy);
        for (int y = 0; m->nback && y < vh; y++)   /* nothing outside the map */
            for (int x = 0; x < vw; x++)
                if (a->view_x + x < 0 || a->view_y + y < 0 || a->view_x + x >= mw || a->view_y + y >= mh) buf[(size_t)y * (size_t)vw + (size_t)x] = ST_CLEAR;
        st_image(a->ui, mu_rect(area.x, area.y, vw * z, vh * z), buf, vw, vh, st_pal_colours(a, m->pal), false);
    }
    int tz = ts * z;
    int ox = area.x - a->view_x * z, oy = area.y - a->view_y * z;   /* screen position of the map's corner */
    int c0x = a->view_x / ts - 1, c0y = a->view_y / ts - 1, c1x = (a->view_x + vw) / ts + 1, c1y = (a->view_y + vh) / ts + 1;
    if (c0x < 0) c0x = 0;
    if (c0y < 0) c0y = 0;
    if (c1x > m->w) c1x = m->w;
    if (c1y > m->h) c1y = m->h;
    mu_push_clip_rect(ctx, area);
    for (int i = 0; i < m->ninst; i++) {   /* placed objects: their sprite's first frame */
        const st_instance *in = &m->inst[i];
        const st_objtype *o = in->type < a->proj.nobj ? &a->proj.obj[in->type] : NULL;
        st_sprite *sp = o && o->sprite >= 0 && o->sprite < a->proj.nspr ? &a->proj.spr[o->sprite] : NULL;
        if (sp) {
            st_image(a->ui, mu_rect(ox + (in->x - sp->ox) * z, oy + (in->y - sp->oy) * z, sp->w * z, sp->h * z), st_sprite_frame(sp, 0),
                     sp->w, sp->h, st_pal_colours(a, m->pal), false);
        } else {
            mu_draw_rect(ctx, mu_rect(ox + (in->x - 4) * z, oy + (in->y - 7) * z, 8 * z, 8 * z), mu_color(255, 120, 200, 200));
        }
        if (objects) {
            int w = sp ? sp->w : 8, h = sp ? sp->h : 8, sx = sp ? sp->ox : 4, sy = sp ? sp->oy : 7;
            mu_draw_box(ctx, mu_rect(ox + (in->x - sx) * z, oy + (in->y - sy) * z, w * z, h * z), mu_color(120, 220, 255, 200));
        }
    }
    if (a->show_coll)
        for (int y = c0y; y < c1y; y++)
            for (int x = c0x, run = 0; x < c1x; x++) {   /* solid cells next to each other are one rectangle */
                uint16_t c = m->cells[1][(size_t)y * (size_t)m->w + (size_t)x];
                bool tile = c && c <= t->ntiles, solid = tile && t->solid[c - 1];
                if (solid) run++;
                if (run && (!solid || x == c1x - 1)) {
                    int end = solid ? x + 1 : x;
                    mu_draw_rect(ctx, mu_rect(ox + (end - run) * tz, oy + y * tz, run * tz, tz), mu_color(255, 70, 70, 110));
                    run = 0;
                }
                if (tile && t->flags[c - 1] && tz >= 6) mu_draw_rect(ctx, mu_rect(ox + x * tz + 1, oy + y * tz + 1, tz / 3, tz / 3), mu_color(255, 210, 60, 230));
            }
    if (a->grid && tz >= 8) {
        mu_Color gc = mu_color(0, 0, 0, 45);
        for (int x = c0x; x <= c1x; x++) mu_draw_rect(ctx, mu_rect(ox + x * tz, oy + c0y * tz, 1, (c1y - c0y) * tz), gc);
        for (int y = c0y; y <= c1y; y++) mu_draw_rect(ctx, mu_rect(ox + c0x * tz, oy + y * tz, (c1x - c0x) * tz, 1), gc);
    }
    if (a->show_screens) {   /* the console's 240×240 screen, repeated over the map */
        mu_Color sc = mu_color(120, 220, 255, 150);
        for (int x = 0; x <= m->w * ts; x += 240) mu_draw_rect(ctx, mu_rect(ox + x * z, oy, 1, m->h * tz), sc);
        for (int y = 0; y <= m->h * ts; y += 240) mu_draw_rect(ctx, mu_rect(ox, oy + y * z, m->w * tz, 1), sc);
    }
    mu_draw_box(ctx, mu_rect(ox - 1, oy - 1, m->w * tz + 2, m->h * tz + 2), mu_color(255, 255, 255, 90));
    for (int i = 0; areas && i < m->narea; i++) {
        const st_area *q = &m->area[i];
        mu_Rect r = mu_rect(ox + q->x * tz, oy + q->y * tz, q->w * tz, q->h * tz);
        bool on = i == a->sel_area;
        mu_draw_rect(ctx, r, mu_color(120, 255, 170, on ? 90 : 50));
        mu_draw_box(ctx, r, on ? mu_color(255, 255, 255, 240) : mu_color(120, 255, 170, 220));
        mu_draw_text(ctx, a->ui->font, q->name, -1, mu_vec2(r.x + 4, r.y + 2), mu_color(255, 255, 255, 255));
    }
    if (a->map_stroking && (a->map_tool == ST_MTOOL_RECT || areas)) {
        int x0 = a->mx0 < cx ? a->mx0 : cx, x1 = a->mx0 < cx ? cx : a->mx0, y0 = a->my0 < cy ? a->my0 : cy, y1 = a->my0 < cy ? cy : a->my0;
        mu_draw_box(ctx, mu_rect(ox + x0 * tz, oy + y0 * tz, (x1 - x0 + 1) * tz, (y1 - y0 + 1) * tz), mu_color(255, 255, 255, 220));
    } else if (over && cx >= 0 && cy >= 0 && cx < m->w && cy < m->h && !objects) {
        mu_draw_box(ctx, mu_rect(ox + cx * tz, oy + cy * tz, tz, tz), mu_color(255, 255, 255, 160));
    }
    mu_pop_clip_rect(ctx);
}

/* the whole map, one pixel per cell (each cell's centre pixel); a click moves the view there */
static void mini_map(st_app *a, st_map *m, st_tileset *t, int width, int view_w, int view_h) {
    mu_Context *ctx = &a->ui->mu;
    int scale = width / (m->w > m->h ? m->w : m->h);
    if (scale < 1) scale = 1;
    mu_layout_row(ctx, 1, (int[]){ m->w * scale }, m->h * scale);
    mu_Rect r = mu_layout_next(ctx);
    uint8_t *buf = malloc((size_t)m->w * (size_t)m->h);
    if (!buf) return;
    int ts = t->size;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            uint8_t v = (uint8_t)m->bg;
            for (int l = 0; l < ST_LAYERS; l++) {
                uint16_t c = m->cells[l][(size_t)y * (size_t)m->w + (size_t)x];
                if (c && c <= t->ntiles) {
                    uint8_t p = t->px[((size_t)(c - 1) * (size_t)ts + (size_t)(ts / 2)) * (size_t)ts + (size_t)(ts / 2)];
                    if (p < 5) v = p;
                }
            }
            buf[(size_t)y * (size_t)m->w + (size_t)x] = v;
        }
    st_image(a->ui, r, buf, m->w, m->h, st_pal_colours(a, m->pal), false);
    free(buf);
    /* where the view is */
    int px = a->view_x * scale / ts, py = a->view_y * scale / ts;
    mu_push_clip_rect(ctx, r);
    mu_draw_box(ctx, mu_rect(r.x + px, r.y + py, view_w * scale / ts, view_h * scale / ts), mu_color(255, 255, 255, 200));
    mu_pop_clip_rect(ctx);
    mu_Id id = mu_get_id(ctx, "Mini-map", 8);
    mu_update_control(ctx, id, r, 0);
    st_ui_register(a->ui, "Mini-map", r);
    if (ctx->focus == id && (ctx->mouse_down & MU_MOUSE_LEFT)) {
        a->view_x = (ctx->mouse_pos.x - r.x) * ts / scale - view_w / 2;
        a->view_y = (ctx->mouse_pos.y - r.y) * ts / scale - view_h / 2;
    }
}

void st_transition_fields(st_app *a, const char *label, const char *key, int *trans, int *colour, int *time, int pal, const char *off) {
    mu_Context *ctx = &a->ui->mu;
    char t[120], pop[60];
    snprintf(t, sizeof t, "%s: %s##%s", label, st_trans_names[*trans], key);
    snprintf(pop, sizeof pop, "Transition %s", key);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_menu(a, t, pop)) {
        for (int k = 0; k < ST_TRANS_COUNT; k++) {
            snprintf(t, sizeof t, "%s##trans%d", st_trans_names[k], k);
            if (st_menu_item(a, t, *trans == k, st_ui_px(a->ui, 200)) && *trans != k) {
                st_app_change(a);
                *trans = k;
                if (*time < 1) *time = 4;
            }
        }
        mu_end_popup(ctx);
    }
    if (*trans) {
        int sw = st_ui_px(a->ui, 24);
        mu_layout_row(ctx, 8, (int[]){ sw, sw, sw, sw, sw, sw, st_ui_px(a->ui, 50), -1 }, sw);
        mu_label(ctx, "in");
        const uint32_t *tp = st_pal_colours(a, pal);
        for (int k = 0; k < 5; k++) {
            mu_Rect r = mu_layout_next(ctx);
            snprintf(t, sizeof t, "Transition colour %d", k);
            mu_Id id = mu_get_id(ctx, t, (int)strlen(t));
            mu_update_control(ctx, id, r, 0);
            if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id && *colour != k) { st_app_change(a); *colour = k; }
            st_swatch(a->ui, r, tp[k], *colour == k);
            st_ui_register(a->ui, t, r);
        }
        st_tenths_field(a, "Transition time", time, 1, 30);
        mu_label(ctx, "s each way");
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, *trans ? "Covered, changed, uncovered." : off);
}

/* the map's moving backgrounds: ready-made ones, any sprite; how each one moves, repeats and is ordered */
static void backs_settings(st_app *a, int inner) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_map *m = &p->map[a->sel_map];
    char t[120];
    int sp = ctx->style->spacing, half = (inner - sp) / 2;
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    snprintf(t, sizeof t, m->nback ? "Moving backgrounds, the furthest first:" : "Moving backgrounds: none");
    mu_label(ctx, t);
    for (int i = 0; i < m->nback; i++) {
        const st_back *b = &m->back[i];
        snprintf(t, sizeof t, "%d. %s%s##back%d", i + 1, b->sprite >= 0 && b->sprite < p->nspr ? p->spr[b->sprite].name : "(no picture)",
                 b->front ? "  (in front)" : "", i);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button_on(a->ui, t, a->sel_back == i)) a->sel_back = i;
    }
    mu_layout_row(ctx, 2, (int[]){ half, -1 }, 0);
    if (st_menu(a, "Ready-made##backs", "Ready-made backgrounds")) {
        for (int k = 0; k < ST_BACKP_COUNT; k++) {
            snprintf(t, sizeof t, "%s##backp", st_back_preset_names[k]);
            if (st_menu_item(a, t, false, st_ui_px(a->ui, 200))) {
                int at = m->nback;
                st_app_change(a);
                m = &p->map[a->sel_map];
                if (st_project_back_preset(p, a->sel_map, k)) {
                    a->sel_back = at;
                    st_app_message(a, false, "%s: two pictures, drawn as sprites you can change (Art)", st_back_preset_names[k]);
                } else {
                    st_app_message(a, true, "No room: a map has up to %d moving backgrounds, a project up to %d sprites", ST_MAX_BACKS, ST_MAX_SPRITES);
                }
            }
        }
        mu_end_popup(ctx);
    }
    if (st_menu(a, "+ From a sprite##backs", "Background from a sprite")) {
        for (int k = 0; k < p->nspr; k++) {
            snprintf(t, sizeof t, "%s (%d×%d)##backs%d", p->spr[k].name, p->spr[k].w, p->spr[k].h, k);
            if (st_menu_item(a, t, false, st_ui_px(a->ui, 240))) {
                st_app_change(a);
                m = &p->map[a->sel_map];
                int at = st_map_add_back(m, k);
                if (at >= 0) a->sel_back = at;
                else st_app_message(a, true, "A map has up to %d moving backgrounds", ST_MAX_BACKS);
            }
        }
        if (!p->nspr) { mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 200) }, 0); mu_label(ctx, "The project has no sprites yet"); }
        mu_end_popup(ctx);
    }
    m = &p->map[a->sel_map];
    if (a->sel_back < 0 || a->sel_back >= m->nback) return;
    int i = a->sel_back;
    st_back *b = &m->back[i];
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    snprintf(t, sizeof t, "Picture: %s##backpic", b->sprite >= 0 && b->sprite < p->nspr ? p->spr[b->sprite].name : "(none)");
    if (st_menu(a, t, "Background picture")) {
        for (int k = 0; k < p->nspr; k++) {
            snprintf(t, sizeof t, "%s (%d×%d)##backpic%d", p->spr[k].name, p->spr[k].w, p->spr[k].h, k);
            if (st_menu_item(a, t, b->sprite == k, st_ui_px(a->ui, 240)) && b->sprite != k) { st_app_change(a); b->sprite = k; }
        }
        mu_end_popup(ctx);
    }
    int lw = st_ui_px(a->ui, 74), nw = st_ui_px(a->ui, 56), xw = st_ui_px(a->ui, 14);
    const struct { const char *name, *kx, *ky, *after; int *x, *y, lo, hi; } rows[3] = {
        { "Follows", "Back follow x", "Back follow y", "% of the map", &b->move_x, &b->move_y, 0, 200 },
        { "Starts at", "Back x", "Back y", "across, down", &b->x, &b->y, -480, 480 },
        { "Drifts", "Back drift x", "Back drift y", "dots a second", &b->drift_x, &b->drift_y, -240, 240 },
    };
    for (int k = 0; k < 3; k++) {
        mu_layout_row(ctx, 5, (int[]){ lw, nw, xw, nw, -1 }, 0);
        mu_label(ctx, rows[k].name);
        st_number_field(a, rows[k].kx, rows[k].x, rows[k].lo, rows[k].hi);
        mu_label(ctx, "");
        st_number_field(a, rows[k].ky, rows[k].y, rows[k].lo, rows[k].hi);
        mu_label(ctx, rows[k].after);
    }
    mu_layout_row(ctx, 2, (int[]){ half, -1 }, 0);
    if (st_button_on(a->ui, b->rep_x ? "Repeats across: yes" : "Repeats across: no", b->rep_x)) { st_app_change(a); b->rep_x = !b->rep_x; }
    if (st_button_on(a->ui, b->rep_y ? "Repeats down: yes" : "Repeats down: no", b->rep_y)) { st_app_change(a); b->rep_y = !b->rep_y; }
    if (st_button_on(a->ui, b->front ? "In front: yes" : "In front: no", b->front)) { st_app_change(a); b->front = !b->front; }
    if (st_button(a->ui, "Delete##back")) {
        st_app_change(a);
        st_map_delete_back(m, i);
        if (a->sel_back >= m->nback) a->sel_back = m->nback - 1;
        return;
    }
    if (st_button(a->ui, "Further##back") && i > 0) { st_app_change(a); st_map_move_back(m, i, -1); a->sel_back--; }
    if (st_button(a->ui, "Nearer##back") && i < m->nback - 1) { st_app_change(a); st_map_move_back(m, i, 1); a->sel_back++; }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, "0% stays put, 100% moves with the map.");
}

static void rename_map(st_app *a, const char *name) {
    for (int k = 0; k < a->proj.nmap; k++)
        if (k != a->sel_map && !strcmp(a->proj.map[k].name, name)) { st_app_message(a, true, "Another map is called \"%s\"", name); return; }
    st_app_change_grouped(a);
    st_project_rename_map(&a->proj, a->sel_map, name);
}

/* the map's settings: its name, size, tiles, palette, music, how it starts, its particles, background, events; true
 * when the page changed (to the map's events) */
bool st_map_settings(st_app *a, int inner) {
    mu_Context *ctx = &a->ui->mu;
    st_map *m = &a->proj.map[a->sel_map];
    st_tileset *t = a->proj.nts > 0 ? &a->proj.ts[m->tileset < a->proj.nts ? m->tileset : 0] : NULL;
    char line[160];
    char newname[ST_NAME_MAX];
    mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 100), -1 }, 0);
    mu_label(ctx, "Map name");
    if (st_edit_text(a, "Map name", m->name, newname, sizeof newname) && newname[0] && strcmp(newname, m->name)) {   /* actions that go to it follow */
        rename_map(a, newname);
        m = &a->proj.map[a->sel_map];
    }
    if (!m->w3 && t) {   /* (a 3D map's size is in its World settings; it has no tiles) */
        /* size, typed, applied with Resize (the top-left part is kept) */
        if (a->size_for != a->sel_map + 1) { a->new_w = m->w; a->new_h = m->h; a->size_for = a->sel_map + 1; }
        int nw = st_ui_px(a->ui, 56);
        mu_layout_row(ctx, 4, (int[]){ st_ui_px(a->ui, 50), nw, nw, -1 }, 0);
        mu_label(ctx, "Size");
        st_int_box(a, "Map W", &a->new_w, 1, ST_MAP_MAX);
        st_int_box(a, "Map H", &a->new_h, 1, ST_MAP_MAX);
        if (st_button(a->ui, "Resize##map") && (a->new_w != m->w || a->new_h != m->h)) {
            st_app_change(a);
            m = &a->proj.map[a->sel_map];
            if (!st_map_resize(m, a->new_w, a->new_h)) st_app_message(a, true, "Not enough memory to resize the map");
            else st_app_message(a, false, "%s is now %d×%d tiles", m->name, m->w, m->h);
            a->size_for = 0;
        }
        snprintf(line, sizeof line, "In tiles; one screen is %d×%d tiles. The top-left part is kept.", (240 + t->size - 1) / t->size,
                 (240 + t->size - 1) / t->size);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, line);
        /* tile set, palette, background */
        char tl[90];
        snprintf(tl, sizeof tl, "Tiles: %s##maptiles", t->name);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button(a->ui, tl)) mu_open_popup(ctx, "Map tile set");
        if (mu_begin_popup(ctx, "Map tile set")) {
            for (int i = 0; i < a->proj.nts; i++) {
                char item[90];
                snprintf(item, sizeof item, "%s##usets%d", a->proj.ts[i].name, i);
                mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 200) }, 0);
                if (st_button_on(a->ui, item, m->tileset == i)) {
                    if (m->tileset != i) {
                        st_app_change(a);
                        m = &a->proj.map[a->sel_map];
                        m->tileset = i;
                        /* cells past the end of the new tile set become empty */
                        for (int l = 0; l < ST_LAYERS; l++)
                            for (int c = 0; c < m->w * m->h; c++)
                                if (m->cells[l][c] > a->proj.ts[i].ntiles) m->cells[l][c] = 0;
                        a->brush = 1;
                    }
                    mu_get_current_container(ctx)->open = 0;
                }
            }
            mu_end_popup(ctx);
        }
    }
    st_palette_menu(a, &m->pal, "mappal", inner);
    m = &a->proj.map[a->sel_map];
    mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 60), -1 }, 0);
    mu_label(ctx, "Music");
    st_sound_menu(a, m->music, "##mapmusic", "map music", true, inner);
    m = &a->proj.map[a->sel_map];
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, m->music[0] ? "It loops while this map is played." : "None: what was playing carries on.");
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_button_on(a->ui, m->show_name ? "Name on screen: on" : "Name on screen: off", m->show_name)) {
        st_app_change(a);
        a->proj.map[a->sel_map].show_name = !a->proj.map[a->sel_map].show_name;
    }
    m = &a->proj.map[a->sel_map];
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_label(ctx, m->show_name ? "Its name shows for 2 seconds as it starts." : "Off: the map starts without its name.");
    /* how the screen changes as the game comes here */
    st_transition_fields(a, "Arriving", "maptrans", &m->trans, &m->trans_colour, &m->trans_time, m->pal, "The map appears at once.");
    m = &a->proj.map[a->sel_map];
    /* particles running all the time here: rain, snow, ... */
    {
        char wl[90];
        snprintf(wl, sizeof wl, "Particles: %s##mapweather", m->weather[0] ? m->weather : "(none)");
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button(a->ui, wl)) mu_open_popup(ctx, "Map particles");
        if (mu_begin_popup(ctx, "Map particles")) {
            for (int k = -1; k < a->proj.npfx; k++) {
                const char *nm = k < 0 ? "" : a->proj.pfx[k].name;
                char item[90];
                snprintf(item, sizeof item, "%s##mapw%d", k < 0 ? "(none)" : nm, k);
                mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 200) }, 0);
                if (st_button_on(a->ui, item, !strcmp(m->weather, nm))) {
                    if (strcmp(m->weather, nm)) {
                        st_app_change(a);
                        m = &a->proj.map[a->sel_map];
                        snprintf(m->weather, sizeof m->weather, "%s", nm);
                    }
                    mu_get_current_container(ctx)->open = 0;
                }
            }
            if (!a->proj.npfx) {
                mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 200) }, 0);
                mu_label(ctx, "Design them on Art → Particles");
            }
            mu_end_popup(ctx);
        }
        m = &a->proj.map[a->sel_map];
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        mu_label(ctx, m->weather[0] ? "They run while this map is played." : "Rain, snow or anything from Art → Particles.");
    }
    /* its own script (optional): what runs while this map is played */
    {
        int si = m->script[0] ? st_project_find_script(&a->proj, m->script) : -1;
        char sl[90];
        snprintf(sl, sizeof sl, "Script: %s##mapscript", si >= 0 ? m->script : "(none)");
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_menu(a, sl, "Map script")) {
            for (int k = -1; k < a->proj.nscript; k++) {
                char item[90];
                snprintf(item, sizeof item, "%s##mapscr%d", k < 0 ? "(none)" : a->proj.script[k].name, k);
                if (st_menu_item(a, item, si == k, st_ui_px(a->ui, 200)) && si != k) {
                    st_app_change(a);
                    m = &a->proj.map[a->sel_map];
                    snprintf(m->script, sizeof m->script, "%s", k < 0 ? "" : a->proj.script[k].name);
                }
            }
            mu_end_popup(ctx);
        }
        m = &a->proj.map[a->sel_map];
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (si < 0) {
            if (st_button(a->ui, "New script for this map")) { st_app_map_script(a, a->sel_map); return true; }
        } else if (st_button(a->ui, "Edit this script##map")) {
            a->sel_script = si;
            st_app_show(a, ST_VIEW_SCRIPT);
            return true;
        }
    }
    if (!m->w3) {
        int sw = st_ui_px(a->ui, 30);
        mu_layout_row(ctx, 6, (int[]){ st_ui_px(a->ui, 90), sw, sw, sw, sw, sw }, sw);
        mu_label(ctx, "Background");
        const uint32_t *pal = st_pal_colours(a, m->pal);
        for (int k = 0; k < 5; k++) {
            mu_Rect r = mu_layout_next(ctx);
            char key[24];
            snprintf(key, sizeof key, "Background %d", k);
            mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
            mu_update_control(ctx, id, r, 0);
            if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id && m->bg != k) { st_app_change(a); m = &a->proj.map[a->sel_map]; m->bg = k; }
            st_swatch(a->ui, r, pal[k], m->bg == k);
            st_ui_register(a->ui, key, r);
        }
        backs_settings(a, inner);
        m = &a->proj.map[a->sel_map];
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    char evl[64];
    snprintf(evl, sizeof evl, "Events for this map (%d)", st_project_count_events(&a->proj, ST_OWN_MAP, a->sel_map));
    if (st_button(a->ui, evl)) { st_app_events(a, ST_OWN_MAP, a->sel_map); return true; }
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_button(a->ui, "Delete map")) {
        st_app_change(a);
        st_project_delete_map(&a->proj, a->sel_map);
        a->sel_map = 0;
        a->size_for = 0;
    }
    return false;
}

/* the map's areas: their names, and what happens when the player gets to one. True: went to its events */
static bool areas_panel(st_app *a, int inner) {
    mu_Context *ctx = &a->ui->mu;
    st_map *m = &a->proj.map[a->sel_map];
    char t[120];
    if (a->sel_area >= m->narea) a->sel_area = -1;
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    snprintf(t, sizeof t, "Areas (%d on this map)", m->narea);
    mu_label(ctx, t);
    mu_layout_row(ctx, 1, (int[]){ inner }, st_font_height(a->ui->font) * 5);
    mu_text(ctx, "Drag on the map to mark a place: a doorway, a room, a ledge. Its event runs when the player gets there. Players do not see areas.");
    for (int i = 0; i < m->narea; i++) {
        int n = 0;
        for (int k = 0; k < a->proj.nev; k++) {
            const st_event *e = &a->proj.ev[k];
            n += e->owner_kind == ST_OWN_MAP && e->owner == a->sel_map && e->trigger == ST_TRIG_REACH && e->param == i;
        }
        snprintf(t, sizeof t, "%s  (%d×%d, %d event%s)##area%d", m->area[i].name, m->area[i].w, m->area[i].h, n, n == 1 ? "" : "s", i);
        mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
        if (st_button_on(a->ui, t, a->sel_area == i)) a->sel_area = i;
    }
    if (a->sel_area < 0) return false;
    st_text_field(a, "Area name", m->area[a->sel_area].name, sizeof m->area[0].name);
    int half = (inner - ctx->style->spacing) / 2;
    mu_layout_row(ctx, 2, (int[]){ half, -1 }, 0);
    if (st_button(a->ui, "+ Event here")) {
        st_app_change(a);
        int k = st_project_add_event(&a->proj, ST_OWN_MAP, a->sel_map, ST_TRIG_REACH);
        if (k < 0) st_app_message(a, true, "A project can have up to %d events", ST_MAX_EVENTS);
        else {
            a->proj.ev[k].param = a->sel_area;
            st_app_events(a, ST_OWN_MAP, a->sel_map);
            return true;
        }
    }
    if (st_button(a->ui, "Delete area")) {
        st_app_change(a);
        st_project_delete_area(&a->proj, a->sel_map, a->sel_area);
        a->sel_area = -1;
    }
    return false;
}

void st_map_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_map *m = &a->proj.map[a->sel_map];
    if (m->tileset >= a->proj.nts) m->tileset = 0;
    st_tileset *t = &a->proj.ts[m->tileset];
    if (a->brush > t->ntiles) a->brush = 1;
    char title[140];
    snprintf(title, sizeof title, "%s  (%d×%d cells, %d×%d pixels)", m->name, m->w, m->h, m->w * t->size, m->h * t->size);
    st_heading(a->ui, title);
    /* layers, tools, view */
    int bw = st_ui_px(a->ui, 70), wide = st_ui_px(a->ui, 80), sep = st_ui_px(a->ui, 14);
    int all = mu_get_current_container(ctx)->body.w - 2 * ctx->style->padding - 10 * ctx->style->spacing;
    if (9 * bw + wide + sep > all) { bw = (all - wide + st_ui_px(a->ui, 14) - sep) / 9; wide = st_ui_px(a->ui, 66); }   /* a narrow window */
    mu_layout_row(ctx, 11, (int[]){ bw, bw, bw, wide, bw, sep, bw, bw, bw, bw, bw }, 0);
    static const char *const LAYER_LABELS[ST_LAYERS + 2] = { "Back", "Main", "Front", "Objects##layer", "Areas##layer" };
    for (int l = 0; l <= LAYER_AREAS; l++)
        if (st_button_on(a->ui, LAYER_LABELS[l], a->layer == l)) a->layer = l;
    mu_label(ctx, "");
    for (int k = 0; k < ST_MTOOL_COUNT; k++)
        if (st_button_on(a->ui, MTOOL_NAMES[k], a->map_tool == k)) a->map_tool = k;
    mu_layout_row(ctx, 8, (int[]){ bw, st_ui_px(a->ui, 86), bw, bw, st_ui_px(a->ui, 14), st_ui_px(a->ui, 44), st_ui_px(a->ui, 44), st_ui_px(a->ui, 44) }, 0);
    if (st_button_on(a->ui, "Grid##map", a->grid)) a->grid = !a->grid;
    if (st_button_on(a->ui, "Collision", a->show_coll)) a->show_coll = !a->show_coll;
    if (st_button_on(a->ui, "Screens", a->show_screens)) a->show_screens = !a->show_screens;
    if (st_button_on(a->ui, "Moving##map", !a->map_still)) { a->map_still = !a->map_still; a->view_t0 = a->now; }
    mu_label(ctx, "");
    for (int zz = 1; zz <= 3; zz++) {
        char label[16];
        snprintf(label, sizeof label, "%d×", zz == 3 ? 4 : zz);
        int zoom = zz == 3 ? 4 : zz;
        if (st_button_on(a->ui, label, a->map_zoom == zoom) && a->map_zoom != zoom) {
            /* keep the centre where it is */
            mu_Container *c = mu_get_current_container(ctx);
            int cw = c->body.w - col_w(a), ch = c->body.h;
            a->view_x += cw / (2 * a->map_zoom) - cw / (2 * zoom);
            a->view_y += ch / (2 * a->map_zoom) - ch / (2 * zoom);
            a->map_zoom = zoom;
        }
    }
    mu_Container *cnt = mu_get_current_container(ctx);
    int right = col_w(a);
    int row = st_font_height(a->ui->font) + 2 * ctx->style->padding + ctx->style->spacing;
    int view_h = st_space_left(a, 0);
    (void)cnt; (void)row;
    if (view_h < st_ui_px(a->ui, 300)) view_h = st_ui_px(a->ui, 300);
    mu_layout_row(ctx, 2, (int[]){ -right - ctx->style->spacing, -1 }, view_h);
    mu_Rect area = mu_layout_next(ctx);
    map_view(a, m, t, area);
    m = &a->proj.map[a->sel_map];
    mu_layout_begin_column(ctx);
    {
        int inner = right - 2 * ctx->style->padding, half = (inner - ctx->style->spacing) / 2;
        mu_layout_row(ctx, 2, (int[]){ half, -1 }, 0);
        if (st_button_on(a->ui, "Paint with##panel", !a->map_settings)) a->map_settings = false;
        if (st_button_on(a->ui, "Map settings", a->map_settings)) a->map_settings = true;
        char line[160];
        if (!a->map_settings && a->layer == LAYER_AREAS) {
            if (areas_panel(a, inner)) { mu_layout_end_column(ctx); return; }
        } else if (!a->map_settings) {
            /* tiles and objects together: choosing one picks what a click on the map puts down */
            mu_layout_row(ctx, 2, (int[]){ inner - st_ui_px(a->ui, 96) - ctx->style->spacing, -1 }, 0);
            snprintf(line, sizeof line, "Tiles: %s", t->name);
            mu_label(ctx, line);
            if (st_button(a->ui, "Edit tiles")) { a->sel_ts = m->tileset; a->sel_tile = a->brush > 0 ? a->brush - 1 : 0; st_app_show(a, ST_VIEW_TILESET); }
            int clicked = tile_grid(a, t, a->layer < ST_LAYERS ? a->brush - 1 : -1, "Brush", inner);
            if (clicked >= 0) {
                a->brush = clicked + 1;
                if (a->layer == ST_LAYERS) a->layer = 1;   /* from objects back to the main layer */
                if (a->map_tool == ST_MTOOL_ERASE || a->map_tool == ST_MTOOL_PICK) a->map_tool = ST_MTOOL_PAINT;
            }
            if (a->layer < ST_LAYERS) {
                snprintf(line, sizeof line, "Tile %d: %s%s%s, on the %s layer", a->brush - 1, st_tileset_auto_of(t, a->brush - 1) >= 0 ? "auto-tiles, " : "",
                         t->solid[a->brush - 1] ? "solid" : "not solid", t->flags[a->brush - 1] ? ", has flags" : "",
                         a->layer == 0 ? "back" : a->layer == 1 ? "main" : "front");
                mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
                mu_label(ctx, line);
            }
            mu_layout_row(ctx, 2, (int[]){ inner - st_ui_px(a->ui, 96) - ctx->style->spacing, -1 }, 0);
            snprintf(line, sizeof line, "Objects (%d on this map)", m->ninst);
            mu_label(ctx, line);
            if (st_button(a->ui, "Edit object")) {
                if (a->proj.nobj == 0) st_app_message(a, true, "No objects yet: + Object on the Objects tab");
                else { a->sel_obj = a->obj_brush; st_app_show(a, ST_VIEW_OBJECT); }
            }
            for (int i = 0; i < a->proj.nobj; i++) {
                char item[90];
                snprintf(item, sizeof item, "%s  (%s)##place%d", a->proj.obj[i].name, st_behaviour_names[a->proj.obj[i].behaviour], i);
                mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
                if (st_button_on(a->ui, item, a->layer == ST_LAYERS && a->obj_brush == i)) {
                    a->obj_brush = i;
                    a->layer = ST_LAYERS;
                    if (a->map_tool != ST_MTOOL_ERASE && a->map_tool != ST_MTOOL_PICK) a->map_tool = ST_MTOOL_PAINT;
                }
            }
            if (a->proj.nobj == 0) {
                mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
                mu_label(ctx, "None yet: + Object on the Objects tab");
            }
            mini_map(a, m, t, inner, area.w / a->map_zoom, area.h / a->map_zoom);
        } else if (st_map_settings(a, inner)) {
            mu_layout_end_column(ctx);
            return;
        }
    }
    mu_layout_end_column(ctx);
}

/* ------------------------------------------------------------------ object editor */
static const char *const BEHAVIOUR_HELP[ST_BEH_COUNT] = {
    "Drawn on the map; nothing happens to it.",
    "The player. Left/right run, A jumps (hold it to jump higher). Solid tiles block; one-way tiles hold it from above; "
    "Up/Down climb ladders; water slows it and lets it swim; slippery tiles slide; bouncy tiles launch it; breakable tiles "
    "break when hit from below; hazards and enemies send it back to its start; landing on an enemy defeats the enemy; a "
    "goal tile goes to the next map (after the last one: you win).",
    "The player, seen from above: the d-pad moves it in eight directions. Solid tiles block; water slows it; slippery tiles "
    "slide; hazards and enemies send it back to its start; a goal tile goes to the next map.",
    "An enemy that walks back and forth, turning at walls and at the edges of ledges. Touching it hurts the player (a "
    "platformer player can land on it).",
    "An enemy that moves straight towards the player once the player is within its range. Touching it hurts the player.",
    "Disappears when the player touches it and adds its value to the score (shown at the top of the screen).",
    "Hurts the player on touch (spikes, fire, ...).",
    "A platform that goes there and back (or round) for ever, and takes along whoever stands on it. It is solid from above only. "
    "For a player seen from above it is a raft: it also carries them over hazard tiles.",
    "Flies straight on until it hits a wall or somebody. Put it in the game with the action Shoot, in an object's events (a player's: "
    "when B is pressed; an enemy's: every few seconds). With gravity it falls in a curve. Shots that hit enemies break breakable tiles.",
    "When the player touches it they start again from here instead of from the beginning of the map. It shows its Moving animation "
    "from then on (a flag that goes up, a lamp that is lit).",
};

static void anim_menu(st_app *a, const char *label, const char *key, char *field, const st_sprite *sp) {
    mu_Context *ctx = &a->ui->mu;
    char bl[120], popup[40];
    snprintf(bl, sizeof bl, "%s: %s##%s", label, field[0] ? field : "first frame", key);
    snprintf(popup, sizeof popup, "anim menu %s", key);
    mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 300) }, 0);
    if (st_button(a->ui, bl)) mu_open_popup(ctx, popup);
    if (mu_begin_popup(ctx, popup)) {
        for (int k = -1; sp && k < sp->nanims; k++) {
            char item[90];
            snprintf(item, sizeof item, "%s##%s%d", k < 0 ? "first frame" : sp->anims[k].name, key, k);
            mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 200) }, 0);
            if (st_button(a->ui, item)) {
                st_app_change(a);
                snprintf(field, ST_NAME_MAX, "%s", k < 0 ? "" : sp->anims[k].name);
                mu_get_current_container(ctx)->open = 0;
            }
        }
        mu_end_popup(ctx);
    }
}

void st_object_editor(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_objtype *o = &a->proj.obj[a->sel_obj];
    st_heading(a->ui, o->name);
    char nm[ST_NAME_MAX];
    mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 100), -1 }, 0);
    mu_label(ctx, "Object name");
    if (st_edit_text(a, "Object name", o->name, nm, sizeof nm) && nm[0] && strcmp(nm, o->name)) {   /* actions that make or shoot it follow */
        bool taken = false;
        for (int k = 0; k < a->proj.nobj; k++) taken = taken || (k != a->sel_obj && !strcmp(a->proj.obj[k].name, nm));
        if (taken) st_app_message(a, true, "Another object is called \"%s\"", nm);
        else { st_app_change_grouped(a); st_project_rename_object(&a->proj, a->sel_obj, nm); }
        o = &a->proj.obj[a->sel_obj];
    }
    /* sprite */
    st_sprite *sp = o->sprite >= 0 && o->sprite < a->proj.nspr ? &a->proj.spr[o->sprite] : NULL;
    char sl[100];
    snprintf(sl, sizeof sl, "Sprite: %s##objspr", sp ? sp->name : "(none)");
    mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 300), st_ui_px(a->ui, 96) }, st_ui_px(a->ui, 96));
    mu_layout_begin_column(ctx);
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    if (st_button(a->ui, sl)) mu_open_popup(ctx, "Object sprite");
    if (mu_begin_popup(ctx, "Object sprite")) {
        for (int k = -1; k < a->proj.nspr; k++) {
            char item[90];
            snprintf(item, sizeof item, "%s##objsprite%d", k < 0 ? "(none)" : a->proj.spr[k].name, k);
            mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 200) }, 0);
            if (st_button_on(a->ui, item, o->sprite == k)) {
                if (o->sprite != k) { st_app_change(a); o = &a->proj.obj[a->sel_obj]; o->sprite = k; o->anim_idle[0] = o->anim_move[0] = 0; }
                mu_get_current_container(ctx)->open = 0;
            }
        }
        mu_end_popup(ctx);
    }
    o = &a->proj.obj[a->sel_obj];
    sp = o->sprite >= 0 && o->sprite < a->proj.nspr ? &a->proj.spr[o->sprite] : NULL;
    anim_menu(a, "Still", "idle", o->anim_idle, sp);
    anim_menu(a, "Moving", "move", o->anim_move, sp);
    mu_layout_end_column(ctx);
    mu_Rect pr = mu_layout_next(ctx);
    if (sp) {
        const uint32_t *pal = st_pal_colours(a, sp->pal);
        mu_draw_rect(ctx, pr, mu_color((int)(pal[0] >> 16 & 255), (int)(pal[0] >> 8 & 255), (int)(pal[0] & 255), 255));
        st_image(a->ui, st_fit(pr, sp->w, sp->h), st_sprite_frame(sp, 0), sp->w, sp->h, pal, false);
    } else {
        mu_draw_box(ctx, pr, ctx->style->colors[MU_COLOR_BORDER]);
    }
    /* behaviour */
    st_heading(a->ui, "Behaviour");
    int bw = st_ui_px(a->ui, 170);
    for (int b = 0; b < ST_BEH_COUNT; b++) {
        if (b % 4 == 0) mu_layout_row(ctx, 4, (int[]){ bw, bw, bw, bw }, 0);
        char item[60];
        snprintf(item, sizeof item, "%s##beh", st_behaviour_names[b]);
        if (st_button_on(a->ui, item, o->behaviour == b) && o->behaviour != b) {
            st_app_change(a);
            o = &a->proj.obj[a->sel_obj];
            st_objtype_defaults(o, b);
        }
    }
    mu_layout_row(ctx, 1, (int[]){ -1 }, st_font_height(a->ui->font) * 4);
    mu_text(ctx, BEHAVIOUR_HELP[o->behaviour]);
    /* its settings */
    int nw = st_ui_px(a->ui, 70);
    struct { const char *label, *key; int *v; int lo, hi; bool on; } fields[] = {
        { "Speed (pixels a second)", "speed", &o->speed, 0, 1000,
          o->behaviour == ST_BEH_PLATFORMER || o->behaviour == ST_BEH_TOPDOWN || o->behaviour == ST_BEH_PATROL || o->behaviour == ST_BEH_CHASER ||
          o->behaviour == ST_BEH_LIFT || o->behaviour == ST_BEH_SHOT },
        { "Jump height (pixels)", "jump", &o->jump, 0, 1000, o->behaviour == ST_BEH_PLATFORMER },
        { "Gravity", "gravity", &o->gravity, 0, 1000, o->behaviour == ST_BEH_PLATFORMER || o->behaviour == ST_BEH_PATROL || o->behaviour == ST_BEH_SHOT },
        { "Goes how far (pixels)", "travel", &o->range, 0, 4000, o->behaviour == ST_BEH_LIFT },
        { "Flies how far (0: no end)", "flight", &o->range, 0, 4000, o->behaviour == ST_BEH_SHOT },
        { "Hits it takes", "health", &o->health, 1, 99, o->behaviour == ST_BEH_PATROL || o->behaviour == ST_BEH_CHASER },
        { "Sight (pixels)", "range", &o->range, 0, 10000, o->behaviour == ST_BEH_CHASER },
        { "Score value", "value", &o->value, -100000, 100000, o->behaviour == ST_BEH_COLLECTIBLE },
    };
    for (size_t k = 0; k < sizeof fields / sizeof fields[0]; k++) {
        if (!fields[k].on) continue;
        mu_layout_row(ctx, 2, (int[]){ st_ui_px(a->ui, 200), nw }, 0);
        mu_label(ctx, fields[k].label);
        st_number_field(a, fields[k].key, fields[k].v, fields[k].lo, fields[k].hi);
    }
    o = &a->proj.obj[a->sel_obj];
    if (o->behaviour == ST_BEH_LIFT || o->behaviour == ST_BEH_SHOT) {   /* which way it goes; whom it hits */
        bool lift = o->behaviour == ST_BEH_LIFT;
        const char *const *names = lift ? st_way_names : st_hits_names;
        mu_layout_row(ctx, 4, (int[]){ st_ui_px(a->ui, 200), bw, bw, bw }, 0);
        mu_label(ctx, lift ? "Goes" : "Hits");
        for (int k = 0; k < 3; k++) {
            char item[60];
            snprintf(item, sizeof item, "%s##way", names[k]);
            if (st_button_on(a->ui, item, o->way == k) && o->way != k) { st_app_change(a); o->way = k; }
        }
        if (lift) {
            mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
            mu_label(ctx, o->way == ST_WAY_CIRCLE ? "Its place on the map is the middle of the circle." : o->way == ST_WAY_UPDOWN ? "It starts at its place on the map and goes up first."
                          : "It starts at its place on the map and goes to the right first.");
        }
    }
    /* its own script (optional) */
    st_heading(a->ui, "Script (optional)");
    o = &a->proj.obj[a->sel_obj];
    int si = o->script[0] ? st_project_find_script(&a->proj, o->script) : -1;
    if (si < 0) o->script[0] = 0;
    st_paragraph(a, si >= 0 ? "This object runs the script's on_start, on_update and on_touch functions, after its behaviour."
                            : "No script: the behaviour does everything. A script adds anything else, in Lua.");
    char sl2[100];
    snprintf(sl2, sizeof sl2, "Script: %s##objscript", si >= 0 ? o->script : "(none)");
    int w3 = st_ui_px(a->ui, 230);
    mu_layout_row(ctx, 3, (int[]){ w3, w3, st_ui_px(a->ui, 140) }, 0);
    if (st_button(a->ui, sl2)) mu_open_popup(ctx, "Object script");
    if (mu_begin_popup(ctx, "Object script")) {
        for (int k = -1; k < a->proj.nscript; k++) {
            char item[90];
            snprintf(item, sizeof item, "%s##objscr%d", k < 0 ? "(none)" : a->proj.script[k].name, k);
            mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 220) }, 0);
            if (st_button_on(a->ui, item, si == k)) {
                if (si != k) { st_app_change(a); o = &a->proj.obj[a->sel_obj]; snprintf(o->script, sizeof o->script, "%s", k < 0 ? "" : a->proj.script[k].name); }
                mu_get_current_container(ctx)->open = 0;
            }
        }
        mu_end_popup(ctx);
    }
    if (si < 0) {
        if (st_button(a->ui, "New script for this object")) st_app_object_script(a, a->sel_obj);
    } else if (st_button(a->ui, "Edit this script")) {
        a->sel_script = si;
        st_app_show(a, ST_VIEW_SCRIPT);
        return;
    }
    mu_layout_next(ctx);
    /* its events */
    st_heading(a->ui, "Events");
    int nev = st_project_count_events(&a->proj, ST_OWN_OBJECT, a->sel_obj);
    st_paragraph(a, nev ? "Rules this object follows on top of its behaviour (when the player touches it, every few seconds, ...)."
                        : "None yet. Events are rules without code: when the player touches it, add 1 to coins, play a sound, remove it.");
    char evl[64];
    snprintf(evl, sizeof evl, "Edit events (%d)##obj", nev);
    mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 230) }, 0);
    if (st_button(a->ui, evl)) { st_app_events(a, ST_OWN_OBJECT, a->sel_obj); return; }
    mu_layout_row(ctx, 1, (int[]){ st_ui_px(a->ui, 160) }, 0);
    if (st_button(a->ui, "Delete object")) {
        st_app_change(a);
        st_project_delete_objtype(&a->proj, a->sel_obj);
        a->sel_obj = 0;
    }
}
