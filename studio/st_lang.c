/* Kirabako Studio: a game in several languages. Collects every text the player reads, keeps the translations, knows
 * the ready-made menus' words in five languages, and writes and reads a table for a translator. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "st_project.h"
#include "st_fonts.h"
#include "st_world.h"
#include "kirabako/kb_gfx2d.h"

const char *const st_pad_ids[ST_PAD_COUNT] = { "A", "B", "C", "L", "R", "START", "SELECT" };
const char *const st_lang_ready[ST_LANG_READY] = { "Français", "Deutsch", "Español", "Italiano", "Português" };

void st_options_defaults(st_options *o) {
    memset(o, 0, sizeof *o);
    o->on = o->controls = o->contrast = o->speed = o->calm = o->text = true;
    o->contrast_pal = -1;
}

/* the words the runtime says by itself (studio/runtime/main.lua: change both together), and when a game has them */
enum { W_BEST, W_PAUSE, W_SAVE, W_SLOTS, W_LIVES, W_QUIT, W_QUIT2, W_WIN, W_SKIP, W_SCORE, W_AUTOLIVES, W_SET, W_SET_PAUSE, W_LANG, W_SPEED,
       W_CONTRAST, W_CALM, W_ONOFF, W_TEXT, W_CONTROLS, W_NEVER /* not the runtime's: words projects often have */ };
