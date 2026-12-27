-- A cartridge that calls everything in kb with whatever comes to hand (tests/test_fuzz_lua.c). Errors are fine, they are
-- what a wrong call should give; what may not happen is a crash, a frozen console or memory that is never given back.
local rnd = math.random
math.randomseed(kb.rndi(1, 1000000))
local unpack, pack = table.unpack, table.pack
local function pick(t) return t[rnd(#t)] end
local kinds = {}           -- name -> list of objects of that kind
local dead = {}            -- objects a finalizer kept: collected, yet still here
local call_any

local METHODS = {
  image = { "width", "height", "draw", "region", "scaled", "rotated", "pget", "pset" },
  sheet = { "draw", "count", "cell_size" },
  anim = { "update", "frame", "done", "reset", "draw" },
  map = { "get", "set", "size", "tile_size", "draw", "solid", "show", "edges", "solid_at", "hits", "move" },
  part = { "emit", "update", "draw", "count", "sheet", "clear" },
  sound = { "play", "length", "loop" },
  song = { "play", "length", "seconds", "bpm", "marker", "tracks", "notes" },
  mesh = { "counts", "bounds" },
  mat = {},
  m4 = { "translate", "rotate_x", "rotate_y", "rotate_z", "scale", "reset", "copy", "mul", "point" },
}
local KIND = {}
for k in pairs(METHODS) do KIND[#KIND + 1] = k kinds[k] = {} end
table.sort(KIND)

-- every function of kb, by name, in a fixed order
local FN = {}
local function collect(t, name)
  local keys = {}
  for k in pairs(t) do if type(k) == "string" then keys[#keys + 1] = k end end
  table.sort(keys)
  for _, k in ipairs(keys) do
    if type(t[k]) == "function" then FN[#FN + 1] = { name .. k, t[k] }
    elseif type(t[k]) == "table" then collect(t[k], name .. k .. ".") end
  end
end
collect(kb, "")
for _, k in ipairs { "sort", "insert", "remove", "move", "concat", "unpack" } do FN[#FN + 1] = { "table." .. k, table[k] } end
for _, k in ipairs { "sin", "cos", "tan", "asin", "acos", "atan", "exp", "log" } do FN[#FN + 1] = { "math." .. k, math[k] } end
FN[#FN + 1] = { "load", load }
FN[#FN + 1] = { "require", require }
FN[#FN + 1] = { "collectgarbage", collectgarbage }

local WORDS = { "a.png", "s.ogg", "song.json", "map.csv", "cube.obj", "none", "", "A", "UP", "START", "square", "noise", "sine", "saw",
  "dither", "wipe", "iris", "b", "x", "lead", "..", "../x", "a\0b", "12", "0x7fffffff", "1e40", "nan", "-3", "héé\xff\xf0", ("w"):rep(300),
  "while true do end", "return 1", "#ff0000", "count", "step", "main", "mod", "bad.png", "\n\n\n" }
local HARD = { 0, -0.0, 1, -1, 2, 0.5, -0.5, 4, 5, 8, 16, 63, 64, 239, 240, 241, 255, 256, 1023, 1024, 1025, 32767, 32768, 65535, 65536, 1e6, -1e6,
  1000001, 2147483647, -2147483648, 2147483648, 4294967296, math.maxinteger, math.mininteger, 1e10, -1e10, 1e30, -1e30, 3.5e38, -3.5e38, 1e300,
  -1e300, 1e-40, 1e-300, math.huge, -math.huge, 0 / 0 }

local function bad_index(t, k)
  local r = rnd(12)
  if r == 1 then error("no such thing") elseif r == 2 then error({}) elseif r == 3 then error()
  elseif r == 4 then pcall(call_any) elseif r == 5 then collectgarbage()
  elseif r == 6 and coroutine.isyieldable() then coroutine.yield(1) elseif r == 7 then return "7" elseif r == 8 then return {} end
  return rnd() * 4
end
local BAD = { __index = bad_index, __len = function() return pick(HARD) end, __tostring = function() return pick { "x", 1, {} } end,
  __call = function() return 1 end, __name = "kb.Image", __eq = bad_index, __lt = bad_index, __le = bad_index, __concat = bad_index }

local value
local function small() return rnd(-20, 260) + (rnd(3) == 1 and rnd() or 0) end
local function num() local r = rnd(10) if r < 6 then return small() elseif r < 8 then return rnd(0, 4) elseif r == 8 then return rnd() else return pick(HARD) end end
local function object(k) local l = kinds[k or pick(KIND)] return #l > 0 and pick(l) or nil end
local function corpse() return #dead > 0 and pick(dead) or nil end
local function tab(depth)
  local t = {}
  local r = rnd(7)
  if r == 1 then for i = 1, rnd(0, 5) do t[i] = rnd(0, 4) end
  elseif r == 2 then for i = 1, rnd(0, 6) do t[i] = value(depth + 1) end
  elseif r == 3 then for _, k in ipairs { "x", "y", "z", "rx", "ry", "rz", "s", "sx", "sy", "sz" } do if rnd(2) == 1 then t[k] = num() end end
  elseif r == 4 then for _, k in ipairs { "color", "colors", "texture", "steps", "floor", "flat", "two_sided", "unlit", "dither", "lut" } do if rnd(3) == 1 then t[k] = value(depth + 1) end end
  elseif r == 5 then for _, k in ipairs { "angle", "spread", "speed", "gravity", "life", "size", "jitter", "drag", "colors", "life_min", "life_max" } do if rnd(3) == 1 then t[k] = num() end end
  elseif r == 6 then for i = 1, 5 do t[i] = "#12345" .. rnd(0, 9) end
  else t = { transition = pick(WORDS), frames = num(), color = num(), update = bad_index, draw = bad_index, enter = bad_index } end
  if rnd(4) == 1 then setmetatable(t, BAD) end
  return t
end
function value(depth)
  depth = depth or 0
  local r = rnd(20)
  if r <= 9 then return num() elseif r <= 11 then return pick(WORDS) elseif r <= 14 then return object()
  elseif r == 15 then return rnd(2) == 1 elseif r == 16 then return nil elseif r == 17 then return corpse()
  elseif r == 18 and depth < 3 then return tab(depth) elseif r == 19 then return pick { bad_index, coroutine.create(bad_index), print, kb.cls, kb.d3.draw } end
  return pick(HARD)
end

-- calls that are right, so that the calls get past the first check
local function verts(n)
  local v, t = {}, {}
  for i = 1, n do v[i] = rnd(2) == 1 and { num(), num(), num(), rnd(), rnd() } or { x = rnd() - 0.5, y = rnd() - 0.5, z = rnd() - 0.5, nx = rnd(2) == 1 and num() or nil } end
  for i = 1, n do t[i] = { rnd(n), rnd(n), rnd(n) } end
  if rnd(4) == 1 then setmetatable(v[rnd(n)], BAD) end
  if rnd(8) == 1 then t[rnd(n)][rnd(3)] = value() end
  return v, t
end
local MAKE = {
  image = function() if rnd(4) == 1 then return kb.image("a.png") end return kb.new_image(rnd(1, 40), rnd(1, 40)) end,
  sheet = function() return kb.sheet(object("image") or "a.png", rnd(1, 9), rnd(1, 9)) end,
  anim = function() return kb.anim({ rnd(0, 9), rnd(0, 9), rnd(0, 99) }, rnd(1, 9), rnd(2) == 1) end,
  map = function() if rnd(3) == 1 then return kb.map("map.csv", rnd(1, 20)) end return kb.new_map(rnd(1, 40), rnd(1, 40), rnd(1, 16), rnd(1, 16)) end,
  part = function() return kb.particles(rnd(1, 300)) end,
  sound = function() if rnd(3) == 1 then return kb.sound("s.ogg") end return kb.sweep(pick { "square", "triangle", "saw", "sine", "noise" }, rnd(20, 9000), rnd(20, 9000), rnd() * 0.2 + 0.00001, rnd()) end,
  song = function() return kb.song("song.json") end,
  mesh = function()
    local r = rnd(6)
    if r == 1 then return kb.shape.cube(rnd() * 3) elseif r == 2 then return kb.shape.plane(rnd() * 9, rnd() * 9, rnd(4)) elseif r == 3 then return kb.shape.sphere(rnd(), rnd(3, 9), rnd(2, 9))
    elseif r == 4 then return kb.shape.torus(rnd(), rnd(), rnd(3, 9), rnd(3, 9)) elseif r == 5 then return kb.model("cube.obj") end
    return kb.new_mesh(verts(rnd(3, 12)))
  end,
  mat = function()
    local t = { flat = rnd(2) == 1, two_sided = rnd(2) == 1, unlit = rnd(3) == 1, dither = rnd(2) == 1, steps = rnd(0, 5) }
    if rnd(2) == 1 then t.texture = object("image") else t.colors = { rnd(0, 2), rnd(2, 4) } end
    if rnd(4) == 1 then t.lut = { 0, 1, { 0, 1, 2, 3, 4 } } end
    return kb.material(t)
  end,
  m4 = function() return kb.transform(num(), num(), num(), rnd() * 6, rnd() * 6, rnd() * 6, rnd() * 3) end,
}
local function thing() return { x = rnd() * 6 - 3, y = rnd() * 6 - 3, z = rnd() * 12 - 6, rx = rnd(2) == 1 and num() or nil, ry = num(), s = rnd(3) == 1 and num() or nil } end
local RIGHT = {
  function() kb.target(object("image")) end, function() kb.target() end,
  function() kb.clip(num(), num(), num(), num()) end, function() kb.clip() end, function() kb.camera(num(), num()) end, function() kb.camera() end,
  function() kb.fillp(rnd(0, 65535), rnd(-1, 4)) end, function() kb.fillp() end, function() kb.pal(rnd(0, 4), rnd(-1, 4)) end, function() kb.pal() end,
  function() kb.line(num(), num(), num(), num(), rnd(0, 4)) end, function() kb.tri(num(), num(), num(), num(), num(), num(), rnd(0, 4)) end,
  function() kb.circ(num(), num(), num(), rnd(0, 4)) end, function() kb.circfill(num(), num(), num(), rnd(0, 4)) end,
  function() kb.rect(num(), num(), num(), num(), rnd(0, 4)) end, function() kb.rectfill(num(), num(), num(), num(), rnd(0, 4)) end,
  function() kb.text(value(), num(), num(), rnd(0, 4), rnd(1, 8)) end, function() kb.textc(pick(WORDS), num(), num(), rnd(0, 4), rnd(1, 8)) end,
  function() kb.spr(object("sheet"), num(), num(), num(), rnd(0, 3), num(), num()) end,
  function() object("image"):draw(num(), num(), rnd(0, 3)) end, function() object("image"):rotated(num(), num(), num(), rnd() * 16, rnd(0, 3)) end,
  function() object("image"):region(num(), num(), num(), num(), num(), num(), rnd(0, 3)) end,
  function() object("image"):scaled(num(), num(), num(), num(), num(), num(), num(), num(), rnd(0, 3)) end,
  function() object("map"):draw(object("sheet"), num(), num(), num(), num(), num(), num()) end, function() object("map"):set(num(), num(), rnd(-1, 1023)) end,
  function() object("map"):solid({ rnd(0, 9), rnd(0, 9), -1 }) object("map"):edges(rnd(2) == 1) end, function() object("map"):show(rnd(0, 1023), rnd(-1, 1023)) end,
  function() object("map"):hits(num(), num(), num(), num()) end, function() object("map"):move(num(), num(), rnd(20), rnd(20), num(), num()) end,
  function() object("part"):emit(num(), num(), rnd(200), tab(0)) end, function() object("part"):sheet(object("sheet"), num()) end,
  function() local p = object("part") p:update() p:draw() end,
  function() object("sound"):play(rnd(), rnd() * 2 - 1, rnd(2) == 1) end, function() local s = object("sound") s:loop(s:length() * rnd(), s:length()) end,
  function() kb.music(object("sound"), rnd()) end, function() object("song"):play(rnd(), rnd(0, 7)) end, function() kb.song_jump(num()) end,
  function() kb.song_tempo(num()) end,
  function() kb.d3.camera(num(), num(), num(), num(), num(), num()) end, function() kb.d3.camera(0, 1, 5, 0, 0, 0) end,
  function() kb.d3.perspective(rnd(1, 170), rnd(), rnd() * 100 + 1) end, function() kb.d3.ortho(num(), -num(), num()) end,
  function() kb.d3.viewport(num(), num(), num(), num()) end, function() kb.d3.begin() end, function() kb.d3.fog(num(), num()) end, function() kb.d3.fog() end,
  function() kb.d3.light(num(), num(), num(), rnd(), rnd()) end,
  function() kb.d3.draw(object("mesh"), object("mat"), thing()) end, function() kb.d3.draw(object("mesh"), object("mat"), object("m4")) end,
  function() kb.d3.draw(object("mesh"), object("mat"), setmetatable(thing(), BAD)) end,
  function() kb.d3.billboard(num(), num(), num(), rnd() * 4, rnd() * 4, object("image")) end,
  function() kb.d3.billboard(rnd() * 3, rnd(), rnd() * 3, rnd() * 4, rnd() * 4, object("sheet"), rnd(0, 9), rnd(), true) end,
  function() object("m4"):mul(object("m4")):translate(num(), num(), num()):scale(num()) end,
  function() kb.save(("s"):rep(rnd(0, 2000))) kb.load() end, function() kb.read(pick(WORDS)) end,
}

local function args()
  local t, n = {}, rnd(0, 11)
  if rnd(30) == 1 then n = rnd(12, 260) end   -- more than the few places a C function has to itself: the stack moves
  for i = 1, n do t[i] = value() end
  return t, n
end
function call_any()
  local r = rnd(10)
  if r <= 4 then pick(RIGHT)() return end
  local t, n = args()
  if r <= 7 then
    local k = pick(KIND)
    local o = object(k)
    local m = o and #METHODS[k] > 0 and o[pick(METHODS[k])]
    if m then
      if rnd(6) == 1 then return m(unpack(t, 1, n)) end               -- on something that is not one
      if rnd(6) == 1 and corpse() then return m(corpse(), unpack(t, 1, n)) end
      return m(o, unpack(t, 1, n))
    end
  end
  return pick(FN)[2](unpack(t, 1, n))
end

local function grave(o)   -- when it is collected, the finalizer looks at the object once more, uses it, and keeps it
  setmetatable({ o = o }, { __gc = function(g) dead[rnd(20)] = g.o pcall(call_any) if rnd(3) == 1 then pcall(pick(RIGHT)) end end })
end
local function new()
  local k = pick(KIND)
  local early = rnd(2) == 1 and setmetatable({}, { __gc = function(g) dead[rnd(20)] = g.o pcall(call_any) end }) or nil   -- finalized after what it holds
  local ok, o = pcall(MAKE[k])
  if not ok or o == nil then return end
  if early then early.o = o end
  local l = kinds[k]
  if #l < 8 then l[#l + 1] = o else l[rnd(8)] = o end
  if rnd(3) == 1 then grave(o) end
end
local function deep(n) if n == 0 then return call_any() end local a, b, c = deep(n - 1) return a, b, c end

local WAYS = {
  function() call_any() end, function() call_any() end, function() call_any() end, new, new,
  function() deep(rnd(1, 150)) end,
  function() local co = coroutine.wrap(function() call_any() coroutine.yield() call_any() end) co() co() end,
  function() local co = coroutine.create(deep) coroutine.resume(co, rnd(1, 30)) coroutine.close(co) end,
  function() return setmetatable({}, { __index = pick(FN)[2] })[value()] end,
  function() return ("abcdef"):gsub(".", pick(FN)[2]) end,
  function() table.sort({ num(), num(), num(), num() }, pick(FN)[2]) end,
  function() setmetatable({}, { __gc = pick(FN)[2] }) end,
  function() local x <close> = setmetatable({}, { __close = pick(FN)[2] }) call_any() end,
  function() xpcall(call_any, pick(FN)[2]) end,
  function() kinds[pick(KIND)] = {} collectgarbage() end,
  function() collectgarbage("step") end,
}
local keep = { kb = kb, table = table, math = math, pcall = pcall }
local function frame()
  for _ = 1, 60 do pcall(pick(WAYS)) end
end
function update() frame() end
function draw() frame() kb.target() kb.clip() kb.pal() end
