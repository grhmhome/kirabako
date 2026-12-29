# Cheat sheet

The whole console on one page. `[...]` may be left out. What everything does in detail: [LUA_API.md](LUA_API.md); 3D:
[3D.md](3D.md); the tools: [SDK_GUIDE.md](SDK_GUIDE.md). (A test compares this page with the console: `test_docs`.)

**240 × 240** pixels, `0, 0` at the top left · colours **0** (dark) to **4** (light), `-1` see-through · `update()` runs
60 times a second · angles in radians · pictures PNG, maps CSV, sounds WAV or OGG, models OBJ, songs JSON

```sh
kirabako-new my-game                    # a new game (--template 3d or native)
kirabako-run --watch my-game            # play it; it starts again when you save a file. F5: start again
kirabako-pack check my-game             # is everything in it all right?
kirabako-pack pack my-game my-game.kbx  # one file to share (unpack: the other way)
```

Keys on a computer: arrows · **Z** = A · **X** = B · **C** = C · **A** = L · **S** = R · **Return** = START · **Right Shift** = SELECT

## The smallest game

```lua
local x = 120
function init() kb.palette("Kawaii") end     -- once
function update()                            -- 60 times a second: change things
  if kb.btn("LEFT") then x = x - 2 end
  if kb.btn("RIGHT") then x = x + 2 end
end
function draw()                              -- once per picture: draw everything
  kb.cls(0)
  kb.circfill(x, 120, 10, 4)
end
```

## Lua

| | |
|---|---|
| Shapes | `kb.cls([c])` `kb.pset(x, y, c)` `kb.pget(x, y)` `kb.line(x0, y0, x1, y1, c)` `kb.rect(x, y, w, h, c)` `kb.rectfill(x, y, w, h, c)` `kb.circ(x, y, r, c)` `kb.circfill(x, y, r, c)` `kb.tri(x0, y0, x1, y1, x2, y2, c)` |
| Text | `kb.text(s, x, y [, c [, scale]])` `kb.textc(s, cx, y [, c [, scale]])` `kb.textwidth(s [, scale])` |
| How things are drawn | `kb.camera([x, y])` `kb.clip([x, y, w, h])` `kb.pal([from, to])` `kb.fillp([pattern [, alt]])` `kb.dither(level)` `kb.transition(kind, t [, color])` |
| Palette | `kb.palette(name)` `kb.palette({"#RRGGBB", ...})` `kb.get_palette()` `kb.cycle(first, last, frames [, dir])` `kb.cycle_stop([handle])` `kb.backdrop(c)` |
| Buttons | `kb.btn(b)` held · `kb.btnp(b)` just pressed · `kb.btnr(b)` just released · `kb.btnrep(b)` pressed, then repeating |
| Pictures | `kb.image(path)` `kb.new_image(w, h)` `kb.target([img])` `img:width()` `img:height()` `img:draw(x, y [, flip])` `img:region(sx, sy, sw, sh, x, y [, flip])` `img:scaled(sx, sy, sw, sh, x, y, w, h [, flip])` `img:rotated(cx, cy, angle [, scale [, flip]])` `img:pget(x, y)` `img:pset(x, y, c)` |
| Sprites | `kb.sheet(img_or_path, w, h)` `kb.spr(sheet, n, x, y [, flip [, wc, hc]])` `sheet:draw(n, x, y [, flip [, wc, hc]])` `sheet:count()` `sheet:cell_size()` |
| Animation | `kb.anim(frames [, ticks [, loop]])` `anim:update()` `anim:draw(sheet, x, y [, flip])` `anim:frame()` `anim:done()` `anim:reset()` |
| Maps | `kb.map(path [, tw [, th]])` `kb.new_map(w, h [, tw [, th]])` `map:draw(sheet [, x, y [, cx, cy, cw, ch]])` `map:get(cx, cy)` `map:set(cx, cy, v)` `map:show(tile [, as])` `map:size()` `map:tile_size()` |
| Walls | `map:solid(tile_or_list [, on])` `map:move(x, y, w, h, dx, dy)` → `x, y, hit_x, hit_y` · `map:hits(x, y, w, h)` `map:solid_at(px, py)` `map:edges(on)` |
| Touching | `kb.overlap(ax, ay, aw, ah, bx, by, bw, bh)` `kb.circles(ax, ay, ar, bx, by, br)` `kb.inside(px, py, x, y, w, h)` |
| Particles | `kb.particles([max])` `fx:emit(x, y [, n [, settings]])` `fx:update()` `fx:draw()` `fx:sheet(sheet [, frames])` `fx:count()` `fx:clear()` |
| Scenes | `kb.scene.add(name, scene)` `kb.scene.go(name [, opts])` `kb.scene.current()`; a scene is `{ enter, update, draw, leave }` |
| Sounds | `kb.sound(path)` `kb.tone(wave, hz, seconds [, volume])` `kb.sweep(wave, hz_from, hz_to, seconds [, volume])` `snd:play([volume [, pan [, loop]]])` `snd:length()` `snd:loop(from [, to])` `kb.stop([voice])` `kb.playing(voice)` |
| Music | `kb.music(snd [, volume])` `kb.music()` `kb.song(path)` `song:play([volume [, beat]])` `kb.song_stop()` `kb.song_playing()` `kb.song_volume([v])` `kb.song_mute(track [, on])` |
| Music games | `kb.song_beat()` `kb.song_tempo([bpm])` `kb.song_jump(to)` `song:length()` `song:seconds([beat])` `song:bpm()` `song:marker(name)` `song:tracks()` `song:notes(track)` |
| Saving, files | `kb.save(string)` `kb.load()` `kb.read(path)` `kb.exists(path)` |
| Chance, time | `kb.rnd([n])` `kb.rndi(a, b)` `kb.seed(n)` `kb.frame()` `kb.time()` `kb.perf()` |
| The rest | `kb.log(...)` `kb.info()` `kb.quit()` |

