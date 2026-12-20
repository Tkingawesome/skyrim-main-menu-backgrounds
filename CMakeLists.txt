cmake_minimum_required(VERSION 3.24)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" MMB_VERSION LIMIT_COUNT 1)
project(MainMenuBackgrounds VERSION ${MMB_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# CommonLibSSE-NG (GPL-3.0-or-later), as a git submodule. Skyrim SE and AE only.
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/CommonLibSSE CommonLibSSE EXCLUDE_FROM_ALL)
include(extern/CommonLibSSE/cmake/CommonLibSSE.cmake)  # add_commonlibsse_plugin()

add_commonlibsse_plugin(${PROJECT_NAME}
	NAME "MainMenuBackgrounds"
	AUTHOR "Tkingawesome"
	SOURCES
		src/main.cpp
		src/Win32.cpp
)

target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
# Win32.cpp includes <windows.h>, <d3d11.h> and <wincodec.h> directly; keep it out of the CommonLib header.
set_source_files_properties(src/Win32.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

# Windows headers arrive through CommonLib; keep their min/max macros away from std::min/std::max.
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(${PROJECT_NAME} PRIVATE windowscodecs ole32 uuid)

if(MSVC)
	target_compile_options(${PROJECT_NAME} PRIVATE /W4 /permissive- /utf-8 /Zc:preprocessor)
	target_link_options(${PROJECT_NAME} PRIVATE /DEBUG:FULL /OPT:REF /OPT:ICF)
endif()
