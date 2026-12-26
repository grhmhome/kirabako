/* Lantern Parade: a rhythm game. The songs are made in the music editor, and so are the steps: each song has two
 * muted tracks, "Easy" and "Hard", whose notes C5, D5, E5 and F5 are the four buttons. One map script reads them
 * (game.song_notes), follows the song (kb.song_beat) and does the rest. */
#include "demos.h"
#include "ex_song.h"

static const char PARADE[] =
"-- The whole game: choosing a song, playing it, the result (World tab, the map's settings, Script).\n"
"-- The steps are notes in the songs' muted tracks \"Easy\" and \"Hard\" (Sound tab): C5 is Left, D5 Down, E5 B and F5 A.\n"
"-- Draw, move or delete notes there and the game changes with them. For a song of your own, make those two tracks\n"
"-- and add its name here:\n"
"local SONGS = { \"Lantern Parade\", \"Firecracker Alley\" }\n"
"local LEVELS = { \"Easy\", \"Hard\" }\n"
"\n"
"local BUTTONS = { \"LEFT\", \"DOWN\", \"B\", \"A\" }\n"
"local FIRST = 72                       -- the note C5: the first lane\n"
"local LANE_X = { 66, 102, 138, 174 }   -- the middle of each lane\n"
"local LINE_Y = 196                     -- where a lantern is on the beat\n"
"local COLOUR = { 2, 3, 3, 2 }\n"
"-- how far off, in seconds, still counts: perfect, good, late\n"
"local PERFECT, GOOD, OK = 0.045, 0.085, 0.125\n"
"local AUTO = false                     -- true: the game plays itself (to hear your steps)\n"
"\n"
"local state, choice, level, t, offset = \"choose\", 1, 1, 0, 0\n"
"local steps, beat, bpm, score, combo, best, life, counts, words, words_t, glow, paused_at, length\n"
"local records = {}                     -- the best result of each song and level, until the game is switched off\n"
"\n"
"function on_start()\n"
"  state, t = \"choose\", 0\n"
"  game.music(nil)\n"
"end\n"
"\n"
"local function start_song()\n"
"  local name = SONGS[choice]\n"
"  steps = {}\n"
"  for _, n in ipairs(game.song_notes(name, LEVELS[level]) or {}) do\n"
"    local lane = n.pitch - FIRST       -- C5 D5 E5 F5 are 0, 2, 4, 5 above C5\n"
"    lane = ({ [0] = 1, [2] = 2, [4] = 3, [5] = 4 })[lane]\n"
"    if lane then steps[#steps + 1] = { beat = n.beat, lane = lane } end\n"
"  end\n"
"  score, combo, best, life, counts = 0, 0, 0, 60, { perfect = 0, good = 0, ok = 0, miss = 0 }\n"
"  words, words_t, glow = \"\", 0, { 0, 0, 0, 0 }\n"
"  game.music(nil)\n"
"  game.music(name)\n"
"  bpm, beat, state, t = kb.song_tempo(), 0, \"play\", 0\n"
"  length = #steps > 0 and steps[#steps].beat + 4 or 8\n"
"  game.log(\"parade: \" .. name .. \", \" .. LEVELS[level] .. \", \" .. #steps .. \" steps\")\n"
"end\n"
"\n"
"local function say(w) words, words_t = w, t end\n"
"\n"
"local function judge(step, off)        -- off: seconds early or late\n"
"  step.done = true\n"
"  off = math.abs(off)\n"
"  if off <= PERFECT then\n"
"    counts.perfect, score, life = counts.perfect + 1, score + 100 + math.min(combo, 50), life + 2\n"
"    say(\"PERFECT\")\n"
"  elseif off <= GOOD then\n"
"    counts.good, score, life = counts.good + 1, score + 60 + math.min(combo, 50) // 2, life + 1\n"
"    say(\"GOOD\")\n"
"  else\n"
"    counts.ok, score = counts.ok + 1, score + 25\n"
"    say(\"OK\")\n"
"  end\n"
"  combo = combo + 1\n"
"  best, life = math.max(best, combo), math.min(100, life)\n"
"  glow[step.lane] = 1\n"
"end\n"
"\n"
"local function miss()\n"
"  counts.miss, combo, life = counts.miss + 1, 0, life - (level == 1 and 4 or 6)\n"
"  say(\"MISS\")\n"
"end\n"
"\n"
"local function finish_song(won)\n"
"  local n = math.max(1, #steps)\n"
"  local percent = (counts.perfect * 100 + counts.good * 70 + counts.ok * 35) // n\n"
"  local grade = not won and \"F\" or percent >= 95 and \"S\" or percent >= 85 and \"A\" or percent >= 70 and \"B\" or \"C\"\n"
"  local key = SONGS[choice] .. level\n"
"  state, t = \"result\", 0\n"
"  result = { won = won, percent = percent, grade = grade, record = won and score > (records[key] or 0) }\n"
"  if result.record then records[key] = score end\n"
"  if won then game.add_score(score) end\n"
"  game.music(nil)\n"
"  game.sound(won and \"cheer\" or \"fail\")\n"
"  game.log(string.format(\"parade: %s, grade %s, %d%%, best run %d, missed %d\", won and \"through\" or \"out\", grade, percent, best, counts.miss))\n"
"end\n"
"\n"
"local function play()\n"
"  if kb.btnp(\"START\") then              -- a pause: the song stops too, and goes on from the same place\n"
"    paused_at, state = beat, \"pause\"\n"
"    game.music(nil)\n"
"    return\n"
"  end\n"
"  -- the song's own clock moves in small jumps (a sound buffer at a time): go on evenly, and lean towards it\n"
"  beat = beat + bpm / 60 / 60\n"
"  local real = kb.song_beat()\n"
"  if real then\n"
"    local d = real - beat\n"
"    if math.abs(d) > 0.5 then beat = real else beat = beat + d * 0.1 end\n"
"  end\n"
"  local now = beat - offset / 1000 * bpm / 60\n"
"  local to_seconds = 60 / bpm\n"
"  for lane, button in ipairs(BUTTONS) do\n"
"    local pressed = kb.btnp(button)\n"
"    local nearest, off\n"
"    for _, s in ipairs(steps) do\n"
"      if not s.done and s.lane == lane then\n"
"        local d = (s.beat - now) * to_seconds\n"
"        if d < -OK then\n"
"          s.done = true\n"
"          miss()\n"
"        elseif d <= OK then\n"
"          if not off or math.abs(d) < math.abs(off) then nearest, off = s, d end\n"
"        else\n"
"          break                          -- the rest come later\n"
"        end\n"
"      end\n"
"    end\n"
"    if AUTO then pressed = nearest and off <= 0 end\n"
"    if pressed then\n"
"      if nearest then judge(nearest, off) else glow[lane] = 0.4 end\n"
"    end\n"
"    glow[lane] = math.max(0, glow[lane] - 0.06)\n"
"  end\n"
"  if life <= 0 then finish_song(false)\n"
"  elseif now > length then finish_song(true) end\n"
"end\n"
"\n"
"function on_update()\n"
"  t = t + 1 / 60\n"
"  if state == \"choose\" then\n"
"    local n = #SONGS + 1                 -- the songs, then Finish\n"
"    if kb.btnp(\"UP\") then choice = (choice - 2) % n + 1 game.sound(\"tick\") end\n"
"    if kb.btnp(\"DOWN\") then choice = choice % n + 1 game.sound(\"tick\") end\n"
"    if kb.btnp(\"LEFT\") or kb.btnp(\"RIGHT\") then level = 3 - level game.sound(\"tick\") end\n"
"    if kb.btnrep(\"L\") then offset = math.max(-150, offset - 5) end\n"
"    if kb.btnrep(\"R\") then offset = math.min(150, offset + 5) end\n"
"    if t > 0.2 and (kb.btnp(\"A\") or kb.btnp(\"START\")) then\n"
"      if choice > #SONGS then game.win() else start_song() end\n"
"    end\n"
"  elseif state == \"play\" then\n"
"    play()\n"
"  elseif state == \"pause\" then\n"
"    if kb.btnp(\"START\") or kb.btnp(\"A\") then\n"
"      game.music(SONGS[choice])\n"
"      kb.song_jump(math.max(0, paused_at - 2))   -- two beats back, to find the rhythm again\n"
"      beat, state = math.max(0, paused_at - 2), \"play\"\n"
"    elseif kb.btnp(\"B\") then\n"
"      state, t = \"choose\", 0\n"
"    end\n"
"  elseif t > 1 and (kb.btnp(\"A\") or kb.btnp(\"START\")) then\n"
"    state, t = \"choose\", 0\n"
"  end\n"
"end\n"
"\n"
"-- ---------------------------------------------------------------- drawing\n"
"local ICON = { \"\\x82\", \"\\x81\", \"B\", \"A\" }   -- (the console's font has arrows for the pad)\n"
"\n"
"local function bounce()                -- 1 on the beat, falling to 0 before the next\n"
"  local b = state == \"play\" and beat or t * 2\n"
"  return 1 - b % 1\n"
"end\n"
"\n"
"function on_draw()                     -- behind the words: the band under the lanterns' string\n"
"  local up = math.floor(bounce() * 3)\n"
"  for i, who in ipairs({ \"drummer\", \"flute\", \"drummer\", \"flute\" }) do\n"
"    local x = ({ 12, 26, 214, 228 })[i]\n"
"    game.draw_sprite(who, \"play\", x - 8, 182 - (i % 2 == 0 and up or 3 - up))\n"
"  end\n"
"end\n"
"\n"
"local function draw_play()\n"
"  -- the road the lanterns come down\n"
"  kb.rectfill(46, 0, 148, 240, 0)\n"
"  for i = 0, 4 do kb.line(48 + i * 36, 0, 48 + i * 36, 239, 1) end\n"
"  local now = beat - offset / 1000 * bpm / 60\n"
"  for b = math.floor(now), math.floor(now) + 5 do   -- a faint line on each beat\n"
"    local y = math.floor(LINE_Y - (b - now) * 48)\n"
"    if y > 0 and y < 236 then kb.line(48, y, 191, y, 1) end\n"
"  end\n"
"  for lane, x in ipairs(LANE_X) do\n"
"    if glow[lane] > 0 then\n"
"      kb.fillp(kb.dither(math.floor(16 - glow[lane] * 14)), 0)\n"
"      kb.rectfill(x - 17, 100, 35, LINE_Y - 100, COLOUR[lane])\n"
"      kb.fillp()\n"
"    end\n"
"    kb.circfill(x, LINE_Y, 13, 1)\n"
"    kb.circ(x, LINE_Y, 13 + math.floor(glow[lane] * 4), glow[lane] > 0 and 4 or 2)\n"
"    kb.textc(ICON[lane], x + 1, LINE_Y - 3, 4)\n"
"  end\n"
"  for _, s in ipairs(steps) do\n"
"    if not s.done then\n"
"      local y = LINE_Y - (s.beat - now) * 48\n"
"      if y < -16 then break end\n"
"      game.draw_sprite(COLOUR[s.lane] == 2 and \"lantern a\" or \"lantern b\", \"play\", LANE_X[s.lane] - 10, y - 11)\n"
"    end\n"
"  end\n"
"  -- the score, the run and how much light is left\n"
"  kb.text(\"SCORE\", 4, 6, 4)\n"
"  kb.text(tostring(score), 4, 16, 3)\n"
"  if combo > 3 then\n"
"    kb.text(\"RUN\", 200, 6, 4)\n"
"    kb.text(tostring(combo), 200, 16, 3, 2)\n"
"  end\n"
"  kb.rect(198, 40, 10, 82, 4)\n"
"  local h = math.floor(life * 0.8)\n"
"  kb.rectfill(199, 41 + 80 - h, 8, h, life < 25 and math.floor(t * 6) % 2 == 0 and 4 or 3)\n"
"  if t - words_t < 0.5 and words ~= \"\" then\n"
"    local y = 150 - math.floor((t - words_t) * 16)\n"
"    kb.textc(words, 121, y + 1, 0, 2)\n"
"    kb.textc(words, 120, y, words == \"MISS\" and 2 or 4, 2)\n"
"  end\n"
"end\n"
"\n"
"function on_hud()\n"
"  if state == \"choose\" then\n"
"    game.box(30, 56, 180, 112)\n"
"    kb.textc(\"CHOOSE A SONG\", 120, 64, 3)\n"
"    for i = 1, #SONGS + 1 do\n"
"      local y = 66 + i * 14\n"
"      local on = i == choice\n"
"      kb.text((on and \"> \" or \"  \") .. (SONGS[i] or \"Finish\"), 38, y, on and 4 or 2)\n"
"      local r = records[(SONGS[i] or \"\") .. level]\n"
"      if r then kb.text(tostring(r), 172, y, 3) end\n"
"    end\n"
"    kb.textc(\"\\x82 \" .. LEVELS[level] .. \" \\x83\", 120, 130, 4)\n"
"    kb.textc(\"L / R timing: \" .. (offset > 0 and \"+\" or \"\") .. offset .. \" ms\", 120, 148, 2)\n"
"  elseif state == \"play\" or state == \"pause\" then\n"
"    draw_play()\n"
"    if state == \"pause\" then\n"
"      game.box(50, 90, 140, 50)\n"
"      kb.textc(\"PAUSED\", 120, 98, 3)\n"
"      kb.textc(\"A: go on\", 120, 112, 4)\n"
"      kb.textc(\"B: another song\", 120, 124, 4)\n"
"    end\n"
"  else\n"
"    game.box(40, 40, 160, 150)\n"
"    kb.textc(result.won and \"WELL PLAYED!\" or \"THE LANTERNS WENT OUT\", 120, 50, 3)\n"
"    kb.textc(result.grade, 122, 68, 4, 5)\n"
"    kb.textc(result.percent .. \"%   SCORE \" .. score, 120, 116, 4)\n"
"    kb.textc(\"perfect \" .. counts.perfect .. \"  good \" .. counts.good, 120, 132, 2)\n"
"    kb.textc(\"ok \" .. counts.ok .. \"  missed \" .. counts.miss, 120, 142, 2)\n"
"    kb.textc(\"longest run \" .. best, 120, 152, 2)\n"
"    if result.record then kb.textc(\"A NEW RECORD!\", 120, 164, 3) end\n"
"    if t > 1 then kb.textc(\"PRESS A\", 120, 178, 4) end\n"
"  end\n"
"end\n";

