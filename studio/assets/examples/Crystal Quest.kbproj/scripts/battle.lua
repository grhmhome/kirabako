-- The "battle" object runs every battle. Monsters start one by calling
-- game.data.start_battle (see the "monster" script); game.freeze stops the map while
-- it lasts. on_update reads the buttons and plays the turns; on_hud draws the battle
-- over the whole screen. The party lives in game.data, so it lasts the whole game.

local FOES = {      -- what each kind of monster is like
  slime  = { name = "SLIME", hp = 9,  atk = 4, def = 0, xp = 3,  gold = 2,  size = 2 },
  wolf   = { name = "WOLF",  hp = 16, atk = 6, def = 1, xp = 6,  gold = 4,  size = 2 },
  knight = { name = "SHADOW KNIGHT", hp = 70, atk = 8, def = 2, xp = 50, gold = 50, size = 3 },
}
local GROUPS = {    -- who you meet when you touch a monster on the map
  ["slime pack"] = { "slime", "slime", "slime" },
  ["wolf pack"]  = { "wolf", "wolf" },
  ["knight"]     = { "knight" },
}

local P, B          -- the party; the battle going on (nil when there is none)

local function alive(list)
  local out = {}
  for i, x in ipairs(list) do if x.hp > 0 then out[#out + 1] = i end end
  return out
end

local function say(text) B.msg, B.wait = text, 0.9 end

local function start(monster)
  local kinds = GROUPS[monster.type] or { "slime" }
  B = { foes = {}, monster = monster, state = "intro", wait = 1.0, cursor = 1, choices = {}, queue = {} }
  local n = #kinds
  for i, k in ipairs(kinds) do
    local f = FOES[k]
    local span = 140 / n
    B.foes[i] = { kind = k, name = f.name, hp = f.hp, max = f.hp, atk = f.atk, def = f.def,
                  xp = f.xp, gold = f.gold, size = f.size,
                  x = math.floor(10 + span * (i - 0.5) - 8 * f.size), y = 70 - 16 * f.size }
  end
  B.boss = monster.type == "knight"
  B.msg = B.boss and "The Shadow Knight blocks the way!" or (#kinds > 2 and "Monsters appear!" or "A pack of wolves!")
  game.freeze(true)
  game.music(B.boss and "Final Battle" or "Battle")
  game.sound("encounter")
  game.log("battle: " .. monster.type)
end

function on_start(self)
  if not game.data.party then
    game.data.party = {
      { name = "REN", sprite = "ren", hp = 42, max = 42, mp = 0,  maxmp = 0,  atk = 8, def = 3 },
      { name = "MIO", sprite = "mio", hp = 28, max = 28, mp = 20, maxmp = 20, atk = 4, def = 1 },
      potions = 3, gold = 0, xp = 0, level = 1,
    }
  end
  P = game.data.party
  B = nil
  game.data.home_x, game.data.home_y = game.player.x, game.player.y
  game.data.start_battle = start
  game.data.rest = function()
    for _, h in ipairs(P) do h.hp, h.mp = h.max, h.maxmp end
  end
end

-- the menu for the hero whose turn it is
local function menu_items(h)
  local m = { "ATTACK" }
  if h.maxmp > 0 then m[#m + 1] = "MAGIC" end
  m[#m + 1] = "POTION x" .. P.potions
  m[#m + 1] = "RUN"
  return m
end

local function first_hero(from)
  for i = from, #P do if P[i].hp > 0 then return i end end
end

-- every hero has chosen: the turn is the heroes' choices, then each monster's attack
local function plan_turn()
  B.queue = {}
  for i = 1, #P do if B.choices[i] then B.queue[#B.queue + 1] = B.choices[i] end end
  for i, f in ipairs(B.foes) do if f.hp > 0 then B.queue[#B.queue + 1] = { who = "foe", foe = i } end end
  B.choices, B.state, B.wait = {}, "act", 0
end

local function choose(action)
  action.hero = B.hero
  B.choices[B.hero] = action
  local next_one = first_hero(B.hero + 1)
  if next_one then B.hero, B.state, B.cursor = next_one, "choose", 1 else plan_turn() end
end

local function act(a)
  local foes_left = alive(B.foes)
  if a.who == "foe" then
    local f = B.foes[a.foe]
    if f.hp <= 0 then return false end
    local heroes = alive(P)
    if #heroes == 0 then return false end
    local h = P[heroes[kb.rndi(1, #heroes)]]
    local dmg = math.max(1, f.atk + kb.rndi(0, 2) - h.def)
    h.hp = math.max(0, h.hp - dmg)
    B.shake = 0.2
    game.sound("ouch")
    say(f.name .. " hits " .. h.name .. " for " .. dmg .. (h.hp == 0 and ". " .. h.name .. " falls!" or ""))
    return true
  end
  local h = P[a.hero]
  if h.hp <= 0 then return false end
  if a.act == "run" then
    if B.boss then say("There is no running from this fight!")
    elseif kb.rnd() < 0.6 then say("The party got away!") B.state = "fled"
    else say("Couldn't get away!") end
    return true
  end
  if a.act == "potion" or a.act == "heal" then
    local t = P[a.target]
    if t.hp <= 0 and a.act == "heal" then say(t.name .. " can't be healed now.") return true end
    local amount = a.act == "potion" and 25 or 20
    if a.act == "potion" then P.potions = P.potions - 1 else h.mp = h.mp - 5 end
    t.hp = math.min(t.max, t.hp + amount)
    game.sound("heal")
    say(h.name .. (a.act == "potion" and " uses a potion on " or " casts HEAL on ") .. t.name .. ".")
    return true
  end
  -- attack or fire: at the chosen monster, or another if it is already down
  local target = B.foes[a.target]
  if not target or target.hp <= 0 then
    if #foes_left == 0 then return false end
    target = B.foes[foes_left[1]]
  end
  local dmg
  if a.act == "fire" then
    h.mp = h.mp - 4
    dmg = 13 + kb.rndi(0, 4)
    game.sound("fire")
  else
    dmg = math.max(1, h.atk + kb.rndi(0, 3) - target.def)
    game.sound("hit")
  end
  target.hp = math.max(0, target.hp - dmg)
  target.flash = 0.3
  say(h.name .. (a.act == "fire" and " casts FIRE! " or " attacks! ") .. dmg .. " damage" ..
      (target.hp == 0 and ". " .. target.name .. " is beaten." or ""))
  return true
end

local function finish_battle()
  local won = B.state == "won"
  if won then game.remove(B.monster) end
  if B.state == "fled" and game.data.safe_x then   -- back to the last step before the monster
    game.player.x, game.player.y = game.data.safe_x, game.data.safe_y
  end
  if B.state == "lost" then                      -- woken up at the start, healed
    game.data.rest()
    P.gold = P.gold // 2
    game.player.x, game.player.y = game.data.home_x, game.data.home_y
  end
  local boss = B.boss and won
  B = nil
  game.freeze(false)
  if boss then game.win() return end
  game.music("Overworld")
end

local function victory()
  local xp, gold = 0, 0
  for _, f in ipairs(B.foes) do xp, gold = xp + f.xp, gold + f.gold end
  P.xp, P.gold = P.xp + xp, P.gold + gold
  local text = "Victory! " .. xp .. " XP and " .. gold .. " gold."
  while P.xp >= P.level * 20 do                   -- a new level: stronger heroes
    P.level = P.level + 1
    for _, h in ipairs(P) do
      h.max, h.atk = h.max + 6, h.atk + 2
      if h.maxmp > 0 then h.maxmp = h.maxmp + 4 end
      h.hp, h.mp = h.max, h.maxmp
    end
    text = text .. " LEVEL " .. P.level .. "!"
    game.set_var("level", P.level)
  end
  B.state, B.msg, B.wait = "won", text, 2.0
  game.music(nil)
  game.sound("victory")
  game.log("battle: won, level " .. P.level)
end

function on_update(self)
  if not B then return end
  local dt = 1 / 60
  for _, f in ipairs(B.foes) do if f.flash then f.flash = f.flash - dt if f.flash <= 0 then f.flash = nil end end end
  if B.shake then B.shake = B.shake - dt if B.shake <= 0 then B.shake = nil end end
  if B.wait > 0 then
    B.wait = B.wait - dt
    if kb.btnp("A") then B.wait = math.min(B.wait, 0.15) end   -- A hurries the words along
    return
  end
  local s = B.state
  if s == "intro" then
    B.hero, B.state, B.cursor, B.msg = first_hero(1), "choose", 1, nil
  elseif s == "won" or s == "lost" or s == "fled" then
    finish_battle()
  elseif s == "act" then
    -- one action at a time: each says what happened, then waits (B.wait)
    local did = false
    while #B.queue > 0 and not did do did = act(table.remove(B.queue, 1)) end
    if B.state == "fled" then return end
    if #alive(B.foes) == 0 then victory() return end
    if #alive(P) == 0 then
      B.state, B.msg, B.wait = "lost", "The party falls... and wakes up at the start.", 2.5
      game.log("battle: lost")
      return
    end
    if not did then B.msg, B.hero, B.state, B.cursor = nil, first_hero(1), "choose", 1 end   -- a new turn
  else
    -- menus: UP and DOWN move, A chooses, B goes back
    local h = P[B.hero]
    local items
    if s == "choose" then items = menu_items(h)
    elseif s == "magic" then items = { "FIRE  4 MP", "HEAL  5 MP" }
    elseif s == "foe" then items = alive(B.foes)
    else items = { 1, 2 } end
    if kb.btnrep("UP") or kb.btnrep("LEFT") then B.cursor = (B.cursor - 2) % #items + 1 game.sound("tick") end
    if kb.btnrep("DOWN") or kb.btnrep("RIGHT") then B.cursor = B.cursor % #items + 1 game.sound("tick") end
    if kb.btnp("B") then
      if s == "choose" then            -- the hero before chooses again
        for i = B.hero - 1, 1, -1 do if P[i].hp > 0 then B.hero, B.choices[i] = i, nil break end end
      else B.state = s == "foe" and B.pending.back or "choose" end
      B.cursor = 1
    elseif kb.btnp("A") then
      local pick = items[B.cursor]
      game.sound("tick")
      if s == "choose" then
        if pick == "ATTACK" then B.pending, B.state, B.cursor = { act = "attack", back = "choose" }, "foe", 1
        elseif pick == "MAGIC" then B.state, B.cursor = "magic", 1
        elseif pick == "RUN" then choose({ act = "run" })
        elseif P.potions > 0 then B.pending, B.state, B.cursor = { act = "potion" }, "ally", B.hero
        else B.msg, B.wait = "No potions left.", 0.8 end
      elseif s == "magic" then
        if B.cursor == 1 and h.mp >= 4 then B.pending, B.state, B.cursor = { act = "fire", back = "magic" }, "foe", 1
        elseif B.cursor == 2 and h.mp >= 5 then B.pending, B.state, B.cursor = { act = "heal" }, "ally", 1
        else B.msg, B.wait = "Not enough MP.", 0.8 end
      elseif s == "foe" then
        choose({ act = B.pending.act, target = pick })
      else
        choose({ act = B.pending.act, target = pick })
      end
    end
  end
end

-- ---------------------------------------------------------------- drawing
local function bar(x, y, w, v, max, c)
  kb.rect(x, y, w, 4, 1)
  if max > 0 then kb.rectfill(x + 1, y + 1, math.floor((w - 2) * v / max), 2, c) end
end

local function box(x, y, w, h)
  kb.rectfill(x, y, w, h, 0)
  kb.rect(x, y, w, h, 4)
  kb.rect(x + 2, y + 2, w - 4, h - 4, 2)
end

function on_hud(self)
  if not B then
    kb.rectfill(0, 0, 240, 12, 0)
    kb.text("LV " .. P.level .. "   GOLD " .. P.gold .. "   POTIONS " .. P.potions, 4, 3, 4)
    return
  end
  local sx = B.shake and (kb.frame() % 4 < 2 and 2 or -2) or 0
  -- the battlefield
  kb.rectfill(0, 0, 240, 240, 0)
  kb.rectfill(0, 0, 240, 96, 1)
  kb.rectfill(0, 96, 240, 50, 2)
  for i = 0, 11 do kb.line(i * 22, 96, i * 22 - 30, 146, 1) end
  for i, f in ipairs(B.foes) do
    if f.hp > 0 or f.flash then
      if not (f.flash and kb.frame() % 6 < 3) then
        game.draw_sprite(f.kind, "play", f.x + sx, f.y + 40, false, f.size)
      end
      if B.state == "foe" and alive(B.foes)[B.cursor] == i then
        kb.textc("v", f.x + 8 * f.size + sx, f.y + 28, 4)
        kb.textc(f.name, f.x + 8 * f.size, 4, 4)
      end
    end
  end
  for i, h in ipairs(P) do                          -- the heroes, on the right
    local x, y = 186 + (i - 1) * 14, 74 + (i - 1) * 28
    if h.hp > 0 then game.draw_sprite(h.sprite, "play", x, y, true, 2)
    else game.draw_sprite(h.sprite, "down", x, y + 8, true, 2) end
    if (B.state == "choose" or B.state == "magic") and B.hero == i then kb.textc("v", x + 16, y - 10, 4) end
    if B.state == "ally" and B.cursor == i then kb.textc(">", x - 8, y + 12, 4) end
  end
  -- the party's strength
  box(100, 150, 138, 88)
  for i, h in ipairs(P) do
    local y = 158 + (i - 1) * 36
    kb.text(h.name, 108, y, h.hp > 0 and 4 or 1)
    kb.text("HP " .. h.hp .. "/" .. h.max, 140, y, 3)
    bar(140, y + 10, 90, h.hp, h.max, 3)
    if h.maxmp > 0 then
      kb.text("MP " .. h.mp .. "/" .. h.maxmp, 140, y + 16, 2)
      bar(140, y + 26, 90, h.mp, h.maxmp, 2)
    end
  end
  -- the menu
  box(2, 150, 96, 88)
  local items
  if B.state == "choose" then items = menu_items(P[B.hero])
  elseif B.state == "magic" then items = { "FIRE  4 MP", "HEAL  5 MP" } end
  if items then
    for i, it in ipairs(items) do
      kb.text(it, 18, 160 + (i - 1) * 14, i == B.cursor and 4 or 2)
      if i == B.cursor then kb.text(">", 8, 160 + (i - 1) * 14, 4) end
    end
  elseif B.state == "foe" then kb.text("WHICH ONE?", 10, 160, 3) kb.text("B: back", 10, 220, 1)
  elseif B.state == "ally" then kb.text("ON WHOM?", 10, 160, 3) kb.text("B: back", 10, 220, 1) end
  -- what is happening
  if B.msg then
    box(4, 4, 232, 30)
    local words, line, y = {}, "", 9
    for w in B.msg:gmatch("%S+") do
      local try = line == "" and w or line .. " " .. w
      if kb.textwidth(try) > 220 then kb.text(line, 10, y, 4) y = y + 10 line = w else line = try end
    end
    kb.text(line, 10, y, 4)
  end
end
