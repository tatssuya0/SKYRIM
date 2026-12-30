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
include(${commonlib_SOURCE_DIR}/cmake/CommonLibSSE.cmake)

add_commonlibsse_plugin(SKConsole SOURCES src/main.cpp)
target_compile_features(SKConsole PRIVATE cxx_std_23)
target_precompile_headers(SKConsole PRIVATE src/pch.h)
