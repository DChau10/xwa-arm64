cmake_minimum_required(VERSION 3.16)
project(xwa-arm64 VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Default to Release build if not specified
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose build type" FORCE)
endif()

# --- Versioning ---------------------------------------------------------------
# Single source of truth for the version shown in the UI, console banner and
# the Windows VERSIONINFO resource. When building exactly on a v* git tag (as
# release builds in CI do), the tag wins so the binary can never drift from
# what was tagged; otherwise the project(VERSION ...) declaration is used.
set(XWA_VERSION "${PROJECT_VERSION}")
set(XWA_VERSION_SUFFIX "")

find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} describe --tags --exact-match --match v*
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE XWA_GIT_TAG
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE XWA_GIT_RESULT
    )

    if(XWA_GIT_RESULT EQUAL 0
       AND XWA_GIT_TAG MATCHES "^v([0-9]+)\\.([0-9]+)\\.([0-9]+)(-(.+))?$")
        set(XWA_VERSION "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}")
        set(XWA_VERSION_SUFFIX "${CMAKE_MATCH_4}")
    endif()
endif()

string(REGEX REPLACE "^([0-9]+)\\.([0-9]+)\\.([0-9]+).*" "\\1" XWA_VERSION_MAJOR "${XWA_VERSION}")
string(REGEX REPLACE "^([0-9]+)\\.([0-9]+)\\.([0-9]+).*" "\\2" XWA_VERSION_MINOR "${XWA_VERSION}")
string(REGEX REPLACE "^([0-9]+)\\.([0-9]+)\\.([0-9]+).*" "\\3" XWA_VERSION_PATCH "${XWA_VERSION}")
set(XWA_VERSION_FULL "${XWA_VERSION}${XWA_VERSION_SUFFIX}")

set(XWA_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(cmake/xwa_version.h.in "${XWA_GENERATED_DIR}/xwa_version.h" @ONLY)
configure_file(cmake/version.rc.in "${XWA_GENERATED_DIR}/xwa-arm64-version.rc" @ONLY)
message(STATUS "xwa-arm64 version: ${XWA_VERSION_FULL}")

# Place output binary in bin/
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/bin")

include(FetchContent)

# 0. Fetch Dear ImGui (single-header UI library with Win32+DX11 backend)
message(STATUS "Configuring Dear ImGui...")
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.9-docking
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)

