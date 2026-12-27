/* Kirabako Studio: the Export page (Game tab) — what the console shows about the game (name, description, kind,
 * icon), exporting a checked cartridge folder and .kbx, and copying the .kbx to cards and the simulator's Library. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_app_int.h"
#include "st_publish.h"
#include "st_standalone.h"

#define ST_MAX_PLACES 12
#define ST_MAX_PLAYERS 8

static int px(st_app *a, int v) { return st_ui_px(a->ui, v); }

static void dim(st_app *a, const char *text) {
    mu_Context *ctx = &a->ui->mu;
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_text(ctx, a->ui->font, text, -1, mu_vec2(r.x, r.y + (r.h - st_font_height(a->ui->font)) / 2), mu_color(150, 146, 170, 255));
}

static void line_text(st_app *a, const char *text, mu_Color c) {
    mu_Context *ctx = &a->ui->mu;
    mu_layout_row(ctx, 1, (int[]){ -1 }, 0);
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_text(ctx, a->ui->font, text, -1, mu_vec2(r.x, r.y + (r.h - st_font_height(a->ui->font)) / 2), c);
}

static void icon_from_sprite(st_app *a, int s) {
    st_app_change(a);
    st_project_icon_from_sprite(&a->proj, s, 0);
}

/* a few drawing tools and the five colours, narrow enough for the icon's column */
static void icon_tools(st_app *a, const uint32_t *pal) {
    mu_Context *ctx = &a->ui->mu;
    static const struct { int tool; const char *label; } T[] = {
        { ST_TOOL_PENCIL, "Pencil##icon" }, { ST_TOOL_FILL, "Fill##icon" }, { ST_TOOL_LINE, "Line##icon" }, { ST_TOOL_RECT, "Box##icon" },
    };
    int tw = px(a, 80);
    mu_layout_row(ctx, 4, (int[]){ tw, tw, tw, tw }, 0);
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (st_button_on(a->ui, T[i].label, a->tool == T[i].tool)) a->tool = T[i].tool;
    int sw = px(a, 34);
    mu_layout_row(ctx, 6, (int[]){ sw, sw, sw, sw, sw, px(a, 120) }, sw);
    for (int k = 0; k < 5; k++) {
        mu_Rect r = mu_layout_next(ctx);
        char key[16];
        snprintf(key, sizeof key, "Colour %d", k);
        mu_Id id = mu_get_id(ctx, key, (int)strlen(key));
        mu_update_control(ctx, id, r, 0);
        if (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id) { a->color = k; if (a->tool == ST_TOOL_ERASER || a->tool == ST_TOOL_PICK) a->tool = ST_TOOL_PENCIL; }
        st_swatch(a->ui, r, pal[k], a->color == k && a->tool != ST_TOOL_ERASER);
        st_ui_register(a->ui, key, r);
    }
    if (st_button_on(a->ui, "See-through##icon", a->tool == ST_TOOL_ERASER)) a->tool = ST_TOOL_ERASER;
    if (a->tool != ST_TOOL_PENCIL && a->tool != ST_TOOL_FILL && a->tool != ST_TOOL_LINE && a->tool != ST_TOOL_RECT && a->tool != ST_TOOL_ERASER)
        a->tool = ST_TOOL_PENCIL;
}

