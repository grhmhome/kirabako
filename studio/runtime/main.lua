-- Kirabako Studio game runtime. Every game exported by Kirabako Studio runs this file; the game itself is the
-- data in game.lua (made by the Studio) plus the project's scripts. Engine API: docs/LUA_API.md.
--
-- What it does: loads the maps (three layers, collision on the main one), the sprites and the placed objects;
-- runs the ready-made behaviours (platformer / top-down player, patrol / chaser enemies, collectibles, hazards,
-- scenery); handles the built-in tile flags (one-way, ladder, water, hazard, slippery, bouncy, breakable, goal);
-- calls custom tile flags' Lua (on_touch / on_stand / on_leave) and objects' own scripts (on_start / on_update /
-- on_touch, on_hurt, on_draw, on_hud), all with a small `game` API; runs the visual events (events.lua, made by the Studio), keeps the
-- variables, and shows the title screen before the first map and the end screen after the last one.

local G = require("game")
local DT = 1 / 60
local SCREEN = 240

local S = {}            -- the running game
local images = {}       -- path -> image (loaded once)
local flag_env = {}     -- custom flag name -> its script's environment
local type_env = {}     -- object type index -> its script's environment (one per type, shared by its copies)

local function img(path)
  if not images[path] then images[path] = kb.image(path) end
  return images[path]
end

-- ---------------------------------------------------------------- sprites and tiles
local sprites = {}
for i, s in ipairs(G.sprites) do
  sprites[i] = { def = s, sheet = kb.sheet(img(s.file), s.w, s.h) }
end
local tilesets = {}
for i, t in ipairs(G.tilesets) do
  tilesets[i] = { def = t, sheet = kb.sheet(img(t.file), t.size, t.size) }
end

local function anim_frame(spr, name, t)
  local a = name and name ~= "" and spr.def.anims[name]
  if not a then return 0 end
  local step = math.floor(t * a.fps)
  if a.loop then return a.first + step % a.count end
  return a.first + math.min(step, a.count - 1)
end

-- ---------------------------------------------------------------- custom flags
local game = {}         -- the API custom flag scripts see

-- draws one of the project's sprites (by name) with an animation (by name) or a frame number
function game.draw_sprite(name, anim, x, y, flip, scale)
  for _, spr in ipairs(sprites) do
    if spr.def.name == name then
      local n = type(anim) == "number" and anim or anim_frame(spr, anim, kb.time())
      if scale and scale > 1 then
        local im = img(spr.def.file)
        local cols = math.max(1, im:width() // spr.def.w)
        im:scaled((n % cols) * spr.def.w, (n // cols) * spr.def.h, spr.def.w, spr.def.h, math.floor(x), math.floor(y),
                  spr.def.w * scale, spr.def.h * scale)
      else
        spr.sheet:draw(n, math.floor(x), math.floor(y), flip)
      end
      return true
    end
  end
  return false
end

-- A, unless it was used this frame to talk to someone (so talking does not also jump)
local function pressed_a() return kb.btnp("A") and S.ate_a ~= kb.frame() end

-- ---------------------------------------------------------------- the player's choices: language, controls, comfort
-- What the game's Settings menu changes (Studio: Player settings, Languages). P.set holds the choices, kept with the
-- saved games. The clock, the buttons and the palette go through here, so everything else (and every script) follows
-- without knowing: kb.time and kb.frame stand still in the frames a slowed game skips, and kb.btn("A") asks for the
-- button the player put A on.
local P = { set = { lang = "", speed = 100, contrast = false, calm = false, instant = false, longer = false, keys = {} },
            ticks = 0, owed = 0, raw = { btn = kb.btn, btnp = kb.btnp, btnr = kb.btnr, btnrep = kb.btnrep, palette = kb.palette },
            pads = { "A", "B", "C", "L", "R", "START", "SELECT", "UP", "DOWN", "LEFT", "RIGHT" }, down = {}, up = {} }
P.has = G.options or G.langs

function kb.frame() return P.ticks end
function kb.time() return P.ticks / 60 end
do
  local function button(b)
    local keys = P.set.keys
    if next(keys) and type(b) == "string" then return keys[string.upper(b)] or b end
    return b
  end
  function kb.btn(b) return P.raw.btn(button(b)) end
  function kb.btnrep(b) return P.raw.btnrep(button(b)) end
  function kb.btnp(b) b = button(b) return P.raw.btnp(b) or P.down[b] == true end   -- (or in a frame that was skipped)
  function kb.btnr(b) b = button(b) return P.raw.btnr(b) or P.up[b] == true end
end

-- whether the game runs this frame: at 50% every other one, at 75% three in four. Menus and talks keep their speed.
function P.runs()
  local slow = P.set.speed < 100 and S.mode == "play" and not (S.menu or S.talk or S.won)
  if slow then
    P.owed = P.owed + P.set.speed
    if P.owed < 100 then
      for _, b in ipairs(P.pads) do   -- a press in a frame that is skipped counts in the next one
        if P.raw.btnp(b) then P.down[b] = true end
        if P.raw.btnr(b) then P.up[b] = true end
      end
      return false
    end
    P.owed = P.owed - 100
  end
  P.ticks = P.ticks + 1
  return true
end
function P.ran() if next(P.down) or next(P.up) then P.down, P.up = {}, {} end end

-- the words in the language chosen; words without a translation stay as they are. Spaces round them are layout.
local function T(text)
  local words = P.words
  if not words then return text end
  local known = words[text]
  if known then return known end
  if type(text) ~= "string" then return text end
  local before, inner, after = text:match("^( *)(.-)( *)$")
  known = words[inner]
  local out = known and before .. known .. after or text
  if known then words[text] = out end   -- found at once the next time
  return out
end

function P.use_lang(name)
  P.words, P.lang = nil, G.langs and G.langs.base or ""
  for _, l in ipairs(G.langs or {}) do if l.name == name then P.words, P.lang = l.words, l.name end end
end

-- text in the player's language (words listed on the Studio's Languages page), and which language that is
function game.tr(text) return T(tostring(text)) end
function game.language() return P.lang or "" end

local function message(text, seconds)
  S.msg, S.msg_until = T(tostring(text)), kb.time() + (seconds or 2) * (P.set.longer and 2.5 or 1)
  if G.debug then kb.log("studio: message " .. S.msg) end
end

local function script_error(where, err)
  local text = where .. ": " .. tostring(err)
  kb.log(text)
  message(text, 6)
end

-- variables: whole numbers kept for the whole game ("score" is the score)
S.vars = {}
function game.var(name)
  if name == "score" then return S.score or 0 end
  return S.vars[name] or 0
end
function game.set_var(name, v)
  if name == "score" then S.score = math.floor(v) else S.vars[name] = math.floor(v) end
end
function game.add_var(name, n) game.set_var(name, game.var(name) + (n or 1)) end

-- "{score} seeds" -> "12 seeds": {name} is replaced by the score or a variable
function game.fill(text)
  return (string.gsub(T(tostring(text)), "{([%w_ %-]+)}", function(n)
    if n == "score" or S.vars[n] ~= nil then return tostring(game.var(n)) end
  end))
end

-- the built-in sounds, made with the synthesiser
local SOUNDS = {
  jump = function() kb.sweep("square", 300, 620, 0.12, 0.35):play() end,
  coin = function() kb.sweep("triangle", 880, 1760, 0.1, 0.35):play() end,
  hit = function() kb.tone("noise", 220, 0.15, 0.4):play() end,
  ["power-up"] = function() kb.sweep("square", 300, 1200, 0.4, 0.35):play() end,
  explosion = function() kb.tone("noise", 90, 0.5, 0.5):play() end,
  blip = function() kb.tone("square", 660, 0.05, 0.3):play() end,
  door = function() kb.sweep("triangle", 220, 440, 0.3, 0.4):play() end,
  thunder = function() kb.tone("noise", 50, 0.9, 0.5):play() end,
}
-- the project's own sounds (effects, tunes and audio files the Studio made into WAV files), loaded once
local loaded = {}
local function project_sound(name)
  local path = G.sounds and G.sounds[name]
  if not path then return nil end
  if loaded[name] == nil then
    local ok, snd = pcall(kb.sound, path)
    loaded[name] = ok and snd or false
    if not ok then script_error("sound " .. name, snd) end
    local lp = G.loops and G.loops[name]   -- music that repeats one part after an intro
    if ok and lp then pcall(snd.loop, snd, lp[1], math.min(lp[2], snd:length())) end
  end
  return loaded[name] or nil
end

-- the game's own moments (jump, collect, hurt, stomp, bounce, break, next map, win, start) use the project's
-- sound of that name when there is one, and the console's beep otherwise
local function cue(name, beep)
  local snd = project_sound(name)
  if snd then snd:play() else beep() end
end

-- the project's songs (made in the Studio's music editor: notes the engine plays), loaded once
local loaded_songs = {}
local function project_song(name)
  local path = G.songs and G.songs[name]
  if not path then return nil end
  if loaded_songs[name] == nil then
    local ok, song = pcall(kb.song, path)
    loaded_songs[name] = ok and song or false
    if not ok then script_error("song " .. name, song) end
  end
  return loaded_songs[name] or nil
end

-- plays one of the project's sounds by name, or a built-in one (a song plays as the music)
function game.sound(name)
  if project_song(name) then game.music(name) return end
  local snd = project_sound(name)
  if snd then snd:play() return end
  local f = SOUNDS[name]
  if f then f() end
end

-- the notes of one track of a song (its name or number): { beat, length, pitch, vel } each, in order; for music games
function game.song_notes(name, track)
  local song = project_song(name)
  return song and song:notes(track) or nil
end

-- loops a song, tune or audio file as the music (the same one again carries on); nil stops the music
function game.music(name)
  if name == nil or name == "" then
    if S.music_name and G.debug then kb.log("studio: music stops") end
    kb.music()
    S.music_name = nil
    return
  end
  if name == S.music_name then return end
  local song = project_song(name)
  if song then
    song:play()
    S.music_name = name
    if G.debug then kb.log("studio: music " .. name) end
    return
  end
  local snd = project_sound(name)
  if snd then
    kb.music(snd)
    S.music_name = name
    if G.debug then kb.log("studio: music " .. name) end
  end
end

-- a hurt player blinks: quickly, or gently for players who asked for no flashes
function P.blinks() return kb.frame() % (P.set.calm and 60 or 8) < (P.set.calm and 12 or 4) end

function game.shake(seconds)
  if P.set.calm then return end   -- the player asked for less
  S.shake_until = kb.time() + (seconds or 0.3)
end

-- ---------------------------------------------------------------- effects: particles, flashes, fades, colour cycles
-- Particle effects are designed in the Studio (Art → Particles); G.particles holds the engine's settings for each,
-- the same numbers the Studio's preview uses. A burst starts all its particles at once; a stream keeps starting them
-- at its place (following the object it was started on) for its time or until stopped; weather starts them along
-- the edge of the screen they move away from, across the whole screen. Streams, weather and colour cycles stop when
-- the map changes; a fade stays until game.fade_in. The Studio does the same in C (studio/st_fx.c): change both.
local FX = { emitters = {}, pics = {} }

local function fx_pools()
  if not FX.world then FX.world, FX.screen = kb.particles(1024), kb.particles(512) end
end

-- where weather starts a particle: along the edge it moves away from (the top for falling rain)
local function fx_edge(d)
  local a = d.cfg.angle
  local dx, dy = math.cos(a), math.sin(a)
  local pad = d.cfg.size or 1
  local r = math.random()
  if math.abs(dy) >= math.abs(dx) then return r * SCREEN, dy >= 0 and -pad or SCREEN end
  return dx >= 0 and -pad or SCREEN, r * SCREEN
end

local function fx_emit(e, n)
  if n <= 0 then return end
  local d = e.def
  if S.w3 and d.kind ~= "weather" then   -- a 3D map: at the thing's (or the player's) place on the screen
    local f = e.follow
    if f and f.z then
      local sx, sy = S.w3_screen(f)
      if not sx then return end   -- behind the camera
      e.x, e.y = math.floor(sx) + e.dx, math.floor(sy) + e.dy
    end
  end
  if d.kind == "weather" then
    for _ = 1, n do
      local x, y = fx_edge(d)
      FX.pool(e):emit(x, y, 1, d.cfg)
    end
  else
    FX.pool(e):emit(e.x, e.y, n, d.cfg)
  end
end

