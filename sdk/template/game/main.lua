-- My Game — a starting point. See docs/LUA_API.md for everything kb.* can do.

local player = { x = 116, y = 116, speed = 1.5 }
local stars = {}
local score = 0
local blip

function init()
  blip = kb.tone("square", 880, 0.08, 0.4)
  for i = 1, 5 do
    stars[i] = { x = kb.rndi(10, 230), y = kb.rndi(20, 230) }
  end
end

function update()
  if kb.btn("LEFT") then player.x = player.x - player.speed end
  if kb.btn("RIGHT") then player.x = player.x + player.speed end
  if kb.btn("UP") then player.y = player.y - player.speed end
  if kb.btn("DOWN") then player.y = player.y + player.speed end
  player.x = math.max(0, math.min(kb.W - 8, player.x))
  player.y = math.max(12, math.min(kb.H - 8, player.y))
  for _, s in ipairs(stars) do
    if kb.overlap(player.x, player.y, 8, 8, s.x - 3, s.y - 3, 7, 7) then
      score = score + 1
      blip:play()
      s.x, s.y = kb.rndi(10, 230), kb.rndi(20, 230)
    end
  end
end

function draw()
  kb.cls(1)
  for _, s in ipairs(stars) do
    kb.circfill(s.x, s.y, 3, 4)
  end
  kb.rectfill(player.x, player.y, 8, 8, 3)
  kb.rectfill(0, 0, kb.W, 10, 0)
  kb.text("SCORE " .. score, 2, 1, 4)
end
