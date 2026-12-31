cmake_minimum_required(VERSION 3.24)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(SKConsole VERSION 1.0.0 LANGUAGES CXX)

set(BUILD_TESTS OFF)
set(ENABLE_SKYRIM_VR OFF)
include(FetchContent)
FetchContent_Declare(commonlib
	GIT_REPOSITORY https://github.com/CharmedBaryon/CommonLibSSE-NG
	GIT_TAG b93280e832f263dbef44e44cbe2936622a02f91a)
FetchContent_MakeAvailable(commonlib)
# Header-only API of SKSE Menu Framework (LGPL-2.1).
FetchContent_Declare(menuframework
	GIT_REPOSITORY https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API
	GIT_TAG 1dcb70179076aae4ab626f43c5baab2735ca5877)
FetchContent_MakeAvailable(menuframework)
include(${commonlib_SOURCE_DIR}/cmake/CommonLibSSE.cmake)

add_commonlibsse_plugin(SKConsole SOURCES src/main.cpp)
target_compile_features(SKConsole PRIVATE cxx_std_23)
target_precompile_headers(SKConsole PRIVATE src/pch.h)
target_include_directories(SKConsole SYSTEM PRIVATE ${menuframework_SOURCE_DIR})
target_compile_definitions(SKConsole PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _SILENCE_ALL_CXX17_DEPRECATION_WARNINGS)
