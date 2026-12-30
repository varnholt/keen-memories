cmake_minimum_required(VERSION 3.24)
# Build the Microsoft runtime in, so the program runs on any PC.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
project(keen_memories C CXX)
set(CMAKE_C_STANDARD 11)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
   set(CMAKE_BUILD_TYPE Release)
endif()

add_library(keen4 STATIC
   runtime/program.c runtime/machine.c runtime/video.c runtime/dos.c runtime/wide.c runtime/blend.c runtime/worker.c runtime/processor.c)
target_include_directories(keen4 PUBLIC runtime)
if(NOT EMSCRIPTEN)
   find_package(Threads REQUIRED)
   target_link_libraries(keen4 PUBLIC Threads::Threads)
endif()
if(UNIX AND NOT EMSCRIPTEN)
   target_link_libraries(keen4 PUBLIC m)
endif()

add_executable(headless runtime/headless.c)
target_link_libraries(headless keen4)
if(EMSCRIPTEN)
   # The code is optimized when it is compiled. Doing it again while linking takes many minutes for the huge functions.
   set(LIGHT_LINK -O1)
   target_link_options(headless PRIVATE ${LIGHT_LINK} -sNODERAWFS -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=1MB)
endif()

# The playable program needs SDL 3, Dear ImGui and the Nuked OPL3 sound chip, see README.md.
set(DEPENDENCIES ${CMAKE_SOURCE_DIR}/build/deps)
option(BUILD_PLAYER "Build the playable program" ON)
if(BUILD_PLAYER)
   set(CMAKE_CXX_STANDARD 20)
   set(SDL_SHARED OFF)
   set(SDL_STATIC ON)
   set(SDL_TEST_LIBRARY OFF)
   add_subdirectory(${DEPENDENCIES}/sdl ${CMAKE_BINARY_DIR}/sdl EXCLUDE_FROM_ALL)
   set(IMGUI ${DEPENDENCIES}/imgui)
   add_library(interface STATIC
      ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
      ${IMGUI}/backends/imgui_impl_sdl3.cpp ${IMGUI}/backends/imgui_impl_sdlrenderer3.cpp ${DEPENDENCIES}/opl3/opl3.c)
   target_include_directories(interface PUBLIC ${IMGUI} ${IMGUI}/backends ${DEPENDENCIES}/opl3 ${DEPENDENCIES}/tsf)
   target_link_libraries(interface PUBLIC SDL3::SDL3-static)

   set(PLAYER runtime/player.cpp runtime/setup.cpp runtime/game_files.cpp runtime/inflate.c runtime/cheats.cpp runtime/colours.cpp runtime/touch.cpp runtime/band.cpp)
   set(INSTRUMENTS ${DEPENDENCIES}/gugs/GeneralUser-GS.sf2)
   set(FONT ${IMGUI}/misc/fonts/Roboto-Medium.ttf)
endif()

if(BUILD_PLAYER AND EMSCRIPTEN)
   # One web page that holds everything except the original game and opens with a double click.
   add_executable(player ${PLAYER})
   target_link_libraries(player keen4 interface)
   set(PAGE ${CMAKE_SOURCE_DIR}/runtime/page.html)
   target_link_options(player PRIVATE ${LIGHT_LINK} "SHELL:--shell-file \"${PAGE}\"" -sSINGLE_FILE -sSINGLE_FILE_BINARY_ENCODE=0 -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=1MB
      -sEXPORTED_RUNTIME_METHODS=callMain,FS,IDBFS,addRunDependency,removeRunDependency -lidbfs.js "SHELL:--embed-file \"${INSTRUMENTS}@/game/instruments.sf2\"" "SHELL:--embed-file \"${FONT}@/game/font.ttf\"")
   set_target_properties(player PROPERTIES OUTPUT_NAME Keen4 SUFFIX .html LINK_DEPENDS ${PAGE})
elseif(BUILD_PLAYER)
   # The finished folder. The program puts the original game and the saved games there when it runs.
   set(PACKAGE ${CMAKE_SOURCE_DIR}/Keen4)
   set(GAME_FOLDER ${PACKAGE}/game)
   add_executable(player WIN32 MACOSX_BUNDLE ${PLAYER})
   target_link_libraries(player keen4 interface)
   set_target_properties(player PROPERTIES OUTPUT_NAME Keen4 RUNTIME_OUTPUT_DIRECTORY ${PACKAGE})
   if(APPLE)
      set(GAME_FOLDER $<TARGET_BUNDLE_CONTENT_DIR:player>/Resources/game)
      set_target_properties(player PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME "Keen Memories" MACOSX_BUNDLE_GUI_IDENTIFIER io.github.varnholt.keen-memories)
   elseif(UNIX)
      target_link_options(player PRIVATE -static-libgcc -static-libstdc++ -s)
   endif()
   add_custom_command(TARGET player POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory ${GAME_FOLDER}
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${INSTRUMENTS} ${GAME_FOLDER}/instruments.sf2
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FONT} ${GAME_FOLDER}/font.ttf
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DEPENDENCIES}/gugs/documentation/LICENSE.txt ${GAME_FOLDER}/instruments-license.txt)
   if(APPLE)
      # Macs refuse to start an app that was changed after it was signed.
      add_custom_command(TARGET player POST_BUILD COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:player>)
   endif()
endif()