/* ------------------------------------------------------------------ pictures */
static void street(uint8_t *px, int w, int h, int frame) {   /* the night street behind everything */
    (void)frame;
    ex_rect(px, w, h, 0, 0, w, h, 0);
    for (int i = 0; i < 70; i++) ex_pset(px, w, h, (i * 97 + i * i * 13) % w, (i * 61 + i * i * 7) % 110, i % 5 ? 2 : 4);
    ex_disc(px, w, h, 196, 34, 16, 4);
    ex_disc(px, w, h, 203, 29, 14, 0);
    static const int house[7][3] = { { 0, 44, 90 }, { 40, 36, 74 }, { 72, 50, 104 }, { 118, 34, 82 }, { 148, 40, 96 }, { 184, 30, 78 }, { 210, 34, 100 } };
    for (int i = 0; i < 7; i++) {
        int x = house[i][0], hw = house[i][1], top = 206 - house[i][2];
        ex_rect(px, w, h, x, top, hw, house[i][2], 1);
        for (int k = 0; k < 10; k++) ex_rect(px, w, h, x - 5 + k, top - k, hw + 10 - 2 * k, 1, k == 0 ? 2 : 0);   /* a curved-looking roof */
        for (int k = 0; k < 9; k++) ex_rect(px, w, h, x - 4 + k, top - 1 - k, hw + 8 - 2 * k, 1, k % 3 == 2 ? 2 : 1);
        for (int wy = top + 12; wy < 190; wy += 22)
            for (int wx = x + 6; wx + 9 < x + hw; wx += 15) {
                int lit = (wx * 7 + wy * 3 + i) % 5;
                ex_rect(px, w, h, wx, wy, 9, 11, lit < 3 ? 3 : 0);
                ex_rect(px, w, h, wx + 4, wy, 1, 11, 1);
                ex_rect(px, w, h, wx, wy + 5, 9, 1, 1);
            }
    }
    ex_rect(px, w, h, 0, 206, w, 34, 2);
    for (int y = 0; y < 34; y++) for (int x = 0; x < w; x++) if ((x + y) % 2 == 0 || y > 22) ex_pset(px, w, h, x, 206 + y, 1);
    for (int x = 0; x < w; x++) {   /* two strings of lanterns across it */
        int a = 96 + (x % 80 - 40) * (x % 80 - 40) / -90 + 18;
        ex_pset(px, w, h, x, a, 2);
        if (x % 20 == 10) { ex_rect(px, w, h, x - 3, a + 2, 7, 7, 3); ex_rect(px, w, h, x - 1, a + 1, 3, 9, 4); }
    }
}
static void lantern(uint8_t *px, int w, int h, int light, int frame) {
    ex_rect(px, w, h, w / 2 - 3, 0, 6, 2, 4);
    ex_disc(px, w, h, w / 2, h / 2 - 1, 8, light);
    for (int y = 3; y < h - 5; y++) { ex_pset(px, w, h, w / 2 - 4, y, 4); ex_pset(px, w, h, w / 2 + 4, y, 4); }
    ex_disc(px, w, h, w / 2, h / 2 - 1, frame ? 4 : 3, 4);
    ex_rect(px, w, h, w / 2 - 3, h - 5, 6, 2, 4);
    ex_rect(px, w, h, w / 2 + (frame ? 0 : -1), h - 3, 1, 3, light);
}
static void lantern_a(uint8_t *px, int w, int h, int f) { lantern(px, w, h, 2, f); }
static void lantern_b(uint8_t *px, int w, int h, int f) { lantern(px, w, h, 3, f); }
static void person(uint8_t *px, int w, int h, int coat, int frame, bool drum) {
    ex_disc(px, w, h, 8, 6, 4, 4);
    ex_rect(px, w, h, 4, 1, 9, 3, 1);
    ex_rect(px, w, h, 6, 5, 1, 2, 0);
    ex_rect(px, w, h, 10, 5, 1, 2, 0);
    ex_rect(px, w, h, 4, 10, 9, 9, coat);
    ex_rect(px, w, h, 5, 19, 3, 5, 0);
    ex_rect(px, w, h, 9, 19, 3, 5, 0);
    if (drum) {
        ex_rect(px, w, h, 3, 13, 11, 6, 4);
        ex_rect(px, w, h, 3, 15, 11, 1, 1);
        ex_rect(px, w, h, frame ? 1 : 3, frame ? 7 : 10, 1, 4, 4);
        ex_rect(px, w, h, frame ? 13 : 15, frame ? 10 : 7, 1, 4, 4);
    } else {
        ex_rect(px, w, h, 7, 8 + frame, 9, 1, 2);
        ex_rect(px, w, h, 11, 9 + frame, 1, 3, 4);
    }
}
static void drummer(uint8_t *px, int w, int h, int f) { person(px, w, h, 3, f, true); }
static void flute(uint8_t *px, int w, int h, int f) { person(px, w, h, 2, f, false); }

