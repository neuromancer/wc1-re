cmake_minimum_required(VERSION 3.21)

project(wc1_slint_gui VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(WC1_GAME_OBJECTS "" CACHE STRING
    "Semicolon-separated game object files for the integrated launcher")
set(WC1_GAME_LIBRARIES "" CACHE STRING
    "Semicolon-separated libraries the game objects need (the network's rooms)")
option(WC1_GAME_SANITIZERS
    "Link the integrated executable with the development sanitizers" OFF)
find_package(PkgConfig REQUIRED)
if(APPLE AND SDL2_DIR)
    find_package(SDL2 CONFIG REQUIRED)
else()
    pkg_check_modules(WC1_SDL2 REQUIRED IMPORTED_TARGET sdl2)
    add_library(SDL2::SDL2 ALIAS PkgConfig::WC1_SDL2)
endif()

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../sdl2-re" sdl2-re EXCLUDE_FROM_ALL)

add_library(wc1-slint-gui STATIC
    launcher.cpp
    launcher_config.cpp
    launcher_config.h
    launcher_hotas.cpp
    launcher_hotas.h
    launcher_joystick.cpp
    launcher_joystick.h
    launcher_paths.cpp
    launcher_paths.h
    wc1_logo.h
)
target_include_directories(wc1-slint-gui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(wc1-slint-gui PROPERTIES
    SLINT_BUNDLE_TRANSLATIONS "${CMAKE_CURRENT_SOURCE_DIR}/../../../translations"
    SLINT_TRANSLATION_DOMAIN launcher
)
# The Multiplayer tab, from wc1-re-mp, comes with the game's co-op (the
# Makefile's MODERN_NET=1). Slint cannot leave a tab out, so without it the
# launcher compiles a copy of launcher.slint without the lines that end in
# "// multiplayer", whose imports name the files here.
option(WC1_MULTIPLAYER "The Multiplayer tab, from wc1-re-mp" OFF)
if(WC1_MULTIPLAYER)
    set(WC1_MP ${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/wc1-re-mp)
    target_sources(wc1-slint-gui PRIVATE
        ${WC1_MP}/launcher/multiplayer.cpp
        ${WC1_MP}/launcher/multiplayer.h
    )
    target_include_directories(wc1-slint-gui PRIVATE ${WC1_MP})
    target_compile_definitions(wc1-slint-gui PRIVATE WC1_MULTIPLAYER=1)
    sdl2_re_target_launcher(wc1-slint-gui launcher.slint)
else()
    file(READ launcher.slint WC1_LAUNCHER_SLINT)
    string(REGEX REPLACE "[^\n]*// multiplayer\r?\n" ""
        WC1_LAUNCHER_SLINT "${WC1_LAUNCHER_SLINT}")
    string(REGEX REPLACE "from \"([a-z_]+\\.slint)\"" "from \"${CMAKE_CURRENT_SOURCE_DIR}/\\1\""
        WC1_LAUNCHER_SLINT "${WC1_LAUNCHER_SLINT}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS launcher.slint)
    file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/alone/launcher.slint
        CONTENT "${WC1_LAUNCHER_SLINT}")
    sdl2_re_target_launcher(wc1-slint-gui ${CMAKE_CURRENT_BINARY_DIR}/alone/launcher.slint)
endif()

if(MSVC)
    target_compile_options(wc1-slint-gui PRIVATE /W4)
else()
    target_compile_options(wc1-slint-gui PRIVATE -Wall -Wextra)
endif()

if(NOT WC1_GUI_OUTPUT_DIRECTORY)
    set(WC1_GUI_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
get_filename_component(
    WC1_GUI_OUTPUT_DIRECTORY
    "${WC1_GUI_OUTPUT_DIRECTORY}"
    ABSOLUTE
)
set_target_properties(wc1-slint-gui PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${WC1_GUI_OUTPUT_DIRECTORY}"
    LIBRARY_OUTPUT_DIRECTORY "${WC1_GUI_OUTPUT_DIRECTORY}"
    RUNTIME_OUTPUT_DIRECTORY "${WC1_GUI_OUTPUT_DIRECTORY}"
)
foreach(CONFIG DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties(wc1-slint-gui PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY_${CONFIG} "${WC1_GUI_OUTPUT_DIRECTORY}"
        LIBRARY_OUTPUT_DIRECTORY_${CONFIG} "${WC1_GUI_OUTPUT_DIRECTORY}"
        RUNTIME_OUTPUT_DIRECTORY_${CONFIG} "${WC1_GUI_OUTPUT_DIRECTORY}"
    )
endforeach()
if(WIN32)
    set_target_properties(wc1-slint-gui PROPERTIES PREFIX "")
endif()

if(WC1_GAME_OBJECTS)
    # Make compiles the game while CMake carries Slint's native link closure.
    # Join the two only for the integrated launcher executable.
    foreach(WC1_GAME_OBJECT IN LISTS WC1_GAME_OBJECTS)
        if(NOT IS_ABSOLUTE "${WC1_GAME_OBJECT}")
            message(FATAL_ERROR
                "WC1_GAME_OBJECTS entries must be absolute: ${WC1_GAME_OBJECT}")
        endif()
    endforeach()
    set_source_files_properties(${WC1_GAME_OBJECTS} PROPERTIES
        EXTERNAL_OBJECT TRUE
        GENERATED TRUE
    )

    pkg_check_modules(WC1_LZO2 REQUIRED IMPORTED_TARGET lzo2)

    add_executable(wc1-modern-gui ${WC1_GAME_OBJECTS})
    set_target_properties(wc1-modern-gui PROPERTIES LINKER_LANGUAGE CXX)
    target_link_libraries(wc1-modern-gui PRIVATE
        ${WC1_GAME_LIBRARIES}
        wc1-slint-gui
        sdl2-re-graphics
        PkgConfig::WC1_LZO2
    )
    if(WC1_GAME_SANITIZERS AND NOT MSVC)
        foreach(target sdl2-re-platform sdl2-re-graphics sdl2-re-input)
            target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        endforeach()
        target_link_options(wc1-modern-gui PRIVATE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
        )
    endif()
    if(APPLE)
        target_link_options(wc1-modern-gui PRIVATE
            "LINKER:-dead_strip"
            "LINKER:-no_fixup_chains"
        )
    elseif(MSVC)
        target_link_options(wc1-modern-gui PRIVATE /OPT:REF)
    elseif(WIN32)
        target_link_options(wc1-modern-gui PRIVATE
            "LINKER:--gc-sections"
        )
    else()
        target_link_options(wc1-modern-gui PRIVATE
            "LINKER:--exclude-libs,ALL"
            "LINKER:--gc-sections"
        )
    endif()

    set_target_properties(wc1-modern-gui PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${WC1_GUI_OUTPUT_DIRECTORY}"
    )
    foreach(CONFIG DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        set_target_properties(wc1-modern-gui PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${CONFIG} "${WC1_GUI_OUTPUT_DIRECTORY}"
        )
    endforeach()
endif()