static const struct { const char *en, *in[ST_LANG_READY]; int when; } WORDS[] = {
    { "PAUSED", { "PAUSE", "PAUSE", "PAUSA", "PAUSA", "PAUSA" }, W_PAUSE },
    { "Continue", { "Continuer", "Weiter", "Continuar", "Continua", "Continuar" }, W_PAUSE },
    { "Restart this map", { "Recommencer ce niveau", "Level neu starten", "Reiniciar este nivel", "Ricomincia il livello", "Reiniciar este nível" }, W_PAUSE },
    { "Save the game", { "Sauvegarder", "Spiel speichern", "Guardar la partida", "Salva la partita", "Salvar o jogo" }, W_SAVE },
    { "Saved", { "Partie sauvegardée", "Gespeichert", "Partida guardada", "Partita salvata", "Jogo salvo" }, W_SAVE },
    { "Could not save", { "Sauvegarde impossible", "Speichern nicht möglich", "No se pudo guardar", "Salvataggio non riuscito", "Não foi possível salvar" }, W_SAVE },
    { "Settings", { "Réglages", "Einstellungen", "Ajustes", "Impostazioni", "Opções" }, W_SET_PAUSE },
    { "Quit to the title", { "Retour au titre", "Zum Titel", "Volver al título", "Torna al titolo", "Voltar ao título" }, W_QUIT },
    { "Start again", { "Recommencer", "Von vorn beginnen", "Empezar de nuevo", "Ricomincia", "Começar de novo" }, W_QUIT2 },
    { "GAME OVER", { "PARTIE TERMINÉE", "SPIEL VORBEI", "FIN DEL JUEGO", "PARTITA FINITA", "FIM DE JOGO" }, W_LIVES },
    { "Try again", { "Réessayer", "Nochmal versuchen", "Reintentar", "Riprova", "Tentar de novo" }, W_LIVES },
    { "NEW GAME", { "NOUVELLE PARTIE", "NEUES SPIEL", "NUEVA PARTIDA", "NUOVA PARTITA", "NOVO JOGO" }, W_SLOTS },
    { "LOAD", { "CHARGER", "LADEN", "CARGAR", "CARICA", "CARREGAR" }, W_SLOTS },
    { "Slot", { "Partie", "Platz", "Ranura", "Slot", "Espaço" }, W_SLOTS },
    { "empty", { "vide", "leer", "vacía", "vuoto", "vazio" }, W_SLOTS },
    { "YOU WIN!", { "GAGNÉ !", "GEWONNEN!", "¡HAS GANADO!", "HAI VINTO!", "VOCÊ VENCEU!" }, W_WIN },
    { "Press A to play again", { "A pour rejouer", "A für ein neues Spiel", "Pulsa A para jugar otra vez", "Premi A per rigiocare", "Aperte A para jogar de novo" }, W_WIN },
    { "START: skip", { "START : passer", "START: weiter", "START: saltar", "START: salta", "START: pular" }, W_SKIP },
    { "BEST SCORES", { "MEILLEURS SCORES", "BESTENLISTE", "MEJORES PUNTOS", "I MIGLIORI", "MELHORES PONTOS" }, W_BEST },
    { "UP and DOWN: letters", { "HAUT et BAS : lettres", "HOCH und RUNTER: Buchstaben", "ARRIBA y ABAJO: letras", "SU e GIÙ: lettere", "CIMA e BAIXO: letras" }, W_BEST },
    { "SCORE", { "SCORE", "PUNKTE", "PUNTOS", "PUNTI", "PONTOS" }, W_SCORE },
    { "LIVES", { "VIES", "LEBEN", "VIDAS", "VITE", "VIDAS" }, W_AUTOLIVES },
    { "SETTINGS", { "RÉGLAGES", "EINSTELLUNGEN", "AJUSTES", "IMPOSTAZIONI", "OPÇÕES" }, W_SET },
    { "Language", { "Langue", "Sprache", "Idioma", "Lingua", "Idioma" }, W_LANG },
    { "Speed", { "Vitesse", "Tempo", "Velocidad", "Velocità", "Velocidade" }, W_SPEED },
    { "Colours", { "Couleurs", "Farben", "Colores", "Colori", "Cores" }, W_CONTRAST },
    { "normal", { "normales", "normal", "normales", "normali", "normais" }, W_CONTRAST },
    { "high contrast", { "contraste élevé", "hoher Kontrast", "alto contraste", "alto contrasto", "alto contraste" }, W_CONTRAST },
    { "Flashes, shaking", { "Flashs, secousses", "Blitze, Wackeln", "Destellos, temblor", "Lampi, scosse", "Flashes, tremores" }, W_CALM },
    { "on", { "oui", "an", "sí", "sì", "sim" }, W_ONOFF },
    { "off", { "non", "aus", "no", "no", "não" }, W_ONOFF },
    { "Words typed out", { "Texte lettre à lettre", "Text Buchstabe für Buchstabe", "Texto letra a letra", "Testo lettera per lettera", "Texto letra por letra" }, W_TEXT },
    { "Long messages", { "Messages plus longs", "Meldungen länger zeigen", "Mensajes más largos", "Messaggi più lunghi", "Mensagens mais longas" }, W_TEXT },
    { "Controls", { "Commandes", "Steuerung", "Controles", "Comandi", "Controles" }, W_CONTROLS },
    { "CONTROLS", { "COMMANDES", "STEUERUNG", "CONTROLES", "COMANDI", "CONTROLES" }, W_CONTROLS },
    { "Back", { "Retour", "Zurück", "Volver", "Indietro", "Voltar" }, W_SET },
    { "Put back", { "Rétablir", "Zurücksetzen", "Restablecer", "Ripristina", "Restaurar" }, W_CONTROLS },
    { "Press a button for", { "Appuie sur un bouton pour", "Drücke eine Taste für", "Pulsa un botón para", "Premi un pulsante per", "Aperte um botão para" }, W_CONTROLS },
    { "Up", { "Haut", "Hoch", "Arriba", "Su", "Cima" }, W_CONTROLS },
    { "Down", { "Bas", "Runter", "Abajo", "Giù", "Baixo" }, W_CONTROLS },
    { "Left", { "Gauche", "Links", "Izquierda", "Sinistra", "Esquerda" }, W_CONTROLS },
    { "Right", { "Droite", "Rechts", "Derecha", "Destra", "Direita" }, W_CONTROLS },
    { "Start", { "Commencer", "Start", "Empezar", "Inizia", "Começar" }, W_NEVER },
    { "New game", { "Nouvelle partie", "Neues Spiel", "Nueva partida", "Nuova partita", "Novo jogo" }, W_NEVER },
    { "Load", { "Charger", "Laden", "Cargar", "Carica", "Carregar" }, W_NEVER },
    { "How to play", { "Comment jouer", "Spielanleitung", "Cómo se juega", "Come si gioca", "Como jogar" }, W_NEVER },
    { "Options", { "Options", "Optionen", "Opciones", "Opzioni", "Opções" }, W_NEVER },
    { "Quit", { "Quitter", "Beenden", "Salir", "Esci", "Sair" }, W_NEVER },
    { "Press A to start", { "Appuie sur A", "Drücke A", "Pulsa A para empezar", "Premi A per iniziare", "Aperte A para começar" }, W_NEVER },
    { "Thanks for playing", { "Merci d'avoir joué", "Danke fürs Spielen", "Gracias por jugar", "Grazie per aver giocato", "Obrigado por jogar" }, W_NEVER },
};
#define NWORDS ((int)(sizeof WORDS / sizeof WORDS[0]))

