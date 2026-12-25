# Build-time version drift guard.
#
# The WeCrack version is written in three places that MUST agree:
#   - kAppVersion    in WeCrack/core/crack_service.cpp  (what the built binary reports it is)
#   - weCrackVersion in WeCrack/core/patches.cpp        (bundled fallback patch set)
#   - weCrackVersion in patches.json                    (the GitHub feed copy)
#
# update_available() compares the feed's weCrackVersion against the binary's kAppVersion to decide
# whether to show an "update available" notice. If these drift, that notice lies (a real update is
# never announced, or every install is nagged about a version that does not exist). This runs before
# the engine compiles and fails the build on any mismatch, so a drifted binary can never ship.

if(NOT DEFINED WC_ROOT)
    message(FATAL_ERROR "check_version.cmake: WC_ROOT not set")
endif()

function(_wc_extract file regex outvar)
    if(NOT EXISTS "${file}")
        message(FATAL_ERROR "version guard: missing ${file}")
    endif()
    file(READ "${file}" _content)
    string(REGEX MATCH "${regex}" _m "${_content}")
    if(NOT _m)
        message(FATAL_ERROR "version guard: no version string found in ${file}")
    endif()
    set(${outvar} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

_wc_extract("${WC_ROOT}/WeCrack/core/crack_service.cpp" "kAppVersion *= *\"([^\"]+)\"" BIN_VER)
_wc_extract("${WC_ROOT}/WeCrack/core/patches.cpp"       "\"weCrackVersion\" *: *\"([^\"]+)\"" BUNDLED_VER)
_wc_extract("${WC_ROOT}/patches.json"                   "\"weCrackVersion\" *: *\"([^\"]+)\"" FEED_VER)

if(NOT (BIN_VER STREQUAL BUNDLED_VER AND BIN_VER STREQUAL FEED_VER))
    message(FATAL_ERROR
        "WeCrack version drift - bump all three to the same value before building:\n"
        "  kAppVersion    (WeCrack/core/crack_service.cpp) = ${BIN_VER}\n"
        "  weCrackVersion (WeCrack/core/patches.cpp)       = ${BUNDLED_VER}\n"
        "  weCrackVersion (patches.json)                   = ${FEED_VER}")
endif()

message(STATUS "WeCrack version guard OK: ${BIN_VER} (binary == bundled == feed)")
