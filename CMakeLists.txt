cmake_minimum_required(VERSION 3.24)
project(game LANGUAGES C)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(GAME_OFFLINE "Require a locally installed raylib" OFF)
find_package(raylib 6.0 CONFIG QUIET)
if(NOT TARGET raylib)
    if(GAME_OFFLINE)
        message(FATAL_ERROR "Install raylib >= 6.0 or set raylib_DIR to its CMake package directory")
    endif()
    include(FetchContent)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(raylib
        GIT_REPOSITORY https://github.com/raysan5/raylib.git
        GIT_TAG dbc56a87da87d973a9c5baa4e7438a9d20121d28 # 6.0
    )
    FetchContent_MakeAvailable(raylib)
endif()

set(CMAKE_C_EXTENSIONS OFF)
add_library(tomlc17 STATIC third_party/tomlc17/tomlc17.c)
target_include_directories(tomlc17 PUBLIC third_party/tomlc17)

# Vendored raygui 5.0 for offline builds.
add_library(raygui INTERFACE)
target_include_directories(raygui SYSTEM INTERFACE third_party/raygui)
target_link_libraries(raygui INTERFACE raylib)

add_executable(game
    src/main.c
    src/config.c
    src/camera.c
    src/player.c
    src/ecs.c
    src/spells.c
    src/world.c
    src/level.c
    src/animation.c
    src/enemy.c
    src/navigation.c
    src/bones.c
    src/bake.c
    src/cavern.c
    src/cache.c
    src/editor.c
    src/resources.c
    src/vegetation.c
    src/mist.c
    src/renderer.c
    src/textures.c
    src/ui.c
)
target_compile_definitions(game PRIVATE PROJECT_DIR="${PROJECT_SOURCE_DIR}" CACHE_DIR="${CMAKE_BINARY_DIR}/cache")
target_link_libraries(game PRIVATE raygui tomlc17)
if(UNIX)
    target_link_libraries(game PRIVATE m)
endif()

set_target_properties(game PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_custom_target(runtime_files
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/config" "$<TARGET_FILE_DIR:game>/config"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:game>/assets"
    VERBATIM)
add_dependencies(game runtime_files)

# Regeneration is opt-in. Normal builds use the checked-in GLBs.
find_program(BLENDER_EXECUTABLE blender)
if(BLENDER_EXECUTABLE)
    add_custom_target(regenerate_cavern
        COMMAND "${CMAKE_COMMAND}" -E env ALSOFT_DRIVERS=null
                "${BLENDER_EXECUTABLE}" -b -noaudio --factory-startup
                --python-exit-code 1 -P tools/assets.py -- --cavern-only
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        VERBATIM)
    add_custom_target(regenerate_assets
        COMMAND "${CMAKE_COMMAND}" -E env ALSOFT_DRIVERS=null
                "${BLENDER_EXECUTABLE}" -b -noaudio --factory-startup
                --python-exit-code 1 -P tools/assets.py
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        VERBATIM)
endif()