static bool word_used(const st_project *p, int when) {
    const st_options *o = &p->opt;
    bool set = o->on || p->nlang > 0;   /* (a game in several languages always has a Settings menu: the language is in it) */
    switch (when) {
    case W_BEST: return p->ending.on && p->ending.scores;
    case W_PAUSE: return p->menus.pause;
    case W_SAVE: return p->menus.pause && p->menus.saves > 0;
    case W_SLOTS: return p->menus.saves > 0;
    case W_LIVES: return p->menus.lives > 0;
    case W_QUIT: return (p->menus.pause || p->menus.lives > 0) && p->title.on;
    case W_QUIT2: return (p->menus.pause || p->menus.lives > 0) && !p->title.on;
    case W_WIN: return !p->ending.on;
    case W_SKIP: for (int i = 0; i < p->nscene; i++) if (p->scene[i].skip && p->scene[i].bars) return true; return false;
    case W_SCORE: return !p->hud.custom || (p->ending.on && p->ending.score);
    case W_AUTOLIVES: return !p->hud.custom && p->menus.lives > 0;
    case W_SET: return set;
    case W_SET_PAUSE: return set && p->menus.pause;
    case W_LANG: return p->nlang > 0;
    case W_SPEED: return o->on && o->speed;
    case W_CONTRAST: return o->on && o->contrast;
    case W_CALM: return o->on && o->calm;
    case W_TEXT: return o->on && o->text;
    case W_ONOFF: return o->on && (o->calm || o->text);
    case W_CONTROLS: return o->on && o->controls;
    default: return false;
    }
}

/* ------------------------------------------------------------------ the languages */
static int find_lang(const st_project *p, const char *name) {
    for (int i = 0; i < p->nlang; i++) if (!strcmp(p->lang[i].name, name)) return i;
    return -1;
}

int st_project_add_lang(st_project *p, const char *name) {
    if (!name || !*name || p->nlang >= ST_MAX_LANGS || find_lang(p, name) >= 0 || !strcmp(p->lang_name, name)) return -1;
    st_lang *l = &p->lang[p->nlang];
    memset(l, 0, sizeof *l);
    snprintf(l->name, sizeof l->name, "%s", name);
    return p->nlang++;
}

void st_project_delete_lang(st_project *p, int i) {
    if (i < 0 || i >= p->nlang) return;
    free(p->lang[i].tr);
    memmove(&p->lang[i], &p->lang[i + 1], (size_t)(p->nlang - i - 1) * sizeof p->lang[0]);
    memset(&p->lang[--p->nlang], 0, sizeof p->lang[0]);
}

static int find_tr(const st_lang *l, const char *src) {
    for (int i = 0; i < l->n; i++) if (!strcmp(l->tr[i].src, src)) return i;
    return -1;
}
const char *st_lang_get(const st_lang *l, const char *src) {
    int i = find_tr(l, src);
    return i < 0 ? "" : l->tr[i].text;
}