/* ------------------------------------------------------------------ songs */
/* the steps: the tune's notes, each on the lane that goes up and down as it does; Easy has only those on a beat */
static void add_steps(st_song *s) {
    int easy = st_song_add_track(s, "Easy", ST_SRC_SINE), hard = st_song_add_track(s, "Hard", ST_SRC_SINE);
    if (easy < 0 || hard < 0) ex_die("no room for the steps");
    s->track[easy].mute = s->track[hard].mute = true;
    static const int key[4] = { 72, 74, 76, 77 };
    for (int k = 0; k < 2; k++) {
        st_strack *to = &s->track[k ? hard : easy];
        const st_strack *lead = &s->track[0];
        int lane = 1, last = -1, same = 0, last_at = -EX_BAR;
        for (int i = 0; i < lead->nnotes; i++) {
            const st_snote *n = &lead->notes[i];
            if (!k && (n->start % ST_SONG_PPQ || n->start - last_at < ST_SONG_PPQ)) continue;
            if (last >= 0 && n->pitch != last) {
                int up = n->pitch > last ? 1 : -1, far = abs(n->pitch - last) > 4 ? 2 : 1;
                lane += up * far;
                if (lane > 3) lane = lane - 4;   /* past the edge: from the other side, so it never sticks there */
                if (lane < 0) lane = lane + 4;
                same = 0;
            } else if (++same > 2) { lane = (lane + 1) % 4; same = 0; }
            last = n->pitch;
            last_at = n->start;
            if (st_song_add_note(to, n->start, ST_SONG_PPQ / 4, key[lane], 100) < 0) ex_die("a step that does not fit");
        }
    }
}