Numbers and names: `kb.W` `kb.H` `kb.TRANSPARENT` `kb.FLIP_H` `kb.FLIP_V`; waves `"square"` `"triangle"` `"saw"` `"sine"`
`"noise"`; buttons `"UP"` `"DOWN"` `"LEFT"` `"RIGHT"` `"A"` `"B"` `"C"` `"L"` `"R"` `"START"` `"SELECT"`.

### 3D

In `draw`: camera, then `kb.d3.begin()`, then draw things; 2D goes on top afterwards.

| | |
|---|---|
| The view | `kb.d3.camera(ex, ey, ez, tx, ty, tz [, ux, uy, uz])` `kb.d3.perspective([fov [, near [, far]]])` `kb.d3.ortho([height [, near, far]])` `kb.d3.viewport(x, y, w, h)` |
| Light | `kb.d3.light(dx, dy, dz [, ambient [, diffuse]])` `kb.d3.fog([start, end])` |
| Drawing | `kb.d3.begin()` `kb.d3.draw(mesh, material [, t])` `kb.d3.billboard(x, y, z, w, h, sheet, n [, brightness [, bottom]])` `kb.d3.project(x, y, z)` `kb.d3.stats()` |
| Shapes | `kb.shape.cube([size])` `kb.shape.sphere([r [, segments [, rings]]])` `kb.shape.torus([R [, r [, segments [, sides]]]])` `kb.shape.plane([w [, d [, repeat]]])` `kb.shape.teapot([detail])` `kb.model(path)` `kb.new_mesh(vertices, triangles)` `mesh:counts()` `mesh:bounds()` |
| Surfaces | `kb.material([settings])`: `colors = {lo, hi}`, `color`, `texture`, `steps`, `floor`, `flat`, `two_sided`, `unlit`, `dither`, `lut` |
| Placing | `t` is `{ x, y, z, rx, ry, rz, s }` or a matrix: `kb.mat4()` `kb.transform([x, y, z [, rx, ry, rz [, s]]])` `m:translate(x, y, z)` `m:rotate_x(a)` `m:rotate_y(a)` `m:rotate_z(a)` `m:scale(s [, sy, sz])` `m:mul(other)` `m:copy()` `m:reset()` `m:point(x, y, z)` |

## C

A native cartridge gets these in the `kb_native_api` table (`kb->cls(0)`); types and notes are in
`engine/include/kirabako/kb_native.h`. The ones *added later* need `KB_NATIVE_HAS(kb, name)` first.

