-- The "room" object runs the adventure. Every thing you can look at puts itself on the
-- list game.data.spots (see its own script) with what it does for each verb:
-- examine, take, use (and use with an item you carry). This script finds the thing
-- under the pointer, keeps the verb you chose (B changes it), and on A asks the thing
-- to do it. It also draws the items you carry, the sentence, the talk box and the
-- safe's code lock.

local hover, talk, talk_t, lock
local choice = 1          -- which entry of choices() is chosen
local ITEMS = { "small key", "note", "brass key" }   -- variables, and sprites of the same name

-- what B goes through: the three verbs, then "use ... on" with each item you carry
local function choices()
  local list = { { verb = "examine", text = "EXAMINE" }, { verb = "take", text = "TAKE" },
                 { verb = "use", text = "USE" } }
  for _, it in ipairs(ITEMS) do
    if game.var(it) > 0 then
      list[#list + 1] = { verb = "use", item = it, text = "USE " .. string.upper(it) .. " ON" }
    end
  end
  return list
end

-- what a thing says when it has nothing of its own for a verb
local DEFAULT = {
  examine = "Nothing special.",
  take = "You can't take that.",
  use = "Nothing happens.",
}

function on_start(self)
  game.data.spots = game.data.spots or {}
  hover, talk, lock, choice = nil, nil, nil, 1
  -- what the things use to talk
  game.data.say = function(text, delay) talk, talk_t = text, -(delay or 0) end
  -- the safe's lock: three numbers, then `done(code)` is called with them
  game.data.ask_code = function(done)
    lock = { digits = { 0, 0, 0 }, at = 1, done = done }
    game.freeze(true)                       -- the pointer stops while the lock is open
  end
  game.data.say("You wake up in a locked study. Arrows: move. B: change what you do. A: do it.", 2.2)
end

local function under_pointer()
  local p, found = game.player, nil
  for _, s in ipairs(game.data.spots) do
    if s.obj.alive and (not s.shown or s.shown()) and game.touching(p, s.obj) then found = s end   -- the last one is on top
  end
  return found
end

function on_update(self)
  if talk then talk_t = talk_t + 1 / 60 end
  if lock then
    local d = lock.digits
    if kb.btnrep("UP") then d[lock.at] = (d[lock.at] + 1) % 10 game.sound("tick") end
    if kb.btnrep("DOWN") then d[lock.at] = (d[lock.at] + 9) % 10 game.sound("tick") end
    if kb.btnp("LEFT") and lock.at > 1 then lock.at = lock.at - 1 end
    if kb.btnp("RIGHT") and lock.at < 3 then lock.at = lock.at + 1 end
    if kb.btnp("A") or kb.btnp("B") then
      local code, done = d[1] * 100 + d[2] * 10 + d[3], lock.done
      lock = nil
      game.freeze(false)
      if kb.btnp("A") then done(code) end
    end
    return
  end
  local list = choices()
  if choice > #list then choice = 1 end
  if kb.btnp("B") then choice = choice % #list + 1 game.sound("tick") end
  hover = under_pointer()
  if kb.btnp("A") then
    if hover then
      local c = list[choice]
      game.add_var("clicks", 1)
      game.log("study: " .. c.text .. " " .. hover.name)
      local f = hover[c.verb]
      if f then f(c.item)
      elseif c.item then game.data.say("That doesn't work.")
      else game.data.say(DEFAULT[c.verb]) end
    else
      talk = nil
    end
  end
end

-- splits text into lines that fit `width` pixels
local function wrap(text, width)
  local lines, line = {}, ""
  for word in text:gmatch("%S+") do
    local try = line == "" and word or (line .. " " .. word)
    if kb.textwidth(try) > width then lines[#lines + 1] = line line = word else line = try end
  end
  if line ~= "" then lines[#lines + 1] = line end
  return lines
end

function on_hud(self)
  -- along the top: the items you carry, then the sentence ("USE SMALL KEY ON Desk")
  kb.rectfill(0, 0, 240, 13, 0)
  local x, list = 4, choices()
  local c = list[choice] or list[1]
  for _, it in ipairs(ITEMS) do
    if game.var(it) > 0 then
      if c.item == it then kb.rect(x - 2, 0, 12, 12, 4) end   -- the item in use
      game.draw_sprite(it, 0, x, 2)
      x = x + 14
    end
  end
  local sentence = c.text .. (hover and (" " .. hover.name) or "")
  kb.text(sentence, 236 - kb.textwidth(sentence), 3, hover and 4 or 3)
  -- the talk box: the words appear a few at a time
  if talk and talk_t >= 0 then
    local shown = talk:sub(1, math.floor(talk_t * 50))
    local lines = wrap(shown, 220)
    local h = 8 + 10 * #wrap(talk, 220)
    kb.rectfill(4, 236 - h, 232, h, 0)
    kb.rect(4, 236 - h, 232, h, 3)
    for i, l in ipairs(lines) do kb.text(l, 10, 236 - h + 5 + (i - 1) * 10, 4) end
  end
  -- the code lock
  if lock then
    kb.rectfill(60, 70, 120, 74, 0)
    kb.rect(60, 70, 120, 74, 3)
    kb.textc("THE SAFE'S LOCK", 120, 78, 3)
    for i = 1, 3 do
      local bx = 78 + (i - 1) * 30
      kb.rect(bx, 94, 22, 22, i == lock.at and 4 or 1)
      kb.textc(tostring(lock.digits[i]), bx + 11, 98, 4, 2)
      if i == lock.at then kb.textc("^", bx + 11, 118, 4) end
    end
    kb.textc("UP DOWN  A: try  B: leave", 120, 132, 1)
  end
end