# 1. Fetch ViGEmClient
message(STATUS "Configuring ViGEmClient...")
FetchContent_Declare(
    ViGEmClient
    GIT_REPOSITORY https://github.com/nefarius/ViGEmClient.git
    # Pinned to the latest stable release tag (matches ViGEmBus 1.22.x).
    # A pinned tag keeps builds reproducible; 'master' would silently track
    # whatever the upstream default branch happens to be.
    GIT_TAG        v1.21.222.0
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(ViGEmClient)

# 2. Fetch libusb source
message(STATUS "Configuring libusb...")
FetchContent_Declare(
    libusb
    GIT_REPOSITORY https://github.com/libusb/libusb.git
    GIT_TAG        v1.0.27
)
FetchContent_GetProperties(libusb)
if(NOT libusb_POPULATED)
    # libusb is compiled as a project-owned static library from its sources
    # (see LIBUSB_SRC below), so we only need the fetched tree and must keep
    # it out of our build graph: FetchContent_Populate fetches sources only.
    # CMP0169 (new in CMake 3.30) deprecates FetchContent_Populate; setting
    # it OLD silences that warning. The if(POLICY) guard is required because
    # cmake_policy(SET <unknown>) is a fatal error on CMake < 3.30, which
    # would break configuration despite the 3.16 minimum declared above.
    cmake_policy(PUSH)
    if(POLICY CMP0169)
        cmake_policy(SET CMP0169 OLD)
    endif()
    FetchContent_Populate(libusb)
    cmake_policy(POP)
endif()

# Build libusb static library for Windows
set(LIBUSB_SRC
    ${libusb_SOURCE_DIR}/libusb/core.c
    ${libusb_SOURCE_DIR}/libusb/descriptor.c
    ${libusb_SOURCE_DIR}/libusb/hotplug.c
    ${libusb_SOURCE_DIR}/libusb/io.c
    ${libusb_SOURCE_DIR}/libusb/strerror.c
    ${libusb_SOURCE_DIR}/libusb/sync.c
    ${libusb_SOURCE_DIR}/libusb/os/events_windows.c
    ${libusb_SOURCE_DIR}/libusb/os/threads_windows.c
    ${libusb_SOURCE_DIR}/libusb/os/windows_common.c
    ${libusb_SOURCE_DIR}/libusb/os/windows_winusb.c
    ${libusb_SOURCE_DIR}/libusb/os/windows_usbdk.c
)

add_library(libusb STATIC ${LIBUSB_SRC})
# SYSTEM: third-party headers must not raise warnings in our build
target_include_directories(libusb SYSTEM PUBLIC
    ${libusb_SOURCE_DIR}/libusb
    ${libusb_SOURCE_DIR}/msvc
)
target_compile_definitions(libusb PRIVATE
    DEFAULT_VISIBILITY=
    _CRT_SECURE_NO_WARNINGS
)
if(MSVC)
    # libusb's windows_winusb.c compares an endpoint-direction enum against a
    # request-type enum; C5287 fires on that upstream pattern. Silence it for
    # this dependency so our build log stays warning-free.
    target_compile_options(libusb PRIVATE /wd5287)
endif()

# Source files
set(SOURCES
    src/main.cpp
    src/compat.h
    src/utils/log.h
    src/utils/log.cpp
    src/utils/bytes.h
    src/utils/buffer.h
    src/dongle/usb.h
    src/dongle/usb.cpp
    src/dongle/driver_setup.h
    src/dongle/driver_setup.cpp
    src/dongle/mt76.h
    src/dongle/mt76.cpp
    src/dongle/dongle.h
    src/dongle/dongle.cpp
    src/controller/gip.h
    src/controller/gip.cpp
    src/controller/controller.h
    src/controller/controller.cpp
    src/gamepad/gamepad.h
    src/gamepad/vigem_gamepad.h
    src/gamepad/vigem_gamepad.cpp
    src/ui/settings_dialog.h
    src/ui/settings_dialog.cpp
    src/ui/imgui_renderer.h
    src/ui/imgui_renderer.cpp
    src/ui/action_dispatcher.h
    src/ui/action_dispatcher.cpp
    src/ui/settings.h
    src/ui/settings.cpp
    src/ui/tray.h
    src/ui/tray.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    res/xwa-arm64.rc
    ${XWA_GENERATED_DIR}/xwa-arm64-version.rc
)

add_executable(xwa-arm64 ${SOURCES})

target_include_directories(xwa-arm64 PRIVATE
    ${XWA_GENERATED_DIR}
    src
)
# Third-party headers are marked SYSTEM so MSVC treats them as external
# includes. ViGEmClient's Client.h carries non-UTF-8 bytes in comments that
# would otherwise trip C4828 under our /utf-8 flag; those belong upstream,
# not in our build log.
target_include_directories(xwa-arm64 SYSTEM PRIVATE
    ${vigemclient_SOURCE_DIR}/include
    ${libusb_SOURCE_DIR}/libusb
    ${imgui_SOURCE_DIR}
)

target_link_libraries(xwa-arm64 PRIVATE
    ViGEmClient
    libusb
    setupapi
    comctl32
    bcrypt
    d3d11
    dxgi
    dwmapi
)

set_target_properties(xwa-arm64 PROPERTIES WIN32_EXECUTABLE TRUE)

if(MSVC)
    target_compile_options(xwa-arm64 PRIVATE /W3 /utf-8 /permissive-)
    target_link_options(xwa-arm64 PRIVATE /ENTRY:mainCRTStartup)
endif()

# --- Unit tests -----------------------------------------------------------------
# doctest is header-only: we consume its include path and compile the
# implementation into our own test binary via DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN.
option(XWA_BUILD_TESTS "Build the unit test suite" ON)

if(XWA_BUILD_TESTS)
    FetchContent_Declare(
        doctest
        GIT_REPOSITORY https://github.com/doctest/doctest.git
        GIT_TAG        v2.5.3
        GIT_SHALLOW    TRUE
    )
    # We only consume doctest's header; keep its optional static lib,
    # tests and install rules out of our build.
    set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF CACHE BOOL "" FORCE)
    set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(doctest)

    add_executable(xwa-tests
        tests/test_main.cpp
        tests/test_bytes.cpp
        tests/test_buffer.cpp
        tests/test_settings.cpp
        tests/test_gip.cpp
        src/controller/gip.cpp
        src/ui/settings.cpp
        src/utils/log.cpp
    )

    target_include_directories(xwa-tests PRIVATE
        src
    )
    # SYSTEM: doctest is third-party; keep its warnings out of our build log.
    target_include_directories(xwa-tests SYSTEM PRIVATE
        ${doctest_SOURCE_DIR}
    )

    if(MSVC)
        target_compile_options(xwa-tests PRIVATE /W3 /utf-8 /permissive-)
    endif()

    # Keep bin/ reserved for the shipping executable. The global
    # CMAKE_RUNTIME_OUTPUT_DIRECTORY_* variables point at bin/, so set the
    # config-specific overrides as well.
    set_target_properties(xwa-tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_BINARY_DIR}/tests"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_BINARY_DIR}/tests"
    )

    enable_testing()
    add_test(NAME unit COMMAND xwa-tests)
endif()