-- starts particle effect `name` at map pixels (x, y), or on an object (following it) moved by (dx, dy); returns it
-- (for game.stop_particles). Weather covers the screen wherever it is started.
function game.particles(name, x, y, dy)
  if name == nil then return nil end
  local d = G.particles and G.particles[name]
  if not d then error("there are no particles called \"" .. tostring(name) .. "\" (Art tab → Particles)", 2) end
  fx_pools()
  local e = { name = name, def = d, acc = 0, ticks = 0, x = 0, y = 0 }
  if type(x) == "table" then
    e.follow, e.dx, e.dy = x, y or 0, dy or 0
    e.x, e.y = (x.x or 0) + e.dx, (x.y or 0) + e.dy
  else
    e.x, e.y = x or 0, y or 0
  end
  if d.kind == "burst" then fx_emit(e, d.count) return e end
  FX.emitters[#FX.emitters + 1] = e
  return e
end

-- stops streams and weather starting more particles: one (what game.particles returned), all of a name, or all
function game.stop_particles(which)
  local keep = {}
  for _, e in ipairs(FX.emitters) do
    if which ~= nil and e ~= which and e.name ~= which then keep[#keep + 1] = e end
  end
  FX.emitters = keep
end

-- a tick of every running effect (Studio: st_pfx_due)
local function fx_tick()
  if not FX.world then return end
  local keep = {}
  for _, e in ipairs(FX.emitters) do
    local f = e.follow
    if f then
      if f.alive == false then e.dead = true else e.x, e.y = (f.x or 0) + e.dx, (f.y or 0) + e.dy end
    end
    if not e.dead then
      local d = e.def
      e.acc = e.acc + d.rate / 60
      local n = math.floor(e.acc)
      e.acc = e.acc - n
      e.ticks = e.ticks + 1
      fx_emit(e, n)
      if d.ticks > 0 and e.ticks >= d.ticks then e.dead = true end
      if not e.dead then keep[#keep + 1] = e end
    end
  end
  FX.emitters = keep
  FX.world:update()
  FX.screen:update()
  for _, ps in pairs(FX.pics) do ps:update() end
end

-- the particles of effects drawn as a sprite: a system each, kept from map to map
function FX.pool(e)
  local d = e.def
  local spr = d.sprite and sprites[d.sprite]
  if not spr then return d.kind == "weather" and FX.screen or FX.world end
  local ps = FX.pics[e.name]
  if not ps then
    ps = kb.particles(400)
    ps:sheet(spr.sheet, spr.def.frames)
    FX.pics[e.name] = ps
  end
  return ps
end

-- draws the particles that belong to the map, or (over = true) the weather over the whole screen
function FX.draw(over)
  if not FX.world then return end
  if over then FX.screen:draw() else FX.world:draw() end
  for name, ps in pairs(FX.pics) do
    if (G.particles[name].kind == "weather") == over then ps:draw() end
  end
end

-- a new map: no particles, no colour cycles
local function fx_clear()
  FX.emitters = {}
  if FX.world then FX.world:clear() FX.screen:clear() for _, ps in pairs(FX.pics) do ps:clear() end end
  kb.cycle_stop()
end

-- the palette in use (a fade works from it): every palette change goes through here
local function set_palette(hex)
  if not hex then return end
  S.pal_wanted = hex
  if P.set.contrast then
    for i, pal in ipairs(G.palettes) do if pal == hex then hex = G.contrast and G.contrast[i] or hex end end
  end
  S.pal_base = hex
  P.raw.palette(hex)
end

-- High contrast for colours a script made up (st_high_contrast in the Studio does the same to the project's palettes): five
-- even steps of brightness from black to white, in the order the colours had.
do
  local function linear(v) v = v / 255 return v <= 0.03928 and v / 12.92 or ((v + 0.055) / 1.055) ^ 2.4 end
  local function light(c) return 0.2126 * linear(c[1]) + 0.7152 * linear(c[2]) + 0.0722 * linear(c[3]) end
  local function shade(c, t)   -- 0: black, 1: the colour, 2: white
    local out = {}
    for i = 1, 3 do
      local v = t <= 1 and c[i] * t or c[i] + (255 - c[i]) * (t - 1)
      out[i] = math.floor(v + 0.5)
    end
    return out
  end
  local made, count = {}, 0
  function P.contrasted(hex)
    for i, pal in ipairs(G.palettes) do
      local same = true
      for k = 1, 5 do same = same and pal[k]:lower() == hex[k]:lower() end
      if same then return G.contrast and G.contrast[i] or hex end
    end
    if G.options and G.options.one_contrast and G.contrast then return G.contrast[1] or hex end
    local key = table.concat(hex):lower()
    if made[key] then return made[key] end
    local c, order = {}, { 1, 2, 3, 4, 5 }
    for i = 1, 5 do local h = hex[i]:gsub("#", "") c[i] = { tonumber(h:sub(1, 2), 16), tonumber(h:sub(3, 4), 16), tonumber(h:sub(5, 6), 16) } end
    for i = 2, 5 do
      for k = i, 2, -1 do
        if light(c[order[k]]) >= light(c[order[k - 1]]) then break end
        order[k], order[k - 1] = order[k - 1], order[k]
      end
    end
    local out = {}
    for i = 1, 5 do
      local want, lo, hi = 0.05 * 21 ^ ((i - 1) / 4) - 0.05, 0, 2
      for _ = 1, 12 do
        local mid = (lo + hi) / 2
        if light(shade(c[order[i]], mid)) < want then lo = mid else hi = mid end
      end
      local s = i == 1 and { 0, 0, 0 } or i == 5 and { 255, 255, 255 } or shade(c[order[i]], hi)
      out[order[i]] = string.format("#%02x%02x%02x", s[1], s[2], s[3])
    end
    if count >= 64 then made, count = {}, 0 end   -- (a script that changes colours all the time)
    made[key], count = out, count + 1
    return out
  end
  -- a script's own kb.palette(...) keeps the player's high contrast too
  local function five(p)
    if type(p) ~= "table" or #p ~= 5 then return false end
    for i = 1, 5 do if type(p[i]) ~= "string" or not p[i]:match("^#?%x%x%x%x%x%x$") then return false end end
    return true
  end
  function kb.palette(...)
    local p = ...
    if not P.set.contrast then return P.raw.palette(...) end
    if type(p) == "string" and pcall(P.raw.palette, p) then
      if kb.get_palette then P.raw.palette(P.contrasted(kb.get_palette())) end   -- (consoles before 0.1.1 cannot tell)
      return
    end
    if five(p) then return P.raw.palette(P.contrasted(p)) end
    return P.raw.palette(...)   -- not a palette: the console says so, with the script's line
  end
end

local function rgb(h) return tonumber(h:sub(2, 3), 16), tonumber(h:sub(4, 5), 16), tonumber(h:sub(6, 7), 16) end

-- the palette moved `amount` (0..1) of the way to one of its colours
local function palette_towards(base, slot, amount)
  local tr, tg, tb = rgb(base[slot + 1] or base[1])
  local out = {}
  for i = 1, 5 do
    local r, g, b = rgb(base[i])
    out[i] = string.format("#%02x%02x%02x", math.floor(r + (tr - r) * amount + 0.5), math.floor(g + (tg - g) * amount + 0.5),
                           math.floor(b + (tb - b) * amount + 0.5))
  end
  return out
end

local function fade_amount()
  local f = S.fade
  if not f then return 0 end
  local t = f.dur > 0 and math.min(1, (kb.time() - f.t0) / f.dur) or 1
  return f.from + (f.to - f.from) * t
end

-- fades the colours to palette slot `colour` (default 0) over `seconds`; the screen stays so until game.fade_in
function game.fade_out(seconds, colour)
  S.fade = { from = fade_amount(), to = 1, t0 = kb.time(), dur = seconds or 0.5, colour = colour or (S.fade and S.fade.colour) or 0 }
end
function game.fade_in(seconds)
  if not S.fade then return end
  S.fade = { from = fade_amount(), to = 0, t0 = kb.time(), dur = seconds or 0.5, colour = S.fade.colour }
end

-- covers the screen in palette slot `colour`, fading away over `seconds`
function game.flash(colour, seconds)
  if P.set.calm then return end
  S.flash = { colour = colour or 4, t0 = kb.time(), dur = seconds or 0.2 }
end

-- turns palette slots first..last round, one step every `frames` frames (up to four cycles; they stop with the map)
function game.cycle(first, last, frames)
  first, last = math.floor(first or 1), math.floor(last or 4)
  if first > last then first, last = last, first end
  if first == last or first < 0 or last > 4 then return nil end
  frames = math.floor(frames or 8)
  if P.set.calm then frames = math.max(30, frames) end   -- never flickering
  local ok, h = pcall(kb.cycle, first, last, math.max(1, frames))
  return ok and h or nil
end
function game.cycle_stop() kb.cycle_stop() end

-- waits inside an event (events run as coroutines); scripts cannot wait
function game.wait(seconds)
  if not coroutine.isyieldable() then error("game.wait only works in events", 2) end
  coroutine.yield(math.max(1, math.floor((seconds or 0) * 60 + 0.5)))
end

-- runs a script file in its own environment (it sees game, kb and the standard library); nil on an error
local function load_script(path)
  local code = kb.read(path)
  local env = setmetatable({ game = game, kb = kb }, { __index = _G })
  local chunk, err = load(code, "=" .. path, "t", env)
  if not chunk then script_error(path, err) return nil end
  local ok, e = pcall(chunk)
  if not ok then script_error(path, e) return nil end
  return env
end

for _, f in ipairs(G.flags) do
  if f.script then flag_env[f.name] = load_script(f.script) end
end
for i, t in ipairs(G.types) do
  if t.script then type_env[i] = load_script(t.script) end
end

-- a map's own script (Studio: the map's settings): on_start when the map begins, on_update every frame, on_draw (2D
-- maps, with the map's camera) and on_hud over everything. Each map has its own copy of the script's variables.
local map_env = {}
for i, m in ipairs(G.maps) do
  if m.script then map_env[i] = load_script(m.script) end
end
local function map_fn(fn) local env = map_env[S.map_index] return env and type(env[fn]) == "function" and env[fn] end
local function call_map(fn)
  local f = map_fn(fn)
  if not f then return end
  local ok, err = pcall(f)
  if not ok then script_error("map script " .. fn, err) end
end

-- ---------------------------------------------------------------- visual events (events.lua)
local E = { game = {}, maps = {}, objects = {}, things = {} }
if G.events then
  local env = setmetatable({ game = game, kb = kb }, { __index = _G })
  local code = kb.read("events.lua")
  local chunk, err = load(code, "=events.lua", "t", env)
  local ok, res = false, err
  if chunk then ok, res = pcall(chunk) end
  if ok and type(res) == "table" then E = res E.things = E.things or {} else script_error("events.lua", res) end
end
local running = {}      -- events that are waiting (game.wait): { co, wake (frame), gen, self, kind }

-- runs one event's actions as a coroutine, so they can wait. kind: "game", "map" or "object"
local function fire(ev, self, kind)
  local co = coroutine.create(ev.run)
  local ok, res = coroutine.resume(co, self)
  if not ok then script_error("event (" .. ev.when .. ")", res) return end
  if coroutine.status(co) ~= "dead" then
    running[#running + 1] = { co = co, wake = kb.frame() + (res or 1), gen = S.gen, self = self, kind = kind,
                              gone = self and self.alive == false }   -- ("When it is gone": waits though its object is not there)
  end
end

-- fires the events of a list that have this trigger
local function fire_all(list, when, self, kind)
  if not list then return end
  for _, ev in ipairs(list) do
    if ev.when == when then fire(ev, self, kind) end
  end
end

-- the work of every frame: "every frame" events, buttons and timers. `t` keeps the owner's timers
local function tick(list, self, kind, t)
  if not list then return end
  local now = kb.time()
  for i, ev in ipairs(list) do
    if ev.when == "frame" then fire(ev, self, kind)
    elseif ev.when == "button" and kb.btnp(ev.button) then fire(ev, self, kind)
    elseif ev.when == "timer" then
      t[i] = t[i] or now + ev.every
      if now >= t[i] then
        t[i] = t[i] + ev.every
        fire(ev, self, kind)
      end
    elseif ev.when == "becomes" then   -- the moment its condition is true, and again after it was not
      local is = ev.test ~= nil and ev.test()
      local was = t[-i]
      t[-i] = is
      if is and not was then fire(ev, self, kind) end
    elseif ev.when == "none_left" then   -- there were some of these on this map, and now there are none
      local n = game.count(ev.object)
      local was = t[-i]
      t[-i] = { S.gen, n }
      if n == 0 and was and was[1] == S.gen and was[2] > 0 then fire(ev, self, kind) end
    end
  end
end

-- wakes the waiting events whose time has come. A map's and its objects' events stop when the map is left; an
-- object's stop when it is removed; the game's carry on.
local function resume_waiting()
  local still = {}
  local now = kb.frame()
  for _, r in ipairs(running) do
    local alive = r.kind == "game" or (r.gen == S.gen and (r.self == nil or r.self.alive or r.gone))
    if alive and now >= r.wake then
      local ok, res = coroutine.resume(r.co)
      if not ok then script_error("event", res) alive = false
      elseif coroutine.status(r.co) == "dead" then alive = false
      else r.wake = now + (res or 1) end
    end
    if alive then still[#still + 1] = r end
  end
  running = still
end

local function call_flag(name, fn, actor, tile)
  local env = flag_env[name]
  local f = env and env[fn]
  if type(f) == "function" then
    local ok, err = pcall(f, actor, tile)
    if not ok then script_error(name .. " " .. fn, err) end
  end
end

-- ---------------------------------------------------------------- maps
local LAYERS = { "back", "main", "front" }

local function parse_row(row, out, y, w)
  if not string.find(row, "[1-9]") then return end   -- nothing on it (a new map is empty): a big map has many of these
  local x = 0
  for v in string.gmatch(row, "[^,]+") do
    if v ~= "0" then out:set(x, y, tonumber(v) - 1) end   -- 0 empty, tile n + 1 -> n
    x = x + 1
    if x >= w then break end
  end
end

local function tile_def(tid)
  local ts = S.tileset.def
  return ts.flags[tid], ts.solid[tid]
end

local function has_flag(tid, name)
  if tid < 0 then return false end
  local f = S.tileset.def.flags[tid]
  return f and f[name] or false
end

local actors = {}
S.lifts = {}   -- the moving platforms of this frame

-- calls one of an object's own script functions (on_start, on_update, on_touch) if its script has it
local function call_obj(a, fn, other)
  local env = type_env[a.type_index]
  local f = env and env[fn]
  if type(f) == "function" then
    local ok, res = pcall(f, a, other)
    if not ok then script_error(a.type .. " " .. fn, res) return nil end
    return res
  end
end

local function obj_events(a) return E.objects[a.type_index] end

-- does an object's script have this function? (on_draw draws with the map, on_hud over everything, on_talk ...)
local function has_fn(a, fn)
  local env = type_env[a.type_index]
  return env and type(env[fn]) == "function"
end

local function make_actor(type_index, x, y)
  local t = G.types[type_index]
  local spr = t.sprite and sprites[t.sprite]
  local d = spr and spr.def or { w = 8, h = 8, ox = 4, oy = 7, hit = { 0, 0, 8, 8 } }
  local a = {
    type = t.name, type_index = type_index, behaviour = t.behaviour, def = t, spr = spr,
    x = x, y = y, vx = 0, vy = 0, rx = 0, ry = 0,
    ox = d.ox, oy = d.oy, hx = d.hit[1], hy = d.hit[2], w = math.max(1, d.hit[3]), h = math.max(1, d.hit[4]),
    face = 1, on_ground = false, alive = true, moving = false, t0 = kb.time(), touching = {},
    dir = 1, timers = {}, look_x = 0, look_y = 1, x0 = x, y0 = y,
  }
  return a
end

local function box(a) return math.floor(a.x) - a.ox + a.hx, math.floor(a.y) - a.oy + a.hy, a.w, a.h end

local W3                -- the 3D part (world3d.lua), loaded with the first 3D map
local load_map_3d       -- (below, with the 3D hooks)
local NO_TILES = { def = { size = 16, solid = {}, flags = {} } }   -- a project with maps but no tile sets

-- The score and the variables as they were on the way into the map: "Try again" and "Restart this map" put them back, or
-- everything picked up on it would count twice.
local function remember_entry()
  S.entry = { score = S.score, vars = {} }
  for k, v in pairs(S.vars) do S.entry.vars[k] = v end
end

local function load_map(i)
  local m = G.maps[i]
  remember_entry()
  if m.w3 then return load_map_3d(i) end
  S.w3 = nil
  S.gen = (S.gen or 0) + 1         -- scripts can change maps in the middle of a frame: loops check this
  S.map_index, S.mapdef = i, m
  S.tileset = tilesets[m.tileset] or NO_TILES
  local ts = S.tileset.def.size
  S.ts = ts
  S.layers = {}
  for li, name in ipairs(LAYERS) do
    local mp = kb.new_map(m.w, m.h, ts, ts)
    for y, row in ipairs(m.layers[name]) do parse_row(row, mp, y - 1, m.w) end
    S.layers[li] = mp
  end
  local main = S.layers[2]
  local solid = {}
  for tid, on in pairs(S.tileset.def.solid) do if on then solid[#solid + 1] = tid end end
  if #solid > 0 then main:solid(solid) end
  main:edges(true)
  set_palette(G.palettes[m.pal])
  S.bg = m.bg
  fx_clear()
  S.map_frames, S.map_t0, S.tile_frames = 0, kb.time(), {}
  S.lifts, S.check, S.in_area = {}, nil, {}
  actors = {}
  S.player = nil
  for _, o in ipairs(m.objects) do
    local a = make_actor(o[1], o[2], o[3])
    actors[#actors + 1] = a
    if not S.player and (a.behaviour == "platformer" or a.behaviour == "topdown") then S.player = a end
  end
  if S.player then S.start_x, S.start_y = S.player.x, S.player.y end
  game.player = S.player
  S.total, S.got = 0, 0
  for _, a in ipairs(actors) do if a.behaviour == "collectible" then S.total = S.total + 1 end end
  if m.show_name then message(m.name, 2) end   -- the map's name for a moment, if the Studio says so
  if m.weather and G.particles and G.particles[m.weather] then   -- the map's own particles (rain, snow, ...)
    if S.player then game.particles(m.weather, S.player, 0, 0)
    else game.particles(m.weather, m.w * ts / 2, m.h * ts / 2) end
  end
  if m.music then game.music(m.music) end
  S.map_timers = {}
  local gen = S.gen
  for _, a in ipairs(actors) do
    call_obj(a, "on_start")
    fire_all(obj_events(a), "start", a, "object")
    if S.gen ~= gen then return end
  end
  call_map("on_start")
  if S.gen ~= gen then return end
  fire_all(E.maps[i], "start", nil, "map")
  local mn = G.menus
  if mn and mn.autosave and not S.loading and S.mode == "play" and S.gen == gen then game.save() end   -- save at each map
end

-- animated tiles: the map keeps the first frame's number (so what is solid stays so) and is drawn with the frame of
-- the moment. A whole auto-tile set moves together: its frames are sets of the same width.
local function show_tiles()
  for i, a in ipairs(S.tileset.def.anims or {}) do
    local first, width, fps, frames = a[1], a[2], a[3], a[4]
    local f = math.floor(kb.time() * fps + 1e-6) % #frames + 1
    if S.tile_frames[i] ~= f then
      S.tile_frames[i] = f
      for li = 1, 3 do for k = 0, width - 1 do S.layers[li]:show(first + k, frames[f] + k) end end
    end
  end
end

-- moving backgrounds: pictures that follow the camera by a share of its movement (0% the sky, 100% the map), drift
-- and repeat. The Studio's map view does the same sums (studio/st_back.c, st_back_place): change both together.
local function draw_backs(front, cx, cy)
  local t = kb.time() - (S.map_t0 or 0)
  for _, b in ipairs(S.mapdef.backs or {}) do
    local spr = sprites[b.sprite]
    if b.front == front and spr then
      local d = spr.def
      local w, h = d.w, d.h
      local x = b.x - math.floor(cx * b.mx / 100 + 1e-6) + math.floor(b.dx * t + 1e-6)
      local y = b.y - math.floor(cy * b.my / 100 + 1e-6) + math.floor(b.dy * t + 1e-6)
      if b.rx then x = -(-x % w) end   -- the first copy starts at the screen's edge or left of it
      if b.ry then y = -(-y % h) end
      local an, n = b.anim, 0
      if an then n = an[1] + math.floor(t * an[3] + 1e-6) % an[2] end
      for yy = y, b.ry and SCREEN - 1 or y, h do
        for xx = x, b.rx and SCREEN - 1 or x, w do spr.sheet:draw(n, xx, yy) end
      end
    end
  end
end

-- ---------------------------------------------------------------- moving through the map
local function cells_of(x, y, w, h)
  local ts = S.ts
  return math.floor(x / ts), math.floor(y / ts), math.floor((x + w - 1) / ts), math.floor((y + h - 1) / ts)
end

-- the box touches a tile with this flag (any layer)
local function touching_flag(x, y, w, h, name)
  local c0, r0, c1, r1 = cells_of(x, y, w, h)
  for li = 1, 3 do
    local mp = S.layers[li]
    for cy = r0, r1 do for cx = c0, c1 do
      if has_flag(mp:get(cx, cy), name) then return true, cx, cy, li end
    end end
  end
  return false
end

-- moves an actor by its velocity through the main layer; one-way tiles hold it from above
local function move(a)
  local main = S.layers[2]
  a.rx = a.rx + a.vx * DT
  a.ry = a.ry + a.vy * DT
  local dx = a.rx >= 0 and math.floor(a.rx) or -math.floor(-a.rx)
  local dy = a.ry >= 0 and math.floor(a.ry) or -math.floor(-a.ry)
  a.rx, a.ry = a.rx - dx, a.ry - dy
  local bx, by, bw, bh = box(a)
  local nx, ny, hitx, hity = main:move(bx, by, bw, bh, dx, dy)
  -- one-way: falling onto the top of a one-way tile stops there
  if dy > 0 and not a.drop then
    local feet0, feet1 = by + bh, ny + bh
    local c0, _, c1 = cells_of(nx, ny, bw, bh)
    for li = 1, 3 do
      local mp = S.layers[li]
      for cx = c0, c1 do
        local row = math.floor((feet1 - 1) / S.ts)
        local top = row * S.ts
        if feet0 <= top and feet1 > top and has_flag(mp:get(cx, row), "one-way") then
          ny, hity = top - bh, true
        end
      end
    end
  end
  if dy > 0 and not a.drop then   -- and onto a moving platform's top
    for _, l in ipairs(S.lifts) do
      local lx, ly, lw = box(l)
      if by + bh <= ly and ny + bh > ly and nx < lx + lw and nx + bw > lx then ny, hity = ly - bh, true end
    end
  end
  a.x = a.x + (nx - bx)
  a.y = a.y + (ny - by)
  return hitx, hity, dy
end

-- is there something to stand on right under this point: a solid tile, a one-way tile's top, a moving platform
function P.floor_at(x, y)
  if S.layers[2]:solid_at(x, y) then return true end
  if y % S.ts == 0 then
    for li = 1, 3 do if has_flag(S.layers[li]:get(math.floor(x / S.ts), y // S.ts), "one-way") then return true end end
  end
  for _, l in ipairs(S.lifts) do
    local lx, ly, lw = box(l)
    if y == ly and x >= lx and x < lx + lw then return true end
  end
  return false
end

-- does this object stand on that platform (a top-down player: is it on it, as on a raft)
function P.rides(a, l)
  if a == l or not a.alive or a.behaviour == "lift" or a.behaviour == "shot" then return false end
  local bx, by, bw, bh = box(a)
  local lx, ly, lw, lh = box(l)
  if a.behaviour == "topdown" then
    local x, y = bx + bw // 2, by + bh // 2
    return x >= lx and x < lx + lw and y >= ly and y < ly + lh
  end
  return by + bh == ly and bx < lx + lw and bx + bw > lx and a.vy >= 0
end

-- moving platforms: before anything else moves, with everyone who stands on them
function P.lifts()
  S.lifts = {}
  if S.player then S.player.raft = nil end
  for _, l in ipairs(actors) do
    if l.alive and l.behaviour == "lift" then
      local t = l.def
      S.lifts[#S.lifts + 1] = l
      l.age = (l.age or 0) + 1
      local d, r, nx, ny = t.speed * l.age * DT, t.range, l.x0, l.y0
      if r > 0 and t.speed > 0 then
        if t.way == 2 then
          local ang = d / (r / 2)
          nx, ny = nx + math.floor(r / 2 * math.sin(ang) + 0.5), ny - math.floor(r / 2 * math.cos(ang) + 0.5)
        else
          local p = d % (2 * r)
          p = math.floor((p > r and 2 * r - p or p) + 0.5)
          if t.way == 1 then ny = ny - p else nx = nx + p end
        end
      end
      local dx, dy = math.floor(nx) - math.floor(l.x), math.floor(ny) - math.floor(l.y)
      for _, a in ipairs(actors) do
        if P.rides(a, l) then
          if a == S.player and a.behaviour == "topdown" then a.raft = l end
          if dx ~= 0 or dy ~= 0 then
            local bx, by, bw, bh = box(a)
            local rx, ry = S.layers[2]:move(bx, by, bw, bh, dx, dy)
            a.x, a.y = a.x + rx - bx, a.y + ry - by
          end
        end
      end
      l.moving = dx ~= 0 or dy ~= 0
      l.x, l.y = nx, ny
    end
  end
end

local function on_ground(a)
  local bx, by, bw, bh = box(a)
  local main = S.layers[2]
  if main:hits(bx, by + bh, bw, 1) then return true end
  local c0, _, c1 = cells_of(bx, by + bh, bw, 1)
  local row = math.floor((by + bh) / S.ts)
  if (by + bh) % S.ts == 0 then
    for li = 1, 3 do for cx = c0, c1 do
      if has_flag(S.layers[li]:get(cx, row), "one-way") then return true end
    end end
  end
  for _, l in ipairs(S.lifts) do
    local lx, ly, lw = box(l)
    if by + bh == ly and bx < lx + lw and bx + bw > lx then return true end
  end
  return false
end

-- ---------------------------------------------------------------- the game API for custom flag scripts
function game.score() return S.score end
function game.add_score(n) S.score = S.score + (n or 1) end
function game.message(text, seconds) message(text, seconds) end
function game.map_name() return S.mapdef.name end
function game.get_tile(x, y, layer)
  local li = ({ back = 1, main = 2, front = 3 })[layer or "main"] or 2
  return S.layers[li]:get(x, y)
end
function game.set_tile(x, y, id, layer)
  local li = ({ back = 1, main = 2, front = 3 })[layer or "main"] or 2
  S.layers[li]:set(x, y, id)
  S.mini_dirty = true
end
function game.find_tile(id, layer)
  local li = ({ back = 1, main = 2, front = 3 })[layer or "main"] or 2
  local w, h = S.layers[li]:size()
  for y = 0, h - 1 do for x = 0, w - 1 do
    if S.layers[li]:get(x, y) == id then return x * S.ts + S.ts // 2, (y + 1) * S.ts - 1 end
  end end
end

-- the player is hurt: a second of safety, then back to the map's start, unless the player's own script has
-- on_hurt(self) and it returns true (it handled it: hearts, lives, being pushed back)
local function hurt(a)
  if a ~= S.player then a.alive = false return end
  if (S.safe_until or 0) > kb.time() then return end
  cue("hurt", function() kb.tone("noise", 200, 0.25, 0.5):play() end)
  S.safe_until = kb.time() + 1
  if call_obj(a, "on_hurt") == true then return end
  a.x, a.y, a.vx, a.vy, a.rx, a.ry, a.climbing = S.start_x, S.start_y, 0, 0, 0, 0, false
  S.deaths = S.deaths + 1
  local lives = G.menus and G.menus.lives or 0
  if lives > 0 and S.deaths >= lives and S.game_over then S.game_over() end   -- the Game over menu
end
game.hurt = hurt

-- going to another map: with the transition the new map has (the screen covered, the map changed, uncovered), or
-- at once. While the screen changes the game waits; the rest of this frame's events stop as after a map change.
local function change_map(i)
  local m = G.maps[i]
  if m and m.transition and S.mode == "play" and not S.trans then
    S.trans = { to = i, kind = m.transition, colour = m.trans_colour or 0, frames = math.max(1, m.trans_frames or 24), t = 0, out = true }
    S.gen = (S.gen or 0) + 1
    return
  end
  load_map(i)
end

-- how much of the screen a transition covers now (0..1)
local function trans_amount()
  local tr = S.trans
  if not tr then return 0 end
  local t = math.min(1, tr.t / tr.frames)
  return tr.out and t or 1 - t
end

local function update_trans()
  local tr = S.trans
  tr.t = tr.t + 1
  if tr.t < tr.frames then return end
  if tr.out then
    tr.out, tr.t = false, 0
    if tr.go then   -- to the title or the end screen
      tr.go()
      S.trans = tr
    else
      load_map(tr.to)
    end
  else
    S.trans = nil
  end
end

-- goes to the title or end screen `c` (go does it), changing the screen the way that screen says. from_dark: nothing was
-- on the screen before, so it only opens
function P.to_card(c, go, from_dark)
  S.trans = nil
  local tr = c.transition and { go = go, kind = c.transition, colour = c.trans_colour or 0, frames = math.max(1, c.trans_frames or 24), t = 0, out = not from_dark }
  if not tr or from_dark then go() end
  S.trans = tr or nil
end

function P.end_screen()
  S.mode = "end"
  S.fade, S.flash, S.faded = nil, nil, false
  set_palette(G.palettes[G.ending.pal])
  if G.ending.music then game.music(G.ending.music) end
end

-- ---------------------------------------------------------------- moving through the map
local function finish()
  if S.map_index < #G.maps then
    cue("next map", function() kb.sweep("square", 440, 880, 0.3, 0.4):play() end)
    change_map(S.map_index + 1)
  else
    game.win()
  end
end

-- the game is won: the end screen (or a "YOU WIN!" box over the map)
function game.win()
  if S.won then return end
  cue("win", function() kb.sweep("square", 523, 1047, 0.5, 0.4):play() end)
  S.won = true
  if G.ending then P.to_card(G.ending, P.end_screen) end
  if G.debug then kb.log(string.format("studio: won with score %d", S.score)) end
end
game.next_map = finish

-- the game is over (won or not): the end screen, without the win sound
function game.end_game()
  if S.won then return end
  S.won = true
  if G.ending then P.to_card(G.ending, P.end_screen) end
  if G.debug then kb.log(string.format("studio: game over with score %d", S.score)) end
end

-- ---------------------------------------------------------------- 3D maps (world3d.lua draws and moves them)
-- the player of a 3D map is hurt: a second of safety, a death counted (and Game over when the lives run out).
-- Returns true when it counted (the player then goes back to the start).
local function hurt_3d()
  if (S.safe_until or 0) > kb.time() then return false end
  cue("hurt", function() kb.tone("noise", 200, 0.25, 0.5):play() end)
  S.safe_until = kb.time() + 1
  S.deaths = S.deaths + 1
  if G.debug then kb.log("studio: the player is hurt") end
  local lives = G.menus and G.menus.lives or 0
  if lives > 0 and S.deaths >= lives and S.game_over then S.game_over() end
  return true
end

-- the player walked into trigger i: the map's "reach" events for it. True when they moved on to another map
local function reach(i)
  local gen = S.gen
  for _, ev in ipairs(E.maps[S.map_index] or {}) do
    if ev.when == "reach" and ev.thing == i then
      fire(ev, nil, "map")
      if S.gen ~= gen or S.won then return true end
    end
  end
  if G.debug then kb.log("studio: reached trigger " .. i) end
  return false
end

P.reach = reach

-- a 3D thing's own events ("touch", "talk", "start"). True when they moved on to another map
local function thing_events(t) local l = E.things[S.map_index] return l and l[t.index] end
local function thing_event(t, when)
  local list = thing_events(t)
  if not list then return false end
  local gen = S.gen
  fire_all(list, when, t, "object")
  return S.gen ~= gen or S.won
end
local function has_event(t, when)
  for _, ev in ipairs(thing_events(t) or {}) do if ev.when == when then return true end end
  return false
end

-- the player back to the start of a 3D map, hurt (the action Hurt the player, and scripts' game.hurt)
local hurt_2d = game.hurt
function game.hurt(p)
  if not S.w3 then return hurt_2d(p) end
  if p ~= nil and p ~= S.w3 then p.alive = false return end   -- (a thing: it goes, as an object does on a 2D map)
  if hurt_3d() then W3.respawn() end
end
function game.flat() return S.w3 == nil end   -- a 2D map?

load_map_3d = function(i)
  local m = G.maps[i]
  if not W3 then
    W3 = require("world3d")
    W3.setup({ G = G, img = img, cue = cue, message = message, blinks = P.blinks, finish = function() finish() end, hurt = hurt_3d, reach = reach, thing_event = thing_event, has_event = has_event,
               add_score = function(n) S.score = S.score + (n or 0) end, ate_a = function() return S.ate_a == kb.frame() end })
    game.thing, game.things, game.ground_at = W3.thing, W3.things, W3.ground_at
    S.w3_screen = W3.screen
  end
  S.gen = (S.gen or 0) + 1
  S.map_index, S.mapdef = i, m
  -- empty tile layers, so the game API's tile functions (and events that use them) do nothing harmful
  S.tileset = { def = { size = 8, solid = {}, flags = {} } }
  S.ts = 8
  S.layers = {}
  for li = 1, #LAYERS do S.layers[li] = kb.new_map(m.w, m.h, 8, 8) end
  set_palette(G.palettes[m.pal])
  S.bg = m.bg
  fx_clear()
  S.map_frames = 0
  actors = {}
  S.player = nil
  S.total, S.got = 0, 0
  S.w3 = W3.load(m)
  game.player = S.w3
  for _, t in ipairs(m.w3.things) do if t.role == "pickup" then S.total = S.total + 1 end end
  if m.show_name then message(m.name, 2) end
  if m.weather and G.particles and G.particles[m.weather] then game.particles(m.weather, SCREEN / 2, SCREEN / 2) end
  if m.music then game.music(m.music) end
  S.map_timers = {}
  local gen = S.gen
  call_map("on_start")
  if S.gen ~= gen then return end
  fire_all(E.maps[i], "start", nil, "map")
  for _, t in ipairs(W3.all()) do
    if S.gen ~= gen then return end
    thing_event(t, "start")
  end
  local mn = G.menus
  if mn and mn.autosave and not S.loading and S.mode == "play" and S.gen == gen then game.save() end
end

-- takes an object off the map
function game.remove(a) if a then a.alive = false end end

-- are two objects touching (their hit boxes overlap)?
function game.touching(a, b)
  if not a or not b or not a.alive or not b.alive then return false end
  local ax, ay, aw, ah = math.floor(a.x) - a.ox + a.hx, math.floor(a.y) - a.oy + a.hy, a.w, a.h
  local bx, by, bw, bh = math.floor(b.x) - b.ox + b.hx, math.floor(b.y) - b.oy + b.hy, b.w, b.h
  return kb.overlap(ax, ay, aw, ah, bx, by, bw, bh)
end

-- stops the ready-made behaviours (moving, enemies, being hurt, collecting) while a script shows its own screen
-- (a battle, a menu, a conversation); objects' own on_update still runs
function game.freeze(on) S.frozen = on and true or false end
function game.frozen() return S.frozen == true end
function game.deaths() return S.deaths end

-- a table every script shares, for anything that is not a whole number (names, lists, a battle in progress);
-- emptied when a new game starts
game.data = {}

-- writes a line to the log when the game was exported for testing (Play writes the log to the Terminal)
function game.log(text) if G.debug then kb.log("studio: " .. tostring(text)) end end

function game.go_map(name)
  for i, m in ipairs(G.maps) do
    if m.name == name then change_map(i) return true end
  end
  return false
end

-- a new object of the type with that name at x, y (map pixels); returns it, or nil if there is no such type
function game.spawn(name, x, y)
  for i, t in ipairs(G.types) do
    if t.name == name then
      local a = make_actor(i, x, y)
      actors[#actors + 1] = a
      call_obj(a, "on_start")
      fire_all(obj_events(a), "start", a, "object")
      return a
    end
  end
end

-- the objects on the map that are still there, of one type (by name) or all of them
function game.objects(name)
  local list = {}
  for _, a in ipairs(actors) do
    if a.alive and (name == nil or a.type == name) then list[#list + 1] = a end
  end
  return list
end

-- ---------------------------------------------------------------- built-in tile flags and custom flag calls
local BUILTIN = { ["one-way"] = true, ladder = true, water = true, hazard = true, slippery = true, bouncy = true,
                  breakable = true, goal = true }

local function tile_events(a)
  local bx, by, bw, bh = box(a)
  local now = {}
  local c0, r0, c1, r1 = cells_of(bx, by, bw, bh + 1)   -- the row under the feet counts as touching
  for li = 1, 3 do
    local mp = S.layers[li]
    for cy = r0, r1 do for cx = c0, c1 do
      local tid = mp:get(cx, cy)
      local fl = tid >= 0 and S.tileset.def.flags[tid]
      if fl then
        for name in pairs(fl) do
          if not BUILTIN[name] then
            local key = name .. "@" .. li .. ":" .. cx .. "," .. cy
            local tile = { x = cx, y = cy, layer = LAYERS[li], id = tid }
            now[key] = { name, tile }
          end
        end
      end
    end end
  end
  for key, v in pairs(now) do
    if not a.touching[key] then call_flag(v[1], "on_touch", a, v[2]) end
    call_flag(v[1], "on_stand", a, v[2])
  end
  for key, v in pairs(a.touching) do
    if not now[key] then call_flag(v[1], "on_leave", a, v[2]) end
  end
  a.touching = now
end

-- ---------------------------------------------------------------- behaviours
local function approach(v, target, step)
  if v < target then return math.min(v + step, target) end
  return math.max(v - step, target)
end

local function platformer(a)
  local t = a.def
  local bx, by, bw, bh = box(a)
  local in_water = touching_flag(bx, by + bh // 2, bw, 1, "water")
  local on_ladder = touching_flag(bx + bw // 2, by, 1, bh, "ladder")
  local ground = on_ground(a)
  local slippery = ground and touching_flag(bx, by + bh, bw, 1, "slippery")
  local speed = t.speed * (in_water and 0.6 or 1)
  local dir = (kb.btn("RIGHT") and 1 or 0) - (kb.btn("LEFT") and 1 or 0)
  if dir ~= 0 then a.face = dir end
  local accel = (ground and (slippery and 150 or 1200) or 700) * DT
  a.vx = approach(a.vx, dir * speed, accel)
  local g = t.gravity * 10
  if on_ladder and (kb.btn("UP") or kb.btn("DOWN")) then a.climbing = true end
  if not on_ladder then a.climbing = false end
  if a.climbing then
    a.vy = ((kb.btn("DOWN") and 1 or 0) - (kb.btn("UP") and 1 or 0)) * speed * 0.7
    a.drop = kb.btn("DOWN")
    if pressed_a() then a.climbing = false; a.vy = -math.sqrt(2 * g * t.jump) * 0.8 end
  else
    a.drop = false
    a.vy = math.min(a.vy + g * (in_water and 0.3 or 1) * DT, in_water and 60 or 300)
    if pressed_a() and (ground or in_water) then
      a.vy = -math.sqrt(2 * g * t.jump) * (in_water and 0.6 or 1)
      cue("jump", function() kb.tone("square", 660, 0.06, 0.25):play() end)
    end
    if not kb.btn("A") and a.vy < 0 and not in_water then a.vy = a.vy + g * DT end   -- short hops
  end
  local hitx, hity, dy = move(a)
  if hitx then a.vx = 0 end
  if hity then
    if dy < 0 then   -- head hit: breakable tiles break
      local nbx, nby, nbw = box(a)
      local c0, _, c1 = cells_of(nbx, nby - 1, nbw, 1)
      local row = math.floor((nby - 1) / S.ts)
      for cx = c0, c1 do
        if has_flag(S.layers[2]:get(cx, row), "breakable") then
          S.layers[2]:set(cx, row, -1)
          S.mini_dirty = true
          cue("break", function() kb.tone("noise", 400, 0.1, 0.4):play() end)
        end
      end
    end
    a.vy = 0
  end
  a.on_ground = on_ground(a)
  if a.on_ground and touching_flag(bx, by + bh, bw, 1, "bouncy") and a.vy >= 0 then
    a.vy = -math.sqrt(2 * g * t.jump) * 1.5
    cue("bounce", function() kb.sweep("triangle", 300, 900, 0.15, 0.3):play() end)
  end
  a.moving = math.abs(a.vx) > 5 or not a.on_ground
end

local function topdown(a)
  local t = a.def
  local bx, by, bw, bh = box(a)
  local in_water = touching_flag(bx, by, bw, bh, "water")
  local slippery = touching_flag(bx, by, bw, bh, "slippery")
  local dx = (kb.btn("RIGHT") and 1 or 0) - (kb.btn("LEFT") and 1 or 0)
  local dy = (kb.btn("DOWN") and 1 or 0) - (kb.btn("UP") and 1 or 0)
  if dx ~= 0 then a.face = dx end
  if dx ~= 0 or dy ~= 0 then a.look_x, a.look_y = dx, dy end   -- the way it last moved (scripts: a sword, a shot)
  local speed = t.speed * (in_water and 0.5 or 1)
  local k = (dx ~= 0 and dy ~= 0) and 0.7071 or 1
  local accel = (slippery and 200 or 2000) * DT
  a.vx = approach(a.vx, dx * speed * k, accel)
  a.vy = approach(a.vy, dy * speed * k, accel)
  local hitx, hity = move(a)
  if hitx then a.vx = 0 end
  if hity then a.vy = 0 end
  a.moving = math.abs(a.vx) + math.abs(a.vy) > 5
end

local function patrol(a)
  local t = a.def
  local g = t.gravity * 10
  a.vx = a.dir * t.speed
  if g > 0 then a.vy = math.min(a.vy + g * DT, 300) end
  local hitx, hity = move(a)
  if hity then a.vy = 0 end
  local bx, by, bw, bh = box(a)
  -- turn at walls, and at ledges when walking on ground
  local ahead = a.dir > 0 and bx + bw or bx - 1
  local ledge = g > 0 and on_ground(a) and not P.floor_at(ahead, by + bh)
  if hitx or ledge then a.dir = -a.dir end
  a.face = a.dir
  a.moving = true
end

local function chaser(a)
  local t, p = a.def, S.player
  a.vx, a.vy = 0, 0
  if p then
    local dx, dy = p.x - a.x, p.y - a.y
    local d = math.sqrt(dx * dx + dy * dy)
    if d > 1 and d <= t.range then
      a.vx, a.vy = dx / d * t.speed, dy / d * t.speed
      if dx ~= 0 then a.face = dx > 0 and 1 or -1 end
    end
  end
  move(a)
  a.moving = a.vx ~= 0 or a.vy ~= 0
end

-- an enemy is hit (stomped on, shot): gone, or after as many hits as it takes. True when it is gone
function P.hit(b)
  b.hp = (b.hp or b.def.health or 1) - 1
  if b.hp <= 0 then
    b.alive = false
    cue("stomp", function() kb.sweep("square", 600, 200, 0.12, 0.4):play() end)
    return true
  end
  b.blink_until = kb.time() + 0.4
  cue("hit", function() kb.tone("square", 220, 0.06, 0.3):play() end)
  return false
end

-- a shot flies until it hits a wall or somebody, has gone as far as it goes, or leaves the map
function P.shot(a)
  local t = a.def
  if not a.aimed then a.aimed, a.vx, a.vy = true, a.vx ~= 0 and a.vx or t.speed, a.vy end   -- (one placed on the map flies to the right)
  if t.gravity > 0 then a.vy = math.min(a.vy + t.gravity * 10 * DT, 400) end
  local bx, by, bw, bh = box(a)
  local inside = S.layers[2]:hits(bx, by, bw, bh)
  local hitx, hity, dy = false, false, 0
  if not inside then hitx, hity, dy = move(a) end
  a.flown = (a.flown or 0) + math.sqrt(a.vx * a.vx + a.vy * a.vy) * DT
  if a.vx ~= 0 then a.face = a.vx > 0 and 1 or -1 end
  a.moving = true
  local hits = t.way or 0   -- 0 enemies, 1 the player, 2 both
  if inside or hitx or hity then
    if hits ~= 1 then   -- the player's shots break breakable tiles
      bx, by, bw, bh = box(a)
      local x = hitx and (a.vx > 0 and bx + bw or bx - 1) or bx + bw // 2
      local y = hity and (dy > 0 and by + bh or by - 1) or by + bh // 2
      local cx, cy = math.floor(x / S.ts), math.floor(y / S.ts)
      if has_flag(S.layers[2]:get(cx, cy), "breakable") then
        S.layers[2]:set(cx, cy, -1)
        S.mini_dirty = true
        cue("break", function() kb.tone("noise", 400, 0.1, 0.4):play() end)
      end
    end
    a.alive = false
    return
  end
  bx, by, bw, bh = box(a)
  if (t.range > 0 and a.flown >= t.range) or bx + bw < -16 or by + bh < -64 or bx > S.mapdef.w * S.ts + 16 or by > S.mapdef.h * S.ts + 16 then
    a.alive = false
    return
  end
  if hits ~= 1 then
    for _, b in ipairs(actors) do
      if b.alive and b ~= a.owner and (b.behaviour == "patrol" or b.behaviour == "chaser") and game.touching(a, b) then
        a.alive = false
        P.hit(b)
        return
      end
    end
  end
  if hits ~= 0 and S.player and a.owner ~= S.player and game.touching(a, S.player) then
    a.alive = false
    hurt(S.player)
  end
end

-- one object shoots another: a shot named `name` leaves `from` the way it faces ("facing"), at the player ("player"),
-- "up", "down", "left" or "right"; no more than `most` of them from it at once. Returns the shot, or nil
function game.shoot(name, from, aim, most)
  from = from or S.player
  if not from or S.w3 then return nil end
  if most and most > 0 then
    local n = 0
    for _, b in ipairs(actors) do if b.alive and b.owner == from and b.type == name then n = n + 1 end end
    if n >= most then return nil end
  end
  local dx, dy = from.face, 0
  local bx, by, bw, bh = box(from)
  local cx, cy = bx + bw / 2, by + bh / 2
  if aim == "up" then dx, dy = 0, -1 elseif aim == "down" then dx, dy = 0, 1
  elseif aim == "left" then dx, dy = -1, 0 elseif aim == "right" then dx, dy = 1, 0
  elseif aim == "player" then
    if not S.player then return nil end
    local px, py, pw, ph = box(S.player)
    dx, dy = px + pw / 2 - cx, py + ph / 2 - cy
  elseif from.behaviour == "topdown" then dx, dy = from.look_x, from.look_y end
  local len = math.sqrt(dx * dx + dy * dy)
  if len < 0.001 then dx, dy, len = 1, 0, 1 end
  dx, dy = dx / len, dy / len
  local a = game.spawn(name, cx, cy)
  if not a then return nil end
  -- its box in the middle of the shooter's, then out to its edge
  local out = math.min(dx ~= 0 and (bw + a.w) / 2 / math.abs(dx) or 1e9, dy ~= 0 and (bh + a.h) / 2 / math.abs(dy) or 1e9)
  a.x = math.floor(cx + dx * out - a.w / 2 + 0.5) + a.ox - a.hx
  a.y = math.floor(cy + dy * out - a.h / 2 + 0.5) + a.oy - a.hy
  a.owner, a.aimed = from, true
  a.vx, a.vy = dx * a.def.speed, dy * a.def.speed
  if dx ~= 0 then a.face = dx > 0 and 1 or -1 end
  cue("shoot", function() kb.sweep("square", 900, 300, 0.09, 0.25):play() end)
  return a
end

-- how many objects of a type are on the map
function game.count(name)
  local n = 0
  for _, a in ipairs(actors) do if a.alive and a.type == name then n = n + 1 end end
  return n
end

-- the player starts again from here (x, y: map pixels; nothing: where they are now)
function game.checkpoint(x, y)
  local p = S.player
  if not p then return end
  S.start_x, S.start_y = x or p.x, y or p.y
  if G.debug then kb.log(string.format("studio: checkpoint %d %d", S.start_x, S.start_y)) end
end

function P.reach_check(a)   -- the player gets to it: from now on they start again here
  if S.check == a then return end
  if S.check then S.check.moving = false end
  S.check, a.moving, a.t0 = a, true, kb.time()
  local p = S.player
  local bx, by, bw, bh = box(a)
  game.checkpoint(math.floor(bx + bw / 2 - p.w / 2) + p.ox - p.hx, by + bh - p.h + p.oy - p.hy)
  cue("checkpoint", function() kb.sweep("triangle", 523, 1047, 0.2, 0.35):play() end)
end

-- the areas of the map the player is in; true when getting to one led to another map
function P.areas()
  for i, r in ipairs(S.mapdef.areas or {}) do
    local bx, by, bw, bh = box(S.player)
    local is = kb.overlap(bx, by, bw, bh, r[1] * S.ts, r[2] * S.ts, r[3] * S.ts, r[4] * S.ts)
    local was = S.in_area[i]
    S.in_area[i] = is
    if is and not was and P.reach(i) then return true end
  end
  return false
end

-- objects that went away in this frame: their "When it is gone" events, once
function P.gone()
  local gen = S.gen
  for _, a in ipairs(actors) do
    if not a.alive and not a.gone then
      a.gone = true
      fire_all(obj_events(a), "removed", a, "object")
      if S.gen ~= gen or S.won then return true end
    end
  end
  return false
end

local RUN = { platformer = platformer, topdown = topdown, patrol = patrol, chaser = chaser, shot = P.shot }

-- ---------------------------------------------------------------- the game loop
-- a new game: the score and the variables start again, then the first map
local function start_game(map)
  local from_title = S.mode == "title"
  S.score, S.deaths, S.won, S.mode, S.frozen = 0, 0, false, "play", false
  S.talk = nil   -- a talk from before (Play in editor's Restart or Play here can start over in the middle of one)
  game.data = {}
  if not from_title then   -- from the title, the variables are already fresh (and a title menu option may have set some)
    S.vars = {}
    for _, v in ipairs(G.vars or {}) do S.vars[v.name] = v.value end
  end
  running, S.game_timers = {}, {}
  if G.debug then kb.log("studio: game starts") end
  if G.title and G.title.music then game.music(nil) end   -- the title's music ends with the title
  S.fade, S.flash, S.trans, S.faded = nil, nil, nil, false
  S.game_frames, S.hud_hidden = 0, {}
  S.scene, S.cam_x, S.cam_y = nil, nil, nil
  local first = map or G.start_map or 1
  load_map(first)
  local fm = G.maps[first]
  if fm and fm.transition and S.mode == "play" then   -- the first map opens the way it was told to
    S.trans = { to = first, kind = fm.transition, colour = fm.trans_colour or 0, frames = math.max(1, fm.trans_frames or 24), t = 0, out = false }
  end
  fire_all(E.game, "start", nil, "game")
end

local function title_screen()
  S.mode, S.won, S.mode_t0 = "title", false, kb.time()
  S.vars = {}
  for _, v in ipairs(G.vars or {}) do S.vars[v.name] = v.value end
  S.score = 0
  S.fade, S.flash, S.trans = nil, nil, nil
  if G.title.pal then set_palette(G.palettes[G.title.pal]) end
  game.music(G.title.music)
  if G.debug then kb.log("studio: title screen") end
end
-- the title screen, from the game (or the end screen) or as the game is switched on
function P.title(from_dark) P.to_card(G.title, title_screen, from_dark) end

-- ---------------------------------------------------------------- dialogue and menus
-- Dialogue boxes (who speaks, a portrait, the words typed out, choices) and the ready-made menus (pause, game over,
-- the title's menu), in the project's look: a font, a box style and colours. The Studio's previews draw the same
-- layout (studio/st_talk.c): change both together.
local LOOK = G.look or { font = "mono", box = "plain", bg = 0, border = 4, ink = 4, accent = 3, speed = 40, top = false }
local MENUS = G.menus or { pause = false, lives = 0, title_menu = false }
local MARGIN, PAD, FACE = 6, 6, 32

-- the font: the console's own (kb.text), or a picture of 96 characters made by the Studio (fonts/<id>.png)
local FONT = G.font                    -- { file, cw, ch, adv = { 96 widths } } or nil
local font_img = FONT and img(FONT.file)
local LINE_H = (FONT and FONT.ch or 8) + 2

-- where a character (a piece of UTF-8 text) is in the font's picture: the 96 of ASCII, then the accented letters
local CHAR_AT = {}
for b = 32, 126 do CHAR_AT[string.char(b)] = b - 32 end
if FONT then
  local n = 96
  for ch in (FONT.chars or ""):gmatch(utf8.charpattern) do CHAR_AT[ch] = n n = n + 1 end
end
local function char_index(ch) return CHAR_AT[ch] or 31 end   -- '?'

-- how many letters a text has, and its first n: an accented letter is one, though it takes two bytes
local function letters(s) return utf8.len(s) or #s end
local function first_letters(s, n)
  if n <= 0 then return "" end
  if not utf8.len(s) then return s:sub(1, n) end
  local at = utf8.offset(s, n + 1)
  return at and s:sub(1, at - 1) or s
end

-- how wide a line of text is in the game's font
function game.text_width(text)
  text = tostring(text)
  if not FONT then return kb.textwidth(text) end
  local w, best = 0, 0
  for ch in text:gmatch(utf8.charpattern) do
    if ch == "\n" then best = math.max(best, w) w = 0 else w = w + FONT.adv[char_index(ch) + 1] end
  end
  best = math.max(best, w)
  return best > 0 and best - 1 or 0
end

-- writes text in the game's font (the one chosen on the Studio's Menus & text page); returns its width
function game.text(text, x, y, colour)
  text = tostring(text)
  colour = colour or LOOK.ink
  if not FONT then return kb.text(text, x, y, colour) end
  kb.pal(4, colour)
  local x0 = x
  for ch in text:gmatch(utf8.charpattern) do
    if ch == "\n" then x, y = x0, y + LINE_H
    else
      local n = char_index(ch)
      font_img:region((n % 16) * FONT.cw, (n // 16) * FONT.ch, FONT.cw, FONT.ch, x, y)
      x = x + FONT.adv[n + 1]
    end
  end
  kb.pal()
  return game.text_width(text)
end

-- the project's own box: a sprite's first frame cut in nine (corners a third of its size each) whose corners stay
-- as drawn while its edges and middle repeat (the Studio's preview: picture_box in studio/st_talk.c)
local BOX_SPR = LOOK.box == "picture" and LOOK.box_sprite and sprites[LOOK.box_sprite]
if BOX_SPR and (BOX_SPR.def.w < 3 or BOX_SPR.def.h < 3) then BOX_SPR = nil end
local function picture_box(x, y, w, h)
  local d = BOX_SPR.def
  local im = img(d.file)
  local cw, ch = d.w // 3, d.h // 3
  local mw, mh = d.w - 2 * cw, d.h - 2 * ch
  local xs, ws, sxs = { x, x + cw, x + w - cw }, { cw, w - 2 * cw, cw }, { 0, cw, d.w - cw }
  local ys, hs, sys = { y, y + ch, y + h - ch }, { ch, h - 2 * ch, ch }, { 0, ch, d.h - ch }
  for r = 1, 3 do
    for c = 1, 3 do
      local pw, ph = c == 2 and mw or cw, r == 2 and mh or ch
      if pw > 0 and ph > 0 then
        for yy = 0, hs[r] - 1, ph do
          for xx = 0, ws[c] - 1, pw do
            im:region(sxs[c], sys[r], math.min(pw, ws[c] - xx), math.min(ph, hs[r] - yy), xs[c] + xx, ys[r] + yy)
          end
        end
      end
    end
  end
end

-- a box in the look's style
local function draw_box(x, y, w, h)
  local bg, br = LOOK.bg, LOOK.border
  if LOOK.box == "none" then return end   -- the words alone
  if LOOK.box == "picture" and BOX_SPR then picture_box(x, y, w, h) return end
  if LOOK.box == "round" then
    kb.rectfill(x + 1, y + 1, w - 2, h - 2, bg)
    kb.line(x + 2, y, x + w - 3, y, br)
    kb.line(x + 2, y + h - 1, x + w - 3, y + h - 1, br)
    kb.line(x, y + 2, x, y + h - 3, br)
    kb.line(x + w - 1, y + 2, x + w - 1, y + h - 3, br)
    kb.pset(x + 1, y + 1, br) kb.pset(x + w - 2, y + 1, br)
    kb.pset(x + 1, y + h - 2, br) kb.pset(x + w - 2, y + h - 2, br)
  elseif LOOK.box == "double" then
    kb.rectfill(x, y, w, h, bg)
    kb.rect(x, y, w, h, br)
    kb.rect(x + 2, y + 2, w - 4, h - 4, br)
  elseif LOOK.box == "shadow" then
    kb.rectfill(x + 3, y + 3, w, h, br)
    kb.rectfill(x, y, w, h, bg)
    kb.rect(x, y, w, h, br)
  else
    kb.rectfill(x, y, w, h, bg)
    kb.rect(x, y, w, h, br)
  end
end
game.box = draw_box

-- text broken into lines that fit `width` pixels (a word longer than a line is cut)
local function wrap(text, width)
  local lines, cur = {}, ""
  for para in (text .. "\n"):gmatch("([^\n]*)\n") do
    cur = ""
    for word in para:gmatch("%S+") do
      local trial = cur == "" and word or cur .. " " .. word
      if game.text_width(trial) <= width then
        cur = trial
      else
        if cur ~= "" then lines[#lines + 1] = cur end
        while game.text_width(word) > width do   -- longer than a line: as much as fits
          local k = 1
          while k < letters(word) and game.text_width(first_letters(word, k + 1)) <= width do k = k + 1 end
          local part = first_letters(word, k)
          lines[#lines + 1] = part
          word = word:sub(#part + 1)
        end
        cur = word
      end
    end
    lines[#lines + 1] = cur
  end
  while #lines > 0 and lines[#lines] == "" do lines[#lines] = nil end
  return lines
end

local ROWS = math.max(2, 40 // LINE_H)
local BOX_H = math.max(ROWS * LINE_H + 2 * PAD - 2, FACE + 2 * PAD)
local TAB_H = LINE_H + 4
local BOX_Y = LOOK.top and MARGIN + TAB_H - 1 or SCREEN - MARGIN - BOX_H

local function blip()
  if LOOK.blip and LOOK.blip ~= "" then game.sound(LOOK.blip) end
end

-- the talk in progress: S.talk = { def, line, pages, page, shown, t0, sel, done, chose }
local function talk_line(t)
  local ln = t.def.lines[t.line]
  local face = ln.portrait and sprites[ln.portrait]
  local tx = MARGIN + PAD + (face and FACE + PAD or 0)
  local pages, lines = {}, wrap(game.fill(ln.text), SCREEN - MARGIN - PAD - tx)
  for i = 1, math.max(1, #lines), ROWS do
    local page = {}
    for k = i, math.min(i + ROWS - 1, #lines) do page[#page + 1] = lines[k] end
    pages[#pages + 1] = page
  end
  t.pages, t.page, t.shown, t.t0, t.face, t.tx = pages, 1, 0, kb.time(), face, tx
  t.letters = 0
  for _, l in ipairs(pages[1]) do t.letters = t.letters + letters(l) end
end

local function talk_start(def, done, chose)
  local t = { def = def, line = 1, sel = 1, done = done, chose = chose }
  talk_line(t)
  S.talk = t
  if G.debug then kb.log("studio: dialogue " .. def.name) end
end

-- shows a dialogue (by its name in the Studio) over the game, which waits while it is open. In an event it waits
-- until the talk is over and returns the number of the choice taken (or nil); in a script it returns at once and
-- done(choice) is called at the end.
function game.dialogue(name, done)
  local def = G.dialogues and G.dialogues[name]
  if not def then script_error("game.dialogue", "there is no dialogue called \"" .. tostring(name) .. "\"") return nil end
  talk_start(def, done)
  if coroutine.isyieldable() then
    local t = S.talk
    while S.talk do coroutine.yield(1) end
    return t.chose
  end
end

-- one box of words, without making a dialogue in the Studio
function game.say(text, who, portrait)
  local spr
  for i, sp in ipairs(sprites) do if sp.def.name == portrait then spr = i end end
  local def = { name = "(say)", lines = { { who = who, portrait = spr, text = tostring(text) } }, choices = {} }
  talk_start(def)
  if coroutine.isyieldable() then while S.talk do coroutine.yield(1) end end
end

function game.talking() return S.talk ~= nil end

local function talk_end(t)
  S.talk = nil
  if G.debug then kb.log("studio: dialogue ends" .. (t.chose and (", choice " .. t.chose) or "")) end
  if t.done then
    local ok, err = pcall(t.done, t.chose)
    if not ok then script_error("dialogue", err) end
  end
end

local function update_talk()
  local t = S.talk
  local page = t.pages[t.page]
  local before = math.floor(t.shown)
  if t.shown < t.letters then
    t.shown = LOOK.speed > 0 and not P.set.instant and math.min(t.letters, t.shown + LOOK.speed / 60) or t.letters
    if math.floor(t.shown) ~= before and math.floor(t.shown) % 2 == 0 then blip() end
    if pressed_a() or kb.btnp("B") then t.shown = t.letters end   -- the rest of the page at once
    return
  end
  local last_page = t.page == #t.pages
  local last_line = t.line == #t.def.lines
  local choices = t.def.choices or {}
  if last_page and last_line and #choices > 0 then
    if kb.btnp("UP") then t.sel = (t.sel - 2) % #choices + 1 blip() end
    if kb.btnp("DOWN") then t.sel = t.sel % #choices + 1 blip() end
    if pressed_a() then
      local c = choices[t.sel]
      t.chose = t.sel
      if G.debug then kb.log("studio: chose " .. c.text) end
      if c.var and c.var ~= "" then game.set_var(c.var, c.value or 0) end
      local next_def = c.next and c.next ~= "" and G.dialogues[c.next]
      if next_def then
        t.def, t.line, t.sel = next_def, 1, 1
        talk_line(t)
        if G.debug then kb.log("studio: dialogue " .. next_def.name) end
      else
        talk_end(t)
      end
    end
    return
  end
  if pressed_a() or kb.btnp("B") then
    if not last_page then
      t.page, t.shown, t.letters = t.page + 1, 0, 0
      for _, l in ipairs(t.pages[t.page]) do t.letters = t.letters + letters(l) end
    elseif not last_line then
      t.line = t.line + 1
      talk_line(t)
    else
      talk_end(t)
    end
  end
end

local function draw_talk()
  local t = S.talk
  local ln = t.def.lines[t.line]
  local x, w, y, h = MARGIN, SCREEN - 2 * MARGIN, BOX_Y, BOX_H
  draw_box(x, y, w, h)
  if t.face then
    local d = t.face.def
    local big = math.max(d.w, d.h)
    local dw, dh
    if big > FACE then dw, dh = d.w * FACE // big, d.h * FACE // big
    else local k = FACE // big dw, dh = d.w * k, d.h * k end
    img(d.file):scaled(0, 0, d.w, d.h, x + PAD + (FACE - math.max(1, dw)) // 2, y + PAD + (FACE - math.max(1, dh)) // 2,
                       math.max(1, dw), math.max(1, dh))
  end
  if ln.who and ln.who ~= "" then
    local who = T(ln.who)
    local nw, tx = game.text_width(who) + 10, x + 6
    local ty = LOOK.top and MARGIN or y - TAB_H + 1
    draw_box(tx, ty, nw, TAB_H)
    game.text(who, tx + 5, ty + 3, LOOK.accent)
  end
  local left = math.floor(t.shown)
  for i, l in ipairs(t.pages[t.page]) do
    if left <= 0 then break end
    game.text(first_letters(l, left), t.tx, y + PAD + (i - 1) * LINE_H, LOOK.ink)
    left = left - letters(l)
  end
  local done = t.shown >= t.letters
  local choices = t.def.choices or {}
  if done and t.page == #t.pages and t.line == #t.def.lines and #choices > 0 then
    local cw = 0
    for _, c in ipairs(choices) do cw = math.max(cw, game.text_width(T(c.text))) end
    cw = cw + 20
    local ch = #choices * LINE_H + 8
    local cx, cy = SCREEN - MARGIN - cw, LOOK.top and y + h + 2 or y - ch - 2
    draw_box(cx, cy, cw, ch)
    for i, c in ipairs(choices) do
      local col = i == t.sel and LOOK.accent or LOOK.ink
      if i == t.sel then game.text(">", cx + 4, cy + 4 + (i - 1) * LINE_H, col) end
      game.text(T(c.text), cx + 12, cy + 4 + (i - 1) * LINE_H, col)
    end
  elseif done and math.floor(kb.time() * 3) % 2 == 0 then   -- more to read: a small arrow
    local ax, ay = x + w - PAD - 5, y + h - PAD - 3
    kb.line(ax, ay, ax + 4, ay, LOOK.ink)
    kb.line(ax + 1, ay + 1, ax + 3, ay + 1, LOOK.ink)
    kb.pset(ax + 2, ay + 2, LOOK.ink)
  end
end

-- a menu: { title, items = { { text, run } }, sel, low }. An item with `change` instead of `run` is a choice: LEFT,
-- RIGHT and A change it, and the menu stays open. A menu longer than the screen scrolls.
local function menu_open(title, items, low)
  S.menu = { title = title, items = items, sel = 1, low = low, t0 = kb.time() }
  if G.debug then kb.log("studio: menu " .. (title ~= "" and title or "title")) end
end

local function item_words(it) return type(it.text) == "function" and it.text() or it.text end

local function update_menu()
  local m = S.menu
  if kb.btnp("UP") then m.sel = (m.sel - 2) % #m.items + 1 blip() end
  if kb.btnp("DOWN") then m.sel = m.sel % #m.items + 1 blip() end
  if kb.time() - m.t0 < 0.15 then return end   -- the press that opened it does not choose
  local choice = m.items[m.sel]
  if choice.change then
    local dir = (pressed_a() or kb.btnp("RIGHT")) and 1 or kb.btnp("LEFT") and -1
    if dir then
      blip()
      choice.change(dir)
      if G.debug then kb.log("studio: menu " .. item_words(choice)) end
      return
    end
  end
  if choice.run and (pressed_a() or (kb.btnp("START") and m.start_choose)) then
    local item = choice
    S.menu = nil
    if G.debug then kb.log("studio: menu " .. item_words(item)) end
    item.run()
  elseif m.back and (kb.btnp("B") or kb.btnp("START")) then
    S.menu = nil
    m.back()
  end
end

local function draw_menu()
  local m = S.menu
  local iw, words = 0, {}
  for i, it in ipairs(m.items) do
    words[i] = type(it.text) == "function" and it.text() or T(it.text)   -- (a function has them translated already)
    iw = math.max(iw, game.text_width(words[i]))
  end
  local title = T(m.title)
  local tw = title ~= "" and game.text_width(title) or 0
  local w = math.max(tw, iw + 12) + 24
  local top = m.title ~= "" and LINE_H + 6 or 0
  local rows = math.min(#m.items, (SCREEN - 24 - top) // LINE_H)   -- those that fit; the list moves with the choice
  local first = math.max(0, math.min(m.sel - (rows + 1) // 2, #m.items - rows))
  local h = top + rows * LINE_H + 10
  local x, y = (SCREEN - w) // 2, m.low and SCREEN - h - 10 or (SCREEN - h) // 2
  draw_box(x, y, w, h)
  if top > 0 then game.text(title, x + (w - tw) // 2, y + 6, LOOK.accent) end
  for i = first + 1, first + rows do
    local col = i == m.sel and LOOK.accent or LOOK.ink
    local iy = y + 6 + top + (i - 1 - first) * LINE_H
    if i == m.sel then game.text(">", x + 8, iy, col) end
    game.text(words[i], x + 18, iy, col)
  end
  if first > 0 then game.text("^", x + w - 12, y + 6 + top, LOOK.ink) end
  if first + rows < #m.items then game.text("v", x + w - 12, y + 6 + top + (rows - 1) * LINE_H, LOOK.ink) end
end

local function to_title()
  game.music(nil)
  if G.title then P.title() else start_game() end
end

local pause_menu
pause_menu = function()
  local items = {
    { text = "Continue", run = function() end },
    { text = "Restart this map", run = function() S.map_again() end },
  }
  if (MENUS.saves or 0) > 0 then
    items[#items + 1] = { text = "Save the game", run = function()
      if game.save() then message("Saved", 2) else message("Could not save", 2) end
    end }
  end
  if P.has then items[#items + 1] = { text = "Settings", run = function() P.open(pause_menu) end } end
  items[#items + 1] = { text = G.title and "Quit to the title" or "Start again", run = to_title }
  menu_open("PAUSED", items, false)
  S.menu.back = function() end
end

S.map_again = function()
  local e = S.entry
  if e then
    S.score = e.score
    for k in pairs(S.vars) do S.vars[k] = e.vars[k] end
    for k, v in pairs(e.vars) do S.vars[k] = v end
  end
  load_map(S.map_index)
end

S.game_over = function()
  if not MENUS or (MENUS.lives or 0) <= 0 then return end
  if G.debug then kb.log("studio: game over") end
  cue("game over", function() kb.sweep("square", 440, 110, 0.6, 0.4):play() end)
  menu_open("GAME OVER", {
    { text = "Try again", run = function() S.deaths = 0 S.map_again() end },
    { text = G.title and "Quit to the title" or "Start again", run = to_title },
  }, false)
end

-- ---------------------------------------------------------------- saved games
-- Up to G.menus.saves slots, all in the cartridge's one save (kb.save): where the player is (map, place), the score,
-- deaths, the variables and what scripts keep in game.data (numbers, text, true/false and tables of them).
local SAVES = { slots = {} }
local saves_read = false
local function read_saves()
  if saves_read then return end
  saves_read = true
  local text = kb.load()
  if not text then return end
  local chunk = load("return " .. text, "=save", "t", {})
  local ok, t = false, nil
  if chunk then ok, t = pcall(chunk) end
  if ok and type(t) == "table" and type(t.slots) == "table" then SAVES = t
  else script_error("saved game", "the save could not be read; starting without it") end
end

-- a value as Lua text: plain values and tables of them (anything else is left out)
local function serialize(v, depth)
  local t = type(v)
  if t == "number" then
    if v ~= v or v == math.huge or v == -math.huge then return "0" end
    return string.format("%.17g", v)
  elseif t == "string" then return string.format("%q", v)
  elseif t == "boolean" then return tostring(v)
  elseif t == "table" and depth < 6 and not v.type_index then
    local parts = {}
    for k, x in pairs(v) do
      local kt, xs = type(k), serialize(x, depth + 1)
      if xs and (kt == "string" or kt == "number") then parts[#parts + 1] = "[" .. serialize(k, depth + 1) .. "]=" .. xs end
    end
    table.sort(parts)
    return "{" .. table.concat(parts, ",") .. "}"
  end
  return nil
end

S.slot = 1   -- the slot being played: chosen when a game starts, kept when it is loaded

-- saves the game being played into a slot (the one being played when none is given); false if it cannot
function game.save(slot)
  slot = math.floor(slot or S.slot or 1)
  local max = MENUS.saves or 0
  if max < 1 or slot < 1 or slot > max then script_error("game.save", "this game has no save slot " .. slot .. " (Menus & text: Save slots)") return false end
  if S.mode ~= "play" or not S.mapdef then return false end
  read_saves()
  local rec = { map = S.mapdef.name, map_index = S.map_index, score = S.score, deaths = S.deaths, vars = S.vars,
                data = game.data, frame = kb.frame() }
  if S.player then rec.x, rec.y = math.floor(S.player.x), math.floor(S.player.y) end
  SAVES.slots[slot] = rec
  SAVES.last = slot
  S.slot = slot
  local ok = kb.save(serialize(SAVES, 0))
  if G.debug then kb.log("studio: saved slot " .. slot .. (ok and "" or " (no save folder)")) end
  return ok
end

-- what is in a slot: { map = name, score = n, deaths = n } or nil
function game.saved(slot)
  read_saves()
  local rec = SAVES.slots[math.floor(slot or 1)]
  if type(rec) ~= "table" then return nil end
  return { map = rec.map, score = rec.score or 0, deaths = rec.deaths or 0 }
end

-- the slot saved last, or nil
function game.last_save()
  read_saves()
  local last = SAVES.last
  return last and SAVES.slots[last] and last or nil
end

-- empties a slot
function game.delete_save(slot)
  read_saves()
  SAVES.slots[math.floor(slot or 1)] = nil
  if SAVES.last == slot then SAVES.last = nil end
  kb.save(serialize(SAVES, 0))
end

-- carries on the game saved in a slot: its map, the player where it was, the score and everything else
function game.load(slot)
  read_saves()
  slot = math.floor(slot or 1)
  local rec = SAVES.slots[slot]
  if type(rec) ~= "table" then return false end
  local m = rec.map_index
  for i, mp in ipairs(G.maps) do if mp.name == rec.map then m = i end end
  if not G.maps[m or 0] then m = 1 end
  S.slot = slot
  S.loading = true
  start_game(m)
  S.loading = false
  S.score, S.deaths = rec.score or 0, rec.deaths or 0
  for k, v in pairs(type(rec.vars) == "table" and rec.vars or {}) do S.vars[k] = v end
  remember_entry()
  game.data = type(rec.data) == "table" and rec.data or {}
  if S.player and rec.x and rec.y then
    S.player.x, S.player.y = rec.x, rec.y
    S.start_x, S.start_y = rec.x, rec.y
  end
  if G.debug then kb.log("studio: loaded slot " .. slot) end
  return true
end

local function slot_words(i)
  local rec = game.saved(i)
  if not rec then return T("Slot") .. " " .. i .. ": " .. T("empty") end
  return T("Slot") .. " " .. i .. ": " .. T(rec.map) .. " (" .. rec.score .. ")"
end

local title_menu

-- ---------------------------------------------------------------- the Settings menu
-- what the player chose is read before the first picture and written each time it changes, next to the saved games
function P.keep()
  read_saves()
  local s, keys = P.set, {}
  for b, on in pairs(s.keys) do keys[b] = on end
  SAVES.settings = { lang = s.lang, speed = s.speed, contrast = s.contrast, calm = s.calm, instant = s.instant, longer = s.longer, keys = keys }
  kb.save(serialize(SAVES, 0))
end

function P.start()
  if not P.has then return end
  read_saves()
  local s, o = type(SAVES.settings) == "table" and SAVES.settings or {}, G.options or {}
  local set = P.set   -- only what this version of the game still offers
  if o.speed and (s.speed == 75 or s.speed == 50) then set.speed = s.speed end
  set.contrast = o.contrast and s.contrast == true or false
  set.calm = o.calm and s.calm == true or false
  set.instant = o.text and s.instant == true or false
  set.longer = o.text and s.longer == true or false
  if o.controls and type(s.keys) == "table" then
    local taken, keys, fine = {}, {}, true   -- every button once, or not at all: a damaged save must not lose one
    for _, b in ipairs(P.pads) do
      local on = s.keys[b] or b
      if type(on) ~= "string" or taken[on] then fine = false else taken[on] = true end
      if on ~= b then keys[b] = on end
    end
    for _, b in ipairs(P.pads) do if not taken[b] then fine = false end end
    if fine then set.keys = keys end
  end
  if G.langs and type(s.lang) == "string" then set.lang = s.lang end
  P.use_lang(set.lang)
end

-- ---------------------------------------------------------------- the best scores (the end screen's "Best scores")
-- The five best, with three letters each, kept with the saved games. A run that makes the list asks for its letters.
P.LETTERS = { " ", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
              "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "!" }
function P.best_list()
  read_saves()
  local list = {}
  for _, e in ipairs(type(SAVES.best) == "table" and SAVES.best or {}) do
    if type(e) == "table" and type(e.score) == "number" and #list < 5 then list[#list + 1] = { name = tostring(e.name or ""), score = math.floor(e.score) } end
  end
  table.sort(list, function(a, b) return a.score > b.score end)
  return list
end
function game.best_scores() return P.best_list() end

function P.best_open()
  local list, at = P.best_list(), nil
  if S.score > 0 then
    at = 1
    while list[at] and list[at].score >= S.score do at = at + 1 end
    if at > 5 then at = nil else
      table.insert(list, at, { name = "", score = S.score })
      list[6] = nil
    end
  end
  local letters = {}
  local last = type(SAVES.best_name) == "string" and SAVES.best_name or "AAA"
  for i = 1, 3 do
    letters[i] = 2
    for n, ch in ipairs(P.LETTERS) do if ch == last:sub(i, i) then letters[i] = n end end
  end
  S.best = { list = list, at = at, letters = letters, pos = at and 1 or nil, t0 = kb.time() }
end

function P.best_update()   -- true when the player is done
  local b = S.best
  if kb.time() - b.t0 < 0.2 then return false end
  if not b.pos then return kb.btnp("A") or kb.btnp("START") end
  local dir = (kb.btnrep("DOWN") and 1 or 0) - (kb.btnrep("UP") and 1 or 0)
  if dir ~= 0 then b.letters[b.pos] = (b.letters[b.pos] - 1 + dir) % #P.LETTERS + 1 blip() end
  if (kb.btnp("LEFT") or kb.btnp("B")) and b.pos > 1 then b.pos = b.pos - 1 blip() end
  if kb.btnp("RIGHT") and b.pos < 3 then b.pos = b.pos + 1 blip()
  elseif kb.btnp("A") or kb.btnp("START") then
    blip()
    if b.pos < 3 and not kb.btnp("START") then b.pos = b.pos + 1
    else
      local name = ""
      for i = 1, 3 do name = name .. P.LETTERS[b.letters[i]] end
      b.list[b.at].name = name
      b.pos, b.t0 = nil, kb.time()
      SAVES.best, SAVES.best_name = b.list, name
      local ok = kb.save(serialize(SAVES, 0))
      if G.debug then kb.log("studio: best score " .. b.at .. ": " .. name .. " " .. S.score .. (ok and "" or " (no save folder)")) end
    end
  end
  return false
end

function P.best_draw(c)
  local b = S.best
  kb.cls(c.bg)
  local head = T("BEST SCORES")
  kb.textc(head, SCREEN // 2, 26, c.ink, kb.textwidth(head, 2) > 232 and 1 or 2)
  for i = 1, 5 do
    local e, y = b.list[i], 66 + (i - 1) * 24
    local mine = i == b.at
    kb.text(i .. ".", 54, y, c.ink)
    if e then
      for k = 1, 3 do
        local ch = mine and b.pos and P.LETTERS[b.letters[k]] or e.name:sub(k, k)
        kb.text(ch, 78 + (k - 1) * 12, y, c.ink)
        if mine and b.pos == k and kb.frame() % 30 < 20 then kb.line(77 + (k - 1) * 12, y + 10, 85 + (k - 1) * 12, y + 10, c.ink) end
      end
      local s = tostring(e.score)
      kb.text(s, 186 - kb.textwidth(s), y, c.ink)
      if mine and not b.pos then kb.rect(48, y - 5, 144, 18, c.ink) end
    else
      kb.text("-", 78, y, c.ink)
    end
  end
  if b.pos then kb.textc(T("UP and DOWN: letters"), SCREEN // 2, 200, c.ink) kb.textc("A >", SCREEN // 2, 216, c.ink)
  elseif math.floor(kb.time() * 2) % 2 == 0 then kb.textc("A >", SCREEN // 2, 216, c.ink) end
end

local NAMES = { UP = "Up", DOWN = "Down", LEFT = "Left", RIGHT = "Right" }
local function button_name(b) return T(NAMES[b] or b) end

-- the controls: choose what a button does, then press the button that should do it; the two change places, so no
-- button is ever lost
function P.controls(back, sel)
  local does, any, items = G.options.does or {}, next(G.options.does or {}) ~= nil, {}
  for _, b in ipairs(P.pads) do
    if NAMES[b] or not any or does[b] then   -- with words for some buttons, the others do nothing in this game
      local what = does[b] and T(does[b]) or button_name(b)
      items[#items + 1] = { text = function() return what .. ": " .. button_name(P.set.keys[b] or b) end, run = function()
        S.menu = { ask = b, what = what, back_to = back, at = #items, t0 = kb.time(), items = {}, title = "" }
        for i, it in ipairs(items) do if it.pad == b then S.menu.at = i end end
      end, pad = b }
    end
  end
  items[#items + 1] = { text = "Put back", run = function()
    P.set.keys = {}
    P.keep()
    P.controls(back)
  end }
  items[#items + 1] = { text = "Back", run = back }
  menu_open("CONTROLS", items, false)
  S.menu.sel = sel or 1
  S.menu.back = back
end

function P.update_ask()   -- waiting for a button
  local m = S.menu
  if kb.time() - m.t0 < 0.15 then return end
  for _, on in ipairs(P.pads) do
    if P.raw.btnp(on) then
      local keys = P.set.keys
      local was = keys[m.ask] or m.ask
      for _, b in ipairs(P.pads) do if (keys[b] or b) == on then keys[b] = was end end
      keys[m.ask] = on
      for _, b in ipairs(P.pads) do if keys[b] == b then keys[b] = nil end end
      if G.debug then kb.log("studio: button " .. m.ask .. " is now " .. on) end
      blip()
      P.keep()
      P.controls(m.back_to, m.at)
      return
    end
  end
end

function P.draw_ask()
  local m = S.menu
  local a, b = T("Press a button for"), m.what
  local w = math.max(game.text_width(a), game.text_width(b)) + 24
  local h = 2 * LINE_H + 16
  local x, y = (SCREEN - w) // 2, (SCREEN - h) // 2
  draw_box(x, y, w, h)
  game.text(a, (SCREEN - game.text_width(a)) // 2, y + 7, LOOK.ink)
  game.text(b, (SCREEN - game.text_width(b)) // 2, y + 9 + LINE_H, LOOK.accent)
end

-- opens the Settings menu; back() is what opens after it
function P.open(back)
  local o, set, items = G.options or {}, P.set, {}
  local function choice(name, value, change)
    items[#items + 1] = { text = function() return T(name) .. ": " .. value() end, change = function(dir) change(dir) P.keep() end }
  end
  local function switch(name, key, on, off, after)
    choice(name, function() return T(set[key] and on or off) end, function() set[key] = not set[key] if after then after() end end)
  end
  if G.langs then
    choice("Language", function() return P.lang end, function(dir)
      local at, n = 0, #G.langs + 1
      for i, l in ipairs(G.langs) do if l.name == P.lang then at = i end end
      at = (at + dir) % n
      set.lang = at == 0 and G.langs.base or G.langs[at].name
      P.use_lang(set.lang)
    end)
  end
  if o.speed then
    choice("Speed", function() return set.speed .. "%" end, function(dir)
      local steps = { 100, 75, 50 }
      local at = set.speed == 75 and 2 or set.speed == 50 and 3 or 1
      set.speed = steps[(at - 1 + dir) % 3 + 1]
    end)
  end
  if o.contrast then
    switch("Colours", "contrast", "high contrast", "normal", function() set_palette(S.pal_wanted) end)
  end
  if o.calm then
    choice("Flashes, shaking", function() return T(set.calm and "off" or "on") end, function()
      set.calm = not set.calm
      if set.calm then S.flash, S.shake_until = nil, nil end
    end)
  end
  if o.text then
    choice("Words typed out", function() return T(set.instant and "off" or "on") end, function() set.instant = not set.instant end)
    switch("Long messages", "longer", "on", "off")
  end
  if o.controls then
    local at = #items + 1
    items[at] = { text = "Controls", run = function() P.controls(function() P.open(back) S.menu.sel = at end) end }
  end
  items[#items + 1] = { text = "Back", run = back }
  menu_open("SETTINGS", items, false)
  S.menu.back = back
end

-- a script's own way in (a sign, a phone, a button of its own): the game goes on when the menu closes
function game.settings()
  if not P.has or S.menu then return false end
  P.open(function() end)
  return true
end

-- the first time a game in several languages starts, it asks (each language's name is its own word for itself)
function P.first_time()
  if not (G.langs and G.langs.ask) or P.set.lang ~= "" then return end
  local items = {}
  local function add(name)
    items[#items + 1] = { text = name, run = function()
      P.set.lang = name
      P.use_lang(name)
      P.keep()
    end }
  end
  add(G.langs.base)
  for _, l in ipairs(G.langs) do add(l.name) end
  menu_open("", items, false)
  P.asking = S.menu
end

local function new_game(slot)
  S.slot = slot or 1
  cue("start", function() kb.sweep("square", 440, 880, 0.15, 0.3):play() end)
  start_game()
end

-- a list of the slots: to start a new game in one, or to carry on one that was saved
local function slot_menu(loading)
  local items = {}
  for i = 1, MENUS.saves do
    if not loading or game.saved(i) then
      items[#items + 1] = { text = slot_words(i), run = function()
        if loading then game.load(i) else new_game(i) end
      end }
    end
  end
  menu_open(loading and "LOAD" or "NEW GAME", items, true)
  S.menu.back = function() title_menu() end
end

-- the title screen's menu: the project's own items (Studio: Menus & text)
title_menu = function()
  local items = {}
  for _, it in ipairs(MENUS.items or { { text = "Start", kind = "new" } }) do
    local run
    if it.kind == "new" then
      run = function() if (MENUS.saves or 0) > 1 then slot_menu(false) else new_game(1) end end
    elseif it.kind == "continue" then
      if game.last_save() then run = function() game.load(game.last_save()) end end
    elseif it.kind == "load" then
      local any = false
      for i = 1, MENUS.saves or 0 do if game.saved(i) then any = true end end
      if any then run = function() slot_menu(true) end end
    elseif it.kind == "dialogue" then
      if it.ref ~= "" and G.dialogues and G.dialogues[it.ref] then run = function() game.dialogue(it.ref) end end
    elseif it.kind == "lua" then
      local env = setmetatable({ game = game, kb = kb }, { __index = _G })
      local chunk, err = load(it.lua, "=title menu", "t", env)
      if chunk then run = function()
        local ok, e = pcall(chunk)
        if not ok then script_error("title menu " .. it.text, e) end
      end else script_error("title menu " .. it.text, err) end
    elseif it.kind == "settings" then
      if P.has then run = function() P.open(title_menu) end end
    elseif it.kind == "quit" then
      run = function() kb.quit() end
    end
    if run then items[#items + 1] = { text = game.fill(it.text), run = run } end   -- (Continue only with a save)
  end
  if #items == 0 then items[1] = { text = "Start", run = function() new_game(1) end } end
  menu_open("", items, true)
  S.menu.start_choose = true
end

-- objects the player can talk to: those with a "talk" event or an on_talk function in their script
local function can_talk(a)
  local evs = obj_events(a)
  if evs then for _, ev in ipairs(evs) do if ev.when == "talk" then return true end end end
  return has_fn(a, "on_talk")
end

-- A next to such an object (their boxes within 6 pixels): its talk events and on_talk run, and A does nothing else
local function try_talk()
  local p = S.player
  if not p or S.frozen or not kb.btnp("A") then return false end
  local px, py, pw, ph = box(p)
  for _, a in ipairs(actors) do
    if a ~= p and a.alive and can_talk(a) then
      local ax, ay, aw, ah = box(a)
      if kb.overlap(px - 6, py - 6, pw + 12, ph + 12, ax, ay, aw, ah) then
        S.ate_a = kb.frame()
        if G.debug then kb.log("studio: talk to " .. a.type) end
        call_obj(a, "on_talk", p)
        fire_all(obj_events(a), "talk", a, "object")
        return true
      end
    end
  end
  return false
end

function init()
  S.score, S.deaths, S.won = 0, 0, false
  if #G.maps == 0 then S.empty = "This project has no maps yet" return end
  P.start()
  if G.title then P.title(true) else start_game() end
  P.first_time()
end

local function overlap(a, b)
  local ax, ay, aw, ah = box(a)
  local bx, by, bw, bh = box(b)
  return kb.overlap(ax, ay, aw, ah, bx, by, bw, bh)
end

-- ---------------------------------------------------------------- cutscenes
-- A cutscene (Game tab → Cutscenes) is a timeline on one map: the camera and objects move between keys ({tenths, x,
-- y, smooth}), cues happen at their frame. While one plays the game stands still (dialogue in it still works, and the
-- timeline waits for it). The Studio does the same sums (studio/st_scene.c): change both together.
local function scene_pos(keys, t)   -- t: tenths of a second
  local n = #keys
  if n == 0 then return nil end
  if t <= keys[1][1] then return keys[1][2], keys[1][3] end
  if t >= keys[n][1] then return keys[n][2], keys[n][3] end
  local k = 1
  while k + 1 <= n and keys[k + 1][1] <= t do k = k + 1 end
  local a, b = keys[k], keys[k + 1]
  local u = (t - a[1]) / (b[1] - a[1])
  if b[4] then u = u * u * (3 - 2 * u) end
  return a[2] + (b[2] - a[2]) * u, a[3] + (b[3] - a[3]) * u
end

local function scene_place(sc)   -- the camera and the objects where the timeline says
  local t = sc.f / 6
  if #sc.def.camera > 0 then S.cam_x, S.cam_y = scene_pos(sc.def.camera, t) end
  for _, tr in ipairs(sc.tracks) do
    local a = tr.actor
    if a and a.alive then
      local x, y = scene_pos(tr.keys, t)
      local dx, dy = x - a.x, y - a.y
      a.moving = math.abs(dx) + math.abs(dy) > 0.01
      if dx < -0.01 then a.face = -1 elseif dx > 0.01 then a.face = 1 end
      a.x, a.y, a.vx, a.vy = x, y, 0, 0
    end
  end
end

local function scene_cue(sc, c)
  local k = c.kind
  if k == "dialogue" then if c.ref ~= "" then game.dialogue(c.ref) end
  elseif k == "message" then message(c.text, math.max(1, c.a) / 10)
  elseif k == "sound" then if c.ref ~= "" then game.sound(c.ref) end
  elseif k == "music" then if c.ref ~= "" then game.music(c.ref) end
  elseif k == "wait" then sc.wait = true
  elseif k == "set_var" then if c.ref ~= "" then game.set_var(c.ref, c.a) end
  elseif k == "shake" then game.shake(math.max(1, c.a) / 10)
  elseif k == "flash" then game.flash(c.a, math.max(1, c.b) / 10)
  elseif k == "particles" then
    if c.ref ~= "" then
      local ok, err = pcall(game.particles, c.ref, c.a, c.b)
      if not ok then script_error("cutscene " .. sc.name, err) end
    end
  elseif k == "lua" then
    local env = setmetatable({ game = game, kb = kb }, { __index = _G })
    local chunk, err = load(c.text, "=cutscene " .. sc.name, "t", env)
    if chunk then
      local ok, e = pcall(chunk)
      if not ok then script_error("cutscene " .. sc.name, e) end
    else script_error("cutscene " .. sc.name, err) end
  end
end

local function scene_end(sc, skipped)
  if skipped then   -- what it would have changed, it changes; everything ends where it would have
    for i = sc.next, #sc.def.cues do
      local c = sc.def.cues[i]
      if c.kind == "set_var" and c.ref ~= "" then game.set_var(c.ref, c.a) end
    end
    sc.f = sc.def.length
    scene_place(sc)
    S.talk = nil
  end
  for _, tr in ipairs(sc.tracks) do if tr.actor then tr.actor.moving = false end end
  S.scene, S.cam_x, S.cam_y = nil, nil, nil
  if G.debug then kb.log("studio: cutscene " .. sc.name .. (skipped and " skipped" or " ends")) end
end

-- plays cutscene `name`; in an event (or any script that can wait) it returns when it is over
function game.cutscene(name)
  local def = G.cutscenes and G.cutscenes[name]
  if not def then script_error("game.cutscene", "there is no cutscene called \"" .. tostring(name) .. "\"") return end
  if S.scene then return end
  if def.map > 0 and def.map ~= S.map_index then load_map(def.map) end
  local sc = { name = name, def = def, f = 0, next = 1, tracks = {} }
  for _, o in ipairs(def.objects) do   -- the first of that kind on the map, or one made for the scene
    local found
    for _, a in ipairs(actors) do if a.alive and a.type_index == o.type then found = a break end end
    if not found then
      local x, y = scene_pos(o.keys, 0)
      found = game.spawn(G.types[o.type].name, x, y)
    end
    sc.tracks[#sc.tracks + 1] = { actor = found, keys = o.keys }
  end
  S.scene = sc
  if G.debug then kb.log("studio: cutscene " .. name .. " starts") end
  scene_place(sc)
  while sc.next <= #def.cues and def.cues[sc.next].t <= 0 do   -- what happens at once
    sc.next = sc.next + 1
    scene_cue(sc, def.cues[sc.next - 1])
  end
  if coroutine.isyieldable() then while S.scene == sc do coroutine.yield(1) end end
end

function game.in_cutscene() return S.scene ~= nil end

local function scene_update()
  local sc = S.scene
  if sc.def.skip and kb.btnp("START") then scene_end(sc, true) return end
  if sc.wait then
    if kb.btnp("A") then sc.wait = false else return end
  end
  sc.f = sc.f + 1
  scene_place(sc)
  while not sc.wait and not S.talk and sc.next <= #sc.def.cues and sc.def.cues[sc.next].t <= sc.f do
    sc.next = sc.next + 1
    scene_cue(sc, sc.def.cues[sc.next - 1])
    if S.scene ~= sc then return end
  end
  if sc.f >= sc.def.length and sc.next > #sc.def.cues and not sc.wait and not S.talk then scene_end(sc, false) end
end

-- the bars and the prompts over a cutscene
local function draw_scene()
  local sc = S.scene
  if not sc then return end
  if sc.def.bars then
    kb.rectfill(0, 0, SCREEN, 20, 0)
    kb.rectfill(0, SCREEN - 20, SCREEN, 20, 0)
  end
  if sc.wait and kb.frame() % 40 < 26 then kb.text("A >", SCREEN - 22, SCREEN - 13, 4) end
  if sc.def.skip and sc.def.bars then kb.text(T("START: skip"), 4, SCREEN - 13, 2) end
end

function P.update()
  if S.empty then return end
  if S.menu and S.menu.ask then P.update_ask() return end
  if S.trans then update_trans() return end
  if S.menu then update_menu() return end
  if S.talk then update_talk() return end
  if S.mode == "title" then
    if MENUS.title_menu then title_menu() return end
    if P.has and kb.btnp("SELECT") then P.open(function() end) return end
    if kb.time() - S.mode_t0 > 0.2 and (kb.btnp("A") or kb.btnp("START")) then
      cue("start", function() kb.sweep("square", 440, 880, 0.15, 0.3):play() end)
      start_game()
    end
    return
  end
  if S.won then
    if S.mode == "end" and S.mode_t0 == nil then S.mode_t0 = kb.time() end
    if S.best then   -- the best scores, after the end screen
      if P.best_update() then
        S.best, S.mode_t0 = nil, nil
        if G.title then P.title() else start_game() end
      end
      return
    end
    if S.mode == "end" and G.ending.scores and (kb.btnp("A") or kb.btnp("START")) then P.best_open() return end
    if kb.btnp("A") or kb.btnp("START") then
      S.mode_t0 = nil
      if G.title then P.title() else start_game() end
    end
    return
  end
  if MENUS.pause and not S.scene and kb.btnp("START") then pause_menu() return end   -- (START skips a cutscene)
  fx_tick()
  S.map_frames, S.game_frames = (S.map_frames or 0) + 1, (S.game_frames or 0) + 1   -- the HUD's timers
  if S.scene then scene_update() if S.scene then return end end   -- a cutscene: the game stands still
  resume_waiting()
  if S.won or S.talk or S.menu then return end
  if S.w3 then   -- a 3D map: world3d.lua moves the player and its things, then the map's and the game's events
    local gen = S.gen
    W3.update(S.frozen)
    if S.gen ~= gen or S.won or S.trans then return end
    call_map("on_update")
    if S.gen ~= gen or S.won or S.trans then return end
    for _, t in ipairs(W3.all()) do
      if t.alive then tick(thing_events(t), t, "object", t.timers) end
      if S.gen ~= gen or S.won then return end
    end
    tick(E.maps[S.map_index], nil, "map", S.map_timers)
    if S.gen ~= gen or S.won then return end
    tick(E.game, nil, "game", S.game_timers)
    if G.debug and kb.frame() % 30 == 0 then
      kb.log(string.format("studio: frame %d map %d player %s score %d", kb.frame(), S.map_index, W3.debug_line(), S.score))
    end
    return
  end
  if try_talk() and (S.talk or S.menu) then return end
  local gen = S.gen
  local list = actors
  if not S.frozen then P.lifts() end
  for i = 1, #list do            -- objects spawned this frame start moving next frame
    local a = list[i]
    if a.alive then
      local run = not S.frozen and RUN[a.behaviour]
      if run then run(a); tile_events(a) end
      if a.alive then call_obj(a, "on_update") end
      if a.alive then tick(obj_events(a), a, "object", a.timers) end
      if S.gen ~= gen or S.won then return end
    end
  end
  call_map("on_update")
  if S.gen ~= gen or S.won then return end
  tick(E.maps[S.map_index], nil, "map", S.map_timers)
  if S.gen ~= gen or S.won then return end
  tick(E.game, nil, "game", S.game_timers)
  if S.gen ~= gen or S.won then return end
  local p = not S.frozen and S.player
  if p then
    local bx, by, bw, bh = box(p)
    if not p.raft and touching_flag(bx, by, bw, bh, "hazard") then hurt(p) end   -- (a raft carries it over)
    if P.areas() then return end
    if touching_flag(bx, by, bw, bh, "goal") then finish() return end
    for _, a in ipairs(actors) do
      local touching = a ~= p and a.alive and overlap(p, a)
      if touching and not a.player_touch then
        a.player_touch = true
        call_obj(a, "on_touch", p)
        fire_all(obj_events(a), "touch", a, "object")
        if S.gen ~= gen or S.won then return end
      end
      a.player_touch = touching
      if touching and a.alive and not S.frozen then   -- (a script that froze the game on touching takes over)
        local b = a.behaviour
        if b == "collectible" then
          a.alive = false
          S.score = S.score + a.def.value
          S.got = S.got + 1
          cue("collect", function() kb.tone("triangle", 1046, 0.08, 0.3):play() end)
        elseif b == "hazard" then
          hurt(p)
        elseif b == "checkpoint" then
          P.reach_check(a)
        elseif b == "patrol" or b == "chaser" then
          local _, py, _, ph = box(p)
          local _, ay = box(a)
          if p.behaviour == "platformer" and p.vy > 0 and py + ph - ay <= 6 then   -- landed on it
            P.hit(a)
            p.vy = -math.sqrt(2 * p.def.gravity * 10 * math.max(p.def.jump, 8)) * 0.7
          else
            hurt(p)
          end
        end
      end
    end
    -- off the bottom of the map
    if p.y - p.oy > S.mapdef.h * S.ts + 32 then hurt(p) end
  end
  if P.gone() then return end
  if G.debug and kb.frame() % 30 == 0 and p then
    kb.log(string.format("studio: frame %d map %d player %d %d score %d", kb.frame(), S.map_index, math.floor(p.x), math.floor(p.y), S.score))
  end
end

local function draw_actor(a)
  if not a.spr then
    local bx, by, bw, bh = box(a)
    kb.rectfill(bx, by, bw, bh, 3)
    return
  end
  if ((a == S.player and (S.safe_until or 0) > kb.time()) or (a.blink_until or 0) > kb.time()) and P.blinks() then return end
  local name = a.moving and a.def.move or a.def.idle
  if a.moving and (not name or name == "") then name = a.def.idle end
  local n = anim_frame(a.spr, name, kb.time() - a.t0)
  a.spr.sheet:draw(n, math.floor(a.x) - a.ox, math.floor(a.y) - a.oy, a.face < 0)
end


-- a message at the bottom of the screen, over as many lines as it needs
local function draw_message()
  if not S.msg or kb.time() >= (S.msg_until or 0) then return end
  if S.msg_of ~= S.msg then   -- broken into lines once
    local lines, cur = {}, ""
    for para in (S.msg .. "\n"):gmatch("([^\n]*)\n") do
      cur = ""
      for word in para:gmatch("%S+") do
        local trial = cur == "" and word or cur .. " " .. word
        if cur ~= "" and kb.textwidth(trial) > SCREEN - 12 then lines[#lines + 1] = cur cur = word else cur = trial end
      end
      if cur ~= "" then lines[#lines + 1] = cur end
    end
    S.msg_of, S.msg_lines = S.msg, #lines > 1 and lines or { S.msg }   -- (one line keeps its own spaces)
  end
  local w, n = 0, #S.msg_lines
  for _, l in ipairs(S.msg_lines) do w = math.max(w, kb.textwidth(l)) end
  local y = 206 - (n - 1) * 10
  kb.rectfill(SCREEN // 2 - w // 2 - 4, y, w + 8, 4 + n * 10, 0)
  for i, l in ipairs(S.msg_lines) do kb.textc(l, SCREEN // 2, y + 3 + (i - 1) * 10, 4) end
end

local function draw_win()
  kb.rectfill(40, 90, 160, 60, 0)
  kb.rect(40, 90, 160, 60, 4)
  local big, small = T("YOU WIN!"), T("Press A to play again")
  kb.textc(big, SCREEN // 2, 104, 4, kb.textwidth(big, 2) > 152 and 1 or 2)
  kb.textc(small, SCREEN // 2, 130, 3)
end

-- the title or end screen: a picture, a big title, a line of text, the score, a blinking prompt
local function draw_card(c, ending)
  kb.cls(c.bg)
  local pic_w, pic_h, pic
  if c.sprite and sprites[c.sprite] then
    pic = sprites[c.sprite]
    local sc = c.scale
    while sc > 1 and (pic.def.w * sc > 224 or pic.def.h * sc > 120) do sc = sc - 1 end
    pic_w, pic_h = pic.def.w * sc, pic.def.h * sc
  end
  local size = c.size
  local title = game.fill(c.title)
  while size > 1 and kb.textwidth(title, size) > 232 do size = size - 1 end
  local line = game.fill(c.line)
  local score = ending and c.score and (T("SCORE") .. " " .. S.score) or nil
  -- stack the parts in the middle of the space above the prompt
  local h = (pic_h and pic_h + 10 or 0) + (title ~= "" and 8 * size or 0) + (line ~= "" and 14 or 0) + (score and 14 or 0)
  local y = math.max(6, (204 - h) // 2)
  if pic then
    local img_ = img(pic.def.file)
    local n = anim_frame(pic, c.anim, kb.time())
    local cols = math.max(1, img_:width() // pic.def.w)
    img_:scaled((n % cols) * pic.def.w, (n // cols) * pic.def.h, pic.def.w, pic.def.h, (SCREEN - pic_w) // 2, y, pic_w, pic_h)
    y = y + pic_h + 10
  end
  if title ~= "" then
    kb.textc(title, SCREEN // 2, y, c.ink, size)
    y = y + 8 * size + 6
  end
  if line ~= "" then
    kb.textc(line, SCREEN // 2, y, c.ink)
    y = y + 14
  end
  if score then kb.textc(score, SCREEN // 2, y, c.ink) end
  if c.prompt ~= "" and not (MENUS.title_menu and not ending) and math.floor(kb.time() * 2) % 2 == 0 then
    kb.textc(game.fill(c.prompt), SCREEN // 2, 216, c.ink)
  end
end

-- ---------------------------------------------------------------- the HUD
-- The project's own HUD (Game tab → HUD): words, numbers, bars, rows of icons, pictures and a mini-map placed on the
-- screen, each shown always or only when a variable says so. Without one the game shows the automatic HUD (the score
-- once there is one, lives, the variables marked "show"). The Studio's editor draws the same (studio/st_hud.c):
-- change both together.
local HUD = G.hud
S.hud_hidden = {}

function game.hud_show(name, on)
  S.hud_hidden[name] = (on == false) or nil
end

local function hud_var(name)
  if name == "score" then return S.score end
  if name == "lives" then return (MENUS.lives or 0) > 0 and math.max(0, MENUS.lives - (S.deaths or 0)) or 0 end
  return game.var(name) or 0
end

local function hud_value(it)
  local v = it.value
  if v == "score" then return S.score end
  if v == "lives" then return hud_var("lives") end
  if v == "var" then return hud_var(it.var or "") end
  if v == "map_time" then return (S.map_frames or 0) // 60 end
  if v == "game_time" then return (S.game_frames or 0) // 60 end
  if v == "left" then return math.max(0, (S.total or 0) - (S.got or 0)) end
  return 0
end

local OPS = {
  ["="] = function(a, b) return a == b end, ["~="] = function(a, b) return a ~= b end,
  ["<"] = function(a, b) return a < b end, [">"] = function(a, b) return a > b end,
  ["<="] = function(a, b) return a <= b end, [">="] = function(a, b) return a >= b end,
}

local function hud_words(it)
  local words = T(it.text)
  if it.kind ~= "number" then return words end
  local v = math.floor(hud_value(it))
  if it.clock then
    v = math.max(0, v)
    return string.format("%s%d:%02d", words, v // 60, v % 60)
  end
  if (it.digits or 0) > 0 then
    return words .. (v < 0 and "-" or "") .. string.format("%0" .. math.min(9, it.digits) .. "d", math.abs(v))
  end
  return words .. tostring(v)
end

local function hud_text(it, s, x, y, c)
  if it.game_font and FONT then game.text(s, x, y, c) else kb.text(s, x, y, c, it.scale or 1) end
end

-- a mini-map's solid tiles, scaled into its size, as runs along each row (built when the map starts or changes)
local function minimap_runs(it)
  local m, main = S.mapdef, S.layers[2]
  local runs = {}
  local s = math.min(it.w / m.w, it.h / m.h)
  local solid = S.tileset.def.solid
  for cy = 0, m.h - 1 do
    local y0, y1 = math.floor(cy * s), math.floor((cy + 1) * s)
    if y1 <= y0 then y1 = y0 + 1 end
    local run = nil
    for cx = 0, m.w do
      local on = false
      if cx < m.w then
        local tid = main:get(cx, cy)
        on = tid >= 0 and solid[tid] == true
      end
      if on and not run then run = cx end
      if not on and run then
        local x0, x1 = math.floor(run * s), math.floor(cx * s)
        if x1 <= x0 then x1 = x0 + 1 end
        runs[#runs + 1] = { x0, y0, x1 - x0, y1 - y0 }
        run = nil
      end
    end
  end
  return runs, s
end

local function draw_minimap(it)
  if it.back >= 0 then kb.rectfill(it.x, it.y, it.w, it.h, it.back) end
  if not S.mapdef or it.ink < 0 then return end
  S.mini = S.mini or {}
  if S.mini_dirty or not S.mini[it] or S.mini[it].map ~= S.map_index then
    local runs, s = minimap_runs(it)
    S.mini[it] = { map = S.map_index, runs = runs, s = s }
  end
  S.mini_dirty_seen = true
  local mm = S.mini[it]
  for _, r in ipairs(mm.runs) do kb.rectfill(it.x + r[1], it.y + r[2], r[3], r[4], it.ink) end
  local p = S.player
  if p and it.edge >= 0 then
    local dx, dy = math.floor(math.floor(p.x) / S.ts * mm.s), math.floor((math.floor(p.y) - 1) / S.ts * mm.s)
    kb.rectfill(it.x + dx - 1, it.y + dy - 1, 3, 3, it.edge)
  end
end

local function draw_item(it)
  local k = it.kind
  if k == "text" or k == "number" then
    local s = hud_words(it)
    if it.edge >= 0 then hud_text(it, s, it.x + 1, it.y + 1, it.edge) end
    if it.ink >= 0 then hud_text(it, s, it.x, it.y, it.ink) end
  elseif k == "bar" then
    local v = hud_value(it)
    local fw = v <= 0 and 0 or v >= it.max and it.w or (it.w * v) // it.max
    if it.back >= 0 then kb.rectfill(it.x, it.y, it.w, it.h, it.back) end
    if fw > 0 and it.ink >= 0 then kb.rectfill(it.x, it.y, fw, it.h, it.ink) end
    if it.edge >= 0 then kb.rect(it.x - 1, it.y - 1, it.w + 2, it.h + 2, it.edge) end
  elseif k == "icons" then
    local on, off = it.sprite and sprites[it.sprite], it.sprite2 and sprites[it.sprite2]
    if not on then return end
    local v = hud_value(it)
    for i = 0, it.max - 1 do
      local s = i < v and on or off
      if s then s.sheet:draw(0, it.x + i * (on.def.w + it.spacing), it.y) end
    end
  elseif k == "picture" then
    local s = it.sprite and sprites[it.sprite]
    if s then s.sheet:draw(0, it.x, it.y) end
  elseif k == "minimap" then
    draw_minimap(it)
  end
end

-- a line of the automatic HUD: outlined, so it can be read over trees and clouds too
local function auto_line(s, y, ink)
  local edge = ink == 0 and 4 or 0
  kb.text(s, 3, y, edge) kb.text(s, 5, y, edge) kb.text(s, 4, y - 1, edge) kb.text(s, 4, y + 1, edge)
  kb.text(s, 4, y, ink)
end

-- draws the HUD; true when something was drawn
local function draw_hud(ink)
  if not HUD then   -- the automatic one
    local hud_y = 4
    if S.total > 0 or S.score ~= 0 then auto_line(T("SCORE") .. " " .. S.score, hud_y, ink) hud_y = hud_y + 10 end   -- once there is a score
    if (MENUS.lives or 0) > 0 and (S.player or S.w3) then
      auto_line(T("LIVES") .. " " .. math.max(0, MENUS.lives - S.deaths), hud_y, ink)
      hud_y = hud_y + 10
    end
    for _, v in ipairs(G.vars or {}) do   -- variables shown on screen
      if v.show then
        auto_line(T(string.upper(v.name)) .. " " .. game.var(v.name), hud_y, ink)
        hud_y = hud_y + 10
      end
    end
    return
  end
  for _, it in ipairs(HUD) do
    local shown = not S.hud_hidden[it.name]
    if shown and it.cond then shown = OPS[it.cond.op](hud_var(it.cond.var), it.cond.value) end
    if shown then draw_item(it) end
  end
  if S.mini_dirty_seen then S.mini_dirty, S.mini_dirty_seen = false, false end
end

-- the collision boxes Kirabako Studio shows while a game runs in the editor: corners on solid tiles, a box round
-- each object's hit box and a double one round the player's. One colour that shows on the map's background.
local function draw_debug_boxes(cx, cy)
  local ink = S.bg >= 2 and 0 or 4
  local L, ts = S.layers[2], S.ts
  local c0, r0 = math.floor(cx / ts), math.floor(cy / ts)
  for r = r0, r0 + SCREEN // ts + 1 do
    for c = c0, c0 + SCREEN // ts + 1 do
      if c >= 0 and r >= 0 and c < S.mapdef.w and r < S.mapdef.h and L:solid_at(c * ts + ts // 2, r * ts + ts // 2) then
        local x, y, e = c * ts, r * ts, ts - 1
        kb.line(x, y, x + 2, y, ink) kb.line(x, y, x, y + 2, ink)
        kb.line(x + e, y, x + e - 2, y, ink) kb.line(x + e, y, x + e, y + 2, ink)
        kb.line(x, y + e, x + 2, y + e, ink) kb.line(x, y + e, x, y + e - 2, ink)
        kb.line(x + e, y + e, x + e - 2, y + e, ink) kb.line(x + e, y + e, x + e, y + e - 2, ink)
      end
    end
  end
  for _, a in ipairs(actors) do
    if a.alive then
      local x, y, w, h = box(a)
      kb.rect(x, y, w, h, ink)
      if a == S.player and w > 4 and h > 4 then kb.rect(x + 2, y + 2, w - 4, h - 4, ink) end
    end
  end
end
local function draw_game()
  if S.empty then
    kb.cls(0)
    kb.textc(S.empty, SCREEN // 2, 116, 4)
    return
  end
  if S.mode == "title" then draw_card(G.title, false) return end
  if S.mode == "end" then
    if S.best then P.best_draw(G.ending) else draw_card(G.ending, true) end
    return
  end
  if S.w3 then   -- a 3D map: the sky, the blocks and things, then the HUD and messages as on any map
    W3.draw()
    FX.draw(false)
    FX.draw(true)
    local ink = 4
    if not (S.scene and S.scene.def.hide_hud) then draw_hud(ink) end
    call_map("on_hud")
    draw_message()
    if S.won and not S.trans then draw_win() end
    return
  end
  kb.cls(S.bg)
  local mw, mh = S.mapdef.w * S.ts, S.mapdef.h * S.ts
  local cx, cy = 0, 0
  if S.player then cx, cy = math.floor(S.player.x) - SCREEN // 2, math.floor(S.player.y) - SCREEN // 2 end
  if S.cam_x then cx, cy = math.floor(S.cam_x) - SCREEN // 2, math.floor(S.cam_y) - SCREEN // 2 end   -- a cutscene's camera
  cx = mw <= SCREEN and (mw - SCREEN) // 2 or math.max(0, math.min(cx, mw - SCREEN))
  cy = mh <= SCREEN and (mh - SCREEN) // 2 or math.max(0, math.min(cy, mh - SCREEN))
  if S.shake_until and kb.time() < S.shake_until then   -- game.shake
    local f = kb.frame()
    cx, cy = cx + (f % 4 < 2 and 2 or -2), cy + (f % 6 < 3 and 1 or -1)
  end
  draw_backs(false, cx, cy)
  show_tiles()
  kb.camera(cx, cy)
  if S.tileset.sheet then
    S.layers[1]:draw(S.tileset.sheet)
    S.layers[2]:draw(S.tileset.sheet)
  end
  for _, a in ipairs(actors) do
    if a.alive then
      local draws = has_fn(a, "on_draw")
      if not a.hidden and (a.spr or not (draws or has_fn(a, "on_hud"))) then draw_actor(a) end   -- a script that draws needs no box
      if draws then call_obj(a, "on_draw") end
    end
  end
  call_map("on_draw")
  if S.tileset.sheet then S.layers[3]:draw(S.tileset.sheet) end
  FX.draw(false)   -- particles over the map
  if S.debug_boxes then draw_debug_boxes(cx, cy) end   -- Play in editor's collision boxes (debug games only)
  kb.camera()
  draw_backs(true, cx, cy)   -- fog, leaves, a window frame
  FX.draw(true)   -- weather, over the whole screen
  local scripted = map_env[S.map_index] ~= nil   -- a map run by a script may have no player
  local ink = S.bg >= 2 and 0 or 4   -- text that shows on the map's background colour
  if not (S.scene and S.scene.def.hide_hud) then draw_hud(ink) end
  draw_scene()
  for _, a in ipairs(actors) do
    if a.alive and has_fn(a, "on_hud") then scripted = true call_obj(a, "on_hud") end
    if has_fn(a, "on_draw") or has_fn(a, "on_update") then scripted = true end   -- a script may move things itself
  end
  call_map("on_hud")
  if not S.player and not scripted then kb.textc("Place a player object on this map", SCREEN // 2, 228, ink) end
  draw_message()
  if S.won and not S.trans then draw_win() end
end

-- the fade and the flash, and a transition's cover, over the game
local function draw_effects()
  local amount, colour = fade_amount(), S.fade and S.fade.colour or 0
  local tr = S.trans
  if tr and tr.kind == "fade" and trans_amount() > amount then amount, colour = trans_amount(), tr.colour end
  if S.pal_base and amount > 0 then
    P.raw.palette(palette_towards(S.pal_base, colour, amount))
    S.faded = true
  elseif S.faded and S.pal_base then
    P.raw.palette(S.pal_base)
    S.faded = false
  end
  if S.fade and S.fade.to == 0 and amount <= 0 then S.fade = nil end
  local f = S.flash
  if f then
    local left = 1 - (kb.time() - f.t0) / math.max(0.01, f.dur)
    if left > 0 then kb.transition("dither", left, f.colour) else S.flash = nil end
  end
  if tr and tr.kind ~= "fade" then kb.transition(tr.kind, trans_amount(), tr.colour) end
end

function update()
  if not P.runs() then return end   -- a slowed game stands still in some frames
  P.update()
  P.ran()
end

function draw()
  draw_game()
  if S.empty then return end
  draw_effects()
  if S.talk then draw_talk() end    -- over everything: the talk, then a menu
  if S.menu and S.menu.ask then P.draw_ask() elseif S.menu then draw_menu() end
end

-- ---------------------------------------------------------------- Play in editor (debug games only)
-- While a game runs inside Kirabako Studio, the Studio asks it questions through studio_debug(command): its
-- variables and objects, its log, to show collision boxes, to start on another map or come back where it was after
-- an edit. Answers are lines of tab-separated fields. A game made with Export (not a debug game) has none of this.
if G.debug then
  local LOG_KEEP = 80
  local log_lines, log_seq = {}, 0
  local function keep(...)
    local parts = {}
    for i = 1, select("#", ...) do parts[i] = tostring((select(i, ...))) end
    local text = table.concat(parts, " "):gsub("^studio: ", ""):gsub("[\t\r\n]", " ")
    log_seq = log_seq + 1
    log_lines[#log_lines + 1] = { log_seq, text }
    if #log_lines > LOG_KEEP then table.remove(log_lines, 1) end
  end
  local raw_log, raw_print = kb.log, print
  kb.log = function(...) keep(...) return raw_log(...) end
  print = function(...) keep(...) return raw_print(...) end

  local function show(v)
    local t = type(v)
    if t == "number" then
      if v == math.floor(v) and math.abs(v) < 1e12 then return string.format("%d", v) end
      return string.format("%.2f", v)
    elseif t == "string" then
      return '"' .. (v:gsub("[%c]", " ")) .. '"'
    elseif t == "table" then
      if v.type_index then return "the " .. v.type end
      local n = 0
      for _ in pairs(v) do n = n + 1 end
      return n == 1 and "a list of 1" or "a list of " .. n
    elseif t == "function" then
      return "a function"
    end
    return tostring(v)
  end
  local function sorted_keys(t)
    local keys = {}
    for k in pairs(t) do keys[#keys + 1] = k end
    table.sort(keys, function(x, y) return tostring(x) < tostring(y) end)
    return keys
  end

  -- a place the object fits at (x, y), or the nearest free one around it, a tile at a time
  local function free_spot(a, x, y)
    local L, ts = S.layers[2], S.ts
    local function fits(px, py)
      local ox, oy = a.x, a.y
      a.x, a.y = px, py
      local bx, by, bw, bh = box(a)
      a.x, a.y = ox, oy
      return not (L:solid_at(bx, by) or L:solid_at(bx + bw - 1, by) or L:solid_at(bx, by + bh - 1)
                  or L:solid_at(bx + bw - 1, by + bh - 1))
    end
    if fits(x, y) then return x, y end
    for ring = 1, 16 do
      for dy = -ring, ring do
        for dx = -ring, ring do
          if math.max(math.abs(dx), math.abs(dy)) == ring and fits(x + dx * ts, y + dy * ts) then
            return x + dx * ts, y + dy * ts
          end
        end
      end
    end
    return x, y
  end

  -- a new game straight on map m (no title screen); the player at (x, y) when x is given
  local function start_at(m, x, y)
    if not G.maps[m] then m = 1 end
    S.empty, S.menu = nil, nil
    start_game(m)
    S.trans = nil   -- Play here and coming back after an edit: straight into the map, without its opening
    if x and S.player then
      x, y = free_spot(S.player, x, y)
      S.player.x, S.player.y = x, y
      S.start_x, S.start_y = x, y
    end
  end

  local function map_named(name, index)
    for i, m in ipairs(G.maps) do if m.name == name then return i end end
    return G.maps[index] and index or 1
  end

  local function field(text, n)
    local i = 0
    for part in (text .. "\t"):gmatch("([^\t]*)\t") do
      i = i + 1
      if i == n then return part end
    end
  end

  function studio_debug(cmd)
    local word, rest = cmd:match("^(%S+)%s*(.*)$")
    local out = {}
    local function add(...) out[#out + 1] = table.concat({ ... }, "\t") end
    if word == "screen" then   -- which screen is showing, for the performance meter
      local name = S.empty and "" or S.mode == "title" and "Title screen" or S.mode == "end" and "End screen" or S.trans and ""
                   or S.mapdef and S.mapdef.name or ""
      return name .. "\t" .. (S.w3 and S.mode == "play" and "3d" or "2d")
    elseif word == "lang" then   -- the Languages page tries one: not kept
      if rest ~= "" and G.langs then
        P.use_lang(rest)
        if P.asking and S.menu == P.asking then S.menu = nil end   -- no need to ask
      end
    elseif word == "watch" then
      local mode = S.empty and "no maps" or S.mode == "title" and "title screen" or S.menu and "in a menu"
                   or S.talk and "talking" or S.won and "won" or S.scene and "in a cutscene" or S.frozen and "frozen" or "playing"
      add("game", "Mode", mode)
      if S.scene then add("game", "Cutscene", S.scene.name .. " at " .. S.scene.f .. " frames" .. (S.scene.wait and ", waiting for A" or "")) end
      if S.mapdef and S.mode ~= "title" then add("game", "Map", S.mapdef.name) end
      add("game", "Score", show(S.score or 0))
      add("game", "Deaths", show(S.deaths or 0))
      if S.total and S.total > 0 then add("game", "Collected", (S.got or 0) .. " of " .. S.total) end
      add("game", "Time", string.format("%.1f s", kb.time()))
      if S.player then add("game", "Player", string.format("%d, %d", math.floor(S.player.x), math.floor(S.player.y))) end
      if S.w3 and W3 then add("game", "Player", W3.debug_line()) end
      for _, v in ipairs(G.vars or {}) do add("var", v.name, show(S.vars[v.name] or 0)) end
      for _, k in ipairs(sorted_keys(game.data or {})) do add("data", tostring(k), show(game.data[k])) end
    elseif word == "objects" then
      for i, a in ipairs(actors) do
        add(i, a.type, math.floor(a.x), math.floor(a.y), a.alive and "yes" or "no", a == S.player and "player" or "")
      end
    elseif word == "object" then
      local a = actors[tonumber(rest) or 0]
      if a then
        for _, k in ipairs(sorted_keys(a)) do
          local v = a[k]
          if type(v) ~= "function" and k ~= "def" and k ~= "spr" and k ~= "type_index" then add(tostring(k), show(v)) end
        end
      end
    elseif word == "boxes" then
      S.debug_boxes = rest == "on"
    elseif word == "goto" then
      local m, x, y = rest:match("^(%d+)%s+(-?%d+)%s+(-?%d+)")
      if m then
        x, y = tonumber(x), tonumber(y)
        if x < 0 then x, y = nil, nil end
        start_at(tonumber(m), x, y)
      end
    elseif word == "state" then
      if S.empty or S.mode == "title" or S.won or not S.mapdef then
        add("mode", "start")
      else
        add("mode", "map")
        add("map", S.mapdef.name, S.map_index)
        if S.player then add("player", math.floor(S.player.x), math.floor(S.player.y)) end
        add("score", S.score or 0)
        add("deaths", S.deaths or 0)
        for name, v in pairs(S.vars) do if type(v) == "number" then add("var", name, v) end end
      end
    elseif word == "restore" then
      local lines = {}
      for line in (rest .. "\n"):gmatch("([^\n]*)\n") do lines[#lines + 1] = line end
      local where, px, py, score, deaths, vars = nil, nil, nil, nil, nil, {}
      for _, line in ipairs(lines) do
        local key = field(line, 1)
        if key == "mode" and field(line, 2) ~= "map" then return "" end
        if key == "map" then where = map_named(field(line, 2), tonumber(field(line, 3)) or 1) end
        if key == "player" then px, py = tonumber(field(line, 2)), tonumber(field(line, 3)) end
        if key == "score" then score = tonumber(field(line, 2)) end
        if key == "deaths" then deaths = tonumber(field(line, 2)) end
        if key == "var" then vars[field(line, 2)] = tonumber(field(line, 3)) end
      end
      if not where then return "" end
      start_at(where, px, py)
      S.score, S.deaths = score or S.score, deaths or S.deaths
      for _, v in ipairs(G.vars or {}) do if vars[v.name] then S.vars[v.name] = vars[v.name] end end
      remember_entry()
    elseif word == "log" then
      local after = tonumber(rest) or 0
      add("seq", log_seq)
      for _, l in ipairs(log_lines) do if l[1] > after then add(l[1], l[2]) end end
    end
    return table.concat(out, "\n")
  end
end
