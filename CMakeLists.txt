cmake_minimum_required(VERSION 3.21)
project(WeCrack VERSION 2.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

# ---- NETFXSDK: cor.h + mscoree.lib for the CLR metadata reader (service patch) ----
find_path(NETFX_INCLUDE NAMES cor.h HINTS
    "C:/Program Files (x86)/Windows Kits/NETFXSDK/4.8/Include/um"
    "C:/Program Files (x86)/Windows Kits/NETFXSDK/4.8.1/Include/um"
    "C:/Program Files (x86)/Windows Kits/NETFXSDK/4.7.2/Include/um")
find_library(NETFX_MSCOREE NAMES mscoree HINTS
    "C:/Program Files (x86)/Windows Kits/NETFXSDK/4.8/Lib/um/x64"
    "C:/Program Files (x86)/Windows Kits/NETFXSDK/4.8.1/Lib/um/x64"
    "C:/Program Files (x86)/Windows Kits/NETFXSDK/4.7.2/Lib/um/x64")
if(NOT NETFX_INCLUDE OR NOT NETFX_MSCOREE)
    message(FATAL_ERROR "NETFXSDK (cor.h / mscoree.lib) not found - install the .NET Framework SDK component in the VS installer")
endif()

# All first-party source and bundled third-party libraries live under WeCrack/.
set(SRC   WeCrack)
set(IMGUI WeCrack/vendor/imgui-1.91.9b)

# ---- Version drift guard: fail the build if the WeCrack version disagrees across the binary,
#      the bundled patch set, and patches.json. Runs before anything compiles. ----
add_custom_target(version_guard
    COMMAND ${CMAKE_COMMAND} -DWC_ROOT=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/cmake/check_version.cmake
    COMMENT "Checking WeCrack version consistency (binary / bundled / feed)")

# ---- WeCrack engine (UI-agnostic) ----
file(GLOB CORE_SRC CONFIGURE_DEPENDS ${SRC}/core/*.cpp)
list(FILTER CORE_SRC EXCLUDE REGEX "selftest\\.cpp$")
add_library(core STATIC ${CORE_SRC})
add_dependencies(core version_guard)
target_include_directories(core PUBLIC ${SRC}/core ${SRC}/vendor PRIVATE "${NETFX_INCLUDE}")
target_compile_definitions(core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_link_libraries(core PUBLIC bcrypt winhttp ole32 shell32 advapi32 "${NETFX_MSCOREE}")

# Console harness that validates the engine against the live install (non-destructive).
add_executable(core_selftest ${SRC}/core/selftest.cpp)
target_link_libraries(core_selftest PRIVATE core)

# ---- UI ----
add_library(ui STATIC
    ${SRC}/menu.cpp ${SRC}/menu.h ${SRC}/session.cpp ${SRC}/session.h ${SRC}/icons.cpp ${SRC}/icons.h
    ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp
    ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp)
target_include_directories(ui PUBLIC ${SRC} ${IMGUI})
target_link_libraries(ui PUBLIC core)

add_executable(WeCrackUI WIN32 ${SRC}/main.cpp ${SRC}/assets.rc
    ${IMGUI}/backends/imgui_impl_win32.cpp ${IMGUI}/backends/imgui_impl_dx11.cpp)
target_include_directories(WeCrackUI PRIVATE ${IMGUI}/backends ${SRC}/assets)
target_compile_definitions(WeCrackUI PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(WeCrackUI PRIVATE ui d3d11 dxgi d3dcompiler dwmapi windowscodecs ole32)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT WeCrackUI)

# Standalone single-exe product -> Build/WeCrack.exe (matches the original repo layout).
install(PROGRAMS "$<TARGET_FILE:WeCrackUI>" DESTINATION Build RENAME WeCrack.exe)
