# SPDX-License-Identifier: MPL-2.0
# Ison's VST3 and Audio Unit (v2): clap-wrapper's, each with Ison.clap inside its bundle (Contents/PlugIns), so
# each one stands alone. plugin/build_plugins.sh runs this with ISON_CLAP set to the built Ison.clap.
cmake_minimum_required(VERSION 3.21)
set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0 CACHE STRING "")
project(IsonPlugins VERSION 1.1.0 LANGUAGES C CXX OBJC OBJCXX)
# the VST3 SDK builds as C++17, Apple's AudioUnitSDK as C++20: build_plugins.sh configures one build of each
set(ISON_FORMAT "vst3" CACHE STRING "vst3 or auv2")
if (ISON_FORMAT STREQUAL "auv2")
    set(CMAKE_CXX_STANDARD 20)
else()
    set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(DEPS "${CMAKE_CURRENT_LIST_DIR}/../deps")
set(CLAP_SDK_ROOT "${DEPS}/clap" CACHE PATH "")
set(VST3_SDK_ROOT "${DEPS}/vst3sdk" CACHE PATH "")
set(AUDIOUNIT_SDK_ROOT "${DEPS}/AudioUnitSDK" CACHE PATH "")
set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES OFF CACHE BOOL "")
add_subdirectory("${DEPS}/clap-wrapper" clap-wrapper)

if (NOT ISON_CLAP)
    message(FATAL_ERROR "set ISON_CLAP to the built Ison.clap")
endif()

if (ISON_FORMAT STREQUAL "vst3")
add_library(ison_vst3 MODULE)
target_add_vst3_wrapper(
    TARGET ison_vst3
    OUTPUT_NAME "Ison"
    BUNDLE_IDENTIFIER "com.akashictrancemachines.ison.vst3"
    BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOS_EMBEDDED_CLAP_LOCATION "${ISON_CLAP}"
)
endif()

if (ISON_FORMAT STREQUAL "auv2")
add_library(ison_auv2 MODULE)
target_add_auv2_wrapper(
    TARGET ison_auv2
    OUTPUT_NAME "Ison"
    BUNDLE_IDENTIFIER "com.akashictrancemachines.ison.component"
    BUNDLE_VERSION "${PROJECT_VERSION}"
    INSTRUMENT_TYPE "aumu"
    MANUFACTURER_NAME "Akashic Trance Machines"
    MANUFACTURER_CODE "AkTM"
    SUBTYPE_CODE "Ison"
    CLAP_TARGET_FOR_CONFIG ""
    PREFER_CMAKE_AUV2_CONFIGURATION TRUE
    MACOS_EMBEDDED_CLAP_LOCATION "${ISON_CLAP}"
)
endif()
