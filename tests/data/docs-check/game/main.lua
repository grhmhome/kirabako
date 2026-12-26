-- Used by tests/test_docs.c: calls every function of docs/LUA_API.md the way its signature says.
-- names() lists what the console really has; try(signature) returns "" or what is wrong with it.

local img = kb.new_image(32, 16)
local sheet = kb.sheet(img, 16, 16)
local things = {
  img = img, sheet = sheet, anim = kb.anim({ 0, 1 }), map = kb.new_map(4, 4), fx = kb.particles(16),
  snd = kb.tone("sine", 440, 0.1), song = kb.song("songs/level.json"), mesh = kb.shape.cube(), m = kb.mat4(),
}

-- values for the names the signatures use; anything else is a number, and 1 will do
local values = {
  name = "Kawaii", kind = "wipe", wave = "square", sheet = sheet, img = img, img_or_path = img,
  snd = things.snd, mesh = things.mesh, material = kb.material(), settings = {}, scene = {}, string = "saved",
  tile_or_list = { 1, 2 }, other = kb.mat4(), loop = false, on = true, opts = { transition = "none" }, t = 0.5,
  hz = 440, hz_from = 200, hz_to = 400, seconds = 0.1, volume = 0.5, bpm = 120, last = 3, w = 16, h = 16,
  flip = kb.FLIP_H, detail = 3, segments = 8, sides = 8, rings = 6, near = 1, far = 50, tx = 0, bottom = true,
}
-- where a name means something else in one function
local special = {
  ["kb.map"] = { path = "assets/map.csv" }, ["kb.image"] = { path = "assets/a.png" }, ["kb.sound"] = { path = "assets/a.ogg" },
  ["kb.song"] = { path = "songs/level.json" }, ["kb.model"] = { path = "assets/a.obj" }, ["kb.read"] = { path = "manifest.json" },
  ["kb.exists"] = { path = "manifest.json" }, ["kb.anim"] = { frames = { 0, 1 }, loop = true },
  ["kb.scene.add"] = { name = "one" }, ["kb.scene.go"] = { name = "one" }, ["kb.d3.draw"] = { t = { x = 1, ry = 0.5 } },
  ["kb.d3.fog"] = { start = 5, ["end"] = 20 }, ["snd:loop"] = { from = 0.02, to = 0.05 }, ["song:marker"] = { name = "chorus" },
  ["kb.new_mesh"] = { vertices = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } }, triangles = { { 1, 2, 3 } } },
  ["kb.shape.sphere"] = { r = 1 }, ["kb.shape.torus"] = { R = 1, r = 0.3 }, ["kb.pal"] = { from = 1, to = 2 },
  ["kb.btn"] = { b = "A" }, ["kb.btnp"] = { b = "A" }, ["kb.btnr"] = { b = "A" }, ["kb.btnrep"] = { b = "A" },
}
-- the last required argument may be missing here: nothing (nil) means something else, which the page describes too
local nil_is_fine = { ["map:edges"] = true, ["kb.log"] = true, ["kb.music"] = true, ["snd:loop"] = true, ["fx:sheet"] = true }

local function walk(t, prefix, out)
  for k, v in pairs(t) do
    if type(v) == "table" then walk(v, prefix .. k .. ".", out)
    else out[#out + 1] = (type(v) == "function" and "f " or "v ") .. prefix .. k end
  end
  return out
end
function names()
  local out = walk(kb, "kb.", {})
  table.sort(out)
  return table.concat(out, "\n") .. "\n"
end

local function find(name)
  local obj, method = name:match("^(%w+):([%w_]+)$")
  if obj then
    if things[obj] == nil then return nil, "the test has no '" .. obj .. "'" end
    return things[obj][method], things[obj]
  end
  local f = _G
  for part in name:gmatch("[%w_]+") do
    f = type(f) == "table" and f[part] or nil
  end
  return f
end

function try(sig)
  local name, inner = sig:match("^([%w_.:]+)%((.*)%)$")
  if not name then return "not a signature" end
  local f, self = find(name)
  if type(f) ~= "function" then return "there is no such function" end
  if name == "kb.palette" and inner:find("{", 1, true) then inner = "colors" values.colors = { "#000000", "#333333", "#777777", "#bbbbbb", "#ffffff" } end
  -- arguments in order; stops: how many there are at each "[" and at the end
  local args, stops, required = {}, {}, nil
  for tok in inner:gmatch("%[?[^%[%]]*") do
    if tok:sub(1, 1) == "[" then
      stops[#stops + 1] = #args
      required = required or #args
    end
    for a in tok:gmatch("[%w_.]+") do args[#args + 1] = a end
  end
  stops[#stops + 1] = #args
  required = required or #args
  local function call(n)
    local v = {}
    for i = 1, n do
      local own = special[name] and special[name][args[i]]
      v[i] = own
      if own == nil then v[i] = values[args[i]] end
      if v[i] == nil then v[i] = 1 end
    end
    if self then table.insert(v, 1, self) n = n + 1 end
    kb.scene.add("one", {})
    kb.d3.begin()
    local ok, err = pcall(f, table.unpack(v, 1, n))
    kb.target()
    return ok, err
  end
  for _, n in ipairs(stops) do
    local ok, err = call(n)
    if not ok then return "with " .. n .. " arguments: " .. tostring(err) end
  end
  if required > 0 and not nil_is_fine[name] and call(required - 1) then
    return "'" .. args[required] .. "' is not marked optional, but may be left out"
  end
  return "fine"
end

function draw() kb.cls(0) end
