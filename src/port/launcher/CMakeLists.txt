cmake_minimum_required(VERSION 3.21)

project(wc1_slint_gui VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# The launcher is linked into the modern-gui executable. Keep Slint itself
# static and enable only the window backend and software renderer it needs.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SLINT_FEATURE_BACKEND_QT OFF CACHE BOOL "" FORCE)
set(SLINT_FEATURE_BACKEND_WINIT ON CACHE BOOL "" FORCE)
set(SLINT_FEATURE_RENDERER_SKIA OFF CACHE BOOL "" FORCE)
set(SLINT_FEATURE_ACCESSIBILITY OFF CACHE BOOL "" FORCE)
set(SLINT_FEATURE_INTERPRETER OFF CACHE BOOL "" FORCE)
set(SLINT_FEATURE_RENDERER_FEMTOVG OFF CACHE BOOL "" FORCE)
set(SLINT_FEATURE_RENDERER_SOFTWARE ON CACHE BOOL "" FORCE)
set(SLINT_FEATURE_TESTING OFF CACHE BOOL "" FORCE)
set(NFD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_BUILD_SDL2_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
set(WC1_GAME_OBJECTS "" CACHE STRING
    "Semicolon-separated game object files for the integrated launcher")
set(WC1_GAME_LIBRARIES "" CACHE STRING
    "Semicolon-separated libraries the game objects need (the network's rooms)")
option(WC1_GAME_SANITIZERS
    "Link the integrated executable with the development sanitizers" OFF)
if(UNIX AND NOT APPLE)
    # The portal backend avoids pulling GTK into the optional launcher.
    set(NFD_PORTAL ON CACHE BOOL "" FORCE)
endif()

include(FetchContent)
FetchContent_Declare(
    Slint
    GIT_REPOSITORY https://github.com/slint-ui/slint.git
    GIT_TAG v1.18.1
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR api/cpp
)
FetchContent_MakeAvailable(Slint)
# GNU make 4.4 hands CMake's -s down as a bare "s" in MAKEFLAGS, which the
# jemalloc build inside slint-compiler reorders into a target name.
if(TARGET slint-compiler)
    corrosion_set_env_vars(slint-compiler MAKEFLAGS=)
endif()
FetchContent_Declare(
    NativeFileDialogExtended
    GIT_REPOSITORY https://github.com/btzy/nativefiledialog-extended.git
    GIT_TAG v1.3.0
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(NativeFileDialogExtended)

find_package(PkgConfig REQUIRED)
if(APPLE AND SDL2_DIR)
    find_package(SDL2 CONFIG REQUIRED)
    set(WC1_SDL_TARGET SDL2::SDL2)
else()
    pkg_check_modules(WC1_SDL2 REQUIRED IMPORTED_TARGET sdl2)
    set(WC1_SDL_TARGET PkgConfig::WC1_SDL2)
endif()

add_library(wc1-slint-gui STATIC
    launcher.cpp
    launcher_axes.cpp
    launcher_axes.h
    launcher_config.cpp
    launcher_config.h
    launcher_joystick.cpp
    launcher_joystick.h
    slint_static.h
    launcher_paths.cpp
    launcher_paths.h
    wc1_logo.h
)
target_include_directories(wc1-slint-gui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wc1-slint-gui PRIVATE Slint::Slint nfd::nfd ${WC1_SDL_TARGET})
set_target_properties(wc1-slint-gui PROPERTIES
    SLINT_BUNDLE_TRANSLATIONS "${CMAKE_CURRENT_SOURCE_DIR}/../../../translations"
    SLINT_TRANSLATION_DOMAIN launcher
)
# Embed images such as the controls window's SC Controller artwork; Slint's
# C++ default would load them from the source tree at run time.
set_property(TARGET wc1-slint-gui PROPERTY SLINT_EMBED_RESOURCES embed-files)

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
    slint_target_sources(wc1-slint-gui launcher.slint)
else()
    file(READ launcher.slint WC1_LAUNCHER_SLINT)
    string(REGEX REPLACE "[^\n]*// multiplayer\r?\n" ""
        WC1_LAUNCHER_SLINT "${WC1_LAUNCHER_SLINT}")
    string(REGEX REPLACE "from \"([a-z_]+\\.slint)\"" "from \"${CMAKE_CURRENT_SOURCE_DIR}/\\1\""
        WC1_LAUNCHER_SLINT "${WC1_LAUNCHER_SLINT}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS launcher.slint)
    file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/alone/launcher.slint
        CONTENT "${WC1_LAUNCHER_SLINT}")
    slint_target_sources(wc1-slint-gui ${CMAKE_CURRENT_BINARY_DIR}/alone/launcher.slint)
endif()

if(UNIX AND NOT APPLE)
    # Slint's static Rust library uses Fontconfig to find system fonts.
    find_package(Fontconfig REQUIRED)
    target_link_libraries(wc1-slint-gui PRIVATE Fontconfig::Fontconfig)
endif()

if(WIN32)
    # Slint's Windows headers assume a DLL even with BUILD_SHARED_LIBS=OFF.
    # With section garbage collection, lld can discard the imported accessors
    # and leave calls pointing at the PE image base. Correct the declarations
    # before either launcher.cpp or Slint's generated source includes them.
    if(MSVC)
        target_compile_options(wc1-slint-gui PRIVATE
            "/FI${CMAKE_CURRENT_SOURCE_DIR}/slint_static.h"
        )
    else()
        target_compile_options(wc1-slint-gui PRIVATE
            -include "${CMAKE_CURRENT_SOURCE_DIR}/slint_static.h"
        )
    endif()
    # DirectInput describes joysticks' axes (launcher_axes.cpp).
    target_link_libraries(wc1-slint-gui PRIVATE
        dinput8
        imm32
        ole32
        shell32
        uuid
        uxtheme
    )
endif()

# Corrosion cannot propagate framework metadata out of a Rust static library.
# These are the native frameworks used by Slint's macOS winit backend.
if(APPLE)
    find_library(APPKIT_FRAMEWORK AppKit REQUIRED)
    find_library(CARBON_FRAMEWORK Carbon REQUIRED)
    find_library(COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
    find_library(COREGRAPHICS_FRAMEWORK CoreGraphics REQUIRED)
    find_library(CORESERVICES_FRAMEWORK CoreServices REQUIRED)
    find_library(CORETEXT_FRAMEWORK CoreText REQUIRED)
    find_library(COREVIDEO_FRAMEWORK CoreVideo REQUIRED)
    find_library(FOUNDATION_FRAMEWORK Foundation REQUIRED)
    # IOKit describes joysticks' axes (launcher_axes.cpp).
    find_library(IOKIT_FRAMEWORK IOKit REQUIRED)
    find_library(QUARTZCORE_FRAMEWORK QuartzCore REQUIRED)
    target_link_libraries(wc1-slint-gui PRIVATE
        ${APPKIT_FRAMEWORK}
        ${CARBON_FRAMEWORK}
        ${COREFOUNDATION_FRAMEWORK}
        ${COREGRAPHICS_FRAMEWORK}
        ${CORESERVICES_FRAMEWORK}
        ${CORETEXT_FRAMEWORK}
        ${COREVIDEO_FRAMEWORK}
        ${FOUNDATION_FRAMEWORK}
        ${IOKIT_FRAMEWORK}
        ${QUARTZCORE_FRAMEWORK}
    )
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
        ${WC1_SDL_TARGET}
        PkgConfig::WC1_LZO2
    )
    if(WC1_GAME_SANITIZERS AND NOT MSVC)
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
