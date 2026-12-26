-- The whole game: choosing a song, playing it, the result (World tab, the map's settings, Script).
-- The steps are notes in the songs' muted tracks "Easy" and "Hard" (Sound tab): C5 is Left, D5 Down, E5 B and F5 A.
-- Draw, move or delete notes there and the game changes with them. For a song of your own, make those two tracks
-- and add its name here:
local SONGS = { "Lantern Parade", "Firecracker Alley" }
local LEVELS = { "Easy", "Hard" }

local BUTTONS = { "LEFT", "DOWN", "B", "A" }
local FIRST = 72                       -- the note C5: the first lane
local LANE_X = { 66, 102, 138, 174 }   -- the middle of each lane
local LINE_Y = 196                     -- where a lantern is on the beat
local COLOUR = { 2, 3, 3, 2 }
-- how far off, in seconds, still counts: perfect, good, late
local PERFECT, GOOD, OK = 0.045, 0.085, 0.125
local AUTO = false                     -- true: the game plays itself (to hear your steps)

local state, choice, level, t, offset = "choose", 1, 1, 0, 0
local steps, beat, bpm, score, combo, best, life, counts, words, words_t, glow, paused_at, length
local records = {}                     -- the best result of each song and level, until the game is switched off

function on_start()
  state, t = "choose", 0
  game.music(nil)
end

local function start_song()
  local name = SONGS[choice]
  steps = {}
  for _, n in ipairs(game.song_notes(name, LEVELS[level]) or {}) do
    local lane = n.pitch - FIRST       -- C5 D5 E5 F5 are 0, 2, 4, 5 above C5
    lane = ({ [0] = 1, [2] = 2, [4] = 3, [5] = 4 })[lane]
    if lane then steps[#steps + 1] = { beat = n.beat, lane = lane } end
  end
  score, combo, best, life, counts = 0, 0, 0, 60, { perfect = 0, good = 0, ok = 0, miss = 0 }
  words, words_t, glow = "", 0, { 0, 0, 0, 0 }
  game.music(nil)
  game.music(name)
  bpm, beat, state, t = kb.song_tempo(), 0, "play", 0
  length = #steps > 0 and steps[#steps].beat + 4 or 8
  game.log("parade: " .. name .. ", " .. LEVELS[level] .. ", " .. #steps .. " steps")
end

local function say(w) words, words_t = w, t end

local function judge(step, off)        -- off: seconds early or late
  step.done = true
  off = math.abs(off)
  if off <= PERFECT then
    counts.perfect, score, life = counts.perfect + 1, score + 100 + math.min(combo, 50), life + 2
    say("PERFECT")
  elseif off <= GOOD then
    counts.good, score, life = counts.good + 1, score + 60 + math.min(combo, 50) // 2, life + 1
    say("GOOD")
  else
    counts.ok, score = counts.ok + 1, score + 25
    say("OK")
  end
  combo = combo + 1
  best, life = math.max(best, combo), math.min(100, life)
  glow[step.lane] = 1
end

local function miss()
  counts.miss, combo, life = counts.miss + 1, 0, life - (level == 1 and 4 or 6)
  say("MISS")
end

local function finish_song(won)
  local n = math.max(1, #steps)
  local percent = (counts.perfect * 100 + counts.good * 70 + counts.ok * 35) // n
  local grade = not won and "F" or percent >= 95 and "S" or percent >= 85 and "A" or percent >= 70 and "B" or "C"
  local key = SONGS[choice] .. level
  state, t = "result", 0
  result = { won = won, percent = percent, grade = grade, record = won and score > (records[key] or 0) }
  if result.record then records[key] = score end
  if won then game.add_score(score) end
  game.music(nil)
  game.sound(won and "cheer" or "fail")
  game.log(string.format("parade: %s, grade %s, %d%%, best run %d, missed %d", won and "through" or "out", grade, percent, best, counts.miss))
end

local function play()
  if kb.btnp("START") then              -- a pause: the song stops too, and goes on from the same place
    paused_at, state = beat, "pause"
    game.music(nil)
    return
  end
  -- the song's own clock moves in small jumps (a sound buffer at a time): go on evenly, and lean towards it
  beat = beat + bpm / 60 / 60
  local real = kb.song_beat()
  if real then
    local d = real - beat
    if math.abs(d) > 0.5 then beat = real else beat = beat + d * 0.1 end
  end
  local now = beat - offset / 1000 * bpm / 60
  local to_seconds = 60 / bpm
  for lane, button in ipairs(BUTTONS) do
    local pressed = kb.btnp(button)
    local nearest, off
    for _, s in ipairs(steps) do
      if not s.done and s.lane == lane then
        local d = (s.beat - now) * to_seconds
        if d < -OK then
          s.done = true
          miss()
        elseif d <= OK then
          if not off or math.abs(d) < math.abs(off) then nearest, off = s, d end
        else
          break                          -- the rest come later
        end
      end
    end
    if AUTO then pressed = nearest and off <= 0 end
    if pressed then
      if nearest then judge(nearest, off) else glow[lane] = 0.4 end
    end
    glow[lane] = math.max(0, glow[lane] - 0.06)
  end
  if life <= 0 then finish_song(false)
  elseif now > length then finish_song(true) end
end

function on_update()
  t = t + 1 / 60
  if state == "choose" then
    local n = #SONGS + 1                 -- the songs, then Finish
    if kb.btnp("UP") then choice = (choice - 2) % n + 1 game.sound("tick") end
    if kb.btnp("DOWN") then choice = choice % n + 1 game.sound("tick") end
    if kb.btnp("LEFT") or kb.btnp("RIGHT") then level = 3 - level game.sound("tick") end
    if kb.btnrep("L") then offset = math.max(-150, offset - 5) end
    if kb.btnrep("R") then offset = math.min(150, offset + 5) end
    if t > 0.2 and (kb.btnp("A") or kb.btnp("START")) then
      if choice > #SONGS then game.win() else start_song() end
    end
  elseif state == "play" then
    play()
  elseif state == "pause" then
    if kb.btnp("START") or kb.btnp("A") then
      game.music(SONGS[choice])
      kb.song_jump(math.max(0, paused_at - 2))   -- two beats back, to find the rhythm again
      beat, state = math.max(0, paused_at - 2), "play"
    elseif kb.btnp("B") then
      state, t = "choose", 0
    end
  elseif t > 1 and (kb.btnp("A") or kb.btnp("START")) then
    state, t = "choose", 0
  end
end

-- ---------------------------------------------------------------- drawing
local ICON = { "\x82", "\x81", "B", "A" }   -- (the console's font has arrows for the pad)

local function bounce()                -- 1 on the beat, falling to 0 before the next
  local b = state == "play" and beat or t * 2
  return 1 - b % 1
end

function on_draw()                     -- behind the words: the band under the lanterns' string
  local up = math.floor(bounce() * 3)
  for i, who in ipairs({ "drummer", "flute", "drummer", "flute" }) do
    local x = ({ 12, 26, 214, 228 })[i]
    game.draw_sprite(who, "play", x - 8, 182 - (i % 2 == 0 and up or 3 - up))
  end
end

local function draw_play()
  -- the road the lanterns come down
  kb.rectfill(46, 0, 148, 240, 0)
  for i = 0, 4 do kb.line(48 + i * 36, 0, 48 + i * 36, 239, 1) end
  local now = beat - offset / 1000 * bpm / 60
  for b = math.floor(now), math.floor(now) + 5 do   -- a faint line on each beat
    local y = math.floor(LINE_Y - (b - now) * 48)
    if y > 0 and y < 236 then kb.line(48, y, 191, y, 1) end
  end
  for lane, x in ipairs(LANE_X) do
    if glow[lane] > 0 then
      kb.fillp(kb.dither(math.floor(16 - glow[lane] * 14)), 0)
      kb.rectfill(x - 17, 100, 35, LINE_Y - 100, COLOUR[lane])
      kb.fillp()
    end
    kb.circfill(x, LINE_Y, 13, 1)
    kb.circ(x, LINE_Y, 13 + math.floor(glow[lane] * 4), glow[lane] > 0 and 4 or 2)
    kb.textc(ICON[lane], x + 1, LINE_Y - 3, 4)
  end
  for _, s in ipairs(steps) do
    if not s.done then
      local y = LINE_Y - (s.beat - now) * 48
      if y < -16 then break end
      game.draw_sprite(COLOUR[s.lane] == 2 and "lantern a" or "lantern b", "play", LANE_X[s.lane] - 10, y - 11)
    end
  end
  -- the score, the run and how much light is left
  kb.text("SCORE", 4, 6, 4)
  kb.text(tostring(score), 4, 16, 3)
  if combo > 3 then
    kb.text("RUN", 200, 6, 4)
    kb.text(tostring(combo), 200, 16, 3, 2)
  end
  kb.rect(198, 40, 10, 82, 4)
  local h = math.floor(life * 0.8)
  kb.rectfill(199, 41 + 80 - h, 8, h, life < 25 and math.floor(t * 6) % 2 == 0 and 4 or 3)
  if t - words_t < 0.5 and words ~= "" then
    local y = 150 - math.floor((t - words_t) * 16)
    kb.textc(words, 121, y + 1, 0, 2)
    kb.textc(words, 120, y, words == "MISS" and 2 or 4, 2)
  end
end

function on_hud()
  if state == "choose" then
    game.box(30, 56, 180, 112)
    kb.textc("CHOOSE A SONG", 120, 64, 3)
    for i = 1, #SONGS + 1 do
      local y = 66 + i * 14
      local on = i == choice
      kb.text((on and "> " or "  ") .. (SONGS[i] or "Finish"), 38, y, on and 4 or 2)
      local r = records[(SONGS[i] or "") .. level]
      if r then kb.text(tostring(r), 172, y, 3) end
    end
    kb.textc("\x82 " .. LEVELS[level] .. " \x83", 120, 130, 4)
    kb.textc("L / R timing: " .. (offset > 0 and "+" or "") .. offset .. " ms", 120, 148, 2)
  elseif state == "play" or state == "pause" then
    draw_play()
    if state == "pause" then
      game.box(50, 90, 140, 50)
      kb.textc("PAUSED", 120, 98, 3)
      kb.textc("A: go on", 120, 112, 4)
      kb.textc("B: another song", 120, 124, 4)
    end
  else
    game.box(40, 40, 160, 150)
    kb.textc(result.won and "WELL PLAYED!" or "THE LANTERNS WENT OUT", 120, 50, 3)
    kb.textc(result.grade, 122, 68, 4, 5)
    kb.textc(result.percent .. "%   SCORE " .. score, 120, 116, 4)
    kb.textc("perfect " .. counts.perfect .. "  good " .. counts.good, 120, 132, 2)
    kb.textc("ok " .. counts.ok .. "  missed " .. counts.miss, 120, 142, 2)
    kb.textc("longest run " .. best, 120, 152, 2)
    if result.record then kb.textc("A NEW RECORD!", 120, 164, 3) end
    if t > 1 then kb.textc("PRESS A", 120, 178, 4) end
  end
end
