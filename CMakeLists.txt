# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
idf_build_set_property(MINIMAL_BUILD ON)
option(IFINK_INKBUDDY "Enable inkbuddy in local test firmware" OFF)
option(IFINK_LANDSCAPE_READER_TEST "Build the local 0.2.3-beta3t reader test firmware" OFF)
option(IFINK_DOCUMENT_TIMING "Build the local document timing test firmware" OFF)
option(IFINK_VERTICAL_LAYOUT_TEST "Build the local 0.2.3-beta.1t1 test firmware" OFF)
option(IFINK_SHELF_TIMING_TEST "Build the local 0.2.4-beta9t performance test firmware" OFF)
option(IFINK_OTA_MIRROR_TEST "Build the local 0.2.5-beta2t OTA mirror firmware" OFF)
option(IFINK_BETA_027_3_TEST "Build the local 0.2.7-beta.3t firmware" OFF)
option(IFINK_BETA_027_4_TEST "Build the local 0.2.7-beta.4t firmware" OFF)
option(IFINK_BETA_027_5_TEST "Build the local 0.2.7-beta.5t firmware" OFF)
option(IFINK_ONEDRIVE_TEST "Build the local 0.2.8-beta.5t OneDrive test firmware" OFF)
set(IFINK_ONEDRIVE_CLIENT_ID "a7bbac81-c0ae-4355-99a0-0b77bfaf46e4" CACHE STRING
    "Microsoft public client application ID for OneDrive")
set(PROJECT_VER "0.2.8-beta.5")
set(IFINK_027_TEST_COUNT 0)
foreach(beta RANGE 3 5)
    if(IFINK_BETA_027_${beta}_TEST)
        set(PROJECT_VER "0.2.7-beta.${beta}t")
        math(EXPR IFINK_027_TEST_COUNT "${IFINK_027_TEST_COUNT} + 1")
    endif()
endforeach()
if(IFINK_027_TEST_COUNT GREATER 0 AND
   (NOT IFINK_INKBUDDY OR IFINK_027_TEST_COUNT GREATER 1 OR
    IFINK_OTA_MIRROR_TEST OR IFINK_SHELF_TIMING_TEST OR IFINK_DOCUMENT_TIMING OR
    IFINK_VERTICAL_LAYOUT_TEST OR IFINK_LANDSCAPE_READER_TEST))
    message(FATAL_ERROR "${PROJECT_VER} requires inkbuddy and excludes other test profiles")
endif()
if(IFINK_OTA_MIRROR_TEST AND (NOT IFINK_INKBUDDY OR IFINK_SHELF_TIMING_TEST OR IFINK_DOCUMENT_TIMING OR IFINK_VERTICAL_LAYOUT_TEST OR IFINK_LANDSCAPE_READER_TEST))
    message(FATAL_ERROR "0.2.5-beta2t requires inkbuddy and excludes other test profiles")
endif()
if(IFINK_SHELF_TIMING_TEST AND (NOT IFINK_INKBUDDY OR IFINK_DOCUMENT_TIMING OR IFINK_VERTICAL_LAYOUT_TEST OR IFINK_LANDSCAPE_READER_TEST))
    message(FATAL_ERROR "0.2.4-beta9t requires inkbuddy and excludes other test profiles")
endif()
# 由同一开关派生版本和功能。/ Derive both the version and the feature from the same option.
if((IFINK_DOCUMENT_TIMING AND IFINK_INKBUDDY) OR
   (IFINK_VERTICAL_LAYOUT_TEST AND (IFINK_DOCUMENT_TIMING OR IFINK_INKBUDDY)))
    message(FATAL_ERROR "Choose one local firmware test")
endif()
if(IFINK_LANDSCAPE_READER_TEST AND (NOT IFINK_INKBUDDY OR IFINK_DOCUMENT_TIMING OR IFINK_VERTICAL_LAYOUT_TEST))
    message(FATAL_ERROR "0.2.3-beta3t requires inkbuddy and excludes other test profiles")