static void song(st_project *p, const char *name, int bpm, const char *const a[8], const char *const b[8], const ex_chord ca[8], const ex_chord cb[8], int style) {
    st_song *s = ex_song(p, name, bpm, 28, false);
    ex_backing(s, style);
    for (int bar = 0; bar < 2; bar++) ex_backing_bar(s, bar, ca[bar], style, bar == 1);   /* two bars to find the beat */
    for (int part = 0; part < 3; part++)
        for (int i = 0; i < 8; i++) {
            int bar = 2 + part * 8 + i;
            ex_line(&s->track[0], bar, part == 1 ? b[i] : a[i]);
            ex_backing_bar(s, bar, part == 1 ? cb[i] : ca[i], style, i == 7);
        }
    ex_backing_bar(s, 26, ca[7], style, false);
    st_song_add_note(&s->track[1], 27 * EX_BAR, EX_BAR / 2, ca[7].root - 12, 110);
    st_song_add_note(&s->track[2], 27 * EX_BAR, EX_BAR / 2, ca[7].root + 12, 100);
    s->nmarkers = 3;
    static const char *const MARK[3] = { "verse", "chorus", "last time" };
    for (int i = 0; i < 3; i++) { snprintf(s->marker[i].name, ST_NAME_MAX, "%s", MARK[i]); s->marker[i].tick = (2 + i * 8) * EX_BAR; }
    add_steps(s);
}

