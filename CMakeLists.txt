cmake_minimum_required(VERSION 3.25)

project(uefiseven-iso-integrator
    VERSION 2.0.0
    DESCRIPTION "Deterministic, verifiable C++23 UefiSeven ISO integration toolkit for Windows 7 x64 UEFI Class 3 systems"
    LANGUAGES CXX
)

option(UEFISEVEN_BUILD_TESTS "Build unit and integration tests" ON)
option(UEFISEVEN_STATIC_RUNTIME "Link CRT statically on Windows for a zero-DLL single executable" ON)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32 AND UEFISEVEN_STATIC_RUNTIME)
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()

# Generate C++23 embedded assets header at build time (zero Python/external tools needed)
set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(EMBEDDED_ASSETS_HEADER "${GENERATED_DIR}/uefiseven_iso/embedded_assets.hpp")
set(ASSET_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/winpeshl.ini"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/UefiSevenSetup.vbs"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/UefiSeven.unattended.ini"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/README_UefiSeven.txt"
)

add_custom_command(
    OUTPUT "${EMBEDDED_ASSETS_HEADER}"
    COMMAND "${CMAKE_COMMAND}"
        "-DASSETS_DIR=${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "-DOUT_HEADER=${EMBEDDED_ASSETS_HEADER}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.cmake"
    DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.cmake"
        ${ASSET_FILES}
    COMMENT "Embedding WinPE and recovery assets into embedded_assets.hpp"
    VERBATIM
)

add_custom_target(uefiseven_assets_gen DEPENDS "${EMBEDDED_ASSETS_HEADER}")

add_library(uefiseven_iso_core STATIC
    src/sha256.cpp
    src/fat12.cpp
    src/pe_verify.cpp
    src/eltorito.cpp
    src/json_writer.cpp
    src/process.cpp
    src/integrator.cpp
)
add_dependencies(uefiseven_iso_core uefiseven_assets_gen)
target_compile_features(uefiseven_iso_core PUBLIC cxx_std_23)
target_include_directories(uefiseven_iso_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${GENERATED_DIR}"
)

if(MSVC)
    target_compile_options(uefiseven_iso_core PUBLIC /W4 /permissive- /utf-8 /EHsc)
    target_compile_definitions(uefiseven_iso_core PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    target_compile_options(uefiseven_iso_core PUBLIC -Wall -Wextra -Wpedantic)
    if(WIN32 AND UEFISEVEN_STATIC_RUNTIME)
        target_link_options(uefiseven_iso_core PUBLIC -static -static-libgcc -static-libstdc++)
    endif()
endif()

add_executable(uefiseven-iso src/main.cpp)
target_link_libraries(uefiseven-iso PRIVATE uefiseven_iso_core)
if(WIN32)
    target_link_libraries(uefiseven-iso PRIVATE shell32)
endif()

if(UEFISEVEN_BUILD_TESTS)
    enable_testing()

    add_executable(test_sha256 tests/test_sha256.cpp)
    target_link_libraries(test_sha256 PRIVATE uefiseven_iso_core)
    add_test(NAME sha256 COMMAND test_sha256)

    add_executable(test_fat12 tests/test_fat12.cpp)
    target_link_libraries(test_fat12 PRIVATE uefiseven_iso_core)
    add_test(NAME fat12 COMMAND test_fat12)

    add_executable(test_pe_and_eltorito tests/test_pe_and_eltorito.cpp)
    target_link_libraries(test_pe_and_eltorito PRIVATE uefiseven_iso_core)
    add_test(NAME pe_and_eltorito COMMAND test_pe_and_eltorito)

    add_executable(test_assets_and_vbs tests/test_assets_and_vbs.cpp)
    target_link_libraries(test_assets_and_vbs PRIVATE uefiseven_iso_core)
    add_test(NAME assets_and_vbs COMMAND test_assets_and_vbs)
endif()