endif()
if(IFINK_ONEDRIVE_TEST)
    if(NOT IFINK_INKBUDDY OR NOT IFINK_ONEDRIVE_CLIENT_ID OR
       IFINK_027_TEST_COUNT GREATER 0 OR IFINK_OTA_MIRROR_TEST OR IFINK_SHELF_TIMING_TEST OR
       IFINK_DOCUMENT_TIMING OR IFINK_VERTICAL_LAYOUT_TEST OR IFINK_LANDSCAPE_READER_TEST)
        message(FATAL_ERROR "0.2.8-beta.5t requires OneDrive client ID and inkbuddy and excludes other test profiles")
    endif()
    set(PROJECT_VER "0.2.8-beta.5t")
elseif(IFINK_027_TEST_COUNT GREATER 0)
    # The local version was set and validated above.
elseif(IFINK_OTA_MIRROR_TEST)
    set(PROJECT_VER "0.2.5-beta2t")
elseif(IFINK_SHELF_TIMING_TEST)
    set(PROJECT_VER "0.2.4-beta9t")
elseif(IFINK_LANDSCAPE_READER_TEST)
    set(PROJECT_VER "0.2.3-beta3t")
elseif(IFINK_INKBUDDY)
    set(PROJECT_VER "0.2.2-beta.3t2")
elseif(IFINK_DOCUMENT_TIMING)
    set(PROJECT_VER "0.2.2-beta-r1t1")
elseif(IFINK_VERTICAL_LAYOUT_TEST)
    set(PROJECT_VER "0.2.3-beta.1t1")
endif()
if(DEFINED CACHE{PROJECT_VER} AND
   (IFINK_INKBUDDY OR "$CACHE{PROJECT_VER}" MATCHES "(-r[0-9]+t[0-9]+|-beta[.]?[0-9]+t[0-9]*)$"))
    if(NOT "$CACHE{PROJECT_VER}" STREQUAL PROJECT_VER)
        message(FATAL_ERROR "Use the matching CMake option to select a local test version")
    endif()
endif()
project(Read_Pico_IF)

# 书架测试版缩短等候时间，沿用常规唤醒流程。/ Shorten the wait for shelf tests without changing the wake path.
if(IFINK_SHELF_TIMING_TEST)
    idf_component_get_property(ifink_main_lib main COMPONENT_LIB)
    target_compile_definitions(${ifink_main_lib} PRIVATE IFINK_SHORT_STAGED_SLEEP=1)
endif()

# 一分钟的深睡诊断仅用于本地唤醒测试。/ Keep the one-minute interval local to wake diagnostics.
if(PROJECT_VER MATCHES "^0[.]2[.]1-beta-r1t[3456]$")
    idf_component_get_property(ifink_main_lib main COMPONENT_LIB)
    target_compile_definitions(${ifink_main_lib} PRIVATE IFINK_WAKE_TIMING_TEST=1)
    if(PROJECT_VER MATCHES "^0[.]2[.]1-beta-r1t[456]$")
        target_compile_definitions(${ifink_main_lib} PRIVATE IFINK_WAKE_TONE_TEST=1)
    endif()
    if(PROJECT_VER STREQUAL "0.2.1-beta-r1t5")
        target_compile_definitions(${ifink_main_lib} PRIVATE IFINK_BANNER_LAYER_TEST=1)
    endif()
endif()

# 固件描述时间统一为 UTC，与概览页标识一致；保留已有编译缓存启动器。
# Compile app-description timestamps in UTC to match Overview; preserve any compiler-cache launcher.
idf_component_get_property(app_desc_lib esp_app_format COMPONENT_LIB)
get_target_property(app_desc_launcher ${app_desc_lib} C_COMPILER_LAUNCHER)
if(NOT app_desc_launcher)
    set(app_desc_launcher "")
endif()
set(app_desc_utc_launcher "${CMAKE_COMMAND}" -E env TZ=UTC)
if(app_desc_launcher)
    list(APPEND app_desc_utc_launcher ${app_desc_launcher})
endif()
set_property(TARGET ${app_desc_lib} PROPERTY C_COMPILER_LAUNCHER "${app_desc_utc_launcher}")