static void icon_section(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_heading(a->ui, "Icon");
    st_paragraph(a, "16 by 16 pixels, for the console's Library and SD card screens (drawn in the console's colours). "
                    "Draw it, or start from a sprite.");
    if (p->icon_pal < 0 || p->icon_pal >= p->npal) p->icon_pal = 0;
    uint32_t pal[5];
    memcpy(pal, p->pal[p->icon_pal].c, sizeof pal);
    icon_tools(a, pal);
    /* the drawing, and beside it the icon at its real size and twice that */
    int side = px(a, 16 * 12);
    mu_layout_row(ctx, 2, (int[]){ side, -1 }, side);
    mu_Rect area = mu_layout_next(ctx);
    st_sprite geom = { .w = ST_ICON, .h = ST_ICON, .nframes = 1 };
    st_pixel_canvas(a, &geom, p->icon, NULL, pal, area, "Icon");
    bool any = false;
    for (int i = 0; i < ST_ICON * ST_ICON; i++) any |= p->icon[i] < 5;
    if (any != p->has_icon) p->has_icon = any;   /* (always together with the drawing's own undo step) */
    mu_Rect side_r = mu_layout_next(ctx);
    int s1 = 16, s2 = 32;
    mu_Rect r1 = mu_rect(side_r.x + px(a, 12), side_r.y, s1, s1), r2 = mu_rect(side_r.x + px(a, 12) + s1 + px(a, 12), side_r.y, s2, s2);
    mu_draw_rect(ctx, mu_rect(r1.x - 2, r1.y - 2, s1 + s2 + px(a, 12) + 4, s2 + 4), mu_color((int)(pal[0] >> 16 & 255), (int)(pal[0] >> 8 & 255), (int)(pal[0] & 255), 255));
    st_image(a->ui, r1, p->icon, ST_ICON, ST_ICON, pal, false);
    st_image(a->ui, r2, p->icon, ST_ICON, ST_ICON, pal, false);
    mu_draw_text(ctx, a->ui->font, any ? "As the console shows it" : "No icon: the console draws its own", -1,
                 mu_vec2(side_r.x + px(a, 12), side_r.y + s2 + px(a, 10)), mu_color(150, 146, 170, 255));
    /* start from a sprite; the palette the icon is drawn in here; clear */
    mu_layout_row(ctx, 2, (int[]){ px(a, 200), px(a, 120) }, 0);
    if (st_button(a->ui, "Start from a sprite...")) mu_open_popup(ctx, "icon sprite");
    if (mu_begin_popup(ctx, "icon sprite")) {
        if (!p->nspr) { mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0); mu_label(ctx, "No sprites yet (Art tab)"); }
        for (int i = 0; i < p->nspr; i++) {
            char item[100];
            snprintf(item, sizeof item, "%s##iconspr%d", p->spr[i].name, i);
            mu_layout_row(ctx, 1, (int[]){ px(a, 220) }, 0);
            if (st_button(a->ui, item)) { icon_from_sprite(a, i); mu_get_current_container(ctx)->open = 0; }
        }
        mu_end_popup(ctx);
    }
    if (st_button(a->ui, "Clear icon") && p->has_icon) {
        st_app_change(a);
        memset(p->icon, ST_CLEAR, sizeof p->icon);
        p->has_icon = false;
    }
    mu_layout_row(ctx, 1, (int[]){ px(a, 328) }, 0);
    int ip = p->icon_pal;
    st_palette_menu(a, &ip, "iconpal", px(a, 240));
    if (ip != p->icon_pal) { st_app_change(a); p->icon_pal = ip; }
}

static void refresh_places(st_app *a) {
    if (!a->places) a->places = calloc(ST_MAX_PLACES, sizeof *a->places);
    if (!a->places) return;
    if (a->places_t > 0 && a->now - a->places_t < 2.0) return;   /* cards come and go: looked at every two seconds */
    a->nplaces = st_places(a->places, ST_MAX_PLACES);
    a->places_t = a->now;
}

static void do_export(st_app *a) {
    if (!a->pub) a->pub = calloc(1, sizeof *a->pub);
    if (!a->pub) return;
    char err[400];
    if (!st_publish_game(&a->proj, a->dir, a->export_dir, a->pub, err, sizeof err)) {
        free(a->pub);
        a->pub = NULL;
        st_app_message(a, true, "%s", err);
        return;
    }
    a->copied[0] = 0;
    a->tut_session |= ST_TUT_EXPORTED;   /* the tutorial's "Make the cartridge" */
    if (a->pub->problems) st_app_message(a, true, "The check found %d problem%s: see the Export page", a->pub->problems, a->pub->problems == 1 ? "" : "s");
    else st_app_message(a, false, "Exported and checked: %s", a->pub->kbx);
}

/* "Mac app (Apple silicon)" and so on */
static const char *player_label(const char *kind) {
    if (!strcmp(kind, "macos-arm64")) return "Mac app (Apple silicon)";
    if (!strcmp(kind, "macos-x86_64")) return "Mac app (Intel)";
    if (!strcmp(kind, "macos-universal")) return "Mac app (any Mac)";
    if (!strcmp(kind, "linux-arm64")) return "Linux (64-bit ARM)";
    if (!strcmp(kind, "linux-armhf")) return "Linux (32-bit ARM)";
    if (!strcmp(kind, "linux-x86_64")) return "Linux (64-bit PC)";
    if (!strcmp(kind, "linux-x86")) return "Linux (32-bit PC)";
    if (!strcmp(kind, "windows-x86_64")) return "Windows (64-bit PC)";
    return kind;
}