| | |
|---|---|
| Drawing | `cls(c)`, `pset(x, y, c)`, `pget(x, y)`, `line(x0, y0, x1, y1, c)`, `rect(x, y, w, h, c)`, `rectfill(x, y, w, h, c)`, `circ(cx, cy, r, c)`, `circfill(cx, cy, r, c)`, `trifill(x0, y0, x1, y1, x2, y2, c)`, `text(s, x, y, c)`, `text_scaled(s, x, y, c, scale)`, `text_width(s)`, `camera(x, y)`, `clip(x, y, w, h)`, `clip_reset()`, `draw_pal(from, to)`, `draw_pal_reset()`, `fillp(pattern, alt)`, `fillp_reset()`, `dither_pattern(level)`, `target(s)`, `blit(src, sx, sy, sw, sh, dx, dy, flip)`, `blit_scaled(src, sx, sy, sw, sh, dx, dy, dw, dh, flip)`, `blit_rotated(src, sx, sy, sw, sh, cx, cy, angle, scale, flip)`, `surface_create(w, h)`, `surface_destroy(s)` |
| Palette | `palette_set(p)`, `palette_make(name, c0, c1, c2, c3, c4)`, `theme(name)`, `palette_cycle_add(first, last, frames_per_step, dir)`, `palette_cycle_clear()`, `palette_set_backdrop(c)` |
| Input | `btn(b)`, `btnp(b)`, `btnr(b)` |
| Sound | `sound_tone(wave, freq, duration, volume)`, `sound_sweep(wave, f0, f1, duration, volume)`, `sound_free(s)`, `play(s, bus, volume, pan, loop)`, `stop(v)`, `stop_all()` |
| Files and the rest | `read(path, data, len)`, `free(p)`, `load_image(path)`, `load_sound(path)`, `log(message)`, `quit()` |
| Sprites, maps, particles | `sheet_create(image, cell_w, cell_h, take_ownership)`, `sheet_destroy(s)`, `spr(s, n, x, y, flip)`, `spr_ex(s, n, x, y, w_cells, h_cells, flip)`, `anim_init(a, frames, nframes, ticks_per_frame, loop)`, `anim_update(a)`, `anim_frame(a)`, `tilemap_load(path, tile_w, tile_h)`, `tilemap_create(w, h, tile_w, tile_h)`, `tilemap_destroy(m)`, `tilemap_draw(m, s, cx, cy, cw, ch, x, y)`, `map_move(m, x, y, w, h, dx, dy, edges_solid, hit_x, hit_y)`, `map_box_hits(m, x, y, w, h, edges_solid)`, `particles_create(max, seed)`, `particles_destroy(ps)`, `particles_emit(ps, x, y, count, cfg)`, `particles_update(ps)`, `particles_draw(ps)`, `transition_draw(kind, t, c)` |
| Maths | `sinf_(x)`, `cosf_(x)`, `atan2f_(y, x)`, `pow_(x, y)` |
| 3D | `m4_mul(a, b)`, `m4_translate(x, y, z)`, `m4_scale(x, y, z)`, `m4_rotate_x(rad)`, `m4_rotate_y(rad)`, `m4_rotate_z(rad)`, `m4_perspective(fovy_rad, aspect, znear, zfar)`, `m4_look_at(eye, target, up)`, `mesh_cube(size)`, `mesh_sphere(r, segments, rings)`, `mesh_torus(R, r, segments, sides)`, `mesh_plane(w, d, uv_repeat)`, `mesh_teapot(tess)`, `mesh_load(path)`, `mesh_free(m)`, `material_ramp(lo, hi)`, `material_textured(tex)`, `begin3d(view, proj)`, `viewport3d(x, y, w, h)`, `light3d(dir_to_light, ambient, diffuse)`, `fog3d(start, end)`, `draw3d(m, model, mat)`, `billboard3d(center, w, h, anchor_bottom, spr, sx, sy, sw, sh, brightness)`, `project3d(p, sx, sy, depth)` |
| Added later | `save_write(data, len)`, `save_read(data, len)`, `song_load(path)`, `song_free(s)`, `song_play(s, volume, from_beat)`, `song_stop()`, `song_playing()`, `song_beat()`, `song_mute(track, mute)`, `song_volume(v)`, `song_jump_marker(name)`, `voice_playing(v)`, `voice_volume(v, volume)`, `voice_pitch(v, ratio)`, `bus_volume(bus, volume)` |
