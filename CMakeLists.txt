cmake_minimum_required(VERSION 3.20)
project(DoubleDragonCollection C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(SDL2_DIR_ROOT ${CMAKE_SOURCE_DIR}/third_party/SDL2)
set(GEN_DIR ${CMAKE_SOURCE_DIR}/gen CACHE PATH "Directory with recompiled sources")
file(GLOB GEN_SRC CONFIGURE_DEPENDS ${GEN_DIR}/dd*_gen_*.c ${GEN_DIR}/dd*_table.c)
list(APPEND GEN_SRC ${GEN_DIR}/interp.c)

# clang-cl (preferred) or plain MSVC cl
set(DD_CLANG OFF)
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
  set(DD_CLANG ON)
endif()
if(MSVC)
  add_compile_options(/utf-8 -D_CRT_SECURE_NO_WARNINGS)
  if(DD_CLANG)
    add_compile_options(-Wno-unused-parameter -Wno-sign-compare)
  endif()
endif()

# generated code (all three games): large and warning-heavy by nature
add_library(dd_gen STATIC ${GEN_SRC})
target_include_directories(dd_gen PRIVATE src)
if(DD_CLANG)
  target_compile_options(dd_gen PRIVATE -Wno-everything)
else()
  target_compile_options(dd_gen PRIVATE /W0 /bigobj)
endif()

set(CORE_SRC src/rt.c src/ppu.c src/apu.c src/cart.c src/widescreen.c src/games.c src/game_hooks.c src/dd1_wide.c src/dd23_wide.c)

add_executable(DoubleDragonCollection WIN32
  src/main.c src/config.c src/menu.c src/launcher.c src/viewer.c src/image.c src/video.c src/input_map.c ${CORE_SRC} src/app.rc)
target_include_directories(DoubleDragonCollection PRIVATE src ${SDL2_DIR_ROOT}/include)
target_link_libraries(DoubleDragonCollection PRIVATE dd_gen
  ${SDL2_DIR_ROOT}/lib/x64/SDL2.lib ${SDL2_DIR_ROOT}/lib/x64/SDL2main.lib opengl32 shell32 comdlg32 ole32 windowscodecs)
add_custom_command(TARGET DoubleDragonCollection POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SDL2_DIR_ROOT}/lib/x64/SDL2.dll $<TARGET_FILE_DIR:DoubleDragonCollection>)

# headless core check (no SDL): build\...\dd_coretest.exe GAME ROM FRAMES [press] [ext] [i]
add_executable(dd_coretest src/coretest.c ${CORE_SRC})
target_include_directories(dd_coretest PRIVATE src)
target_link_libraries(dd_coretest PRIVATE dd_gen)
