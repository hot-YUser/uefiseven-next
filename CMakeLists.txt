cmake_minimum_required(VERSION 3.25)

project(uefiseven-next
    VERSION 4.2.1
    DESCRIPTION "UefiSeven-Next: Pure-UEFI x64 Windows 7 compatibility suite (Hyper-V Gen 2 + UEFI Class 3 + deterministic C++23 ISO integrator)"
    LANGUAGES C CXX
)

option(UEFISEVEN_BUILD_TESTS "Build unit and integration tests" ON)
option(UEFISEVEN_STATIC_RUNTIME "Link CRT statically on Windows for a zero-DLL single executable" ON)

set(_default_native_uefi OFF)
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(_default_native_uefi ON)
endif()
option(UEFISEVEN_BUILD_EFI "Build freestanding UefiSevenNextDxe.efi + UefiSevenNext.efi (MSVC x64, zero EDK2 required)" ${_default_native_uefi})
option(UEFISEVEN_BUILD_HVFB64 "Build freestanding u7gop.sys UEFI GOP video miniport (MSVC x64, zero WDK required)" ${_default_native_uefi})
option(UEFISEVEN_BUILD_HVKBD64 "Build freestanding u7kbd.sys Hyper-V Gen 2 VMBus keyboard driver (MSVC x64, zero WDK required)" ${_default_native_uefi})

# Single version source: every binary reads PROJECT_VERSION through this header.
set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(CONFIGURE OUTPUT "${GENERATED_DIR}/u7_version.h" CONTENT [=[
#pragma once
#define U7_VERSION "@PROJECT_VERSION@"
#define U7_VERSION_W u"@PROJECT_VERSION@"
]=] @ONLY)
set(U7_VERSION_HEADER "${GENERATED_DIR}/u7_version.h")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32 AND UEFISEVEN_STATIC_RUNTIME)
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()

