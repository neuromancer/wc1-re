# wclobby for the port: the lobbylink rooms and the pages' public lobby in C++
# (third_party/wclobby/include/wclobby.h's contract), on lobbylink's C++ client,
# libdatachannel and Mbed TLS (submodules under third_party/). Builds the static
# libraries and writes what a program links with them, in order, to link-flags.
cmake_minimum_required(VERSION 3.16)
project(wclobby C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
get_filename_component(TP ${CMAKE_CURRENT_SOURCE_DIR}/../../../../third_party ABSOLUTE)

set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(GEN_FILES OFF CACHE BOOL "" FORCE)
# (Its warnings are not errors here: MinGW's GCC 13 checks %zu against
# Microsoft's printf, though Mbed TLS uses MinGW's own.)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
# (libdatachannel exports its targets, so Mbed TLS's must be exported too.)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL OFF CACHE BOOL "" FORCE)
set(MBEDTLS_USER_CONFIG_FILE ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls_config.h CACHE FILEPATH "" FORCE)
set(TF_PSA_CRYPTO_USER_CONFIG_FILE ${CMAKE_CURRENT_SOURCE_DIR}/tf_psa_crypto_config.h CACHE FILEPATH "" FORCE)
add_subdirectory(${TP}/mbedtls mbedtls EXCLUDE_FROM_ALL)
add_library(MbedTLS::MbedTLS ALIAS mbedtls)

set(USE_MBEDTLS ON CACHE BOOL "" FORCE)
set(NO_MEDIA ON CACHE BOOL "" FORCE)
set(NO_WEBSOCKET OFF CACHE BOOL "" FORCE)
set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
set(NO_TESTS ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory(${TP}/libdatachannel libdatachannel EXCLUDE_FROM_ALL)
if(MINGW)
    # (libdatachannel defines NOMINMAX for all it builds, but on MinGW usrsctp
    # takes min and max from windows.h.)
    set(USRSCTP_DIR ${TP}/libdatachannel/deps/usrsctp/usrsctplib)
    get_property(USRSCTP_DEFS DIRECTORY ${USRSCTP_DIR} PROPERTY COMPILE_DEFINITIONS)
    list(REMOVE_ITEM USRSCTP_DEFS NOMINMAX)
    set_property(DIRECTORY ${USRSCTP_DIR} PROPERTY COMPILE_DEFINITIONS ${USRSCTP_DEFS})
endif()

set(LOBBYLINK ${TP}/lobbylink/clients/cpp)
add_library(wclobby_lobbylink STATIC ${LOBBYLINK}/src/lobbylink.cpp)
target_include_directories(wclobby_lobbylink PUBLIC ${LOBBYLINK}/include ${LOBBYLINK}/third_party)
target_link_libraries(wclobby_lobbylink PRIVATE datachannel-static)

add_library(wclobby_utf8proc STATIC ${TP}/utf8proc/utf8proc.c)
target_compile_definitions(wclobby_utf8proc PUBLIC UTF8PROC_STATIC)
target_include_directories(wclobby_utf8proc PUBLIC ${TP}/utf8proc)

# Mozilla's roots (certifi's cacert.pem), NUL-terminated, as a C array.
file(READ ${TP}/certifi/certifi/cacert.pem ROOTS_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," ROOTS_ARRAY "${ROOTS_HEX}")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/roots.c
    "const unsigned char wclobby_roots_pem[] = {${ROOTS_ARRAY}0x00};\n"
    "const unsigned long wclobby_roots_pem_size = sizeof wclobby_roots_pem;\n")

add_library(wclobby STATIC
    chatfilter.cpp
    hall.cpp
    log.cpp
    loop.cpp
    room.cpp
    roots.cpp
    signaling.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/roots.c)
target_include_directories(wclobby PRIVATE ${TP}/wclobby/include)
target_compile_options(wclobby PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -Wno-unused-parameter>)
target_link_libraries(wclobby PRIVATE wclobby_lobbylink datachannel-static mbedtls wclobby_utf8proc)

if(APPLE)
    set(WCLOBBY_SYSTEM_LIBS "-lc++")
elseif(WIN32)
    set(WCLOBBY_SYSTEM_LIBS "-lstdc++ -lws2_32 -liphlpapi -lbcrypt -lpthread -lm")
else()
    set(WCLOBBY_SYSTEM_LIBS "-lstdc++ -lpthread -lm")
endif()
# The chat rules' test (make check-net).
add_executable(chatfilter-test EXCLUDE_FROM_ALL ../../../../tests/net/chatfilter_test.cpp chatfilter.cpp)
target_include_directories(chatfilter-test PRIVATE ../..)
target_link_libraries(chatfilter-test PRIVATE wclobby_utf8proc)

# Everything link-flags names; libraries.stamp is touched whenever one of them
# is rebuilt.
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/libraries.stamp
    COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/libraries.stamp
    DEPENDS wclobby wclobby_lobbylink datachannel-static juice-static usrsctp mbedtls mbedx509 tfpsacrypto
        wclobby_utf8proc)
add_custom_target(wclobby-all DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/libraries.stamp)
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/link-flags CONTENT
    "$<TARGET_FILE:wclobby> $<TARGET_FILE:wclobby_lobbylink> $<TARGET_FILE:datachannel-static> $<TARGET_FILE:LibJuice::LibJuiceStatic> $<TARGET_FILE:Usrsctp::Usrsctp> $<TARGET_FILE:mbedtls> $<TARGET_FILE:mbedx509> $<TARGET_FILE:tfpsacrypto> $<TARGET_FILE:wclobby_utf8proc> ${WCLOBBY_SYSTEM_LIBS}\n")