static void made(st_app *a, bool ok, const st_standalone *r, const char *err) {
    if (!ok) {
        snprintf(a->made_msg, sizeof a->made_msg, "%.690s", err);
        st_app_message(a, true, "%s", err);
        return;
    }
    if (!a->made) a->made = calloc(1, sizeof *a->made);
    if (a->made) *a->made = *r;
    snprintf(a->made_msg, sizeof a->made_msg, "%.690s", r->notes);
    st_app_message(a, false, "Made %s", r->folder);
}

static void sharing_section(st_app *a, bool exported) {
    mu_Context *ctx = &a->ui->mu;
    st_heading(a->ui, "Make for sharing");
    st_paragraph(a, "For people without a Kirabako: the game with the player built in, as a Windows or Linux program or a Mac app, "
                    "or a folder to put on an RG CubeXX's card. Made from the last export, next to it.");
    if (!exported) { dim(a, "Export first."); return; }
    st_player pl[ST_MAX_PLAYERS];
    int n = st_players(a->runner, a->players_dir, pl, ST_MAX_PLAYERS);
    bool any_linux = false, any_mac = false, any_windows = false;
    for (int i = 0; i < n; i++) {
        bool mac = !strncmp(pl[i].kind, "macos-", 6);
        bool windows = !strncmp(pl[i].kind, "windows-", 8);
        any_mac |= mac;
        any_windows |= windows;
        any_linux |= !mac && !windows;
        char label[120];
        snprintf(label, sizeof label, "%s##share%d", player_label(pl[i].kind), i);
        mu_layout_row(ctx, 2, (int[]){ px(a, 260), -1 }, 0);
        if (st_button(a->ui, label)) {
            st_standalone r;
            char err[700];
            bool ok = mac ? st_make_mac_app(&a->proj, a->pub->kbx, pl[i].path, a->export_dir, &r, err, sizeof err)
                    : windows ? st_make_windows(&a->proj, a->pub->kbx, pl[i].path, a->export_dir, &r, err, sizeof err)
                          : st_make_linux(&a->proj, a->pub->kbx, pl[i].path, a->export_dir, &r, err, sizeof err);
            made(a, ok, &r, err);
        }
        dim(a, pl[i].own ? "with this computer's player" : pl[i].path);
    }
    if (!any_mac || !any_linux || !any_windows) {
        char line[1400];
        snprintf(line, sizeof line, "For %s%s%s%s%s too, put the kirabako-run made for it in %s.", !any_mac ? "a Mac" : "",
                 !any_mac && !any_linux ? (any_windows ? " or " : ", ") : "", !any_linux ? "Linux" : "",
                 !any_windows && (!any_mac || !any_linux) ? " or " : "", !any_windows ? "Windows" : "", a->players_dir);
        st_paragraph(a, line);
    }
    /* the CubeXX */
    mu_layout_row(ctx, 3, (int[]){ px(a, 260), px(a, 260), -1 }, 0);
    if (st_button(a->ui, "RG CubeXX card folder")) {
        st_standalone r;
        char err[700];
        bool ok = st_make_cubexx(&a->proj, a->pub->kbx, a->share_with_os && a->overlay[0] ? a->overlay : NULL,
                                 a->share_autostart, a->export_dir, &r, err, sizeof err);
        made(a, ok, &r, err);
    }
    if (st_button_on(a->ui, a->share_autostart ? "Starts at switch-on: yes" : "Starts at switch-on: no", a->share_autostart))
        a->share_autostart = !a->share_autostart;
    if (a->overlay[0]) {
        if (st_button_on(a->ui, a->share_with_os ? "With Kirabako: yes" : "With Kirabako: no", a->share_with_os))
            a->share_with_os = !a->share_with_os;
    } else dim(a, "Kirabako for the CubeXX not found");
    dim(a, "With Kirabako: also for a KNULLI card that does not have it yet (16 MB more).");
    if (a->made) {
        mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
        if (a->reveal && st_button(a->ui, "Show it")) a->reveal(a->made->main);
        dim(a, a->made->folder);
        if (!strcmp(a->made->kind, "rg-cubexx")) {
            refresh_places(a);
            for (int i = 0; i < a->nplaces; i++) {
                const st_place *pl2 = &a->places[i];
                if (pl2->kind != ST_PLACE_CUBEXX) continue;
                char label[300];
                snprintf(label, sizeof label, "Put it on %s##shareon%d", pl2->name, i);
                mu_layout_row(ctx, 1, (int[]){ px(a, 260) }, 0);
                if (st_button(a->ui, label)) {
                    char out[1300], err[600];
                    if (st_cubexx_install(a->made, pl2, out, sizeof out, err, sizeof err)) {
                        snprintf(a->made_msg, sizeof a->made_msg, "%.640s. Eject the card before taking it out.", out);
                        st_app_message(a, false, "%s", a->made_msg);
                    } else {
                        snprintf(a->made_msg, sizeof a->made_msg, "%.690s", err);
                        st_app_message(a, true, "%s", err);
                    }
                }
            }
        }
    }
    if (a->made_msg[0]) line_text(a, a->made_msg, mu_color(150, 230, 160, 255));
}

