# Release-only cross-compilation on the x64 Windows CI runner.
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE static)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_PLATFORM_TOOLSET v145)
set(VCPKG_BUILD_TYPE release)

if(DEFINED CURRENT_BUILDTREES_DIR)
    file(TO_NATIVE_PATH "${CURRENT_BUILDTREES_DIR}" source_root)
    set(VCPKG_C_FLAGS "/d1trimfile:\"${source_root}\"")
    set(VCPKG_CXX_FLAGS "${VCPKG_C_FLAGS}")
endif()