bool st_lang_set(st_lang *l, const char *src, const char *text) {
    if (!src[0]) return true;
    int i = find_tr(l, src);
    if (!text[0]) {
        if (i < 0) return true;
        memmove(&l->tr[i], &l->tr[i + 1], (size_t)(l->n - i - 1) * sizeof l->tr[0]);
        if (--l->n == 0) { free(l->tr); l->tr = NULL; }
        return true;
    }
    if (i < 0) {
        if (l->n >= ST_MAX_TR) return false;
        st_tr *n = realloc(l->tr, (size_t)(l->n + 1) * sizeof *n);
        if (!n) return false;
        l->tr = n;
        i = l->n++;
        memset(&l->tr[i], 0, sizeof l->tr[i]);
        snprintf(l->tr[i].src, sizeof l->tr[i].src, "%s", src);
    }
    snprintf(l->tr[i].text, sizeof l->tr[i].text, "%s", text);
    return true;
}

bool st_lang_is_builtin(const char *src) {
    for (int w = 0; w < NWORDS; w++) if (!strcmp(WORDS[w].en, src)) return true;
    return false;
}

int st_lang_fill(st_project *p, int lang) {
    if (lang < 0 || lang >= p->nlang) return 0;
    int k = 0, n = 0, wrote = 0;
    while (k < ST_LANG_READY && strcmp(st_lang_ready[k], p->lang[lang].name)) k++;
    if (k == ST_LANG_READY) return 0;
    st_ltext *t = st_lang_texts(p, &n);
    for (int i = 0; i < n; i++) {
        if (st_lang_get(&p->lang[lang], t[i].src)[0]) continue;
        for (int w = 0; w < NWORDS; w++)
            if (!strcmp(WORDS[w].en, t[i].src) && st_lang_set(&p->lang[lang], t[i].src, WORDS[w].in[k])) { wrote++; break; }
    }
    free(t);
    return wrote;
}

/* ------------------------------------------------------------------ every text */
typedef struct { st_ltext *t; int n, cap; } texts;

static void put(texts *l, const char *src, const char *where, bool builtin) {
    /* spaces round the words ("SCORE ") are the project's layout, not the translator's business: the game keeps them */
    while (*src == ' ') src++;
    size_t len = strlen(src);
    while (len && src[len - 1] == ' ') len--;
    if (!len || len >= ST_DLG_TEXT) return;
    bool letters = false;   /* nothing to translate in "{score}", "???" or "3" */
    bool brace = false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '{') brace = true;
        else if (c == '}') brace = false;
        else if (!brace && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80)) letters = true;
    }
    if (!letters) return;
    for (int i = 0; i < l->n; i++) if (!strncmp(l->t[i].src, src, len) && !l->t[i].src[len]) return;
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        st_ltext *t = realloc(l->t, (size_t)cap * sizeof *t);
        if (!t) return;
        l->t = t;
        l->cap = cap;
    }
    st_ltext *e = &l->t[l->n++];
    memset(e, 0, sizeof *e);
    memcpy(e->src, src, len);
    snprintf(e->where, sizeof e->where, "%s", where);
    e->builtin = builtin;
}

/* words written in Lua: a plain text as the first argument of the functions that show it */
static void put_lua(texts *l, const char *code, const char *where) {
    static const char *const FN[] = { "game.message", "game.say", "game.tr", "game.fill" };
    for (const char *s = code; s && *s; s++) {
        if (s[0] == '-' && s[1] == '-') {   /* a comment: to the end of its line */
            while (*s && *s != '\n') s++;
            if (!*s) break;
            continue;
        }
        if (*s != 'g') continue;
        for (size_t f = 0; f < sizeof FN / sizeof FN[0]; f++) {
            size_t fl = strlen(FN[f]);
            if (strncmp(s, FN[f], fl)) continue;
            const char *c = s + fl;
            while (*c == ' ') c++;
            if (*c == '(') c++;
            while (*c == ' ') c++;
            char q = *c, out[ST_DLG_TEXT];
            size_t o = 0;
            if (q != '"' && q != '\'') break;
            for (c++; *c && *c != q && *c != '\n' && o + 1 < sizeof out; c++) {
                if (*c == '\\' && c[1]) { c++; out[o++] = *c == 'n' ? '\n' : *c; }
                else out[o++] = *c;
            }
            out[o] = 0;
            if (*c != q) break;
            c++;
            while (*c == ' ') c++;
            if (c[0] == '.' && c[1] == '.') break;   /* joined to something: only the whole is known, when it runs */
            put(l, out, where, false);
            break;
        }
    }
}

