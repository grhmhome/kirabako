cmake_minimum_required(VERSION 3.16)
project(Kirabako VERSION 0.1.1 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

option(KIRABAKO_WITH_SDL2   "Build the SDL2 HAL backend and the simulator" ON)
option(KIRABAKO_BUILD_TESTS "Build automated tests" ON)
option(KIRABAKO_WERROR      "Treat warnings as errors" OFF)
option(KIRABAKO_PORTABLE    "For a download: programs look only beside themselves, never in this source folder" OFF)
option(KIRABAKO_SANITIZE    "Build with AddressSanitizer + UBSan (debug/CI)" OFF)

# ---- platform target name (used by cartridges for native builds later) ----
if(APPLE)
  set(KIRABAKO_PLATFORM "macos")
elseif(UNIX)
  set(KIRABAKO_PLATFORM "linux")
elseif(WIN32)
  set(KIRABAKO_PLATFORM "windows")
  if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU" AND NOT MINGW)
    message(FATAL_ERROR "Kirabako for Windows is built with MinGW-w64 (see docs/WINDOWS.md); Visual Studio's compiler is not supported")
  endif()
else()
  set(KIRABAKO_PLATFORM "unknown")
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$" OR CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
  set(KIRABAKO_ARCH "arm64")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(armv7|armv7l|armhf|arm)")
  set(KIRABAKO_ARCH "armhf")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
  set(KIRABAKO_ARCH "x86_64")
else()
  set(KIRABAKO_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
endif()
message(STATUS "Kirabako target: ${KIRABAKO_PLATFORM}-${KIRABAKO_ARCH}")

set(KIRABAKO_WARNINGS -Wall -Wextra -Wshadow -Wpointer-arith -Wstrict-prototypes -Wmissing-prototypes -Wno-unused-parameter)
if(KIRABAKO_WERROR)
  list(APPEND KIRABAKO_WARNINGS -Werror)
endif()
if(WIN32)
  list(APPEND KIRABAKO_WARNINGS -Wno-unknown-pragmas -include${CMAKE_SOURCE_DIR}/platform/windows/include/kb_win.h)
endif()
# Identical pixels on every platform: never let the compiler fuse float multiply-adds
# (Apple clang would otherwise emit FMA on arm64 and rotated sprites could differ by a pixel).
add_compile_options(-ffp-contract=off)
if(WIN32)
  set(CMAKE_C_EXTENSIONS ON)   # MinGW hides strcasecmp, fileno, ... from strict C11
  add_compile_definitions(_WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX __USE_MINGW_ANSI_STDIO=1 SDL_MAIN_HANDLED)
  # one .exe that needs nothing beside it, with as much stack as macOS and Linux give
  add_link_options(-static -Wl,--stack,8388608)
  # our own C files see Windows through platform/windows (paths in UTF-8, POSIX names); third-party ones do not
  set(KB_WIN_FLAGS -include${CMAKE_SOURCE_DIR}/platform/windows/include/kb_win.h)
  include_directories(platform/windows/include)
  enable_language(RC)
  add_library(kb_win STATIC platform/windows/kb_win.c)
  target_link_libraries(kb_win PUBLIC psapi shell32 ole32 user32 winpthread)
  set(KB_WIN_RC ${CMAKE_SOURCE_DIR}/platform/windows/kirabako.rc)   # the icon, the version, the manifest
endif()
if(KIRABAKO_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

# ---- engine ----
add_library(kirabako_engine STATIC
  engine/core/kb_core.c
  engine/core/kb_png.c
  engine/core/kb_platform.c
  engine/audio/kb_audio.c
  engine/audio/kb_song.c
  engine/renderer3d/kb_3d.c
  engine/renderer3d/kb_obj.c
  engine/palette/kb_palette.c
  engine/graphics/kb_surface.c
  engine/graphics/kb_gfx2d.c
  engine/debug/kb_debug.c
  engine/input/kb_input.c
  engine/hal/hal_common.c
  engine/hal/hal_headless.c
  engine/hal/kb_handheld.c
  engine/core/kb_device.c
  engine/core/kb_json.c
  engine/core/kb_cart.c engine/core/kb_cart_check.c
  engine/core/kb_math.c
  engine/graphics/kb_image.c
  engine/graphics/kb_png_write.c
  engine/game/kb_game.c
  engine/audio/kb_vorbis.c
)
# vendored stb_vorbis (OGG decoding), built without the project's warning flags
add_library(kb_stb_vorbis OBJECT engine/audio/stb_vorbis_impl.c)
set_target_properties(kb_stb_vorbis PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(kb_stb_vorbis PRIVATE -w)
target_sources(kirabako_engine PRIVATE $<TARGET_OBJECTS:kb_stb_vorbis>)
target_include_directories(kirabako_engine PUBLIC engine/include PRIVATE engine/graphics engine/renderer3d)
target_compile_options(kirabako_engine PRIVATE ${KIRABAKO_WARNINGS})
target_compile_definitions(kirabako_engine PUBLIC
  KIRABAKO_PLATFORM="${KIRABAKO_PLATFORM}" KIRABAKO_ARCH="${KIRABAKO_ARCH}")
if(WIN32)
  target_link_libraries(kirabako_engine PUBLIC kb_win)
endif()
find_library(MATH_LIB m)
if(MATH_LIB)
  target_link_libraries(kirabako_engine PUBLIC ${MATH_LIB})
endif()

# ---- Linux handheld backend (framebuffer + evdev + ALSA via dlopen) ----
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Threads REQUIRED)
  target_sources(kirabako_engine PRIVATE engine/hal/hal_linuxdev.c)
  target_link_libraries(kirabako_engine PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()

# ---- SDL2 backend + simulator ----
if(KIRABAKO_WITH_SDL2)
  find_package(SDL2 CONFIG QUIET)
  if(NOT SDL2_FOUND)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
      pkg_check_modules(SDL2PC QUIET IMPORTED_TARGET sdl2)
    endif()
  endif()
  if(WIN32 AND TARGET SDL2::SDL2-static)   # inside the programs: nothing to install, nothing to lose
    set(KIRABAKO_SDL_TARGET SDL2::SDL2-static)
  elseif(TARGET SDL2::SDL2)
    set(KIRABAKO_SDL_TARGET SDL2::SDL2)
  elseif(TARGET SDL2::SDL2-static)
    set(KIRABAKO_SDL_TARGET SDL2::SDL2-static)
  elseif(TARGET PkgConfig::SDL2PC)
    set(KIRABAKO_SDL_TARGET PkgConfig::SDL2PC)
  endif()

  if(KIRABAKO_SDL_TARGET)
    message(STATUS "SDL2 found: building simulator")
    target_sources(kirabako_engine PRIVATE engine/hal/hal_sdl2.c)
    target_compile_definitions(kirabako_engine PUBLIC KIRABAKO_HAVE_SDL2=1)
    target_link_libraries(kirabako_engine PUBLIC ${KIRABAKO_SDL_TARGET})
    # SDL2's CMake config may expose <SDL2/SDL.h> only; add the inner dir so <SDL.h> works.
    get_target_property(_sdl_inc ${KIRABAKO_SDL_TARGET} INTERFACE_INCLUDE_DIRECTORIES)
    foreach(_d IN LISTS _sdl_inc)
      if(EXISTS "${_d}/SDL2/SDL.h")
        target_include_directories(kirabako_engine PRIVATE "${_d}/SDL2")
      endif()
    endforeach()
  else()
    message(WARNING "SDL2 not found — building headless engine + tests only. "
                    "macOS: brew install sdl2   Debian/Raspberry Pi OS: sudo apt install libsdl2-dev")
  endif()
endif()

# ---- Lua 5.4 (vendored) + the cartridge runtime ----
file(GLOB KB_LUA_SOURCES ${CMAKE_SOURCE_DIR}/third_party/lua-5.4.7/*.c)
add_library(kb_lua STATIC ${KB_LUA_SOURCES})
target_include_directories(kb_lua PUBLIC third_party/lua-5.4.7)
target_compile_options(kb_lua PRIVATE -w -include ${CMAKE_SOURCE_DIR}/runtime/kb_lua_config.h)
target_include_directories(kb_lua PRIVATE engine/include)
if(MATH_LIB)
  target_link_libraries(kb_lua PUBLIC ${MATH_LIB})
endif()
add_library(kirabako_runtime STATIC runtime/kb_runtime.c runtime/kb_lua.c runtime/kb_native.c runtime/kb_rt_assets.c runtime/kb_mark.c)
target_include_directories(kirabako_runtime PUBLIC runtime)
target_link_libraries(kirabako_runtime PUBLIC kirabako_engine kb_lua ${CMAKE_DL_LIBS})
target_compile_options(kirabako_runtime PRIVATE ${KIRABAKO_WARNINGS})

# ---- Kirabako OS (shell + built-in software) ----
add_library(kirabako_os STATIC
  os/os.c os/os_ui.c os/os_library.c os/os_settings.c os/os_carts.c os/os_themes.c os/os_bench.c
  os/apps/palette_lab.c os/apps/palette_studio.c os/apps/mini_apps.c
  os/apps/game_util.c os/apps/demos.c os/apps/game_blockfall.c os/apps/game_quest.c
  os/apps/game_delve.c os/apps/game_bunker.c)
target_include_directories(kirabako_os PUBLIC os os/apps)

# ---- kirabako: the OS for Linux handhelds (RG CubeXX etc.) ----
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(kirabako platform/handheld/handheld_main.c platform/handheld/input_test.c)
  target_link_libraries(kirabako PRIVATE kirabako_os)
  target_compile_options(kirabako PRIVATE ${KIRABAKO_WARNINGS})
endif()
target_link_libraries(kirabako_os PUBLIC kirabako_runtime kirabako_engine)
target_compile_options(kirabako_os PRIVATE ${KIRABAKO_WARNINGS})

# ---- cartridge tools ----
add_executable(kirabako-run tools/kirabako_run.c ${KB_WIN_RC})
target_link_libraries(kirabako-run PRIVATE kirabako_runtime)
target_compile_options(kirabako-run PRIVATE ${KIRABAKO_WARNINGS})
add_executable(kirabako-pack tools/kirabako_pack.c ${KB_WIN_RC})
target_link_libraries(kirabako-pack PRIVATE kirabako_engine)
target_compile_options(kirabako-pack PRIVATE ${KIRABAKO_WARNINGS})
add_executable(kirabako-new tools/kirabako_new.c ${KB_WIN_RC})
target_link_libraries(kirabako-new PRIVATE kirabako_engine)
target_compile_options(kirabako-new PRIVATE ${KIRABAKO_WARNINGS})
if(NOT KIRABAKO_PORTABLE)
  target_compile_definitions(kirabako-new PRIVATE KB_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
endif()
add_executable(kirabako-convert tools/kirabako_convert.c ${KB_WIN_RC})
target_link_libraries(kirabako-convert PRIVATE kirabako_engine)
target_compile_options(kirabako-convert PRIVATE ${KIRABAKO_WARNINGS})

add_executable(kirabako-sim emulator/sim_main.c emulator/sim_panel.c ${KB_WIN_RC})
target_link_libraries(kirabako-sim PRIVATE kirabako_os)
target_compile_options(kirabako-sim PRIVATE ${KIRABAKO_WARNINGS})
# Windows: the same simulator without a console window, to double-click
if(WIN32 AND KIRABAKO_SDL_TARGET)
  add_executable(KirabakoSimulatorWin WIN32 emulator/sim_main.c emulator/sim_panel.c ${KB_WIN_RC})
  set_target_properties(KirabakoSimulatorWin PROPERTIES OUTPUT_NAME "Kirabako Simulator")
  target_link_libraries(KirabakoSimulatorWin PRIVATE kirabako_os)
  target_compile_options(KirabakoSimulatorWin PRIVATE ${KIRABAKO_WARNINGS})
endif()
# macOS: also build a double-clickable "Kirabako Simulator.app" (same code as kirabako-sim).
if(APPLE AND KIRABAKO_SDL_TARGET)
  option(KIRABAKO_MACOS_APP "Also build 'Kirabako Simulator.app'" ON)
  if(KIRABAKO_MACOS_APP)
    add_executable(KirabakoSimulatorApp MACOSX_BUNDLE emulator/sim_main.c emulator/sim_panel.c)
    set_target_properties(KirabakoSimulatorApp PROPERTIES
      OUTPUT_NAME "Kirabako Simulator"
      MACOSX_BUNDLE_BUNDLE_NAME "Kirabako Simulator"
      MACOSX_BUNDLE_GUI_IDENTIFIER "dev.kirabako.simulator"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
      MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
    target_link_libraries(KirabakoSimulatorApp PRIVATE kirabako_os)
    target_compile_options(KirabakoSimulatorApp PRIVATE ${KIRABAKO_WARNINGS})
  endif()
endif()

# ---- Kirabako Studio (Milestone 10): the UI, editors and project files are a library with no window code,
# so tests drive the whole app headless; the window is st_main_sdl.c ----
# the Studio game runtime (studio/runtime/main.lua) is built into the Studio as bytes; editing it re-runs CMake
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/studio/runtime/main.lua)
file(READ ${CMAKE_SOURCE_DIR}/studio/runtime/main.lua KBS_RT_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," KBS_RT_HEX "${KBS_RT_HEX}")
# and its 3D part (studio/runtime/world3d.lua), written into games that have 3D maps
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/studio/runtime/world3d.lua)
file(READ ${CMAKE_SOURCE_DIR}/studio/runtime/world3d.lua KBS_W3_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," KBS_W3_HEX "${KBS_W3_HEX}")
file(WRITE ${CMAKE_BINARY_DIR}/generated/kbs_runtime.h
  "/* made by CMake from studio/runtime/main.lua and world3d.lua */\nstatic const unsigned char KBS_RUNTIME[] = { ${KBS_RT_HEX} 0x00 };\n"
  "static const unsigned char KBS_WORLD3D[] = { ${KBS_W3_HEX} 0x00 };\n")
# Kirabako's icon as it is in kirabako-run.exe: Make for sharing finds it there and puts the game's in its place
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/platform/windows/kirabako.ico)
file(READ ${CMAKE_SOURCE_DIR}/platform/windows/kirabako.ico KBS_ICO_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," KBS_ICO_HEX "${KBS_ICO_HEX}")
file(WRITE ${CMAKE_BINARY_DIR}/generated/kbs_winicon.h
  "/* made by CMake from platform/windows/kirabako.ico */\nstatic const unsigned char KBS_WINICON[] = { ${KBS_ICO_HEX} };\n")
# Learn Lua's lessons and cheat sheet are built into the Studio too
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/studio/learn/lessons.txt ${CMAKE_SOURCE_DIR}/studio/learn/cheatsheet.txt)
file(READ ${CMAKE_SOURCE_DIR}/studio/learn/lessons.txt KBS_LESSONS_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," KBS_LESSONS_HEX "${KBS_LESSONS_HEX}")
file(READ ${CMAKE_SOURCE_DIR}/studio/learn/cheatsheet.txt KBS_CHEATS_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," KBS_CHEATS_HEX "${KBS_CHEATS_HEX}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/studio/learn/tutorial.txt)
file(READ ${CMAKE_SOURCE_DIR}/studio/learn/tutorial.txt KBS_TUTORIAL_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," KBS_TUTORIAL_HEX "${KBS_TUTORIAL_HEX}")
file(WRITE ${CMAKE_BINARY_DIR}/generated/kbs_tutorial.h
  "/* made by CMake from studio/learn/tutorial.txt */\nstatic const unsigned char KBS_TUTORIAL[] = { ${KBS_TUTORIAL_HEX} 0x00 };\n")
file(WRITE ${CMAKE_BINARY_DIR}/generated/kbs_learn.h
  "/* made by CMake from studio/learn/lessons.txt and cheatsheet.txt */\nstatic const unsigned char KBS_LESSONS[] = { ${KBS_LESSONS_HEX} 0x00 };\nstatic const unsigned char KBS_CHEATS[] = { ${KBS_CHEATS_HEX} 0x00 };\n")
# the code editor's autocomplete: the console's API (docs/LUA_API.md) and the Studio's (studio/learn/api_game.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/docs/LUA_API.md ${CMAKE_SOURCE_DIR}/studio/learn/api_game.txt)
file(READ ${CMAKE_SOURCE_DIR}/docs/LUA_API.md KBS_LUAAPI_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," KBS_LUAAPI_HEX "${KBS_LUAAPI_HEX}")
file(READ ${CMAKE_SOURCE_DIR}/studio/learn/api_game.txt KBS_GAMEAPI_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," KBS_GAMEAPI_HEX "${KBS_GAMEAPI_HEX}")
file(WRITE ${CMAKE_BINARY_DIR}/generated/kbs_api.h
  "/* made by CMake from docs/LUA_API.md and studio/learn/api_game.txt */\nstatic const unsigned char KBS_LUA_API[] = { ${KBS_LUAAPI_HEX} 0x00 };\nstatic const unsigned char KBS_GAME_API[] = { ${KBS_GAMEAPI_HEX} 0x00 };\n")
# Ogg Vorbis encoding (Xiph's libogg and libvorbis, in third_party/xiph), for the games the Studio makes; not in games
set(KB_XIPH ${CMAKE_SOURCE_DIR}/third_party/xiph)
file(GLOB KB_XIPH_SRC ${KB_XIPH}/ogg/src/*.c ${KB_XIPH}/vorbis/lib/*.c)
add_library(kb_vorbisenc STATIC ${KB_XIPH_SRC})
target_include_directories(kb_vorbisenc PUBLIC ${KB_XIPH}/ogg/include ${KB_XIPH}/vorbis/include PRIVATE ${KB_XIPH}/vorbis/lib)
target_compile_options(kb_vorbisenc PRIVATE -w)
target_compile_definitions(kb_vorbisenc PRIVATE alloca=__builtin_alloca)
add_library(kirabako_studio_core STATIC
  studio/st_canvas.c studio/st_font.c studio/st_ui.c studio/st_project.c studio/st_app.c studio/st_maped.c studio/st_code.c studio/st_export.c studio/st_events.c studio/st_events_ui.c studio/st_audio.c studio/st_sound_ui.c
  studio/st_decode.c studio/st_publish.c studio/st_export_ui.c studio/st_play.c studio/st_play_ui.c studio/st_fonts.c studio/st_talk.c studio/st_talk_ui.c studio/st_learn.c studio/st_learn_ui.c
  studio/st_evref.c studio/st_tutorial.c studio/st_guides_ui.c studio/st_song.c studio/st_song_ui.c studio/st_midi.c studio/st_fx.c studio/st_fx_ui.c studio/st_hud.c studio/st_hud_ui.c studio/st_scene.c studio/st_scene_ui.c studio/st_api.c studio/st_standalone.c studio/st_world.c studio/st_world_ui.c studio/st_lang.c studio/st_perf.c studio/st_player_ui.c studio/st_back.c studio/st_ogg.c studio/st_find.c studio/st_json.c third_party/microui/microui.c)
target_include_directories(kirabako_studio_core PUBLIC studio third_party/microui third_party/stb_truetype)
target_include_directories(kirabako_studio_core PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_compile_options(kirabako_studio_core PRIVATE ${KB_WIN_FLAGS})
target_link_libraries(kirabako_studio_core PUBLIC kirabako_runtime kb_lua kirabako_engine PRIVATE kb_vorbisenc PUBLIC m)
set_source_files_properties(third_party/microui/microui.c PROPERTIES COMPILE_OPTIONS "-w")
# MP3, XM and MOD import: third-party decoders, compiled in this one file with their warnings off
# -fsigned-char: jar_mod keeps its samples in char, which ARM Linux has without a sign: a .mod came out silent there
set_source_files_properties(studio/st_decode.c PROPERTIES COMPILE_OPTIONS "-w;-fsigned-char"
  INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/third_party/dr_libs;${CMAKE_SOURCE_DIR}/third_party/jar")
set_source_files_properties(studio/st_canvas.c studio/st_ui.c studio/st_project.c studio/st_app.c studio/st_maped.c studio/st_code.c studio/st_export.c studio/st_events.c studio/st_events_ui.c studio/st_audio.c studio/st_sound_ui.c
  studio/st_publish.c studio/st_export_ui.c studio/st_play.c studio/st_play_ui.c
  studio/st_fonts.c studio/st_talk.c studio/st_talk_ui.c studio/st_learn.c studio/st_learn_ui.c studio/st_fx.c studio/st_fx_ui.c studio/st_hud.c studio/st_hud_ui.c studio/st_scene.c studio/st_scene_ui.c studio/st_api.c studio/st_standalone.c studio/st_world.c studio/st_world_ui.c studio/st_lang.c studio/st_perf.c studio/st_player_ui.c studio/st_back.c studio/st_ogg.c studio/st_find.c PROPERTIES COMPILE_OPTIONS "${KIRABAKO_WARNINGS}")
# the example project's generator: studio/assets/examples/Lantern Meadow.kbproj is its output (test: example_project)
add_executable(kirabako-studio-example studio/examples/make_lantern_meadow.c)
target_link_libraries(kirabako-studio-example PRIVATE kirabako_studio_core)
target_compile_options(kirabako-studio-example PRIVATE ${KIRABAKO_WARNINGS})
# the templates' generator: studio/assets/templates/<name>.kbproj (test: template_projects)
add_executable(kirabako-studio-templates studio/examples/make_templates.c studio/examples/templates.c)
target_link_libraries(kirabako-studio-templates PRIVATE kirabako_studio_core)
target_compile_options(kirabako-studio-templates PRIVATE ${KIRABAKO_WARNINGS})
# the tutorial and the event reference as Markdown: docs/STUDIO_TUTORIAL.md and docs/STUDIO_EVENTS.md (test: studio_guides)
add_executable(kirabako-studio-guides studio/learn/make_guides.c)
target_link_libraries(kirabako-studio-guides PRIVATE kirabako_studio_core)
target_compile_options(kirabako-studio-guides PRIVATE ${KIRABAKO_WARNINGS})
# Studio projects without the Studio's window: check, export, tidy
add_executable(kirabako-project tools/kirabako_project.c)
target_link_libraries(kirabako-project PRIVATE kirabako_studio_core)
target_compile_options(kirabako-project PRIVATE ${KIRABAKO_WARNINGS})
# Learn Lua as a Markdown guide: docs/LEARN_LUA.md is its output (test: learn_guide)
add_executable(kirabako-studio-learn studio/learn/make_guide.c)
target_link_libraries(kirabako-studio-learn PRIVATE kirabako_studio_core)
target_compile_options(kirabako-studio-learn PRIVATE ${KIRABAKO_WARNINGS})
# the quick example games' generator: studio/assets/examples/<name>.kbproj (test: example_demos)
add_executable(kirabako-studio-demos studio/examples/make_demos.c studio/examples/demo_blocks.c
  studio/examples/demo_starfield.c studio/examples/demo_study.c studio/examples/demo_glade.c studio/examples/demo_crystal.c studio/examples/demo_racer.c studio/examples/demo_parade.c)
target_link_libraries(kirabako-studio-demos PRIVATE kirabako_studio_core)
target_compile_options(kirabako-studio-demos PRIVATE ${KIRABAKO_WARNINGS})
if(KIRABAKO_SDL_TARGET)
  if(APPLE)
    set(KB_STUDIO_FONTS studio/assets/fonts/FiraSans-Regular.ttf studio/assets/fonts/FiraSans-Medium.ttf studio/assets/fonts/OFL.txt
      studio/assets/fonts/DejaVuSansMono.ttf studio/assets/fonts/DejaVu-LICENSE.txt)
    # the example projects and templates go inside the app too, under Resources/examples and Resources/templates
    file(GLOB_RECURSE KB_STUDIO_EXAMPLES RELATIVE ${CMAKE_SOURCE_DIR}/studio/assets ${CMAKE_SOURCE_DIR}/studio/assets/examples/*
         ${CMAKE_SOURCE_DIR}/studio/assets/templates/*)
    set(KB_STUDIO_EXAMPLE_FILES "")
    foreach(f ${KB_STUDIO_EXAMPLES})
      get_filename_component(d ${f} DIRECTORY)
      # HEADER_FILE_ONLY: only copied. CMake takes a 3D model (kart.obj) for compiled code and gives it to the linker otherwise
      set_source_files_properties(studio/assets/${f} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/${d} HEADER_FILE_ONLY ON)
      list(APPEND KB_STUDIO_EXAMPLE_FILES studio/assets/${f})
    endforeach()
    # Kirabako for the RG CubeXX, for Make for sharing's card folders (Resources/rg-cubexx/overlay)
    set(KB_STUDIO_OVERLAY "")
    if(EXISTS ${CMAKE_SOURCE_DIR}/platform/rg-cubexx/dist/overlay)
      set(KB_STUDIO_OVERLAY platform/rg-cubexx/dist/overlay)
      set_source_files_properties(${KB_STUDIO_OVERLAY} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/rg-cubexx)
    endif()
    add_executable(kirabako-studio MACOSX_BUNDLE studio/st_main_sdl.c ${KB_STUDIO_FONTS} ${KB_STUDIO_EXAMPLE_FILES} ${KB_STUDIO_OVERLAY})
    set_source_files_properties(${KB_STUDIO_FONTS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/fonts)
    set_target_properties(kirabako-studio PROPERTIES
      OUTPUT_NAME "Kirabako Studio"
      MACOSX_BUNDLE_BUNDLE_NAME "Kirabako Studio"
      MACOSX_BUNDLE_GUI_IDENTIFIER "dev.kirabako.studio"
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/studio/Info.plist.in"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
      MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
  else()
    add_executable(kirabako-studio studio/st_main_sdl.c ${KB_WIN_RC})
    if(WIN32)
      set_target_properties(kirabako-studio PROPERTIES OUTPUT_NAME "Kirabako Studio" WIN32_EXECUTABLE ON)
    endif()
  endif()
  target_link_libraries(kirabako-studio PRIVATE kirabako_studio_core ${KIRABAKO_SDL_TARGET})
  if(NOT KIRABAKO_PORTABLE)
    target_compile_definitions(kirabako-studio PRIVATE KB_SOURCE_DIR="${CMAKE_SOURCE_DIR}" KB_BINARY_DIR="${CMAKE_BINARY_DIR}")
  endif()
  add_dependencies(kirabako-studio kirabako-run)   # Play runs it
  target_compile_options(kirabako-studio PRIVATE ${KIRABAKO_WARNINGS})
endif()

# ---- tests ----
if(KIRABAKO_BUILD_TESTS)
  enable_testing()
  foreach(t test_palette test_gfx2d test_enforcement test_input test_core test_audio test_song test_sim test_os test_display test_3d test_games test_handheld test_cart test_math)
    add_executable(${t} tests/${t}.c)
    target_link_libraries(${t} PRIVATE kirabako_os)
    target_include_directories(${t} PRIVATE tests)
    target_compile_options(${t} PRIVATE ${KIRABAKO_WARNINGS})
    add_test(NAME ${t} COMMAND ${t})
  endforeach()
  target_sources(test_sim PRIVATE emulator/sim_panel.c)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(test_pacing tests/test_pacing.c)
    target_link_libraries(test_pacing PRIVATE kirabako_os)
    target_compile_options(test_pacing PRIVATE ${KIRABAKO_WARNINGS})
    add_test(NAME test_pacing COMMAND test_pacing)
    set_tests_properties(test_pacing PROPERTIES RUN_SERIAL TRUE)   # it measures time
  endif()
  # cartridge runtime tests: data files + a native test cartridge built as a shared library
  add_library(kb_test_native_cart MODULE tests/native_cart.c)
  target_include_directories(kb_test_native_cart PRIVATE engine/include)
  set_target_properties(kb_test_native_cart PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
  add_executable(test_runtime tests/test_runtime.c)
  target_link_libraries(test_runtime PRIVATE kirabako_os)
  target_include_directories(test_runtime PRIVATE tests)
  target_compile_options(test_runtime PRIVATE ${KIRABAKO_WARNINGS})
  target_compile_definitions(test_runtime PRIVATE KB_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
                             KB_TEST_NATIVE_CART="$<TARGET_FILE:kb_test_native_cart>")
  add_dependencies(test_runtime kb_test_native_cart)
  add_test(NAME test_runtime COMMAND test_runtime)
  # everything in the Lua API called with nonsense (longer: test_fuzz_lua 2000)
  add_executable(test_fuzz_lua tests/test_fuzz_lua.c)
  target_link_libraries(test_fuzz_lua PRIVATE kirabako_os)
  target_include_directories(test_fuzz_lua PRIVATE tests)
  target_compile_options(test_fuzz_lua PRIVATE ${KIRABAKO_WARNINGS})
  target_compile_definitions(test_fuzz_lua PRIVATE KB_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
  add_test(NAME test_fuzz_lua COMMAND test_fuzz_lua)
  add_executable(test_golden tests/test_golden.c)
  target_link_libraries(test_golden PRIVATE kirabako_os)
  target_include_directories(test_golden PRIVATE tests os)
  target_compile_options(test_golden PRIVATE ${KIRABAKO_WARNINGS})
  target_compile_definitions(test_golden PRIVATE KB_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_test(NAME test_golden COMMAND test_golden)
  # the documentation against the console: signatures, samples, links
  add_executable(test_docs tests/test_docs.c)
  target_link_libraries(test_docs PRIVATE kirabako_os)
  target_include_directories(test_docs PRIVATE tests)
  target_compile_options(test_docs PRIVATE ${KIRABAKO_WARNINGS})
  target_compile_definitions(test_docs PRIVATE KB_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_test(NAME test_docs COMMAND test_docs)
  add_executable(test_sdk tests/test_sdk.c)
  target_link_libraries(test_sdk PRIVATE kirabako_engine)
  target_include_directories(test_sdk PRIVATE tests)
  target_compile_options(test_sdk PRIVATE ${KIRABAKO_WARNINGS})
  add_test(NAME test_sdk COMMAND test_sdk)
  add_executable(test_os_carts tests/test_os_carts.c)
  target_link_libraries(test_os_carts PRIVATE kirabako_os)
  target_include_directories(test_os_carts PRIVATE tests)
  target_compile_options(test_os_carts PRIVATE ${KIRABAKO_WARNINGS})
  target_compile_definitions(test_os_carts PRIVATE KB_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_test(NAME test_os_carts COMMAND test_os_carts)
  target_include_directories(test_sim PRIVATE emulator)
  add_executable(kirabako-shots tests/shots.c)
  target_link_libraries(kirabako-shots PRIVATE kirabako_os)
  target_include_directories(kirabako-shots PRIVATE tests)
  target_compile_options(kirabako-shots PRIVATE ${KB_WIN_FLAGS})
  add_executable(kirabako-bench tests/bench_frame.c)
  target_link_libraries(kirabako-bench PRIVATE kirabako_os)
  target_compile_options(kirabako-bench PRIVATE ${KB_WIN_FLAGS})
  target_compile_definitions(kirabako-bench PRIVATE KB_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # the RG CubeXX launcher script, with stand-ins for kirabako / EmulationStation (needs pidof, killall, timeout)
    add_test(NAME cubexx_launcher COMMAND sh ${CMAKE_SOURCE_DIR}/tests/test_cubexx_launcher.sh ${CMAKE_C_COMPILER})
    # Studio projects from the command line, and looking at a game without a window
    add_test(NAME project_tool COMMAND sh ${CMAKE_SOURCE_DIR}/tests/test_project_tool.sh ${CMAKE_BINARY_DIR})
    # the Kirabako-only card's power button, battery and card slot program
    add_test(NAME cubexx_image COMMAND sh ${CMAKE_SOURCE_DIR}/tests/test_cubexx_image.sh ${CMAKE_C_COMPILER})
    add_test(NAME pi_installer COMMAND sh ${CMAKE_SOURCE_DIR}/tests/test_pi_install.sh)
  endif()
  add_test(NAME sim_headless_smoke COMMAND kirabako-sim --headless --frames 240 --validate-every-frame
           --screenshot ${CMAKE_BINARY_DIR}/sim_smoke.png)
  add_test(NAME sim_play_card COMMAND kirabako-sim --headless --frames 240 --validate-every-frame --no-audio --play
           --card ${CMAKE_SOURCE_DIR}/games/cartridges/lantern-hop)
  set_tests_properties(sim_play_card PROPERTIES PASS_REGULAR_EXPRESSION "started cartridge [a-z.-]*lantern-hop")
  # the example cartridge: checks cleanly, packs, and plays 900 frames of scripted input in five colours
  add_test(NAME cart_lantern_hop_check COMMAND kirabako-pack check ${CMAKE_SOURCE_DIR}/games/cartridges/lantern-hop)
  add_test(NAME cart_lantern_hop_pack COMMAND kirabako-pack pack ${CMAKE_SOURCE_DIR}/games/cartridges/lantern-hop ${CMAKE_BINARY_DIR}/lantern-hop.kbx)
  add_test(NAME cart_lantern_hop_play COMMAND kirabako-run --headless --seed 7 --frames 900 --validate-every-frame
           --press "START@20-22,RIGHT@60-880,A@90-100,A@150-160,A@230-240,A@300-310,A@380-392,A@460-470,A@540-552,A@620-630,A@700-712,A@780-790"
           ${CMAKE_SOURCE_DIR}/games/cartridges/lantern-hop)
  set_tests_properties(cart_lantern_hop_play PROPERTIES FAIL_REGULAR_EXPRESSION "stopped")
  add_test(NAME cart_ring_run_check COMMAND kirabako-pack check ${CMAKE_SOURCE_DIR}/games/cartridges/ring-run)
  add_test(NAME cart_ring_run_play COMMAND kirabako-run --headless --seed 3 --frames 900 --validate-every-frame
           --press "START@30-32,LEFT@80-140,UP@100-200,RIGHT@220-300,A@320-400,DOWN@420-470,RIGHT@500-560,UP@600-700"
           ${CMAKE_SOURCE_DIR}/games/cartridges/ring-run)
  set_tests_properties(cart_ring_run_play PROPERTIES FAIL_REGULAR_EXPRESSION "stopped")
  add_test(NAME cart_dewdrop_maze_check COMMAND kirabako-pack check ${CMAKE_SOURCE_DIR}/games/cartridges/dewdrop-maze)
  # 3,000 frames: the title, the autopilot demo game, then a real game with scripted input
  add_test(NAME cart_dewdrop_maze_play COMMAND kirabako-run --headless --seed 5 --frames 3000 --validate-every-frame
           --press "A@1500-1502,LEFT@1700-1760,UP@1760-1800,RIGHT@1800-1900,DOWN@1900-1960,LEFT@1960-2100,UP@2100-2200,START@2400-2402,START@2500-2502"
           ${CMAKE_SOURCE_DIR}/games/cartridges/dewdrop-maze)
  set_tests_properties(cart_dewdrop_maze_play PROPERTIES FAIL_REGULAR_EXPRESSION "stopped")
  add_test(NAME cart_comet_circuit_check COMMAND kirabako-pack check ${CMAKE_SOURCE_DIR}/games/cartridges/comet-circuit)
  # the attract race, a Grand Prix start (countdown, driving, a drift, the pause menu and a restart), then a time trial
  add_test(NAME cart_comet_circuit_play COMMAND kirabako-run --headless --seed 9 --frames 2400 --validate-every-frame
           --press "SELECT@100-101,SELECT@140-141,A@400-401,A@630-1300,RIGHT@700-720,LEFT@760-790,R@800-840,RIGHT@800-840,START@900-901,DOWN@910-911,A@920-921,A@1150-1600,START@1650-1651,DOWN@1660-1661,DOWN@1670-1671,A@1680-1681,DOWN@1750-1751,A@1760-1761,A@2000-2400"
           ${CMAKE_SOURCE_DIR}/games/cartridges/comet-circuit)
  set_tests_properties(cart_comet_circuit_play PROPERTIES FAIL_REGULAR_EXPRESSION "stopped")
  add_test(NAME sdk_template_play COMMAND kirabako-run --headless --frames 200 --validate-every-frame
           --press "RIGHT@10-150,DOWN@40-120" ${CMAKE_SOURCE_DIR}/sdk/template)
  set_tests_properties(sdk_template_play PROPERTIES FAIL_REGULAR_EXPRESSION "stopped")
  add_executable(kirabako-doc-shots EXCLUDE_FROM_ALL tests/doc_shots.c)   # the pictures in docs/images
  target_link_libraries(kirabako-doc-shots PRIVATE kirabako_studio_core kirabako_os)
  target_include_directories(kirabako-doc-shots PRIVATE tests)
  add_executable(test_studio tests/test_studio.c)
  target_link_libraries(test_studio PRIVATE kirabako_studio_core)
  target_compile_definitions(test_studio PRIVATE KB_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
  target_compile_definitions(test_studio PRIVATE KB_SOURCE_DIR="${CMAKE_SOURCE_DIR}" KB_RUN="$<TARGET_FILE:kirabako-run>")
  add_dependencies(test_studio kirabako-run)
  target_compile_options(test_studio PRIVATE ${KIRABAKO_WARNINGS})
  add_test(NAME test_studio COMMAND test_studio)
  # the shipped example project is exactly what its generator writes
  add_test(NAME example_project COMMAND sh -c "rm -rf \"$1\" && $KB_EMU \"$2\" \"$1\" >/dev/null && sh \"$4\" \"$1\" \"$3\""
           example_project "${CMAKE_BINARY_DIR}/example_check/Lantern Meadow.kbproj" $<TARGET_FILE:kirabako-studio-example>
           "${CMAKE_SOURCE_DIR}/studio/assets/examples/Lantern Meadow.kbproj" "${CMAKE_SOURCE_DIR}/tests/same_files.sh")
  add_test(NAME studio_guides COMMAND sh -c "mkdir -p \"$1\" && $KB_EMU \"$2\" \"$1\" && diff \"$1/STUDIO_TUTORIAL.md\" \"$3/STUDIO_TUTORIAL.md\" && diff \"$1/STUDIO_EVENTS.md\" \"$3/STUDIO_EVENTS.md\""
           studio_guides "${CMAKE_BINARY_DIR}/studio_guides" $<TARGET_FILE:kirabako-studio-guides> "${CMAKE_SOURCE_DIR}/docs")
  add_test(NAME learn_guide COMMAND sh -c "$KB_EMU \"$1\" \"$2\" && diff \"$2\" \"$3\""
           learn_guide $<TARGET_FILE:kirabako-studio-learn> "${CMAKE_BINARY_DIR}/LEARN_LUA.md" "${CMAKE_SOURCE_DIR}/docs/LEARN_LUA.md")
  # and so are the quick example games
  add_test(NAME example_demos COMMAND sh -c "rm -rf \"$1\" && mkdir -p \"$1\" && $KB_EMU \"$2\" \"$1\" >/dev/null && sh \"$4\" --projects \"$1\" \"$3\""
           example_demos "${CMAKE_BINARY_DIR}/example_demos" $<TARGET_FILE:kirabako-studio-demos>
           "${CMAKE_SOURCE_DIR}/studio/assets/examples" "${CMAKE_SOURCE_DIR}/tests/same_files.sh")
  add_test(NAME template_projects COMMAND sh -c "rm -rf \"$1\" && mkdir -p \"$1\" && $KB_EMU \"$2\" \"$1\" >/dev/null && sh \"$4\" --projects \"$1\" \"$3\""
           template_projects "${CMAKE_BINARY_DIR}/template_projects" $<TARGET_FILE:kirabako-studio-templates>
           "${CMAKE_SOURCE_DIR}/studio/assets/templates" "${CMAKE_SOURCE_DIR}/tests/same_files.sh")
  add_test(NAME sdk_tools COMMAND sh ${CMAKE_SOURCE_DIR}/tests/test_sdk_tools.sh ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR})
  # KB_EMU: what runs our programs when they are built for another system (Wine)
  set_tests_properties(example_project studio_guides learn_guide example_demos template_projects sdk_tools PROPERTIES
                       ENVIRONMENT "KB_EMU=${CMAKE_CROSSCOMPILING_EMULATOR};KB_EXE=${CMAKE_EXECUTABLE_SUFFIX}")
  add_test(NAME sdk_template_3d_play COMMAND kirabako-run --headless --frames 300 --validate-every-frame
           --press "A@10-250,LEFT@40-90,RIGHT@150-170" ${CMAKE_SOURCE_DIR}/sdk/template-3d)
  set_tests_properties(sdk_template_3d_play PROPERTIES FAIL_REGULAR_EXPRESSION "stopped")
  add_test(NAME sim_headless_lab COMMAND kirabako-sim --headless --lab --frames 180 --validate-every-frame)
endif()

# ---- export built-in themes as .hex palette files ----
add_custom_target(export-palettes
  COMMAND kirabako-sim --export-palettes ${CMAKE_SOURCE_DIR}/palettes
  DEPENDS kirabako-sim
  COMMENT "Writing palettes/*.hex")
