# FindArena.cmake
#
# Locates the LUCID Vision Labs Arena SDK (used to capture from LUCID GigE /
# GenICam cameras). Arena does not ship a CMake config file, so this module
# searches the standard install locations.
#
# The Arena C++ API depends on GenICam. LUCID ships the GenICam runtime libs
# (GCBase / GenApi / ...) built for the VC140 toolset with a hardcoded compiler
# tag, and the GenICam headers auto-link them via `#pragma comment(lib, ...)`.
# So we only need to link Arena + Save explicitly and put the GenICam lib
# directory on the link search path. Because the shipped libs are VC140 while
# FicTrac builds with a newer MSVC toolset (ABI-compatible), we also define
# GENICAM_USER_ACCEPTS_ANY_COMPILER to silence GenICam's compiler check. This
# mirrors LUCID's own example property sheet (cpp_examples.props).
#
# Hints (any of these are honoured if set):
#   - Arena_ROOT (cache var or env, recommended; CMake 3.12+ uses it
#     automatically as a search prefix)
#   - ARENA_ROOT (cache var or env, alias)
#   - ARENA_DIR  (cache var or env, alias)
#
# Result variables:
#   Arena_FOUND        - true if SDK was found
#   Arena_INCLUDE_DIRS - header search paths
#   Arena_LIBRARIES    - libraries to link
#   Arena_LIBRARY_DIRS - extra library search paths (GenICam auto-link libs)
#
# Imported target:
#   Arena::Arena

set(_arena_hints
    ${Arena_ROOT}
    ${ARENA_ROOT}
    ${ARENA_DIR}
    $ENV{Arena_ROOT}
    $ENV{ARENA_ROOT}
    $ENV{ARENA_DIR})
list(REMOVE_ITEM _arena_hints "")

if(WIN32)
    set(_arena_default_paths
        "C:/Program Files/Lucid Vision Labs/Arena SDK")
    set(_arena_lib_suffixes  lib64/Arena lib/Arena lib64 lib)
    set(_arena_arena_names   Arena_v140)
    set(_arena_save_names    Save_v140)
    set(_arena_genicam_libsubdir "GenICam/library/CPP/lib/Win64_x64")
else()
    file(GLOB _arena_default_paths LIST_DIRECTORIES true
        /opt/ArenaSDK*
        /opt/ArenaSDK/ArenaSDK*)
    list(APPEND _arena_default_paths /usr/local /usr)
    set(_arena_lib_suffixes  lib64 lib)
    set(_arena_arena_names   arena)
    set(_arena_save_names    save)
    set(_arena_genicam_libsubdir "GenICam/library/lib/Linux64_x64")
endif()

# Locate the SDK by finding the umbrella header. include/Arena/ArenaApi.h is the
# main C++ entry point; the found include dir is <root>/include.
find_path(Arena_INCLUDE_DIR
    NAMES Arena/ArenaApi.h
    HINTS ${_arena_hints}
    PATHS ${_arena_default_paths}
    PATH_SUFFIXES include)

if(Arena_INCLUDE_DIR)
    get_filename_component(_arena_root "${Arena_INCLUDE_DIR}" DIRECTORY)
endif()

find_library(Arena_LIBRARY
    NAMES ${_arena_arena_names}
    HINTS ${_arena_hints} ${_arena_root}
    PATHS ${_arena_default_paths}
    PATH_SUFFIXES ${_arena_lib_suffixes})

find_library(Arena_SAVE_LIBRARY
    NAMES ${_arena_save_names}
    HINTS ${_arena_hints} ${_arena_root}
    PATHS ${_arena_default_paths}
    PATH_SUFFIXES ${_arena_lib_suffixes})

# Assemble include dirs: Arena headers + the GenTL/Save headers they pull in,
# plus the GenICam C++ include tree.
if(Arena_INCLUDE_DIR)
    set(Arena_INCLUDE_DIRS
        "${Arena_INCLUDE_DIR}/Arena"
        "${Arena_INCLUDE_DIR}/GenTL"
        "${Arena_INCLUDE_DIR}/Save"
        "${_arena_root}/GenICam/library/CPP/include")
    list(REMOVE_DUPLICATES Arena_INCLUDE_DIRS)
endif()

# GenICam runtime libs are auto-linked via pragma; expose their directory.
if(_arena_root)
    set(Arena_LIBRARY_DIRS "${_arena_root}/${_arena_genicam_libsubdir}")
endif()

set(Arena_LIBRARIES "${Arena_LIBRARY}")
if(Arena_SAVE_LIBRARY)
    list(APPEND Arena_LIBRARIES "${Arena_SAVE_LIBRARY}")
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Arena
    REQUIRED_VARS Arena_LIBRARY Arena_INCLUDE_DIR)

if(Arena_FOUND AND NOT TARGET Arena::Arena)
    add_library(Arena::Arena INTERFACE IMPORTED)
    set_target_properties(Arena::Arena PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${Arena_INCLUDE_DIRS}"
        INTERFACE_LINK_LIBRARIES      "${Arena_LIBRARIES}"
        INTERFACE_COMPILE_DEFINITIONS "GENICAM_USER_ACCEPTS_ANY_COMPILER")
    if(Arena_LIBRARY_DIRS)
        set_property(TARGET Arena::Arena PROPERTY
            INTERFACE_LINK_DIRECTORIES "${Arena_LIBRARY_DIRS}")
    endif()
endif()

mark_as_advanced(Arena_INCLUDE_DIR Arena_LIBRARY Arena_SAVE_LIBRARY)