st_ltext *st_lang_texts(const st_project *p, int *n) {
    texts l = { 0 };
    char w[80];
    const st_card *cards[2] = { &p->title, &p->ending };
    for (int i = 0; i < 2; i++) {
        if (!cards[i]->on) continue;
        const char *nm = i ? "End screen" : "Title screen";
        put(&l, cards[i]->title, nm, false);
        put(&l, cards[i]->line, nm, false);
        if (i || !p->menus.title_menu) put(&l, cards[i]->prompt, nm, false);
    }
    if (p->title.on && p->menus.title_menu)
        for (int i = 0; i < p->menus.nitems; i++) {
            put(&l, p->menus.item[i].text, "Title menu", false);
            if (p->menus.item[i].kind == ST_ITEM_LUA) put_lua(&l, p->menus.item[i].lua, "Title menu");
        }
    for (int i = 0; i < p->ndlg; i++) {
        const st_dialogue *d = &p->dlg[i];
        for (int k = 0; k < d->nlines; k++) {
            snprintf(w, sizeof w, "Dialogue %.30s, line %d", d->name, k + 1);
            put(&l, d->line[k].text, w, false);
        }
        for (int k = 0; k < d->nchoices; k++) {
            snprintf(w, sizeof w, "Dialogue %.30s, choice %d", d->name, k + 1);
            put(&l, d->choice[k].text, w, false);
        }
    }
    for (int i = 0; i < p->ndlg; i++)
        for (int k = 0; k < p->dlg[i].nlines; k++) put(&l, p->dlg[i].line[k].who, "Who is speaking", false);
    for (int i = 0; i < p->nev; i++) {
        const st_event *e = &p->ev[i];
        const char *owner = e->owner_kind == ST_OWN_MAP && e->owner >= 0 && e->owner < p->nmap ? p->map[e->owner].name
                          : e->owner_kind == ST_OWN_OBJECT && e->owner >= 0 && e->owner < p->nobj ? p->obj[e->owner].name
                          : e->owner_kind == ST_OWN_GAME ? "the game" : "a 3D thing";
        snprintf(w, sizeof w, "Event of %.40s", owner);
        for (int k = 0; k < e->nact; k++) {
            if (e->act[k].kind == ST_ACT_MESSAGE) put(&l, e->act[k].text, w, false);
            else if (e->act[k].kind == ST_ACT_LUA) put_lua(&l, e->act[k].text, w);
        }
    }
    for (int i = 0; i < p->nscene; i++) {
        snprintf(w, sizeof w, "Cutscene %.40s", p->scene[i].name);
        for (int k = 0; k < p->scene[i].ncue; k++) {
            const st_cue *c = &p->scene[i].cue[k];
            if (c->kind == ST_CUE_MESSAGE) put(&l, c->text, w, false);
            else if (c->kind == ST_CUE_LUA) put_lua(&l, c->text, w);
        }
    }
    for (int i = 0; i < p->nmap; i++) {
        const st_world *w3 = p->map[i].w3;
        if (!w3) continue;
        snprintf(w, sizeof w, "Sign on %.40s", p->map[i].name);
        for (int k = 0; k < w3->nthing; k++) if (w3->thing[k].role == ST_ROLE_SIGN) put(&l, w3->thing[k].text, w, false);
    }
    for (int i = 0; i < p->nmap; i++) if (p->map[i].show_name || p->menus.saves > 0) put(&l, p->map[i].name, "A map's name", false);
    if (p->hud.custom) {
        for (int i = 0; i < p->hud.n; i++)
            if (p->hud.item[i].kind == ST_HUD_TEXT || p->hud.item[i].kind == ST_HUD_NUMBER) put(&l, p->hud.item[i].text, "HUD", false);
    } else {
        for (int i = 0; i < p->nvar; i++) {   /* the automatic HUD: the variable's name in capitals */
            if (!p->var[i].show) continue;
            char up[ST_NAME_MAX];
            snprintf(up, sizeof up, "%s", p->var[i].name);
            for (char *c = up; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
            put(&l, up, "HUD: a variable", false);
        }
    }
    for (int i = 0; i < p->nscript; i++) {
        snprintf(w, sizeof w, "Script %.40s", p->script[i].name);
        put_lua(&l, p->script[i].code, w);
    }
    if (p->opt.on && p->opt.controls)
        for (int i = 0; i < ST_PAD_COUNT; i++) put(&l, p->opt.does[i], "What a button does", false);
    for (int i = 0; i < NWORDS; i++) if (word_used(p, WORDS[i].when)) put(&l, WORDS[i].en, "Ready-made menus", true);
    *n = l.n;
    return l.t;
}

/* ------------------------------------------------------------------ what can go wrong */
void st_lang_problem(const st_project *p, const char *src, const char *text, char *out, size_t cap) {
    out[0] = 0;
    if (!text[0]) return;
    for (const char *s = strchr(src, '{'); s; s = strchr(s + 1, '{')) {   /* {score} must stay {score} */
        const char *e = strchr(s, '}');
        if (!e) break;
        char name[80];
        snprintf(name, sizeof name, "%.*s", (int)(e - s + 1 < 79 ? e - s + 1 : 79), s);
        if (!strstr(text, name)) { snprintf(out, cap, "%s is missing: write it as it is, the game puts the value there", name); return; }
    }
    for (const char *s = text; *s;) {
        const char *at = s;
        int cp = kb_text_next(&s);
        if (cp == '\n' || (cp >= 32 && cp < 127) || kb_font_ext_index(cp) >= 0) continue;
        snprintf(out, cap, "The console's fonts have no \"%.*s\": it would show as ?", (int)(s - at), at);
        return;
    }
    (void)p;
}

/* ------------------------------------------------------------------ the translator's table */
static void cell(FILE *f, const char *s) {   /* tabs and lines inside a text are written \t and \n */
    bool quote = strchr(s, '"') != NULL;   /* as spreadsheets do: the whole in quotes, the ones inside doubled */
    if (quote) fputc('"', f);
    for (; *s; s++) {
        if (*s == '"') fputc('"', f);
        if (*s == '\n') fputs("\\n", f);
        else if (*s == '\t') fputs("\\t", f);
        else if (*s == '\\') fputs("\\\\", f);
        else fputc(*s, f);
    }
    if (quote) fputc('"', f);
}

bool st_lang_write_table(const st_project *p, const char *path, char *err, int errlen) {
    int n = 0;
    st_ltext *t = st_lang_texts(p, &n);
    FILE *f = fopen(path, "wb");
    if (!f) { snprintf(err, (size_t)errlen, "cannot write %s", path); free(t); return false; }
    fputs("Where\t", f);
    cell(f, p->lang_name);
    for (int i = 0; i < p->nlang; i++) { fputc('\t', f); cell(f, p->lang[i].name); }
    fputc('\n', f);
    for (int k = 0; k < n; k++) {
        cell(f, t[k].where);
        fputc('\t', f);
        cell(f, t[k].src);
        for (int i = 0; i < p->nlang; i++) { fputc('\t', f); cell(f, st_lang_get(&p->lang[i], t[k].src)); }
        fputc('\n', f);
    }
    free(t);
    bool ok = !ferror(f);
    if (fclose(f) != 0) ok = false;
    if (!ok) snprintf(err, (size_t)errlen, "could not write all of %s", path);
    return ok;
}

/* one field of a line, unescaped; spreadsheets put "quotes" round some, doubling the ones inside */
static const char *read_cell(const char *s, char *out, size_t cap) {
    size_t o = 0;
    bool quoted = *s == '"';
    if (quoted) s++;
    while (*s) {
        if (quoted && *s == '"') {
            if (s[1] == '"') s++;
            else { quoted = false; s++; continue; }
        } else if (!quoted && (*s == '\t' || *s == '\n' || (*s == '\r' && (s[1] == '\n' || !s[1])))) break;
        char c = *s++;
        if (c == '\\' && (*s == 'n' || *s == 't' || *s == '\\')) { c = *s == 'n' ? '\n' : *s == 't' ? '\t' : '\\'; s++; }
        if (o + 1 < cap) out[o++] = c;
    }
    while (o && ((unsigned char)out[o - 1] & 0xC0) == 0x80 && o + 1 >= cap) o--;   /* cut: not inside a letter */
    out[o] = 0;
    return s;
}

int st_lang_read_table(st_project *p, const char *path, char *err, int errlen) {
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, (size_t)errlen, "cannot open %s", path); return -1; }
    size_t cap = 4u << 20;
    char *buf = malloc(cap + 1);
    size_t len = buf ? fread(buf, 1, cap, f) : 0;
    bool more = buf && len == cap && fgetc(f) != EOF;
    fclose(f);
    if (!buf || more) { free(buf); snprintf(err, (size_t)errlen, more ? "the table is too big (4 MB at most)" : "out of memory"); return -1; }
    buf[len] = 0;
    if (len >= 2 && (((unsigned char)buf[0] == 0xFF && (unsigned char)buf[1] == 0xFE) || memchr(buf, 0, len))) {
        free(buf);
        snprintf(err, (size_t)errlen, "the table is not UTF-8 text: save it as UTF-8, with tabs between the columns");
        return -1;
    }
    const char *s = buf;
    if (len >= 3 && !memcmp(buf, "\xEF\xBB\xBF", 3)) s += 3;
    int col[64], ncol = 0, src_col = -1, any = 0, changed = 0;
    char v[ST_TR_TEXT], src[ST_DLG_TEXT];
    while (*s && *s != '\n' && *s != '\r') {   /* the first line: which language each column is */
        s = read_cell(s, v, sizeof v);
        if (ncol < 64) {
            col[ncol] = find_lang(p, v);
            if (!strcmp(v, p->lang_name) && src_col < 0) src_col = ncol;
            if (col[ncol] >= 0) any++;
            ncol++;
        }
        if (*s == '\t') { s++; continue; }
        break;
    }
    if (src_col < 0 || !any) {
        free(buf);
        snprintf(err, (size_t)errlen, "the first line must name the columns: %s and at least one of the project's other languages, with tabs between", p->lang_name);
        return -1;
    }
    while (*s) {
        while (*s == '\n' || *s == '\r') s++;
        if (!*s) break;
        const char *line = s;
        src[0] = 0;
        for (int pass = 0; pass < 2; pass++) {   /* the words first, then each translation of them */
            s = line;
            for (int c = 0;; c++) {
                if (pass == 0 && c == src_col) s = read_cell(s, src, sizeof src);
                else {
                    s = read_cell(s, v, sizeof v);
                    if (pass == 1 && c < ncol && col[c] >= 0 && v[0] && src[0] && strcmp(st_lang_get(&p->lang[col[c]], src), v)) {
                        if (!st_lang_set(&p->lang[col[c]], src, v)) { free(buf); snprintf(err, (size_t)errlen, "too many texts"); return -1; }
                        changed++;
                    }
                }
                if (*s != '\t') break;
                s++;
            }
        }
    }
    free(buf);
    return changed;
}
