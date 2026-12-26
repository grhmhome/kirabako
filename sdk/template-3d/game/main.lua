-- My 3D Game — a starting point for kb.d3. See docs/3D.md and docs/LUA_API.md.
-- Drive a little rover over a chequered floor and collect the spinning gems.

local rover, gem, floor_mesh
local m_rover, m_gem, m_floor
local x, z, heading, speed = 0, 0, 0, 0
local gems = {}
local score = 0
local ding

local function checker()
  local img = kb.new_image(16, 16)
  kb.target(img)
  kb.cls(1)
  kb.rectfill(0, 0, 8, 8, 2)
  kb.rectfill(8, 8, 8, 8, 2)
  kb.target()
  return img
end

local function place_gem(g)
  g.x, g.z = kb.rnd(40) - 20, kb.rnd(40) - 20
end

function init()
  rover = kb.shape.cube(1)
  gem = kb.shape.sphere(0.5, 6, 4)
  floor_mesh = kb.shape.plane(60, 60, 15)
  m_rover = kb.material({ colors = { 2, 4 } })                      -- shaded from slot 2 to slot 4
  m_gem = kb.material({ lut = { 3, 4 }, flat = true })              -- never darker than slot 3: it glows
  m_floor = kb.material({ texture = checker(), steps = 1 })
  for i = 1, 6 do gems[i] = {}; place_gem(gems[i]) end
  ding = kb.tone("triangle", 1320, 0.12, 0.5)
end

function update()
  if kb.btn("LEFT") then heading = heading + 0.05 end
  if kb.btn("RIGHT") then heading = heading - 0.05 end
  if kb.btn("A") or kb.btn("UP") then speed = math.min(0.3, speed + 0.01) end
  if kb.btn("B") or kb.btn("DOWN") then speed = math.max(-0.1, speed - 0.02) end
  speed = speed * 0.97
  -- the model's front is -z; turning by `heading` around y
  x = math.max(-28, math.min(28, x - math.sin(heading) * speed))
  z = math.max(-28, math.min(28, z - math.cos(heading) * speed))
  for _, g in ipairs(gems) do
    if (g.x - x) ^ 2 + (g.z - z) ^ 2 < 1.2 then
      score = score + 1
      ding:play()
      place_gem(g)
    end
  end
end

function draw()
  kb.cls(3)                                                        -- sky
  -- the camera follows behind the rover
  local cx, cz = x + math.sin(heading) * 6, z + math.cos(heading) * 6
  kb.d3.camera(cx, 3, cz, x, 0.5, z)
  kb.d3.perspective(60, 0.1, 60)
  kb.d3.light(0.4, 1, 0.3)
  kb.d3.fog(20, 55)                                                -- far things fade to each material's darkest
  kb.d3.begin()
  kb.d3.draw(rover, m_rover, { x = x, y = 0.5, z = z, ry = heading })
  for _, g in ipairs(gems) do
    kb.d3.draw(gem, m_gem, { x = g.x, y = 0.7 + math.sin(kb.time() * 3 + g.x) * 0.15, z = g.z, ry = kb.time() * 2 })
  end
  kb.d3.draw(floor_mesh, m_floor)                                  -- big things last: hidden pixels are skipped
  kb.text("GEMS " .. score, 4, 4, 0)
end