# =============================================================================
# 1. Freestanding UEFI Pre-loader & Runtime DXE Patcher (UefiSevenNext.efi)
# =============================================================================
set(U7NEXT_EFI_OUT "")
set(U7NEXT_DXE_OUT "")
if(UEFISEVEN_BUILD_EFI)
    if(NOT (MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8))
        message(FATAL_ERROR "UEFISEVEN_BUILD_EFI requires 64-bit MSVC (x64)")
    endif()

    get_filename_component(_msvc_bin_dir "${CMAKE_C_COMPILER}" DIRECTORY)
    find_program(U7_LINK_EXE NAMES link.exe link HINTS "${_msvc_bin_dir}" NO_DEFAULT_PATH REQUIRED)
    find_program(U7_DUMPBIN_EXE NAMES dumpbin.exe dumpbin HINTS "${_msvc_bin_dir}" NO_DEFAULT_PATH REQUIRED)
    set(EFI_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/efi")
    set(U7NEXT_DXE_OUT "${EFI_BUILD_DIR}/UefiSevenNextDxe.efi")
    set(U7NEXT_EFI_OUT "${EFI_BUILD_DIR}/UefiSevenNext.efi")
    set(EMBEDDED_DXE_H "${EFI_BUILD_DIR}/embedded_dxe.h")

    set(_efi_cflags /nologo /std:c11 /O2 /W4 /WX /utf-8 /GS- /Gs65536 /Zl /TC
        "/I${CMAKE_CURRENT_SOURCE_DIR}/efi/include" "/I${GENERATED_DIR}")

    set(_efi_headers
        "${CMAKE_CURRENT_SOURCE_DIR}/efi/include/uefi_min.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/efi/include/u7_modules.h"
        "${U7_VERSION_HEADER}"
    )

    add_custom_command(
        OUTPUT "${U7NEXT_DXE_OUT}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${EFI_BUILD_DIR}"
        COMMAND "${CMAKE_C_COMPILER}" ${_efi_cflags} /c
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/efi_crt.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/config.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/platform.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/acpi_patch.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/bootpatch.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/dxe_main.c"
            "/Fo${EFI_BUILD_DIR}/"
        COMMAND "${CMAKE_COMMAND}" "-DDUMPBIN=${U7_DUMPBIN_EXE}" "-DOBJ=${EFI_BUILD_DIR}/bootpatch.obj"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_no_xmm.cmake"
        COMMAND "${CMAKE_COMMAND}" "-DDUMPBIN=${U7_DUMPBIN_EXE}" "-DOBJ=${EFI_BUILD_DIR}/efi_crt.obj"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_no_xmm.cmake"
        COMMAND "${U7_LINK_EXE}" /nologo /NODEFAULTLIB /SUBSYSTEM:EFI_RUNTIME_DRIVER
            /ENTRY:dxe_main /FIXED:NO /OPT:REF /OPT:ICF /ALIGN:4096 /IGNORE:4108
            "/OUT:${U7NEXT_DXE_OUT}"
            "${EFI_BUILD_DIR}/efi_crt.obj"
            "${EFI_BUILD_DIR}/config.obj"
            "${EFI_BUILD_DIR}/platform.obj"
            "${EFI_BUILD_DIR}/acpi_patch.obj"
            "${EFI_BUILD_DIR}/bootpatch.obj"
            "${EFI_BUILD_DIR}/dxe_main.obj"
        DEPENDS
            ${_efi_headers}
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_no_xmm.cmake"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/efi_crt.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/config.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/platform.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/acpi_patch.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/bootpatch.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/dxe_main.c"
        COMMENT "Building freestanding UefiSevenNextDxe.efi (EFI_RUNTIME_DRIVER)"
        VERBATIM
    )

    add_custom_command(
        OUTPUT "${EMBEDDED_DXE_H}"
        COMMAND "${CMAKE_COMMAND}"
            "-DDXE_EFI=${U7NEXT_DXE_OUT}"
            "-DOUT_HEADER=${EMBEDDED_DXE_H}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_dxe.cmake"
        DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_dxe.cmake"
            "${U7NEXT_DXE_OUT}"
        COMMENT "Embedding UefiSevenNextDxe.efi into embedded_dxe.h"
        VERBATIM
    )

    add_custom_command(
        OUTPUT "${U7NEXT_EFI_OUT}"
        COMMAND "${CMAKE_C_COMPILER}" ${_efi_cflags} "/I${EFI_BUILD_DIR}" /c
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/fake_vesa.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/loader_main.c"
            "/Fo${EFI_BUILD_DIR}/"
        COMMAND "${U7_LINK_EXE}" /nologo /NODEFAULTLIB /SUBSYSTEM:EFI_APPLICATION
            /ENTRY:efi_main /FIXED:NO /OPT:REF /OPT:ICF
            "/OUT:${U7NEXT_EFI_OUT}"
            "${EFI_BUILD_DIR}/efi_crt.obj"
            "${EFI_BUILD_DIR}/config.obj"
            "${EFI_BUILD_DIR}/platform.obj"
            "${EFI_BUILD_DIR}/fake_vesa.obj"
            "${EFI_BUILD_DIR}/loader_main.obj"
        DEPENDS
            ${_efi_headers}
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/fake_vesa.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/efi/src/loader_main.c"
            "${U7NEXT_DXE_OUT}"
            "${EMBEDDED_DXE_H}"
        COMMENT "Building freestanding UefiSevenNext.efi (EFI_APPLICATION)"
        VERBATIM
    )

    add_custom_target(uefiseven_next_efi ALL DEPENDS "${U7NEXT_EFI_OUT}")
endif()

# =============================================================================
# 2. Freestanding UEFI GOP Linear Framebuffer Video Miniport (u7gop.sys)
# =============================================================================
set(U7GOP_SYS_OUT "")
if(UEFISEVEN_BUILD_HVFB64)
    if(NOT (MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8))
        message(FATAL_ERROR "UEFISEVEN_BUILD_HVFB64 requires 64-bit MSVC (x64)")
    endif()

    get_filename_component(_msvc_bin_dir "${CMAKE_C_COMPILER}" DIRECTORY)
    find_program(U7_LINK_EXE NAMES link.exe link HINTS "${_msvc_bin_dir}" NO_DEFAULT_PATH REQUIRED)
    find_program(U7_LIB_EXE NAMES lib.exe lib HINTS "${_msvc_bin_dir}" NO_DEFAULT_PATH REQUIRED)
    set(DRV_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/drivers")
    set(U7GOP_SYS_OUT "${DRV_BUILD_DIR}/u7gop.sys")

    add_custom_command(
        OUTPUT "${U7GOP_SYS_OUT}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${DRV_BUILD_DIR}"
        COMMAND "${U7_LIB_EXE}" /nologo
            "/DEF:${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvfb64/videoprt.def"
            /MACHINE:X64 "/OUT:${DRV_BUILD_DIR}/videoprt.lib"
        COMMAND "${U7_LIB_EXE}" /nologo
            "/DEF:${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvfb64/ntoskrnl.def"
            /MACHINE:X64 "/OUT:${DRV_BUILD_DIR}/ntoskrnl.lib"
        COMMAND "${CMAKE_C_COMPILER}" /nologo /std:c11 /O2 /W4 /WX /utf-8 /GS- /Zl /TC /c
            "/I${GENERATED_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvfb64/u7gop.c"
            "/Fo${DRV_BUILD_DIR}/u7gop.obj"
        COMMAND "${U7_LINK_EXE}" /nologo /NODEFAULTLIB /DRIVER /RELEASE
            /SUBSYSTEM:NATIVE,5.02 /ENTRY:DriverEntry /OPT:REF /OPT:ICF
            "/OUT:${U7GOP_SYS_OUT}"
            "${DRV_BUILD_DIR}/u7gop.obj"
            "${DRV_BUILD_DIR}/videoprt.lib"
            "${DRV_BUILD_DIR}/ntoskrnl.lib"
        DEPENDS
            "${U7_VERSION_HEADER}"
            "${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvfb64/u7gop.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvfb64/videoprt.def"
            "${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvfb64/ntoskrnl.def"
        COMMENT "Building freestanding u7gop.sys (UEFI GOP Video Miniport, zero WDK)"
        VERBATIM
    )

    add_custom_target(uefiseven_next_hvfb64 ALL DEPENDS "${U7GOP_SYS_OUT}")
endif()

# =============================================================================
# 2b. Freestanding Hyper-V Gen 2 VMBus Synthetic Keyboard Driver (u7kbd.sys)
# =============================================================================
set(U7KBD_SYS_OUT "")
if(UEFISEVEN_BUILD_HVKBD64)
    if(NOT (MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8))
        message(FATAL_ERROR "UEFISEVEN_BUILD_HVKBD64 requires 64-bit MSVC (x64)")
    endif()

    get_filename_component(_msvc_bin_dir "${CMAKE_C_COMPILER}" DIRECTORY)
    find_program(U7_LINK_EXE NAMES link.exe link HINTS "${_msvc_bin_dir}" NO_DEFAULT_PATH REQUIRED)
    find_program(U7_LIB_EXE NAMES lib.exe lib HINTS "${_msvc_bin_dir}" NO_DEFAULT_PATH REQUIRED)
    set(KBD_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/drivers_kbd")
    set(U7KBD_SYS_OUT "${KBD_BUILD_DIR}/u7kbd.sys")

    add_custom_command(
        OUTPUT "${U7KBD_SYS_OUT}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${KBD_BUILD_DIR}"
        COMMAND "${U7_LIB_EXE}" /nologo
            "/DEF:${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvkbd64/ntoskrnl.def"
            /MACHINE:X64 "/OUT:${KBD_BUILD_DIR}/ntoskrnl_kbd.lib"
        COMMAND "${CMAKE_C_COMPILER}" /nologo /std:c11 /O2 /W4 /WX /utf-8 /GS- /Zl /TC /c
            "${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvkbd64/u7kbd.c"
            "/Fo${KBD_BUILD_DIR}/u7kbd.obj"
        COMMAND "${U7_LINK_EXE}" /nologo /NODEFAULTLIB /DRIVER /RELEASE
            /SUBSYSTEM:NATIVE,5.02 /ENTRY:DriverEntry /OPT:REF /OPT:ICF
            "/OUT:${U7KBD_SYS_OUT}"
            "${KBD_BUILD_DIR}/u7kbd.obj"
            "${KBD_BUILD_DIR}/ntoskrnl_kbd.lib"
        DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvkbd64/u7kbd.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/drivers/hvkbd64/ntoskrnl.def"
        COMMENT "Building freestanding u7kbd.sys (Hyper-V Gen 2 VMBus Synthetic Keyboard, zero WDK)"
        VERBATIM
    )

    add_custom_target(uefiseven_next_hvkbd64 ALL DEPENDS "${U7KBD_SYS_OUT}")
endif()

# =============================================================================
# 3. Deterministic C++23 ISO Integrator (uefiseven-iso)
# =============================================================================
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
    src/deploy.cpp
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

add_executable(uefiseven-deploy src/deploy_main.cpp)
target_link_libraries(uefiseven-deploy PRIVATE uefiseven_iso_core)

# Copy built UefiSevenNext.efi & u7gop.sys next to CLI tools for zero-config auto-discovery
if(UEFISEVEN_BUILD_EFI)
    add_dependencies(uefiseven-iso uefiseven_next_efi)
    add_dependencies(uefiseven-deploy uefiseven_next_efi)
    add_custom_command(TARGET uefiseven-iso POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${U7NEXT_EFI_OUT}" "$<TARGET_FILE_DIR:uefiseven-iso>/UefiSevenNext.efi"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${U7NEXT_DXE_OUT}" "$<TARGET_FILE_DIR:uefiseven-iso>/UefiSevenNextDxe.efi"
    )
endif()
if(UEFISEVEN_BUILD_HVFB64)
    add_dependencies(uefiseven-iso uefiseven_next_hvfb64)
    add_dependencies(uefiseven-deploy uefiseven_next_hvfb64)
    add_custom_command(TARGET uefiseven-iso POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${U7GOP_SYS_OUT}" "$<TARGET_FILE_DIR:uefiseven-iso>/u7gop.sys"
    )
endif()
if(UEFISEVEN_BUILD_HVKBD64)
    add_dependencies(uefiseven-iso uefiseven_next_hvkbd64)
    add_dependencies(uefiseven-deploy uefiseven_next_hvkbd64)
    add_custom_command(TARGET uefiseven-iso POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${U7KBD_SYS_OUT}" "$<TARGET_FILE_DIR:uefiseven-iso>/u7kbd.sys"
    )
endif()

# =============================================================================
# 4. Unit & Artifact Verification Tests (CTest)
# =============================================================================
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

    add_executable(test_deploy tests/test_deploy.cpp)
    target_link_libraries(test_deploy PRIVATE uefiseven_iso_core)
    add_test(NAME deploy COMMAND test_deploy)

    if(UEFISEVEN_BUILD_EFI AND UEFISEVEN_BUILD_HVFB64 AND UEFISEVEN_BUILD_HVKBD64)
        add_executable(test_uefiseven_next_artifacts tests/test_uefiseven_next_artifacts.cpp)
        target_link_libraries(test_uefiseven_next_artifacts PRIVATE uefiseven_iso_core)
        add_dependencies(test_uefiseven_next_artifacts uefiseven_next_efi uefiseven_next_hvfb64 uefiseven_next_hvkbd64)
        add_test(NAME uefiseven_next_artifacts
            COMMAND test_uefiseven_next_artifacts "${U7NEXT_EFI_OUT}" "${U7NEXT_DXE_OUT}" "${U7GOP_SYS_OUT}" "${U7KBD_SYS_OUT}")
    endif()
endif()