static void left_column(st_app *a);

void st_export_page(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    int right = px(a, 16 * 12) + px(a, 150);
    int full = mu_get_current_container(ctx)->body.w - ctx->style->padding * 2;
    if (full - right < px(a, 420)) {   /* a narrow window: one column, the icon last */
        left_column(a);
        icon_section(a);
        return;
    }
    mu_layout_row(ctx, 2, (int[]){ full - right - ctx->style->spacing * 3, -1 }, 0);
    mu_layout_begin_column(ctx);
    left_column(a);
    mu_layout_end_column(ctx);
    mu_layout_begin_column(ctx);
    icon_section(a);
    mu_layout_end_column(ctx);
}

static void left_column(st_app *a) {
    mu_Context *ctx = &a->ui->mu;
    st_project *p = &a->proj;
    st_heading(a->ui, "What the console shows");
    st_text_field(a, "Name", p->name, sizeof p->name);
    mu_layout_row(ctx, 2, (int[]){ st_label_w(a), -1 }, 0);
    mu_label(ctx, "Description");
    st_inline_text(a, "Description", p->description, sizeof p->description);
    mu_layout_row(ctx, ST_KIND_COUNT + 2, (int[]){ st_label_w(a), px(a, 110), px(a, 110), px(a, 110), -1 }, 0);
    mu_label(ctx, "Kind");
    static const char *const KINDS[ST_KIND_COUNT] = { "Game##kind", "App##kind", "Demo##kind" };
    for (int k = 0; k < ST_KIND_COUNT; k++)
        if (st_button_on(a->ui, KINDS[k], p->kind == k) && p->kind != k) { st_app_change(a); p->kind = k; }
    dim(a, "the Library folder it goes in");
    st_text_field(a, "Developer", p->developer, sizeof p->developer);
    st_text_field(a, "Version", p->version, sizeof p->version);
    st_text_field(a, "ID", p->id, sizeof p->id);
    st_paragraph(a, "The ID tells games apart on a console (saved games are kept by it): lower case, with dots, for example "
                    "studio.my-game. Change the version (1.0.0, 1.1.0, ...) when you share a new one.");

    st_heading(a->ui, "Export");
    {
        mu_layout_row(ctx, 2, (int[]){ st_label_w(a), -1 }, 0);
        mu_label(ctx, "Folder");
        mu_Id id = mu_get_id(ctx, "Export folder", 13);   /* not part of the project: no undo step */
        mu_Rect r = mu_layout_next(ctx);
        mu_textbox_raw(ctx, a->export_dir, (int)sizeof a->export_dir, id, r, MU_OPT_SELECTALL);
        st_ui_register(a->ui, "Export folder", r);
    }
    char slug[40], line[1400];
    st_slug(p->name, "game", slug, sizeof slug);
    snprintf(line, sizeof line, "Writes %s/%s (the cartridge folder) and %s.kbx (the same in one file), then checks them.", a->export_dir, slug, slug);
    st_paragraph(a, line);
    mu_layout_row(ctx, 3, (int[]){ px(a, 200), px(a, 200), -1 }, px(a, 34));
    if (st_button_on(a->ui, "Export##go", true)) do_export(a);
    bool done = a->pub && a->pub->kbx[0];
    if (done && a->reveal && st_button(a->ui, "Show the file")) a->reveal(a->pub->kbx);
    if (a->pub) {
        st_publish *r = a->pub;
        if (r->problems) {
            snprintf(line, sizeof line, "The check found %d problem%s in %d files; nothing was packed:", r->problems, r->problems == 1 ? "" : "s", r->files);
            line_text(a, line, mu_color(255, 150, 150, 255));
            for (int i = 0; i < r->nlines; i++) line_text(a, r->line[i], mu_color(255, 200, 200, 255));
        } else {
            snprintf(line, sizeof line, "Checked: all %d files read as the console reads them. %s", r->files, r->notes);
            line_text(a, line, mu_color(150, 230, 160, 255));
            snprintf(line, sizeof line, "%s", r->kbx);
            line_text(a, line, mu_color(220, 216, 235, 255));
        }
    }

    if (a->run_sim) {
        mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
        if (st_button(a->ui, "Play in the simulator")) st_app_play_sim(a);
        dim(a, "the whole console on this computer, with this game in its card slot");
    }

    st_heading(a->ui, "Eject to code");
    st_paragraph(a, "For when you want to go on in a text editor: the game as a normal SDK cartridge folder (Lua and plain "
                    "files, with a README saying what each is), next to the export. This project stays as it is.");
    snprintf(line, sizeof line, "Writes %s/%s-code.", a->export_dir, slug);
    dim(a, line);
    mu_layout_row(ctx, 2, (int[]){ px(a, 200), -1 }, 0);
    if (st_button(a->ui, "Eject to code")) {
        st_publish r;
        char err[600];
        if (!st_publish_eject(&a->proj, a->dir, a->export_dir, &r, err, sizeof err)) st_app_message(a, true, "%s", err);
        else {
            snprintf(a->ejected, sizeof a->ejected, "%s", r.folder);
            if (r.problems) st_app_message(a, true, "Ejected to %s, but the check found %d problem%s", r.folder, r.problems, r.problems == 1 ? "" : "s");
            else st_app_message(a, false, "Ejected to %s: %d files, checked", r.folder, r.files);
        }
    }
    if (a->ejected[0] && a->reveal && st_button(a->ui, "Show the folder")) a->reveal(a->ejected);
    if (a->ejected[0]) line_text(a, a->ejected, mu_color(150, 230, 160, 255));

    st_heading(a->ui, "Copy to a card");
    if (!done) {
        st_paragraph(a, "Export first; then the .kbx can be copied to a card or to the simulator's Library from here.");
        sharing_section(a, done);
        return;
    }
    refresh_places(a);
    st_paragraph(a, "Put a card in this computer and it appears here. An RG CubeXX's card shows as KIRABAKO (SHARE with KNULLI): "
                    "the game goes in its games folder and appears in the Library. On any other card the console finds it when the card "
                    "is put in. Eject the card before taking it out.");
    int cards = 0;
    for (int i = 0; i < a->nplaces; i++) {
        const st_place *pl = &a->places[i];
        if (pl->kind != ST_PLACE_LIBRARY) cards++;
        char label[300];
        snprintf(label, sizeof label, "%s %s##place%d", pl->kind == ST_PLACE_LIBRARY ? "Add to the" : "Copy to", pl->name, i);
        mu_layout_row(ctx, 2, (int[]){ px(a, 260), -1 }, 0);
        if (st_button(a->ui, label)) {
            char out[1300], err[400];
            if (st_copy_cartridge(a->pub->kbx, pl, out, sizeof out, err, sizeof err)) {
                snprintf(a->copied, sizeof a->copied, "Copied to %.500s and read back.%s", out,
                         pl->kind == ST_PLACE_LIBRARY ? " Open the simulator's Library to play it." : " Eject the card before taking it out.");
                st_app_message(a, false, "%s", a->copied);
            } else {
                snprintf(a->copied, sizeof a->copied, "%.590s", err);
                st_app_message(a, true, "%s", err);
            }
        }
        snprintf(line, sizeof line, "%s%s", pl->kind == ST_PLACE_CUBEXX ? "RG CubeXX: " : pl->kind == ST_PLACE_LIBRARY ? "" : "card: ", pl->dest);
        dim(a, line);
    }
    if (!cards) line_text(a, "No card found yet (looking every two seconds).", mu_color(150, 146, 170, 255));
    if (a->copied[0]) line_text(a, a->copied, mu_color(150, 230, 160, 255));
    sharing_section(a, done);
}