void make_parade(const char *dir) {
    st_project p;
    st_project_init(&p, "Lantern Parade");
    snprintf(p.description, sizeof p.description, "A rhythm game: press the four buttons as the lanterns reach the line. Two songs, two levels; the steps are drawn in the music editor.");
    static const uint32_t NIGHT[5] = { 0x141029, 0x3A2C5E, 0xC7446B, 0xF79A4B, 0xFFF1CF };
    snprintf(p.pal[0].name, ST_NAME_MAX, "Lantern light");
    memcpy(p.pal[0].c, NIGHT, sizeof NIGHT);
    int bg = ex_picture(&p, "street", 240, 240, 1, 1, street);
    p.spr[bg].ox = p.spr[bg].oy = 0;
    int la = ex_picture(&p, "lantern a", 20, 22, 2, 4, lantern_a);
    ex_picture(&p, "lantern b", 20, 22, 2, 4, lantern_b);
    ex_picture(&p, "drummer", 17, 24, 2, 4, drummer);
    ex_picture(&p, "flute", 17, 24, 2, 4, flute);
    (void)la;
    if (st_project_add_tileset(&p, "nothing", 16) < 0) ex_die("cannot add the tile set");
    int m = st_project_add_map(&p, "The parade", 15, 15, 0);
    if (m < 0) ex_die("cannot add the map");
    int o = ex_object(&p, "street", ST_BEH_NONE, bg, "still", "", "");
    if (st_map_add_instance(&p.map[m], o, 0, 0) < 0) ex_die("cannot put the street down");
    snprintf(p.map[m].script, ST_NAME_MAX, "parade");
    ex_script(&p, "parade", PARADE);

    ex_effect(&p, "tick", ST_WAVE_SQUARE, 880, 880, 0, 10, 40, 25, 0, 0, 0, 0, 25);
    ex_effect(&p, "cheer", ST_WAVE_SQUARE, 523, 523, 2, 200, 600, 25, 4, 60, 7, 160, 45);
    ex_effect(&p, "fail", ST_WAVE_TRIANGLE, 300, 90, 2, 100, 500, 50, 8, 60, 0, 0, 50);

    static const char *const PA[8] = { "A4:2 C5:1 D5:1 E5:2 D5:1 C5:1", "A4:2 C5:2 F4:2 A4:2", "G4:2 B4:1 D5:1 G5:2 E5:1 D5:1", "E5:4 -:2 E5:1 G5:1",
                                       "A5:2 G5:1 E5:1 D5:2 E5:1 G5:1", "F5:2 E5:1 D5:1 C5:2 A4:2", "B4:1 D5:1 G4:2 B4:2 D5:1 E5:1", "A4:6 -:2" };
    static const char *const PB[8] = { "C5:1 C5:1 E5:2 G5:2 E5:2", "D5:1 D5:1 G5:2 B5:2 G5:2", "C5:1 E5:1 A5:2 G5:1 E5:1 C5:2", "D5:2 C5:1 A4:1 F4:2 A4:2",
                                       "C5:1 C5:1 E5:2 G5:1 A5:1 G5:2", "B5:2 A5:1 G5:1 D5:2 G5:2", "A5:1 G5:1 F5:2 E5:1 D5:1 C5:2", "B4:2 D5:2 E5:4" };
    static const ex_chord PCA[8] = { { 45, true }, { 41, false }, { 43, false }, { 45, true }, { 45, true }, { 41, false }, { 43, false }, { 45, true } };
    static const ex_chord PCB[8] = { { 48, false }, { 43, false }, { 45, true }, { 41, false }, { 48, false }, { 43, false }, { 41, false }, { 40, false } };
    song(&p, "Lantern Parade", 120, PA, PB, PCA, PCB, 0);
    static const char *const FA[8] = { "E5:1 E5:1 G5:1 E5:1 B4:2 D5:2", "E5:1 E5:1 G5:1 A5:1 B5:2 A5:2", "G5:1 F#5:1 E5:1 D5:1 C5:2 E5:2", "D5:1 E5:1 F#5:1 D5:1 B4:4",
                                       "E5:1 E5:1 G5:1 E5:1 B4:2 D5:2", "E5:1 G5:1 B5:1 G5:1 C6:2 B5:2", "A5:1 G5:1 F#5:1 E5:1 D5:1 E5:1 F#5:2", "E5:2 B4:1 B4:1 E5:4" };
    static const char *const FB[8] = { "C5:2 E5:1 G5:1 C6:2 G5:2", "D5:2 F#5:1 A5:1 D6:2 A5:2", "B4:1 D5:1 G5:1 B5:1 A5:1 G5:1 D5:2", "E5:2 G5:2 B5:4",
                                       "C5:2 E5:1 G5:1 C6:2 G5:2", "D5:2 F#5:1 A5:1 D6:2 A5:2", "E6:1 D6:1 B5:1 A5:1 G5:1 F#5:1 E5:2", "D5:1 F#5:1 B5:2 B4:4" };
    static const ex_chord FCA[8] = { { 40, true }, { 40, true }, { 48, false }, { 47, true }, { 40, true }, { 48, false }, { 50, false }, { 40, true } };
    static const ex_chord FCB[8] = { { 48, false }, { 50, false }, { 43, false }, { 40, true }, { 48, false }, { 50, false }, { 40, true }, { 47, false } };
    song(&p, "Firecracker Alley", 156, FA, FB, FCA, FCB, 1);

    int d = st_project_add_dialogue(&p, "How to play");
    if (d < 0) ex_die("cannot add the help");
    static const char *const HELP[] = {
        "Lanterns come down four lanes: Left, Down, B and A. Press a lane's button as its lantern reaches the line.",
        "Every one you catch keeps the parade alight. Miss too many and the lanterns go out.",
        "If the beat feels early or late on your screen, change the timing with L and R when you choose a song.",
    };
    for (int i = 0; i < 3; i++) {
        if (i) st_dialogue_add_line(&p.dlg[d], i - 1);
        snprintf(p.dlg[d].line[i].text, ST_DLG_TEXT, "%s", HELP[i]);
    }
    p.look.box = ST_BOX_DOUBLE;
    p.look.accent = 3;
    ex_card(&p.title, "LANTERN PARADE", "Follow the beat", "", la, "play", 4, 0, 0, 4, false, "");
    ex_card(&p.ending, "GOOD NIGHT!", "The parade is over", "Press A to play again", la, "play", 4, 0, 0, 4, true, "");
    p.menus.title_menu = true;
    p.menus.nitems = 0;
    snprintf(p.menus.item[st_menus_add_item(&p.menus, ST_ITEM_NEW)].text, ST_TEXT_MAX, "Play");
    int help = st_menus_add_item(&p.menus, ST_ITEM_DIALOGUE);
    snprintf(p.menus.item[help].ref, ST_NAME_MAX, "How to play");
    st_menus_add_item(&p.menus, ST_ITEM_SETTINGS);
    p.menus.pause = false;      /* the script has its own: the song must stop too */
    p.opt.speed = false;        /* a song cannot wait for a slower game */
    p.hud.custom = true;
    static const char *const DOES[ST_PAD_COUNT] = { "Lane 4", "Lane 3", "", "", "", "Pause", "" };
    for (int i = 0; i < ST_PAD_COUNT; i++) snprintf(p.opt.does[i], ST_NAME_MAX, "%s", DOES[i]);
    st_project_icon_from_sprite(&p, la, 0);
    ex_save(&p, dir);
}
