# CMake build file list for OpenAL

cmake_minimum_required(VERSION 3.13...3.31)
enable_testing()

if(POLICY CMP0219)
    # CMP0219: macro() invocations preserve backslashes in arguments.
    # CMake 4.4+ prefers to preserve backslashes through macro() invocations,
    # where this policy was added, but as long as we support earlier versions
    # of CMake, this can't be set to NEW since there's no way to compensate for
    # backslashes in those earlier versions without adversely affecting newer
    # versions.
    cmake_policy(SET CMP0219 OLD)
endif()

if(APPLE)
    # The workaround for try_compile failing with code signing
    # since cmake-3.18.2, not required
    set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
        ${CMAKE_TRY_COMPILE_PLATFORM_VARIABLES}
        "CMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED"
        "CMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED")
    set(CMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED NO)
    set(CMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    # Fix compile failure with armv7 deployment target >= 11.0, xcode clang
    # will report:
    # error: invalid iOS deployment version '--target=armv7-apple-ios13.6',
    # iOS 10 is the maximum deployment target for 32-bit targets
    # If CMAKE_OSX_DEPLOYMENT_TARGET is not defined, cmake will choose latest
    # deployment target
    if("${CMAKE_OSX_ARCHITECTURES}" MATCHES ".*armv7.*")
        if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET
            OR NOT CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "11.0")
            message(STATUS "Forcing iOS deployment target to 10.0 for armv7")
            set(CMAKE_OSX_DEPLOYMENT_TARGET "10.0" CACHE STRING "Minimum OS X deployment version"
                FORCE)
        endif()
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
    set(ALSOFT_UWP TRUE)
endif()

# Don't mistake macOS for unix
if(UNIX AND NOT ANDROID AND NOT APPLE AND NOT RISCOS AND NOT HAIKU)
  set(UNIX_ELF ON)
else()
  set(UNIX_ELF OFF)
endif()

project(OpenAL
    VERSION 1.25.2
    LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING
        "Choose the type of build, options are: Debug Release RelWithDebInfo MinSizeRel."
        FORCE)
endif()
if(NOT CMAKE_DEBUG_POSTFIX)
    set(CMAKE_DEBUG_POSTFIX "" CACHE STRING
        "Library postfix for debug builds. Normally left blank."
        FORCE)
endif()

set(ALSOFT_STD_VERSION_PROPS
    # Require C++20.
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED TRUE
    # Prefer C17, but support earlier when necessary.
    C_STANDARD 17)

set(CMAKE_MODULE_PATH "${OpenAL_SOURCE_DIR}/cmake")

include(CheckFunctionExists)
include(CheckLibraryExists)
include(CheckIncludeFile)
include(CheckIncludeFiles)
include(CheckSymbolExists)
include(CheckCCompilerFlag)
include(CheckCXXCompilerFlag)
include(CheckCSourceCompiles)
include(CheckCXXSourceCompiles)
include(CheckCXXSymbolExists)
include(CheckLinkerFlag)
include(CheckStructHasMember)
include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

set(THREADS_PREFER_PTHREAD_FLAG TRUE)
find_package(Threads)
find_package(PkgConfig)
find_package(SDL3 QUIET)

option(ALSOFT_DLOPEN  "Check for the dlopen API for loading optional libs"  ON)
option(ALSOFT_DLOPEN_NOTES  "Record dlopen dependencies in .note.dlopen section"  ${UNIX_ELF})

option(ALSOFT_WERROR  "Treat compile warnings as errors"      OFF)

option(ALSOFT_UTILS "Build utility programs"  ON)
option(ALSOFT_NO_CONFIG_UTIL "Disable building the alsoft-config utility" OFF)

option(ALSOFT_EXAMPLES  "Build example programs"  ON)
option(ALSOFT_TESTS "Build test programs"  OFF)

option(ALSOFT_INSTALL "Install main library" ON)
option(ALSOFT_INSTALL_CONFIG "Install alsoft.conf sample configuration file" ON)
option(ALSOFT_INSTALL_HRTF_DATA "Install HRTF data files" ON)
option(ALSOFT_INSTALL_AMBDEC_PRESETS "Install AmbDec preset files" ON)
option(ALSOFT_INSTALL_EXAMPLES "Install example programs (alplay, alstream, ...)" ON)
option(ALSOFT_INSTALL_UTILS "Install utility programs (openal-info, alsoft-config, ...)" ON)
option(ALSOFT_UPDATE_BUILD_VERSION "Update git build version info" ON)

option(ALSOFT_EAX "Enable legacy EAX extensions" ${WIN32})

option(ALSOFT_SEARCH_INSTALL_DATADIR "Search the installation data directory" OFF)
if(ALSOFT_SEARCH_INSTALL_DATADIR)
    set(ALSOFT_INSTALL_DATADIR ${CMAKE_INSTALL_FULL_DATADIR})
endif()

if(DEFINED SHARE_INSTALL_DIR)
    message(WARNING "SHARE_INSTALL_DIR is deprecated.  Use the variables provided by the GNUInstallDirs module instead")
    set(CMAKE_INSTALL_DATADIR "${SHARE_INSTALL_DIR}")
endif()

if(DEFINED LIB_SUFFIX)
    message(WARNING "LIB_SUFFIX is deprecated.  Use the variables provided by the GNUInstallDirs module instead")
endif()
if(DEFINED ALSOFT_CONFIG)
    message(WARNING "ALSOFT_CONFIG is deprecated. Use ALSOFT_INSTALL_CONFIG instead")
endif()
if(DEFINED ALSOFT_HRTF_DEFS)
    message(WARNING "ALSOFT_HRTF_DEFS is deprecated. Use ALSOFT_INSTALL_HRTF_DATA instead")
endif()
if(DEFINED ALSOFT_AMBDEC_PRESETS)
    message(WARNING "ALSOFT_AMBDEC_PRESETS is deprecated. Use ALSOFT_INSTALL_AMBDEC_PRESETS instead")
endif()

if(MSVC)
    option(FORCE_STATIC_VCRT "Force /MT for static VC runtimes" OFF)
    if(FORCE_STATIC_VCRT)
        if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.15)
            set(ALSOFT_STD_VERSION_PROPS ${ALSOFT_STD_VERSION_PROPS}
                MSVC_RUNTIME_LIBRARY MultiThreaded$<$<CONFIG:Debug>:Debug>)
        else()
            foreach(flag_var
                CMAKE_C_FLAGS CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELEASE
                CMAKE_C_FLAGS_MINSIZEREL CMAKE_C_FLAGS_RELWITHDEBINFO
                CMAKE_CXX_FLAGS CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELEASE
                CMAKE_CXX_FLAGS_MINSIZEREL CMAKE_CXX_FLAGS_RELWITHDEBINFO)
                if(${flag_var} MATCHES "/MD")
                    string(REGEX REPLACE "/MD" "/MT" ${flag_var} "${${flag_var}}")
                endif()
            endforeach(flag_var)
        endif()
    endif()
endif()

if(WIN32 AND MINGW AND CMAKE_SIZEOF_VOID_P MATCHES "4")
    # HACK: 32-bit MinGW defines __STDCPP_DEFAULT_NEW_ALIGNMENT__ to 16, while
    # its default operator new relies on the system/Windows malloc that only
    # guarantees 8-byte alignment, leading to structs that need 16-byte
    # alignment being misaligned. This switch overrides that to assume only
    # 8-byte alignment from the default operator new.
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-faligned-new=8>")
endif()

# Setting ALSOFT_STL_HARDENING=None disables/minimizes STL hardening, doing
# only checks required by the standard (or can't be disabled at all). Should
# really only be used where maximum performance is critical and the extra
# safety can be sacrificed.
#
# ALSOFT_STL_HARDENING=Performance enables some STL hardening, checking for more
# significant issues that can also be done "fast", that's easier to optimize
# away when unneeded and/or not become a bottleneck. This is generally
# considered fine for production use, and is the default here.
#
# ALSOFT_STL_HARDENING=Debug enables even more STL hardening, which has a much
# higher runtime cost for less benefit. It's not intended for production use.
set(ALSOFT_STL_HARDENING "Performance" CACHE STRING
    "Specifies the level of C++ STL hardening. None, Performance, Debug")
if(ALSOFT_STL_HARDENING STREQUAL "Default")
    message(NOTICE "STL hardening option \"${ALSOFT_STL_HARDENING}\" deprecated, please set \"Performance\"")
    set(ALSOFT_STL_HARDENING "Performance" CACHE STRING
        "Specifies the level of C++ STL hardening. None, Performance, Debug" FORCE)
endif()

check_cxx_symbol_exists(__GLIBCXX__ "version" HAVE_LIBSTDCXX)
check_cxx_symbol_exists(_LIBCPP_VERSION "version" HAVE_LIBCXX)
check_cxx_symbol_exists(_MSVC_STL_UPDATE "version" HAVE_MSSTL)
set(HARDENING_LEVEL "Default")
if(NOT (ALSOFT_STL_HARDENING STREQUAL ""))
    if(HAVE_LIBSTDCXX)
        if(ALSOFT_STL_HARDENING STREQUAL "Debug")
            add_compile_definitions("_GLIBCXX_DEBUG=1")
            set(HARDENING_LEVEL "Debug")
        elseif(ALSOFT_STL_HARDENING STREQUAL "None")
            # TODO: Not sure how to fully disable STL hardening with libstdc++,
            # aside from not defining anything and using the compiler's
            # default. _GLIBCXX_NO_ASSERTIONS can explicitly disable the
            # hardening assertions, but not all STL debugging functionality.
            add_compile_definitions("_GLIBCXX_NO_ASSERTIONS=1")
            set(HARDENING_LEVEL "None")
        else()
            if(NOT (ALSOFT_STL_HARDENING STREQUAL "Performance"))
                message(NOTICE "Unsupported STL hardening option \"${ALSOFT_STL_HARDENING}\", using Performance")
            endif()
            add_compile_definitions("_GLIBCXX_ASSERTIONS=1")
            set(HARDENING_LEVEL "Performance")
        endif()
    elseif(HAVE_LIBCXX)
        if(ALSOFT_STL_HARDENING STREQUAL "Debug")
            add_compile_definitions("_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG")
            set(HARDENING_LEVEL "Debug")
        elseif(ALSOFT_STL_HARDENING STREQUAL "None")
            add_compile_definitions("_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_NONE")
            set(HARDENING_LEVEL "None")
        else()
            if(NOT (ALSOFT_STL_HARDENING STREQUAL "Performance"))
                message(NOTICE "Unsupported STL hardening option \"${ALSOFT_STL_HARDENING}\", using Performance")
            endif()
            add_compile_definitions("_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST")
            set(HARDENING_LEVEL "Performance")
        endif()
    elseif(HAVE_MSSTL)
        # MSVC doesn't seem to have anything more than an on/off switch for STL
        # hardening, so Debug and Performance are the same here.
        if(ALSOFT_STL_HARDENING STREQUAL "Debug")
            add_compile_definitions("_MSVC_STL_HARDENING=1")
            set(HARDENING_LEVEL "Enabled")
        elseif(ALSOFT_STL_HARDENING STREQUAL "None")
            add_compile_definitions("_MSVC_STL_HARDENING=0")
            set(HARDENING_LEVEL "None")
        else()
            if(NOT (ALSOFT_STL_HARDENING STREQUAL "Performance"))
                message(NOTICE "Unsupported STL hardening option \"${ALSOFT_STL_HARDENING}\", using Performance")
            endif()
            add_compile_definitions("_MSVC_STL_HARDENING=1")
            set(HARDENING_LEVEL "Enabled")
        endif()
    endif()
endif()

# Work out whether C++20 modules are supported. Currently only works with CMake
# 3.28+ and the Ninja or VS 17 2022 generator, along with GCC 15+, Clang 17+,
# or MSVC 14.34+. Unfortunately CMake doesn't provide any check to tell whether
# it supports modules with the given generator and compiler, so we have to do a
# check ourselves (which is far less inclusive and more pessimistic than what
# it can actually do, especially as CMake continues to update and improve).
if((CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19.52)
    OR (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 17.0))
    # MSVC 19.44 has too many failures to be worth working around, while 19.52
    # works a little better. GCC 16 also results in a number of compile errors.
    option(ALSOFT_ENABLE_MODULES "Enable use of C++20 modules when supported" OFF)
else()
    option(ALSOFT_ENABLE_MODULES "Enable use of C++20 modules when supported" ON)
endif()

set(HAVE_AUTO_IMPORT_STD FALSE)
if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5 AND CMAKE_GENERATOR STREQUAL "Ninja"
    AND ((CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 19.1)
        OR (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 15.0)
        OR (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 14.36)))
    set(HAVE_AUTO_IMPORT_STD TRUE)
endif()

set(GENERATOR_SUPPORTS_MODULES FALSE)
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
    if(CMAKE_GENERATOR STREQUAL "Ninja" OR CMAKE_GENERATOR STREQUAL "Ninja Multi-Config")
        set(GENERATOR_SUPPORTS_MODULES TRUE)
    # Only MSVC 14.34+ is supported with the Visual Studio generators
    elseif((CMAKE_GENERATOR STREQUAL "Visual Studio 17 2022"
            OR CMAKE_GENERATOR STREQUAL "Visual Studio 18 2026")
        AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC"
        AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 14.34)
        set(GENERATOR_SUPPORTS_MODULES TRUE)
    endif()
endif()

set(COMPILER_SUPPORTS_MODULES FALSE)
if((CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 17.0)
    OR (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 15.0)
    OR (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 14.34))
    set(COMPILER_SUPPORTS_MODULES TRUE)
endif()


macro(parse_json_array JSON_STRING MEMBER OUTVAR)
    string(JSON JSON_ARG_ARRAY ERROR_VARIABLE PARSE_ERROR GET "${JSON_STRING}" "${MEMBER}")
    if(NOT PARSE_ERROR)
        string(JSON JSON_ARG_ARRAY_LEN ERROR_VARIABLE PARSE_ERROR LENGTH "${JSON_ARG_ARRAY}")
    endif()
    if(PARSE_ERROR)
        message(WARNING "Failed to get ${MEMBER} JSON array")
        return()
    endif()

    set(COUNTER 0)
    while(${COUNTER} LESS ${JSON_ARG_ARRAY_LEN})
        string(JSON CURRENT_ARG GET "${JSON_ARG_ARRAY}" ${COUNTER})
        if(CURRENT_ARG)
            list(APPEND ${OUTVAR} "${CURRENT_ARG}")
        endif()
        math(EXPR COUNTER "${COUNTER}+1")
    endwhile()

    unset(CURRENT_ARG)
    unset(COUNTER)
    unset(JSON_ARG_ARRAY_LEN)
    unset(JSON_ARG_ARRAY)
endmacro()

macro(get_sub_index JSON_STRING ERROR_OUT MEMBER SUBMEMBER MATCHSTR OUTVAR)
    set(${OUTVAR} "NOTFOUND")

    string(JSON JSON_ARG_ARRAY ERROR_VARIABLE PARSE_ERROR GET "${JSON_STRING}" "${MEMBER}")
    if(NOT PARSE_ERROR)
        string(JSON JSON_ARG_ARRAY_LEN ERROR_VARIABLE PARSE_ERROR LENGTH "${JSON_ARG_ARRAY}")
    endif()
    set(${ERROR_OUT} ${PARSE_ERROR})
    if(PARSE_ERROR)
        message(WARNING "Failed to get ${MEMBER} JSON array")
        return()
    endif()

    set(COUNTER 0)
    while(${COUNTER} LESS ${JSON_ARG_ARRAY_LEN} AND NOT ${OUTVAR})
        string(JSON CURRENT_ARG GET "${JSON_ARG_ARRAY}" ${COUNTER})
        if(CURRENT_ARG)
            string(JSON CURRENT_NAME GET "${CURRENT_ARG}" "${SUBMEMBER}")
            if(CURRENT_NAME STREQUAL "${MATCHSTR}")
                set(${OUTVAR} ${COUNTER})
            endif()
            unset(CURRENT_NAME)
        endif()
        math(EXPR COUNTER "${COUNTER}+1")
    endwhile()

    unset(CURRENT_ARG)
    unset(COUNTER)
    unset(JSON_ARG_ARRAY_LEN)
    unset(JSON_ARG_ARRAY)
endmacro()

set(STD_MODULE_FILENAME )
set(STD_MODULE_COMPILE_OPTIONS )
# Don't look for the system std module if CMake is handling it for us.
if(ALSOFT_ENABLE_MODULES AND NOT HAVE_AUTO_IMPORT_STD)
    if(HAVE_MSSTL)
        if(DEFINED ENV{VCToolsInstallDir})
            file(TO_CMAKE_PATH "$ENV{VCToolsInstallDir}/modules/std.ixx" STD_MODULE_FILENAME)
            if(NOT EXISTS "${STD_MODULE_FILENAME}")
                message(STATUS "Could not find ${STD_MODULE_FILENAME}: skipping std module")
                set(STD_MODULE_FILENAME )
            endif()
        else()
            message(STATUS "VCToolsInstallDir not set: skipping std module")
        endif()
    elseif((HAVE_LIBSTDCXX OR HAVE_LIBCXX)
        AND (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU"))
        if(HAVE_LIBSTDCXX)
            set(MODULES_JSON_FILENAME libstdc++.modules.json)
        else()
            set(MODULES_JSON_FILENAME libc++.modules.json)
        endif()
        execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=${MODULES_JSON_FILENAME}
            RESULT_VARIABLE GOT_STD_MODULES_JSON
            OUTPUT_VARIABLE STD_MODULES_JSON_FILE
            OUTPUT_STRIP_TRAILING_WHITESPACE)
        file(TO_CMAKE_PATH "${STD_MODULES_JSON_FILE}" STD_MODULES_JSON_FILE)

        if(NOT GOT_STD_MODULES_JSON STREQUAL "0")
            message(WARNING "'${CMAKE_CXX_COMPILER} -print-file-name=${MODULES_JSON_FILENAME}' returned error '${GOT_STD_MODULES_JSON}': skipping std module")
        elseif(NOT EXISTS "${STD_MODULES_JSON_FILE}")
            message(WARNING "${STD_MODULES_JSON_FILE} not found: skipping std module")
        else()
            file(READ "${STD_MODULES_JSON_FILE}" JSON_STRING)

            get_sub_index("${JSON_STRING}" PARSE_ERROR "modules" "logical-name" "std"
                STD_MODULE_IDX)
            if(NOT PARSE_ERROR)
                string(JSON STD_MODULE_STRUCT ERROR_VARIABLE PARSE_ERROR GET "${JSON_STRING}"
                    "modules" ${STD_MODULE_IDX})
            endif()
            if(NOT PARSE_ERROR)
                string(JSON STD_MODULE_FILENAME ERROR_VARIABLE PARSE_ERROR GET
                    "${STD_MODULE_STRUCT}" "source-path")
            endif()
            if(PARSE_ERROR)
                set(STD_MODULE_FILENAME )
                message(WARNING "Failed to parse ${MODULES_JSON_FILENAME} for source-path:
${JSON_STRING}")
            elseif(NOT IS_ABSOLUTE ${STD_MODULE_FILENAME})
                # If source-path specifies a relative filename, it's relative
                # to the json file path.
                string(REPLACE "${MODULES_JSON_FILENAME}$$" "${STD_MODULE_FILENAME}"
                    STD_MODULE_FILENAME "${STD_MODULES_JSON_FILE}")
            endif()
            file(TO_CMAKE_PATH "${STD_MODULE_FILENAME}" STD_MODULE_FILENAME)

            string(JSON JSON_ARG_STRING ERROR_VARIABLE PARSE_ERROR GET "${STD_MODULE_STRUCT}"
                "local-arguments")
            if(NOT PARSE_ERROR)
                parse_json_array("${JSON_ARG_STRING}" "system-include-directories" SYSDIRS)
                foreach(DIR IN LISTS SYSDIRS)
                    file(TO_CMAKE_PATH "${DIR}" DIR)
                    if(NOT IS_ABSOLUTE ${DIR})
                        string(REPLACE "${MODULES_JSON_FILENAME}$$" "${DIR}" DIR
                            "${STD_MODULES_JSON_FILE}")
                    endif()
                    cmake_path(NATIVE_PATH DIR NORMALIZE NATIVEDIR)
                    list(APPEND STD_MODULE_COMPILE_OPTIONS -isystem "${NATIVEDIR}")
                endforeach()
                unset(NATIVEDIR)
                unset(SYSDIRS)
            endif()
            unset(JSON_ARG_STRING)
            unset(STD_MODULE_STRUCT)
            unset(STD_MODULE_IDX)
            unset(JSON_STRING)
        endif()
    endif()
endif()
if(STD_MODULE_FILENAME)
    file(TO_CMAKE_PATH "${STD_MODULE_FILENAME}" STD_MODULE_FILENAME)
    message(STATUS "Found std module: ${STD_MODULE_FILENAME}")
endif()


set(HAVE_CXXMODULES FALSE)
if(NOT ALSOFT_ENABLE_MODULES)
    message(STATUS "C++20 modules disabled")
elseif(NOT GENERATOR_SUPPORTS_MODULES)
    message(NOTICE "C++20 modules not supported with ${CMAKE_GENERATOR} on CMake ${CMAKE_VERSION}")
elseif(NOT COMPILER_SUPPORTS_MODULES)
    message(NOTICE "C++20 modules not supported with ${CMAKE_CXX_COMPILER_ID} compiler v${CMAKE_CXX_COMPILER_VERSION}")
elseif(NOT STD_MODULE_FILENAME AND NOT HAVE_AUTO_IMPORT_STD)
    message(NOTICE "C++20 modules not supported without the std module")
else()
    message(STATUS "C++20 modules enabled using ${CMAKE_CXX_COMPILER_ID} compiler v${CMAKE_CXX_COMPILER_VERSION} (CMake ${CMAKE_VERSION}, ${CMAKE_GENERATOR} generator)")
    set(HAVE_CXXMODULES TRUE)
endif()


add_subdirectory(fmt-11.2.0 EXCLUDE_FROM_ALL)


set(CPP_DEFS ) # C pre-processor, not C++
set(INC_PATHS )
set(C_FLAGS )
set(LINKER_FLAGS )
set(LINKER_FLAGS_DEBUG )
set(LINKER_FLAGS_RELEASE )
set(EXTRA_LIBS )

if(HAVE_LIBCXX)
    if((CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang"
            AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 17.0)
        OR (CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
            AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 20.0))
        check_cxx_compiler_flag(-Wfunction-effects HAVE_WFUNCTION_EFFECTS)
        if(HAVE_WFUNCTION_EFFECTS)
            list(APPEND C_FLAGS $<$<COMPILE_LANGUAGE:CXX>:-Wfunction-effects>)
        endif()
    endif()
endif()

if(WIN32)
    list(APPEND CPP_DEFS _WIN32 NOMINMAX WIN32_LEAN_AND_MEAN)
    if(MINGW)
        list(APPEND CPP_DEFS __USE_MINGW_ANSI_STDIO)
    endif()

    option(ALSOFT_BUILD_ROUTER  "Build the router (EXPERIMENTAL; creates OpenAL32.dll and soft_oal.dll)"  OFF)
    if(MINGW)
        option(ALSOFT_BUILD_IMPORT_LIB "Build an import .lib using dlltool (requires sed)" ON)
    endif()

    if(NOT ALSOFT_UWP)
        # Some systems may need NTDDI_VERSION defined to NTDDI_VISTA or later
        check_c_source_compiles("#define INITGUID
            #include <shlobj.h>
            #include <knownfolders.h>
            int main()
            {
                SHGetKnownFolderPath(&FOLDERID_RoamingAppData, KF_FLAG_DONT_UNEXPAND, NULL, NULL);
                return 0;
            }" HAVE_SHGETKNOWNFOLDERPATH_NO_NTDDI)
        if(NOT HAVE_SHGETKNOWNFOLDERPATH_NO_NTDDI)
            list(APPEND CPP_DEFS NTDDI_VERSION=NTDDI_VISTA)
        endif()
    endif()
elseif(APPLE)
    option(ALSOFT_OSX_FRAMEWORK "Build as macOS framework" OFF)
endif()


# QNX's gcc do not uses /usr/include and /usr/lib paths by default
if("${CMAKE_C_PLATFORM_ID}" STREQUAL "QNX")
    list(APPEND INC_PATHS /usr/include)
    list(APPEND LINKER_FLAGS -L/usr/lib)
endif()

# When the library is built for static linking, apps should define
# AL_LIBTYPE_STATIC when including the AL headers.
if(NOT LIBTYPE)
    set(LIBTYPE SHARED)
endif()

set(EXPORT_DECL "")


# Some systems may need libatomic for atomic functions to work
set(OLD_REQUIRED_LIBRARIES ${CMAKE_REQUIRED_LIBRARIES})
set(CMAKE_REQUIRED_LIBRARIES ${OLD_REQUIRED_LIBRARIES} atomic)
check_cxx_source_compiles("#include <atomic>
std::atomic<int> foo{0};
int main() { return foo.fetch_add(2); }"
HAVE_LIBATOMIC)
if(NOT HAVE_LIBATOMIC)
    set(CMAKE_REQUIRED_LIBRARIES ${OLD_REQUIRED_LIBRARIES})
else()
    list(APPEND EXTRA_LIBS atomic)
endif()
unset(OLD_REQUIRED_LIBRARIES)

if(ANDROID)
    # Include liblog for Android logging
    check_library_exists(log __android_log_print "" HAVE_LIBLOG)
    if(HAVE_LIBLOG)
        list(APPEND EXTRA_LIBS log)
        list(APPEND CMAKE_REQUIRED_LIBRARIES log)
    endif()
endif()

if(MSVC)
    # NOTE: _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR is temporary. When building on
    # VS 2022 17.10 or newer, but using an older runtime, mutexes can crash
    # when locked. Ideally the runtime should be updated on the system, but
    # until the update becomes more widespread, this helps avoid some pain
    # points.
    list(APPEND CPP_DEFS _CRT_SECURE_NO_WARNINGS _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
    check_cxx_compiler_flag(/permissive- HAVE_PERMISSIVE_SWITCH)
    if(HAVE_PERMISSIVE_SWITCH)
        list(APPEND C_FLAGS $<$<COMPILE_LANGUAGE:CXX>:/permissive->)
    endif()
    # C4116 - unnamed type definition in parentheses
    # C4127 - conditional expression is constant
    # C4324 - structure was padded due to alignment specifier
    # C4373 - virtual function overrides 'base_function', previous versions of
    #         the compiler did not override when parameters only differed by
    #         const/volatile qualifiers
    list(APPEND C_FLAGS /W4 /wd4116 /wd4127 /wd4324 /wd4373 /utf-8
        $<$<COMPILE_LANGUAGE:CXX>:/EHsc>)

    if(NOT DXSDK_DIR)
        string(REGEX REPLACE "\\\\" "/" DXSDK_DIR "$ENV{DXSDK_DIR}")
    else()
        string(REGEX REPLACE "\\\\" "/" DXSDK_DIR "${DXSDK_DIR}")
    endif()
    if(DXSDK_DIR)
        message(STATUS "Using DirectX SDK directory: ${DXSDK_DIR}")
    endif()
else()
    # FIXME: Should include -Winline, but GCC tries inlining too much with
    # fmtlib due to all the constexpr functions and template classes, spamming
    # a bunch of warnings that we can't do anything about. Until something like
    # feeble_inline gets implemented and used, or inline is ignored by default,
    # we'll have to ignore inline warning.
    # https://gcc.gnu.org/bugzilla/show_bug.cgi?id=93008
    list(APPEND C_FLAGS -Wunused -Wall -Wextra -Wshadow -Wconversion -Wcast-align -Wpedantic
        -Wformat -Wformat=2 $<$<COMPILE_LANGUAGE:CXX>:-Wold-style-cast -Wnon-virtual-dtor
            -Woverloaded-virtual>)

    check_c_compiler_flag(-Wtrampolines HAVE_WTRAMPOLINES)
    if(HAVE_WTRAMPOLINES)
        list(APPEND C_FLAGS -Wtrampolines)
    endif()
    check_c_compiler_flag(-Wconversion HAVE_WCONVERSION)
    if(HAVE_WCONVERSION)
        list(APPEND C_FLAGS -Wconversion)
    endif()
    check_c_compiler_flag(-Wbidi-chars=any HAVE_WBIDI_CHARS_ANY)
    if(HAVE_WBIDI_CHARS_ANY)
        list(APPEND C_FLAGS -Wbidi-chars=any)
    endif()
    check_cxx_compiler_flag(-Wno-interference-size HAVE_WNO_INTERFERENCE_SIZE)
    if(HAVE_WNO_INTERFERENCE_SIZE)
        list(APPEND C_FLAGS $<$<COMPILE_LANGUAGE:CXX>:-Wno-interference-size>)
    endif()

    if(ALSOFT_WERROR)
        list(APPEND C_FLAGS -Werror)
    else()
        list(APPEND C_FLAGS -Werror=undef -Werror=format-security
            $<$<COMPILE_LANGUAGE:C>:-Werror=implicit -Werror=incompatible-pointer-types
                -Werror=int-conversion>)
    endif()

    # NOTE: This essentially provides the equivalent of the C++26 feature to
    # initialize all local variables with a non-0 bit pattern. Until C++26 is
    # adopted, the [[gnu::uninitialized]] attribute will avoid the auto-
    # initialization where necessary.
    check_c_compiler_flag(-ftrivial-auto-var-init=pattern HAVE_FTRIVIAL_AUTO_VAR_INIT)
    if(HAVE_FTRIVIAL_AUTO_VAR_INIT)
        list(APPEND C_FLAGS -ftrivial-auto-var-init=pattern)
    endif()

    check_c_compiler_flag(-fno-math-errno HAVE_FNO_MATH_ERRNO)
    if(HAVE_FNO_MATH_ERRNO)
        list(APPEND C_FLAGS -fno-math-errno)
    endif()

    check_linker_flag(C "-Wl,-z,noexecstack" HAVE_WL_Z_NOEXECSTACK)
    if(HAVE_WL_Z_NOEXECSTACK)
        list(APPEND LINKER_FLAGS "-Wl,-z,noexecstack")
    endif()
    check_linker_flag(C "-Wl,-z,relro" HAVE_WL_Z_RELRO)
    if(HAVE_WL_Z_RELRO)
        list(APPEND LINKER_FLAGS "-Wl,-z,relro")
    endif()
    check_linker_flag(C "-Wl,-z,now" HAVE_WL_Z_NOW)
    if(HAVE_WL_Z_NOW)
        list(APPEND LINKER_FLAGS "-Wl,-z,now")
    endif()
    check_linker_flag(C "-Wl,--as-needed,--no-copy-dt-needed-entries" HAVE_WL_AS_NEEDED)
    if(HAVE_WL_AS_NEEDED)
        list(APPEND LINKER_FLAGS "-Wl,--as-needed,--no-copy-dt-needed-entries")
    endif()

    option(ALSOFT_STATIC_LIBGCC "Force -static-libgcc for static GCC runtimes" OFF)
    if(ALSOFT_STATIC_LIBGCC)
        set(OLD_REQUIRED_LIBRARIES ${CMAKE_REQUIRED_LIBRARIES})
        list(APPEND CMAKE_REQUIRED_LIBRARIES -static-libgcc)
        check_cxx_source_compiles("int main() { }" HAVE_STATIC_LIBGCC_SWITCH)
        set(CMAKE_REQUIRED_LIBRARIES ${OLD_REQUIRED_LIBRARIES})
        unset(OLD_REQUIRED_LIBRARIES)

        if(NOT HAVE_STATIC_LIBGCC_SWITCH)
            message(FATAL_ERROR "Cannot static link libgcc")
        endif()
        list(APPEND LINKER_FLAGS -static-libgcc)
    endif()

    option(ALSOFT_STATIC_STDCXX "Static link libstdc++" OFF)
    if(ALSOFT_STATIC_STDCXX)
        set(OLD_REQUIRED_LIBRARIES ${CMAKE_REQUIRED_LIBRARIES})
        list(APPEND CMAKE_REQUIRED_LIBRARIES "-static-libstdc++")
        check_cxx_source_compiles("int main() { }" HAVE_STATIC_LIBSTDCXX_SWITCH)
        set(CMAKE_REQUIRED_LIBRARIES ${OLD_REQUIRED_LIBRARIES})
        unset(OLD_REQUIRED_LIBRARIES)

        if(NOT HAVE_STATIC_LIBSTDCXX_SWITCH)
            message(FATAL_ERROR "Cannot static link libstdc++")
        endif()
        list(APPEND LINKER_FLAGS "-static-libstdc++")
    endif()

    if(WIN32)
        option(ALSOFT_STATIC_WINPTHREAD "Static link libwinpthread" OFF)
        if(ALSOFT_STATIC_WINPTHREAD)
            set(OLD_REQUIRED_LIBRARIES ${CMAKE_REQUIRED_LIBRARIES})
            list(APPEND CMAKE_REQUIRED_LIBRARIES "-Wl,--push-state,-Bstatic,-lstdc++,-lwinpthread,--pop-state")
            check_cxx_source_compiles("int main() { }" HAVE_STATIC_LIBWINPTHREAD_SWITCH)
            set(CMAKE_REQUIRED_LIBRARIES ${OLD_REQUIRED_LIBRARIES})
            unset(OLD_REQUIRED_LIBRARIES)

            if(NOT HAVE_STATIC_LIBWINPTHREAD_SWITCH)
                message(FATAL_ERROR "Cannot static link libwinpthread")
            endif()
            list(APPEND LINKER_FLAGS "-Wl,--push-state,-Bstatic,-lstdc++,-lwinpthread,--pop-state")
        endif()
    endif()
endif()

# Set visibility/export options if available
if(NOT LIBTYPE STREQUAL "STATIC")
    if(WIN32)
        set(EXPORT_DECL "__declspec(dllexport)")
    else()
        set(OLD_REQUIRED_FLAGS ${CMAKE_REQUIRED_FLAGS})
        # Yes GCC, really don't accept visibility modes you don't support
        list(APPEND CMAKE_REQUIRED_FLAGS -Wattributes -Werror)

        check_c_source_compiles("int foo() __attribute__((visibility(\"default\")));
                                int main() {return 0;}" HAVE_GCC_DEFAULT_VISIBILITY)
        if(HAVE_GCC_DEFAULT_VISIBILITY)
            set(EXPORT_DECL "__attribute__((visibility(\"default\")))")
        endif()
        if(HAVE_GCC_DEFAULT_VISIBILITY)
            set(CMAKE_C_VISIBILITY_PRESET hidden)
            set(CMAKE_CXX_VISIBILITY_PRESET hidden)
        endif()

        set(CMAKE_REQUIRED_FLAGS ${OLD_REQUIRED_FLAGS})
    endif()
endif()


set(SSE2_SWITCH "")

if(NOT MSVC)
    set(OLD_REQUIRED_FLAGS ${CMAKE_REQUIRED_FLAGS})
    # Yes GCC, really don't accept command line options you don't support
    list(APPEND CMAKE_REQUIRED_FLAGS -Werror)
    check_c_compiler_flag(-msse2 HAVE_MSSE2_SWITCH)
    if(HAVE_MSSE2_SWITCH)
        set(SSE2_SWITCH "-msse2")
    endif()
    set(CMAKE_REQUIRED_FLAGS ${OLD_REQUIRED_FLAGS})
    unset(OLD_REQUIRED_FLAGS)
    # Allow detection of the OpenPOWER<-->SSE translation layer
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "ppc64.*")
        list(APPEND C_FLAGS -DNO_WARN_X86_INTRINSICS)
        list(APPEND CMAKE_REQUIRED_FLAGS -DNO_WARN_X86_INTRINSICS)
    endif()
endif()

macro(alsoft_check_cxx_source_compiles VAR SOURCE)
    set(OLD_REQUIRED_FLAGS ${CMAKE_REQUIRED_FLAGS})
    check_cxx_source_compiles("${SOURCE}" ${VAR})
    set(CMAKE_REQUIRED_FLAGS ${OLD_REQUIRED_FLAGS})
    unset(OLD_REQUIRED_FLAGS)
endmacro()

set(HAVE_SSE        0)
set(HAVE_SSE2       0)
set(HAVE_SSE3       0)
set(HAVE_SSE4_1     0)
set(HAVE_NEON       0)

# Check for SSE support
option(ALSOFT_CPUEXT_SSE "Enable SSE support" ON)
option(ALSOFT_REQUIRE_SSE "Require SSE support" OFF)
if(ALSOFT_CPUEXT_SSE)
    alsoft_check_cxx_source_compiles(HAVE_SSE_COMPILES [[
        #include <xmmintrin.h>
        #if defined(__GNUC__) && !defined(__clang__) && !defined(__SSE__) && !defined(__powerpc64__)
        #pragma GCC target("sse")
        #endif
        int main()
        {
            __m128 ret = _mm_setzero_ps();
            return _mm_cvtss_f32(ret) != 0.0f;
        }]])
    if(HAVE_SSE_COMPILES)
        set(HAVE_SSE 1)
    endif()
endif()
if(ALSOFT_REQUIRE_SSE AND NOT HAVE_SSE)
    message(FATAL_ERROR "Failed to enable required SSE CPU extensions")
endif()

option(ALSOFT_CPUEXT_SSE2 "Enable SSE2 support" ON)
option(ALSOFT_REQUIRE_SSE2 "Require SSE2 support" OFF)
if(ALSOFT_CPUEXT_SSE2 AND HAVE_SSE)
    alsoft_check_cxx_source_compiles(HAVE_SSE2_COMPILES [[
        #include <emmintrin.h>
        #if defined(__GNUC__) && !defined(__clang__) && !defined(__SSE2__) && !defined(__powerpc64__)
        #pragma GCC target("sse2")
        #endif
        int main()
        {
            __m128i ret = _mm_setzero_si128();
            return _mm_cvtsi128_si32(ret);
        }]])
    if(HAVE_SSE2_COMPILES)
        set(HAVE_SSE2 1)
    endif()
endif()
if(ALSOFT_REQUIRE_SSE2 AND NOT HAVE_SSE2)
    message(FATAL_ERROR "Failed to enable required SSE2 CPU extensions")
endif()

option(ALSOFT_CPUEXT_SSE3 "Enable SSE3 support" ON)
option(ALSOFT_REQUIRE_SSE3 "Require SSE3 support" OFF)
if(ALSOFT_CPUEXT_SSE3 AND HAVE_SSE2)
    alsoft_check_cxx_source_compiles(HAVE_SSE3_COMPILES [[
        #include <pmmintrin.h>
        #if defined(__GNUC__) && !defined(__clang__) && !defined(__SSE3__) && !defined(__powerpc64__)
        #pragma GCC target("sse3")
        #endif
        int main()
        {
            __m128 ret = _mm_addsub_ps(_mm_setzero_ps(), _mm_setzero_ps());
            return _mm_cvtss_f32(ret) != 0.0f;
        }]])
    if(HAVE_SSE3_COMPILES)
        set(HAVE_SSE3 1)
    endif()
endif()
if(ALSOFT_REQUIRE_SSE3 AND NOT HAVE_SSE3)
    message(FATAL_ERROR "Failed to enable required SSE3 CPU extensions")
endif()

option(ALSOFT_CPUEXT_SSE4_1 "Enable SSE4.1 support" ON)
option(ALSOFT_REQUIRE_SSE4_1 "Require SSE4.1 support" OFF)
if(ALSOFT_CPUEXT_SSE4_1 AND HAVE_SSE3)
    alsoft_check_cxx_source_compiles(HAVE_SSE4_1_COMPILES [[
        #include <smmintrin.h>
        #if defined(__GNUC__) && !defined(__clang__) && !defined(__SSE4_1__) && !defined(__powerpc64__)
        #pragma GCC target("sse4.1")
        #endif
        int main()
        {
            __m128 ret = _mm_blendv_ps(_mm_setzero_ps(), _mm_set1_ps(1.0f), _mm_setzero_ps());
            return _mm_cvtss_f32(ret) != 0.0f;
        }]])
    if(HAVE_SSE4_1_COMPILES)
        set(HAVE_SSE4_1 1)
    endif()
endif()
if(ALSOFT_REQUIRE_SSE4_1 AND NOT HAVE_SSE4_1)
    message(FATAL_ERROR "Failed to enable required SSE4.1 CPU extensions")
endif()

# Check for ARM Neon support
option(ALSOFT_CPUEXT_NEON "Enable ARM NEON support" ON)
option(ALSOFT_REQUIRE_NEON "Require ARM NEON support" OFF)
if(ALSOFT_CPUEXT_NEON)
    alsoft_check_cxx_source_compiles(HAVE_NEON_INTRINSICS [[
        #include <arm_neon.h>
        #if defined(__GNUC__) && !defined(__clang__) && !defined(__ARM_NEON)
        #pragma GCC target("fpu=neon")
        #endif
        int main()
        {
            int32x4_t ret4 = vdupq_n_s32(0);
            return vgetq_lane_s32(ret4, 0);
        }]])
    if(HAVE_NEON_INTRINSICS)
        set(HAVE_NEON 1)
    endif()
endif()
if(ALSOFT_REQUIRE_NEON AND NOT HAVE_NEON)
    message(FATAL_ERROR "Failed to enable required ARM NEON CPU extensions")
endif()


set(ALSOFT_FORCE_ALIGN )
set(SSE_FLAGS )
set(FPMATH_SET "0")
if(CMAKE_SIZEOF_VOID_P MATCHES "4" AND HAVE_SSE2)
    option(ALSOFT_ENABLE_SSE2_CODEGEN "Enable SSE2 code generation instead of x87 for 32-bit targets." TRUE)
    if(ALSOFT_ENABLE_SSE2_CODEGEN)
        if(MSVC)
            check_c_compiler_flag("/arch:SSE2" HAVE_ARCH_SSE2)
            if(HAVE_ARCH_SSE2)
                list(APPEND SSE_FLAGS "/arch:SSE2")
                list(APPEND C_FLAGS ${SSE_FLAGS})
                set(FPMATH_SET 2)
            endif()
        elseif(SSE2_SWITCH)
            check_c_compiler_flag("${SSE2_SWITCH} -mfpmath=sse" HAVE_MFPMATH_SSE_2)
            if(HAVE_MFPMATH_SSE_2)
                list(APPEND SSE_FLAGS ${SSE2_SWITCH} -mfpmath=sse)
                list(APPEND C_FLAGS ${SSE_FLAGS})
                set(FPMATH_SET 2)
            endif()
            # SSE depends on a 16-byte aligned stack, and by default, GCC
            # assumes the stack is suitably aligned. Older Linux code or other
            # OSs don't guarantee this on 32-bit, so externally-callable
            # functions need to ensure an aligned stack.
            set(EXPORT_DECL "${EXPORT_DECL}__attribute__((force_align_arg_pointer))")
            set(ALSOFT_FORCE_ALIGN "__attribute__((force_align_arg_pointer))")
        endif()
    endif()
endif()

if(HAVE_SSE2)
    set(OLD_REQUIRED_FLAGS ${CMAKE_REQUIRED_FLAGS})
    list(APPEND CMAKE_REQUIRED_FLAGS ${SSE_FLAGS})

    check_c_source_compiles("#include <emmintrin.h>
        int main() {_mm_pause(); return 0;}" HAVE_SSE_INTRINSICS)

    set(CMAKE_REQUIRED_FLAGS ${OLD_REQUIRED_FLAGS})
    unset(OLD_REQUIRED_FLAGS)
endif()


check_include_file(cpuid.h HAVE_CPUID_H)
check_include_file(intrin.h HAVE_INTRIN_H)
check_include_file(guiddef.h HAVE_GUIDDEF_H)

# Some systems need libm for some math functions to work
set(MATH_LIB )
check_library_exists(m pow "" HAVE_LIBM)
if(HAVE_LIBM)
    list(APPEND MATH_LIB m)
    list(APPEND CMAKE_REQUIRED_LIBRARIES m)
endif()

# Some systems need to link with -lrt for clock_gettime as used by the common
# eaxmple functions.
set(RT_LIB )
check_library_exists(rt clock_gettime "" HAVE_LIBRT)
if(HAVE_LIBRT)
    set(RT_LIB rt)
endif()

# Check for the dlopen API (for dynamically loading backend libs)
set(HAVE_DYNLOAD 0)
if(ALSOFT_DLOPEN)
    check_include_file(dlfcn.h HAVE_DLFCN_H)
    check_library_exists(dl dlopen "" HAVE_LIBDL)
    if(HAVE_LIBDL)
        list(APPEND EXTRA_LIBS dl)
        list(APPEND CMAKE_REQUIRED_LIBRARIES dl)
    endif()

    if(HAVE_LIBDL OR WIN32)
      set(HAVE_DYNLOAD 1)
    endif()
endif()

# Check for a cpuid intrinsic
if(HAVE_CPUID_H)
    check_c_source_compiles("#include <cpuid.h>
        int main()
        {
            unsigned int eax, ebx, ecx, edx;
            return __get_cpuid(0, &eax, &ebx, &ecx, &edx);
        }" HAVE_GCC_GET_CPUID)
endif()

check_symbol_exists(proc_pidpath     libproc.h HAVE_PROC_PIDPATH)

if(NOT WIN32)
    check_symbol_exists(pthread_setschedparam pthread.h HAVE_PTHREAD_SETSCHEDPARAM)

    # Some systems need pthread_np.h to get pthread_setname_np
    check_include_files("pthread.h;pthread_np.h" HAVE_PTHREAD_NP_H)
    if(HAVE_PTHREAD_NP_H)
        check_symbol_exists(pthread_setname_np "pthread.h;pthread_np.h" HAVE_PTHREAD_SETNAME_NP)
        if(NOT HAVE_PTHREAD_SETNAME_NP)
            check_symbol_exists(pthread_set_name_np "pthread.h;pthread_np.h" HAVE_PTHREAD_SET_NAME_NP)
        endif()
    else()
        check_symbol_exists(pthread_setname_np pthread.h HAVE_PTHREAD_SETNAME_NP)
        if(NOT HAVE_PTHREAD_SETNAME_NP)
            check_symbol_exists(pthread_set_name_np pthread.h HAVE_PTHREAD_SET_NAME_NP)
        endif()
    endif()
endif()


# Common sources used by both the OpenAL implementation library, the OpenAL
# router, and certain tools and examples.
set(COMMON_MODS )
set(COMMON_SRCS
    common/alcomplex.cpp
    common/almalloc.cpp
    common/alstring.cpp
    common/althrd_setname.cpp
    common/dynload.cpp
    common/envutils.cpp
    common/filesystem.cpp
    common/pffft.cpp
    common/polyphase_resampler.cpp
)
set(COMMON_HDRS
    common/alcomplex.hpp
    common/alformat.hpp
    common/almalloc.hpp
    common/alstring.h
    common/althrd_setname.h
    common/atomic.hpp
    common/bit.hpp
    common/bitset.hpp
    common/cemath.hpp
    common/comptr.hpp
    common/disable_alloc.hpp
    common/dynload.hpp
    common/dlopennote.hpp
    common/dlopennote_macros.hpp
    common/expected.hpp
    common/filesystem.h
    common/flexarray.hpp
    common/ghc_filesystem.h
    common/inout_ptr.hpp
    common/instance_of.hpp
    common/intrusive_ptr.hpp
    common/numeric.hpp
    common/openal_apientry.h
    common/opthelper_macros.hpp
    common/opthelpers.hpp
    common/pffft.hpp
    common/polyphase_resampler.h
    common/pragmadefs.h
    common/ringbuffer.hpp
    common/spanstream.hpp
    common/tss.hpp
    common/vecmat.hpp
    common/vector.hpp
    common/zstring_view.hpp
    common/zudl.hpp
    gsl/include/gsl/algorithm
    gsl/include/gsl/assert
    gsl/include/gsl/byte
    gsl/include/gsl/gsl
    gsl/include/gsl/narrow
    gsl/include/gsl/pointers
    gsl/include/gsl/span
    gsl/include/gsl/span_ext
    gsl/include/gsl/util
    gsl/include/gsl/zstring
)
if(HAVE_CXXMODULES)
    if(STD_MODULE_FILENAME)
        list(APPEND COMMON_MODS "${STD_MODULE_FILENAME}")
        if(HAVE_LIBSTDCXX)
            list(APPEND STD_MODULE_COMPILE_OPTIONS "-Wno-undef")
        endif()
        check_cxx_compiler_flag("-Wreserved-module-identifier" HAVE_WRESERVED_MODULE_IDENTIFIER)
        if(HAVE_WRESERVED_MODULE_IDENTIFIER)
            list(APPEND STD_MODULE_COMPILE_OPTIONS "-Wno-reserved-module-identifier")
        endif()
        if(STD_MODULE_COMPILE_OPTIONS)
            set_source_files_properties("${STD_MODULE_FILENAME}" PROPERTIES
                COMPILE_OPTIONS "${STD_MODULE_COMPILE_OPTIONS}")
        endif()
    endif()
    list(APPEND COMMON_MODS
        alsoft-modules/fmtlib.cppm
        alsoft-modules/gsl.cppm
        common/alcomplex.cppm
        common/alformat.cppm
        common/almalloc.cppm
        common/alstring.cppm
        common/atomic.cppm
        common/bit.cppm
        common/bitset.cppm
        common/cemath.cppm
        common/comptr.cppm
        common/dlopennote.cppm
        common/dynload.cppm
        common/envutils.cppm
        common/expected.cppm
        common/filesystem.cppm
        common/flexarray.cppm
        common/hann_window.cppm
        common/inout_ptr.cppm
        common/intrusive_ptr.cppm
        common/numeric.cppm
        common/opthelpers.cppm
        common/pffft.cppm
        common/phase_shifter.cppm
        common/ringbuffer.cppm
        common/spanstream.cppm
        common/stdext.cppm
        common/vecmat.cppm
        common/vector.cppm
        common/zstring_view.cppm
        common/zudl.cppm
    )
else()
    list(APPEND COMMON_HDRS
        common/alformatpath.hpp
        common/alformatzsv.hpp
        common/envutils.hpp
        common/hann_window.hpp
        common/phase_shifter.hpp
    )
endif()


# Core library routines
set(CORE_MODS )
set(CORE_SRCS
    core/ambdec.cpp
    core/bformatdec.cpp
    core/bs2b.cpp
    core/context.cpp
    core/converter.cpp
    core/cpu_caps.cpp
    core/devformat.cpp
    core/device.cpp
    core/effectslot.cpp
    core/filters/biquad.cpp
    core/filters/nfc.cpp
    core/filters/splitter.cpp
    core/fpu_ctrl.cpp
    core/helpers.cpp
    core/hrtf.cpp
    core/hrtf_loader.cpp
    core/hrtf_resource.cpp
    core/logging.cpp
    core/mastering.cpp
    core/mixer.cpp
    core/storage_formats.cpp
    core/tsmefilter.cpp
    core/uhjfilter.cpp
    core/uiddefs.cpp
    core/voice.cpp)
set(CORE_HDRS
    core/allpass_conv.hpp
    core/allpass_iir.hpp
    core/ambdec.hpp
    core/ambidefs.h
    core/ambi_utils.hpp
    core/async_event.hpp
    core/bformatdec.hpp
    core/bs2b.hpp
    core/bsinc_defs.hpp
    core/bsinc_tables.hpp
    core/bufferline.h
    core/buffer_storage.h
    core/context.h
    core/converter.hpp
    core/cpu_caps.hpp
    core/cubic_defs.hpp
    core/cubic_tables.hpp
    core/decoderbase.hpp
    core/devformat.hpp
    core/device.h
    core/effects/base.hpp
    core/effectslot.h
    core/encoderbase.hpp
    core/filters/biquad.hpp
    core/filters/nfc.hpp
    core/filters/splitter.hpp
    core/fmt_traits.hpp
    core/fpu_ctrl.hpp
    core/front_stablizer.hpp
    core/hrtf.hpp
    core/hrtf_loader.hpp
    core/hrtf_resource.hpp
    core/mastering.hpp
    core/mixer.hpp
    core/mixparams.hpp
    core/resampler_limits.hpp
    core/storage_formats.hpp
    core/tsmefilter.hpp
    core/uhjfilter.hpp
    core/voice.h
    core/voice_change.h)
if(HAVE_CXXMODULES)
    list(APPEND CORE_MODS
        core/allpass_conv.cppm
        core/allpass_iir.cppm
        core/ambdec.cppm
        core/ambi_utils.cppm
        core/async_event.cppm
        core/bformatdec.cppm
        core/bs2b.cppm
        core/bsinc_defs.cppm
        core/bsinc_tables.cppm
        core/buffer_storage.cppm
        core/context.cppm
        core/converter.cppm
        core/cpu_caps.cppm
        core/cubic_defs.cppm
        core/cubic_tables.cppm
        core/devformat.cppm
        core/device.cppm
        core/effects/base.cppm
        core/effectslot.cppm
        core/except.cppm
        core/filters/biquad.cppm
        core/filters/nfc.cppm
        core/filters/splitter.cppm
        core/fmt_traits.cppm
        core/fpu_ctrl.cppm
        core/front_stablizer.cppm
        core/helpers.cppm
        core/hrtf.cppm
        core/hrtfstore.cppm
        core/logging.cppm
        core/mastering.cppm
        core/mixer.cppm
        core/mixparams.cppm
        core/storage_formats.cppm
        core/tsmefilter.cppm
        core/uhjfilter.cppm
        core/voice.cppm)
else()
    list(APPEND CORE_HDRS
        core/except.hpp
        core/helpers.hpp
        core/hrtfstore.hpp
        core/logging.h)
endif()

set(HAVE_RTKIT 0)
if(NOT WIN32)
    option(ALSOFT_RTKIT "Enable RTKit support" ON)
    option(ALSOFT_REQUIRE_RTKIT "Require RTKit/D-Bus support" FALSE)
    if(ALSOFT_RTKIT)
        find_package(DBus1 QUIET)
        if(NOT DBus1_FOUND AND PkgConfig_FOUND)
            pkg_check_modules(DBUS dbus-1)
        endif()
        if(DBus1_FOUND OR DBUS_FOUND)
            set(HAVE_RTKIT 1)
            list(APPEND CORE_SRCS core/rtkit.cpp)
            list(APPEND CORE_HDRS core/rtkit.hpp)
            if(HAVE_CXXMODULES)
                list(APPEND CORE_MODS core/rtkit.cppm)
            endif()
            if(NOT DBus1_FOUND)
                list(APPEND INC_PATHS ${DBUS_INCLUDE_DIRS})
                list(APPEND CPP_DEFS ${DBUS_CFLAGS_OTHER})
                if(NOT HAVE_DLFCN_H)
                    list(APPEND EXTRA_LIBS ${DBUS_LINK_LIBRARIES})
                endif()
            elseif(HAVE_DLFCN_H)
                list(APPEND INC_PATHS ${DBus1_INCLUDE_DIRS})
                list(APPEND CPP_DEFS ${DBus1_DEFINITIONS})
            else()
                list(APPEND EXTRA_LIBS ${DBus1_LIBRARIES})
            endif()
        else()
            set(MISSING_VARS "")
            if(NOT DBus1_INCLUDE_DIRS)
                set(MISSING_VARS "${MISSING_VARS} DBus1_INCLUDE_DIRS")
            endif()
            if(NOT DBus1_LIBRARIES)
                set(MISSING_VARS "${MISSING_VARS} DBus1_LIBRARIES")
            endif()
            message(STATUS "Could NOT find DBus1 (missing:${MISSING_VARS})")
            unset(MISSING_VARS)
        endif()
    endif()
endif()
if(ALSOFT_REQUIRE_RTKIT AND NOT HAVE_RTKIT)
    message(FATAL_ERROR "Failed to enable required RTKit support")
endif()

# Default mixers, always available
list(APPEND CORE_SRCS
    core/mixer/mixer_c.cpp)
list(APPEND CORE_HDRS
    core/mixer/defs.hpp
    core/mixer/hrtfbase.hpp
    core/mixer/hrtfdefs.hpp)
if(HAVE_CXXMODULES)
    list(APPEND CORE_MODS  core/mixer/defs.cppm core/mixer/hrtfbase.cppm core/mixer/hrtfdefs.cppm)
endif()

# AL and related routines
set(OPENAL_SRCS
    al/auxeffectslot.cpp
    al/buffer.cpp
    al/debug.cpp
    al/effect.cpp
    al/effects/autowah.cpp
    al/effects/chorus.cpp
    al/effects/compressor.cpp
    al/effects/convolution.cpp
    al/effects/dedicated.cpp
    al/effects/distortion.cpp
    al/effects/echo.cpp
    al/effects/equalizer.cpp
    al/effects/fshifter.cpp
    al/effects/modulator.cpp
    al/effects/null.cpp
    al/effects/pshifter.cpp
    al/effects/reverb.cpp
    al/effects/vmorpher.cpp
    al/error.cpp
    al/event.cpp
    al/extension.cpp
    al/filter.cpp
    al/listener.cpp
    al/source.cpp
    al/state.cpp)
set(OPENAL_HDRS
    al/auxeffectslot.h
    al/buffer.h
    al/debug.h
    al/direct_defs.h
    al/effect.h
    al/effects/handlers.hpp
    al/event.h
    al/filter.h
    al/listener.h
    al/source.h)
if(HAVE_CXXMODULES)
    list(APPEND CORE_MODS  al/effects/handlers.cppm al/iface.cppm)
endif()

# ALC and related routines
set(ALC_SRCS
    alc/alc.cpp
    alc/alu.cpp
    alc/alconfig.cpp
    alc/context.cpp
    alc/device.cpp
    alc/effects/autowah.cpp
    alc/effects/chorus.cpp
    alc/effects/compressor.cpp
    alc/effects/convolution.cpp
    alc/effects/dedicated.cpp
    alc/effects/distortion.cpp
    alc/effects/echo.cpp
    alc/effects/equalizer.cpp
    alc/effects/fshifter.cpp
    alc/effects/modulator.cpp
    alc/effects/null.cpp
    alc/effects/pshifter.cpp
    alc/effects/reverb.cpp
    alc/effects/vmorpher.cpp
    alc/events.cpp
    alc/panning.cpp
    alc/version_strings.cpp)
set(ALC_HDRS
    alc/alu.hpp
    alc/alconfig.hpp
    alc/context.hpp
    alc/device.h
    alc/effects/base.h
    alc/events.hpp
    alc/export_list.hpp
    alc/funcalias_macros.hpp
    alc/inprogext.h
    alc/version_strings.hpp)
if(HAVE_CXXMODULES)
    list(APPEND CORE_MODS
        alc/alconfig.cppm
        alc/alu.cppm
        alc/context.cppm
        alc/device.cppm
        alc/events.cppm
        alc/export_list.cppm
        alc/version_strings.cppm)
endif()

if(ALSOFT_EAX)
    list(APPEND OPENAL_SRCS
        al/eax.cpp
        al/eax/api.cpp
        al/eax/call.cpp
        al/eax/exception.cpp
        al/eax/fx_slot_index.cpp
        al/eax/fx_slots.cpp
    )
    list(APPEND OPENAL_HDRS
        al/eax/alapi.hpp
        al/eax/api.h
        al/eax/call.hpp
        al/eax/effect.hpp
        al/eax/fx_slot_index.h
        al/eax/fx_slots.h
        al/eax/presets.hpp
    )
    if(HAVE_CXXMODULES)
        list(APPEND CORE_MODS
            al/eax/alapi.cppm
            al/eax/call.cppm
            al/eax/effect.cppm
            al/eax/exception.cppm
            al/eax/validator.cppm)
    else()
        list(APPEND OPENAL_HDRS al/eax/exception.hpp al/eax/validator.hpp)
    endif()
endif()

# Include SIMD mixers
set(CPU_EXTS "Default")
if(HAVE_SSE)
    list(APPEND CORE_SRCS core/mixer/mixer_sse.cpp)
    set(CPU_EXTS "${CPU_EXTS}, SSE")
endif()
if(HAVE_SSE2)
    list(APPEND CORE_SRCS core/mixer/mixer_sse2.cpp)
    set(CPU_EXTS "${CPU_EXTS}, SSE2")
endif()
if(HAVE_SSE3)
    list(APPEND CORE_SRCS core/mixer/mixer_sse3.cpp)
    set(CPU_EXTS "${CPU_EXTS}, SSE3")
endif()
if(HAVE_SSE4_1)
    list(APPEND CORE_SRCS core/mixer/mixer_sse41.cpp)
    set(CPU_EXTS "${CPU_EXTS}, SSE4.1")
endif()
if(HAVE_NEON)
    list(APPEND CORE_SRCS core/mixer/mixer_neon.cpp)
    set(CPU_EXTS "${CPU_EXTS}, Neon")
endif()


set(HAVE_ALSA       0)
set(HAVE_OSS        0)
set(HAVE_PIPEWIRE   0)
set(HAVE_SOLARIS    0)
set(HAVE_SNDIO      0)
set(HAVE_WASAPI     0)
set(HAVE_DSOUND     0)
set(HAVE_WINMM      0)
set(HAVE_PORTAUDIO  0)
set(HAVE_PULSEAUDIO 0)
set(HAVE_COREAUDIO  0)
set(HAVE_OPENSL     0)
set(HAVE_OBOE       0)
set(HAVE_WAVE       0)
set(HAVE_SDL2       0)
set(HAVE_SDL3       0)

if(WIN32 OR HAVE_DLFCN_H)
    set(IS_LINKED "")
    macro(ADD_BACKEND_LIBS _LIBS)
    endmacro()
else()
    set(IS_LINKED " (linked)")
    macro(ADD_BACKEND_LIBS _LIBS)
        list(APPEND EXTRA_LIBS ${_LIBS})
    endmacro()
endif()

set(BACKENDS "")
if(HAVE_CXXMODULES)
    list(APPEND CORE_MODS alc/backends/base.cppm alc/backends/exception.cppm)
else()
    list(APPEND ALC_HDRS alc/backends/exception.hpp)
endif()
list(APPEND ALC_SRCS
    alc/backends/base.cpp
    # Default backends, always available
    alc/backends/loopback.cpp
    alc/backends/null.cpp
)
list(APPEND ALC_HDRS
    alc/backends/base.hpp
)

# Check PipeWire backend
option(ALSOFT_BACKEND_PIPEWIRE "Enable PipeWire backend" ON)
option(ALSOFT_REQUIRE_PIPEWIRE "Require PipeWire backend" OFF)
if(ALSOFT_BACKEND_PIPEWIRE AND PkgConfig_FOUND)
    pkg_check_modules(PIPEWIRE libpipewire-0.3>=0.3.23)
    if(PIPEWIRE_FOUND)
        set(HAVE_PIPEWIRE 1)
        set(BACKENDS  "${BACKENDS} PipeWire${IS_LINKED},")
        list(APPEND ALC_SRCS alc/backends/pipewire.cpp)
        add_backend_libs(${PIPEWIRE_LIBRARIES})
        list(APPEND INC_PATHS ${PIPEWIRE_INCLUDE_DIRS})
    endif()
endif()
if(ALSOFT_REQUIRE_PIPEWIRE AND NOT HAVE_PIPEWIRE)
    message(FATAL_ERROR "Failed to enable required PipeWire backend")
endif()

# Check PulseAudio backend
option(ALSOFT_BACKEND_PULSEAUDIO "Enable PulseAudio backend" ON)
option(ALSOFT_REQUIRE_PULSEAUDIO "Require PulseAudio backend" OFF)
if(ALSOFT_BACKEND_PULSEAUDIO)
    find_package(PulseAudio)
    if(PULSEAUDIO_FOUND)
        set(HAVE_PULSEAUDIO 1)
        set(BACKENDS  "${BACKENDS} PulseAudio${IS_LINKED},")
        list(APPEND ALC_SRCS alc/backends/pulseaudio.cpp)
        add_backend_libs(${PULSEAUDIO_LIBRARY})
        list(APPEND INC_PATHS ${PULSEAUDIO_INCLUDE_DIR})
    endif()
endif()
if(ALSOFT_REQUIRE_PULSEAUDIO AND NOT HAVE_PULSEAUDIO)
    message(FATAL_ERROR "Failed to enable required PulseAudio backend")
endif()

if(NOT WIN32)
    # Check ALSA backend
    option(ALSOFT_BACKEND_ALSA "Enable ALSA backend" ON)
    option(ALSOFT_REQUIRE_ALSA "Require ALSA backend" OFF)
    if(ALSOFT_BACKEND_ALSA)
        find_package(ALSA)
        if(ALSA_FOUND)
            set(HAVE_ALSA 1)
            set(BACKENDS  "${BACKENDS} ALSA${IS_LINKED},")
            list(APPEND ALC_SRCS alc/backends/alsa.cpp)
            add_backend_libs(${ALSA_LIBRARIES})
            list(APPEND INC_PATHS ${ALSA_INCLUDE_DIRS})
        endif()
    endif()

    # Check OSS backend
    option(ALSOFT_BACKEND_OSS "Enable OSS backend" ON)
    option(ALSOFT_REQUIRE_OSS "Require OSS backend" OFF)
    if(ALSOFT_BACKEND_OSS)
        find_package(OSS)
        if(OSS_FOUND)
            set(HAVE_OSS 1)
            set(BACKENDS  "${BACKENDS} OSS,")
            list(APPEND ALC_SRCS alc/backends/oss.cpp)
            if(OSS_LIBRARIES)
                list(APPEND EXTRA_LIBS ${OSS_LIBRARIES})
            endif()
            list(APPEND INC_PATHS ${OSS_INCLUDE_DIRS})
        endif()
    endif()

    # Check Solaris backend
    option(ALSOFT_BACKEND_SOLARIS "Enable Solaris backend" ON)
    option(ALSOFT_REQUIRE_SOLARIS "Require Solaris backend" OFF)
    if(ALSOFT_BACKEND_SOLARIS)
        find_package(AudioIO)
        if(AUDIOIO_FOUND)
            set(HAVE_SOLARIS 1)
            set(BACKENDS  "${BACKENDS} Solaris,")
            list(APPEND ALC_SRCS alc/backends/solaris.cpp)
            list(APPEND INC_PATHS ${AUDIOIO_INCLUDE_DIRS})
        endif()
    endif()

    # Check SndIO backend (disabled by default on non-BSDs)
    if(BSD)
        option(ALSOFT_BACKEND_SNDIO "Enable SndIO backend" ON)
    else()
        option(ALSOFT_BACKEND_SNDIO "Enable SndIO backend" OFF)
    endif()
    option(ALSOFT_REQUIRE_SNDIO "Require SndIO backend" OFF)
    if(ALSOFT_BACKEND_SNDIO)
        find_package(SndIO)
        if(SNDIO_FOUND)
            set(HAVE_SNDIO 1)
            set(BACKENDS  "${BACKENDS} SndIO (linked),")
            list(APPEND ALC_SRCS alc/backends/sndio.cpp)
            list(APPEND EXTRA_LIBS ${SNDIO_LIBRARIES})
            list(APPEND INC_PATHS ${SNDIO_INCLUDE_DIRS})
        endif()
    endif()
endif()
if(ALSOFT_REQUIRE_ALSA AND NOT HAVE_ALSA)
    message(FATAL_ERROR "Failed to enable required ALSA backend")
endif()
if(ALSOFT_REQUIRE_OSS AND NOT HAVE_OSS)
    message(FATAL_ERROR "Failed to enable required OSS backend")
endif()
if(ALSOFT_REQUIRE_SOLARIS AND NOT HAVE_SOLARIS)
    message(FATAL_ERROR "Failed to enable required Solaris backend")
endif()
if(ALSOFT_REQUIRE_SNDIO AND NOT HAVE_SNDIO)
    message(FATAL_ERROR "Failed to enable required SndIO backend")
endif()

# Check Windows-only backends
if(WIN32)
    # Check for WASAPI backend
    option(ALSOFT_BACKEND_WASAPI "Enable WASAPI backend" ON)
    option(ALSOFT_REQUIRE_WASAPI "Require WASAPI backend" OFF)
    if(ALSOFT_BACKEND_WASAPI)
        check_include_file(mmdeviceapi.h HAVE_MMDEVICEAPI_H)
        if(HAVE_MMDEVICEAPI_H)
            set(HAVE_WASAPI 1)
            set(BACKENDS  "${BACKENDS} WASAPI,")
            list(APPEND ALC_SRCS alc/backends/wasapi.cpp)
            if(NOT ALSOFT_UWP)
                list(APPEND EXTRA_LIBS avrt)
            endif()
        endif()
    endif()

    if (NOT ALSOFT_UWP)
        # Check DSound backend
        option(ALSOFT_BACKEND_DSOUND "Enable DirectSound backend" ON)
        option(ALSOFT_REQUIRE_DSOUND "Require DirectSound backend" OFF)
        if(ALSOFT_BACKEND_DSOUND)
            check_include_file(dsound.h HAVE_DSOUND_H)
            if(DXSDK_DIR)
                find_path(DSOUND_INCLUDE_DIR NAMES "dsound.h"
                    PATHS "${DXSDK_DIR}" PATH_SUFFIXES include
                    DOC "The DirectSound include directory")
            endif()
            if(HAVE_DSOUND_H OR DSOUND_INCLUDE_DIR)
                set(HAVE_DSOUND 1)
                set(BACKENDS "${BACKENDS} DirectSound,")
                list(APPEND ALC_SRCS alc/backends/dsound.cpp)
                if(NOT HAVE_DSOUND_H)
                    list(APPEND INC_PATHS ${DSOUND_INCLUDE_DIR})
                endif()
            endif()
        endif()

        # Check MMSystem backend
        option(ALSOFT_BACKEND_WINMM "Enable Windows Multimedia backend" ON)
        option(ALSOFT_REQUIRE_WINMM "Require Windows Multimedia backend" OFF)
        if(ALSOFT_BACKEND_WINMM)
            set(HAVE_WINMM 1)
            set(BACKENDS "${BACKENDS} WinMM,")
            list(APPEND ALC_SRCS alc/backends/winmm.cpp)
            # There doesn't seem to be good way to search for winmm.lib for MSVC.
            # find_library doesn't find it without being told to look in a specific
            # place in the WindowsSDK, but it links anyway. If there ends up being
            # Windows targets without this, another means to detect it is needed.
            list(APPEND EXTRA_LIBS winmm)
        endif()
    endif()
endif()
if(ALSOFT_REQUIRE_WASAPI AND NOT HAVE_WASAPI)
    message(FATAL_ERROR "Failed to enable required WASAPI backend")
endif()
if(ALSOFT_REQUIRE_DSOUND AND NOT HAVE_DSOUND)
    message(FATAL_ERROR "Failed to enable required DSound backend")
endif()
if(ALSOFT_REQUIRE_WINMM AND NOT HAVE_WINMM)
    message(FATAL_ERROR "Failed to enable required WinMM backend")
endif()

# Check JACK backend
option(ALSOFT_BACKEND_JACK "Enable JACK backend" ON)
option(ALSOFT_REQUIRE_JACK "Require JACK backend" OFF)
if(ALSOFT_BACKEND_JACK)
    find_package(JACK)
    if(JACK_FOUND)
        set(HAVE_JACK 1)
        set(BACKENDS  "${BACKENDS} JACK${IS_LINKED},")
        list(APPEND ALC_SRCS alc/backends/jack.cpp)
        add_backend_libs(${JACK_LIBRARIES})
        list(APPEND INC_PATHS ${JACK_INCLUDE_DIRS})
    endif()
endif()
if(ALSOFT_REQUIRE_JACK AND NOT HAVE_JACK)
    message(FATAL_ERROR "Failed to enable required JACK backend")
endif()

# Check CoreAudio backend
option(ALSOFT_BACKEND_COREAUDIO "Enable CoreAudio backend" ON)
option(ALSOFT_REQUIRE_COREAUDIO "Require CoreAudio backend" OFF)
if(ALSOFT_BACKEND_COREAUDIO)
    find_library(COREAUDIO_FRAMEWORK NAMES CoreAudio)
    find_path(AUDIOUNIT_INCLUDE_DIR NAMES AudioUnit/AudioUnit.h)
    if(COREAUDIO_FRAMEWORK AND AUDIOUNIT_INCLUDE_DIR)
        set(HAVE_COREAUDIO 1)
        set(BACKENDS  "${BACKENDS} CoreAudio,")
        list(APPEND ALC_SRCS alc/backends/coreaudio.cpp)

        # Some versions of OSX may need the AudioToolbox framework. Add it if
        # it's found.
        find_library(AUDIOTOOLBOX_LIBRARY NAMES AudioToolbox)
        if(AUDIOTOOLBOX_LIBRARY)
            list(APPEND EXTRA_LIBS "-Wl,-framework,AudioToolbox")
        endif()

        if(CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|visionOS)$")
            find_library(COREFOUNDATION_FRAMEWORK NAMES CoreFoundation)
            if(COREFOUNDATION_FRAMEWORK)
                list(APPEND EXTRA_LIBS "-Wl,-framework,CoreFoundation")
            endif()
        else()
            list(APPEND EXTRA_LIBS "-Wl,-framework,AudioUnit,-framework,ApplicationServices")
        endif()
        list(APPEND EXTRA_LIBS "-Wl,-framework,CoreAudio")

        list(APPEND INC_PATHS ${AUDIOUNIT_INCLUDE_DIR})
    endif()
endif()
if(ALSOFT_REQUIRE_COREAUDIO AND NOT HAVE_COREAUDIO)
    message(FATAL_ERROR "Failed to enable required CoreAudio backend")
endif()

# Check for Oboe (Android) backend
option(ALSOFT_BACKEND_OBOE "Enable Oboe backend" ON)
option(ALSOFT_REQUIRE_OBOE "Require Oboe backend" OFF)
if(ALSOFT_BACKEND_OBOE)
    set(OBOE_TARGET )
    if(ANDROID)
        set(OBOE_SOURCE "" CACHE STRING "Source directory for Oboe.")
        if(OBOE_SOURCE)
            add_subdirectory(${OBOE_SOURCE} ./oboe EXCLUDE_FROM_ALL)
            set(OBOE_TARGET oboe)
        else()
            find_package(oboe CONFIG)
            if(NOT TARGET oboe::oboe)
                find_package(Oboe)
            endif()
            if(TARGET oboe::oboe)
                set(OBOE_TARGET "oboe::oboe")
            endif()
        endif()
    endif()

    if(OBOE_TARGET)
        set(HAVE_OBOE 1)
        set(BACKENDS  "${BACKENDS} Oboe,")
        list(APPEND ALC_SRCS alc/backends/oboe.cpp)
        list(APPEND EXTRA_LIBS ${OBOE_TARGET})
    endif()
endif()
if(ALSOFT_REQUIRE_OBOE AND NOT HAVE_OBOE)
    message(FATAL_ERROR "Failed to enable required Oboe backend")
endif()

# Check for OpenSL (Android) backend
option(ALSOFT_BACKEND_OPENSL "Enable OpenSL backend" ON)
option(ALSOFT_REQUIRE_OPENSL "Require OpenSL backend" OFF)
if(ALSOFT_BACKEND_OPENSL)
    find_package(OpenSL)
    if(OPENSL_FOUND)
        set(HAVE_OPENSL 1)
        set(BACKENDS  "${BACKENDS} OpenSL${IS_LINKED},")
        list(APPEND ALC_SRCS alc/backends/opensl.cpp)
        add_backend_libs(${OPENSL_LIBRARIES})
        list(APPEND INC_PATHS ${OPENSL_INCLUDE_DIRS})
    endif()
endif()
if(ALSOFT_REQUIRE_OPENSL AND NOT HAVE_OPENSL)
    message(FATAL_ERROR "Failed to enable required OpenSL backend")
endif()

# Check PortAudio backend
option(ALSOFT_BACKEND_PORTAUDIO "Enable PortAudio backend" ON)
option(ALSOFT_REQUIRE_PORTAUDIO "Require PortAudio backend" OFF)
if(ALSOFT_BACKEND_PORTAUDIO)
    find_package(PortAudio)
    if(PORTAUDIO_FOUND)
        set(HAVE_PORTAUDIO 1)
        set(BACKENDS  "${BACKENDS} PortAudio${IS_LINKED},")
        list(APPEND ALC_SRCS alc/backends/portaudio.cpp)
        add_backend_libs(${PORTAUDIO_LIBRARIES})
        list(APPEND INC_PATHS ${PORTAUDIO_INCLUDE_DIRS})
    endif()
endif()
if(ALSOFT_REQUIRE_PORTAUDIO AND NOT HAVE_PORTAUDIO)
    message(FATAL_ERROR "Failed to enable required PortAudio backend")
endif()

# Check for SDL2 or SDL3 backend
# Off by default, since it adds a runtime dependency. Additionally, both SDL2
# and SDL3 can't be enabled simultaneously.
option(ALSOFT_BACKEND_SDL3 "Enable SDL3 backend" OFF)
option(ALSOFT_REQUIRE_SDL3 "Require SDL3 backend" OFF)
if(ALSOFT_BACKEND_SDL3)
    if(SDL3_FOUND)
        set(HAVE_SDL3 1)
        set(BACKENDS  "${BACKENDS} SDL3,")
        list(APPEND ALC_SRCS alc/backends/sdl3.cpp)
        list(APPEND EXTRA_LIBS SDL3::SDL3)
    else()
        message(STATUS "Could NOT find SDL3")
    endif()
endif()
if(ALSOFT_REQUIRE_SDL3 AND NOT HAVE_SDL3)
    message(FATAL_ERROR "Failed to enable required SDL3 backend")
endif()

option(ALSOFT_BACKEND_SDL2 "Enable SDL2 backend" OFF)
option(ALSOFT_REQUIRE_SDL2 "Require SDL2 backend" OFF)
if(ALSOFT_BACKEND_SDL2 AND NOT HAVE_SDL3)
    find_package(SDL2)
    if(SDL2_FOUND)
        set(HAVE_SDL2 1)
        set(BACKENDS  "${BACKENDS} SDL2,")
        list(APPEND ALC_SRCS alc/backends/sdl2.cpp)
        list(APPEND EXTRA_LIBS SDL2::SDL2)
    else()
        message(STATUS "Could NOT find SDL2")
    endif()
endif()
if(ALSOFT_REQUIRE_SDL2 AND NOT HAVE_SDL2)
    message(FATAL_ERROR "Failed to enable required SDL2 backend")
endif()

# Optionally enable the Wave Writer backend
option(ALSOFT_BACKEND_WAVE "Enable Wave Writer backend" ON)
if(ALSOFT_BACKEND_WAVE)
    set(HAVE_WAVE 1)
    set(BACKENDS  "${BACKENDS} WaveFile,")
    list(APPEND ALC_SRCS alc/backends/wave.cpp)
endif()

# This is always available
set(BACKENDS  "${BACKENDS} Null")


# Get the known version info to create version.h
set(LIB_VERSION ${OpenAL_VERSION})
set(LIB_VERSION_NUM ${OpenAL_VERSION_MAJOR},${OpenAL_VERSION_MINOR},${OpenAL_VERSION_PATCH},0)
find_package(Git)
if(ALSOFT_UPDATE_BUILD_VERSION AND GIT_FOUND AND EXISTS "${OpenAL_SOURCE_DIR}/.git")
    set(GIT_DIR "${OpenAL_SOURCE_DIR}/.git")

    # Check if this is a submodule, if it is then find the .git directory
    if(NOT IS_DIRECTORY "${OpenAL_SOURCE_DIR}/.git")
        file(READ ${GIT_DIR} submodule)
        string(REGEX REPLACE "gitdir: (.*)$" "\\1" GIT_DIR_RELATIVE ${submodule})
        string(STRIP ${GIT_DIR_RELATIVE} GIT_DIR_RELATIVE)
        get_filename_component(SUBMODULE_DIR ${GIT_DIR} PATH)
        get_filename_component(GIT_DIR ${SUBMODULE_DIR}/${GIT_DIR_RELATIVE} ABSOLUTE)
    endif()

    # Get the current working branch and its latest abbreviated commit hash
    add_custom_command(OUTPUT "${OpenAL_BINARY_DIR}/version_witness.txt"
        BYPRODUCTS "${OpenAL_BINARY_DIR}/version.h"
        COMMAND ${CMAKE_COMMAND} -D GIT_EXECUTABLE=${GIT_EXECUTABLE}
            -D LIB_VERSION=${LIB_VERSION} -D LIB_VERSION_NUM=${LIB_VERSION_NUM}
            -D SRC=${OpenAL_SOURCE_DIR}/version.h.in -D DST=${OpenAL_BINARY_DIR}/version.h
            -P ${OpenAL_SOURCE_DIR}/version.cmake
        COMMAND ${CMAKE_COMMAND} -E touch "${OpenAL_BINARY_DIR}/version_witness.txt"
        WORKING_DIRECTORY "${OpenAL_SOURCE_DIR}"
        MAIN_DEPENDENCY "${OpenAL_SOURCE_DIR}/version.h.in"
        DEPENDS "${GIT_DIR}/index" "${OpenAL_SOURCE_DIR}/version.cmake"
        VERBATIM
    )

    add_custom_target(alsoft.build_version DEPENDS "${OpenAL_BINARY_DIR}/version_witness.txt")
else()
    set(GIT_BRANCH "")
    set(GIT_COMMIT_HASH "")
    configure_file(
        "${OpenAL_SOURCE_DIR}/version.h.in"
        "${OpenAL_BINARY_DIR}/version.h")
endif()


set(HRTF_DATA_FILES )
set(HRTF_DATA_TARGETS )
option(ALSOFT_EMBED_HRTF_DATA "Embed the HRTF data files (increases library footprint)" ON)
if(ALSOFT_EMBED_HRTF_DATA)
    macro(make_hrtf_header FILENAME VARNAME)
        set(infile "${OpenAL_SOURCE_DIR}/hrtf/${FILENAME}")
        set(outfile "${OpenAL_BINARY_DIR}/${VARNAME}.hpp")
        set(witnessfile "${OpenAL_BINARY_DIR}/${VARNAME}_witness.txt")

        add_custom_command(OUTPUT "${witnessfile}"
            BYPRODUCTS "${outfile}"
            COMMAND ${CMAKE_COMMAND} -D "INPUT_FILE=${infile}" -D "OUTPUT_FILE=${outfile}"
                -D "VARNAME=${VARNAME}" -P "${CMAKE_MODULE_PATH}/bin2h.script.cmake"
            COMMAND ${CMAKE_COMMAND} -E touch "${OpenAL_BINARY_DIR}/${VARNAME}_witness.txt"
            WORKING_DIRECTORY "${OpenAL_SOURCE_DIR}"
            MAIN_DEPENDENCY "${infile}"
            DEPENDS "${CMAKE_MODULE_PATH}/bin2h.script.cmake"
            VERBATIM
        )

        add_custom_target(alsoft.${VARNAME}_data DEPENDS "${witnessfile}")
        list(APPEND HRTF_DATA_FILES "${outfile}")
        list(APPEND HRTF_DATA_TARGETS "alsoft.${VARNAME}_data")
    endmacro()

    make_hrtf_header("Default HRTF.mhr" "default_hrtf")
endif()

# Set a 16KB page size for Android
if(ANDROID)
    set(CPP_DEFS ${CPP_DEFS} __BIONIC_NO_PAGE_SIZE_MACRO)
    check_linker_flag(C "-Wl,-z,max-page-size=16384" HAS_MAX_PAGE_SIZE_16384)
    if(HAS_MAX_PAGE_SIZE_16384)
        list(APPEND LINKER_FLAGS "-Wl,-z,max-page-size=16384")
    endif()
endif()


if(ALSOFT_UTILS)
    find_package(MySOFA)
    if(NOT ALSOFT_NO_CONFIG_UTIL)
        find_package(Qt6Widgets QUIET)
        if(NOT Qt6Widgets_FOUND)
            message(STATUS "Could NOT find Qt6Widgets")
        endif()
    endif()
endif()
if(ALSOFT_UTILS OR ALSOFT_EXAMPLES)
    find_package(SndFile)
endif()
if(ALSOFT_EXAMPLES AND SDL3_FOUND)
    find_package(FFmpeg COMPONENTS AVFORMAT AVCODEC AVUTIL SWSCALE SWRESAMPLE)
endif()

if(NOT WIN32)
    set(LIBNAME "openal")
else()
    set(LIBNAME "OpenAL32")
endif()

# Needed for openal.pc.in
set(prefix ${CMAKE_INSTALL_PREFIX})
set(exec_prefix "\${prefix}")
set(libdir "${CMAKE_INSTALL_FULL_LIBDIR}")
set(bindir "${CMAKE_INSTALL_FULL_BINDIR}")
set(includedir "${CMAKE_INSTALL_FULL_INCLUDEDIR}")
set(PACKAGE_VERSION "${OpenAL_VERSION}")
set(PKG_CONFIG_CFLAGS )
set(PKG_CONFIG_PRIVATE_LIBS )
if(LIBTYPE STREQUAL "STATIC")
    set(PKG_CONFIG_CFLAGS -DAL_LIBTYPE_STATIC)
    foreach(FLAG  ${LINKER_FLAGS} ${EXTRA_LIBS} ${MATH_LIB})
        # If this is already a linker flag, or is a full path+file, add it
        # as-is. If it's an SDL2 or SDL3 target, add the link flag for it.
        # Otherwise, it's a name intended to be dressed as -lname.
        if(FLAG MATCHES "^-.*" OR EXISTS "${FLAG}")
            set(PKG_CONFIG_PRIVATE_LIBS "${PKG_CONFIG_PRIVATE_LIBS} ${FLAG}")
        elseif(FLAG MATCHES "^SDL2::SDL2")
            set(PKG_CONFIG_PRIVATE_LIBS "${PKG_CONFIG_PRIVATE_LIBS} -lSDL2")
        elseif(FLAG MATCHES "^SDL3::SDL3")
            set(PKG_CONFIG_PRIVATE_LIBS "${PKG_CONFIG_PRIVATE_LIBS} -lSDL3")
        else()
            set(PKG_CONFIG_PRIVATE_LIBS "${PKG_CONFIG_PRIVATE_LIBS} -l${FLAG}")
        endif()
    endforeach()
endif()

if(UNIX_ELF)
  if(ALSOFT_DLOPEN_NOTES)
    set(CHECK_ELF_DLNOTES_SRC [==[
    #ifndef __ELF__
      ELF DL notes is only supported on ELF platforms
    #endif
    __attribute__ ((used,aligned(4),section(".note.dlopen"))) static const struct {
      struct { int a; int b; int c; } hdr; char name[4]; __attribute__((aligned(4))) char json[24];
    } dlnote = { { 4, 0x407c0c0aU, 16 }, "FDO", "[\\"a\\":{\\"a\\":\\"1\\",\\"b\\":\\"2\\"}]" };
    int main(int argc, char *argv[]) {
      return argc + dlnote.hdr.a;
    }
    ]==])
    check_c_source_compiles("${CHECK_ELF_DLNOTES_SRC}" COMPILER_SUPPORTS_ELFNOTES)
    if(COMPILER_SUPPORTS_ELFNOTES)
      set(HAVE_DLOPEN_NOTES TRUE)
    endif()
  endif()
endif()

# End configuration
configure_file(
    "${OpenAL_SOURCE_DIR}/config.h.in"
    "${OpenAL_BINARY_DIR}/config.h")
configure_file(
    "${OpenAL_SOURCE_DIR}/config_backends.h.in"
    "${OpenAL_BINARY_DIR}/config_backends.h")
configure_file(
    "${OpenAL_SOURCE_DIR}/config_simd.h.in"
    "${OpenAL_BINARY_DIR}/config_simd.h")
configure_file(
    "${OpenAL_SOURCE_DIR}/openal.pc.in"
    "${OpenAL_BINARY_DIR}/openal.pc"
    @ONLY)


set(PUBLIC_MODULES )
set(MODULES_TARGET )
if(HAVE_CXXMODULES)
    set(PUBLIC_MODULES  modules/alc.cppm modules/al.cppm modules/alstd.cppm modules/efx.cppm
        modules/alext.cppm modules/openal.cppm)

    # For importing while building the examples and utilities (functions are
    # set to be imported from the shared library, or as free functions with
    # static library builds).
    # TODO: Expose a "pure" version of this target for projects that have
    # OpenAL Soft as a sub-project in its own build? It would depend on the
    # parent or builder setting properties globally for this to inherit the
    # desired build settings, since modules need to build with the same
    # settings as the sources they're imported into.
    add_library(alsoft.api-modules OBJECT EXCLUDE_FROM_ALL)
    target_sources(alsoft.api-modules PUBLIC FILE_SET CXX_MODULES FILES ${PUBLIC_MODULES})
    target_include_directories(alsoft.api-modules PRIVATE ${OpenAL_SOURCE_DIR}/include)
    target_compile_definitions(alsoft.api-modules PRIVATE ${CPP_DEFS})
    target_compile_options(alsoft.api-modules PRIVATE ${C_FLAGS})
    target_link_libraries(alsoft.api-modules PRIVATE Threads::Threads)
    set_target_properties(alsoft.api-modules PROPERTIES ${ALSOFT_STD_VERSION_PROPS}
        POSITION_INDEPENDENT_CODE TRUE)
    add_library(alsoft::api-modules ALIAS alsoft.api-modules)
    set(MODULES_TARGET alsoft::api-modules)

    # For importing while building the library (functions are set to be
    # exported from the shared library).
    add_library(alsoft.buildapi-modules OBJECT EXCLUDE_FROM_ALL)
    target_sources(alsoft.buildapi-modules PUBLIC FILE_SET CXX_MODULES FILES ${PUBLIC_MODULES})
    target_compile_definitions(alsoft.buildapi-modules PRIVATE AL_ALEXT_PROTOTYPES
        "ALC_API=${EXPORT_DECL}" "AL_API=${EXPORT_DECL}" ${CPP_DEFS})
    target_compile_options(alsoft.buildapi-modules PRIVATE ${C_FLAGS})
    target_link_libraries(alsoft.buildapi-modules PRIVATE Threads::Threads)
    set_target_properties(alsoft.buildapi-modules PROPERTIES ${ALSOFT_STD_VERSION_PROPS}
        POSITION_INDEPENDENT_CODE TRUE)
    add_library(alsoft::buildapi-modules ALIAS alsoft.buildapi-modules)
endif()

add_library(alsoft.common STATIC EXCLUDE_FROM_ALL)
if(CMAKE_VERSION GREATER_EQUAL 3.23)
    target_sources(alsoft.common PRIVATE ${COMMON_SRCS}
        PUBLIC FILE_SET HEADERS FILES ${COMMON_HDRS})
    if(HAVE_CXXMODULES)
        set(BASES ${CMAKE_CURRENT_SOURCE_DIR})
        if(STD_MODULE_FILENAME)
            cmake_path(GET STD_MODULE_FILENAME PARENT_PATH STD_MODULE_PATH)
            list(APPEND BASES "${STD_MODULE_PATH}")
            unset(STD_MODULE_PATH)
        endif()
        target_sources(alsoft.common PUBLIC FILE_SET CXX_MODULES FILES ${COMMON_MODS}
            BASE_DIRS ${BASES})
        unset(BASES)
    endif()
else()
    target_sources(alsoft.common PRIVATE ${COMMON_SRCS} PUBLIC ${COMMON_HDRS})
endif()
target_include_directories(alsoft.common
    PUBLIC ${OpenAL_BINARY_DIR} ${OpenAL_SOURCE_DIR}/common ${OpenAL_SOURCE_DIR}/gsl/include)
target_compile_definitions(alsoft.common PUBLIC ${CPP_DEFS})
target_compile_options(alsoft.common PUBLIC ${C_FLAGS})
target_link_libraries(alsoft.common PUBLIC Threads::Threads ${LINKER_FLAGS} alsoft::fmt)
set_target_properties(alsoft.common PROPERTIES ${ALSOFT_STD_VERSION_PROPS}
    POSITION_INDEPENDENT_CODE TRUE)
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND DEFINED CMAKE_OSX_DEPLOYMENT_TARGET
    AND CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "10.13")
    check_cxx_compiler_flag("-faligned-allocation" HAVE_FALIGNED_ALLOCATION)
    if(HAVE_FALIGNED_ALLOCATION)
        # Targeting versions prior to macOS 10.13 requires specifying custom
        # alignment-aware operators, which we do. This lets the compiler know
        # they exist and it can use them.
        target_compile_options(alsoft.common PUBLIC "-faligned-allocation")
    endif()
endif()
add_library(alsoft::common ALIAS alsoft.common)

if(HAVE_CXXMODULES)
    add_library(alsoft.core-modules OBJECT EXCLUDE_FROM_ALL)
    target_sources(alsoft.core-modules PUBLIC FILE_SET CXX_MODULES FILES ${CORE_MODS})
    target_compile_definitions(alsoft.core-modules PRIVATE AL_ALEXT_PROTOTYPES
        "ALC_API=${EXPORT_DECL}" "AL_API=${EXPORT_DECL}" ${CPP_DEFS})
    target_include_directories(alsoft.core-modules PRIVATE
        ${INC_PATHS} ${OpenAL_BINARY_DIR} ${OpenAL_SOURCE_DIR} ${OpenAL_SOURCE_DIR}/include
        ${OpenAL_SOURCE_DIR}/common
    )
    target_link_libraries(alsoft.core-modules PRIVATE alsoft::common ${EXTRA_LIBS} ${MATH_LIB})
    set_target_properties(alsoft.core-modules PROPERTIES ${ALSOFT_STD_VERSION_PROPS}
        POSITION_INDEPENDENT_CODE TRUE)
endif()


unset(HAS_ROUTER)
set(IMPL_TARGET OpenAL) # Either OpenAL or soft_oal.


set(NEED_ANALYZE_SOURCE_FILES "")
foreach(obj ${OPENAL_SRCS} ${OPENAL_HDRS} ${ALC_SRCS} ${ALC_HDRS} ${CORE_SRCS} ${CORE_HDRS}
    ${CORE_MODS} ${COMMON_SRCS} ${COMMON_HDRS} ${COMMON_MODS} ${PUBLIC_MODULES})
    if(IS_ABSOLUTE "${obj}")
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${obj}")
    else()
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/${obj}")
    endif()
endforeach()

set(TARGET_PUBLIC_HEADERS include/AL/al.h include/AL/alc.h include/AL/alext.h include/AL/efx.h
    include/AL/efx-presets.h)

# Build main library
if(LIBTYPE STREQUAL "STATIC")
    if(TARGET alsoft.api-modules)
        target_compile_definitions(alsoft.api-modules PUBLIC AL_LIBTYPE_STATIC)
    endif()

    add_library(${IMPL_TARGET} STATIC)
    if(CMAKE_VERSION GREATER_EQUAL 3.23)
        target_sources(${IMPL_TARGET}
            PRIVATE ${COMMON_SRCS} ${OPENAL_SRCS} ${ALC_SRCS} ${CORE_SRCS}
            PRIVATE FILE_SET internal_headers TYPE HEADERS
                FILES ${COMMON_HDRS} ${OPENAL_HDRS} ${ALC_HDRS} ${CORE_HDRS}
            PUBLIC FILE_SET public_headers TYPE HEADERS
                BASE_DIRS "${OpenAL_SOURCE_DIR}/include" FILES ${TARGET_PUBLIC_HEADERS}
        )
        if(HAVE_CXXMODULES)
            set(BASES ${CMAKE_CURRENT_SOURCE_DIR})
            if(STD_MODULE_FILENAME)
                cmake_path(GET STD_MODULE_FILENAME PARENT_PATH STD_MODULE_PATH)
                list(APPEND BASES "${STD_MODULE_PATH}")
                unset(STD_MODULE_PATH)
            endif()
            target_sources(${IMPL_TARGET} PRIVATE FILE_SET CXX_MODULES
                FILES ${COMMON_MODS} ${CORE_MODS} BASE_DIRS ${BASES})
            unset(BASES)
        endif()
    else()
        target_sources(${IMPL_TARGET} PRIVATE ${COMMON_SRCS} ${COMMON_HDRS} ${OPENAL_SRCS}
            ${OPENAL_HDRS} ${ALC_SRCS} ${ALC_HDRS} ${CORE_SRCS} ${CORE_HDRS})
    endif()
    target_compile_definitions(${IMPL_TARGET} PUBLIC AL_LIBTYPE_STATIC)
    target_include_directories(${IMPL_TARGET} PRIVATE ${OpenAL_SOURCE_DIR}/gsl/include)
    target_link_libraries(${IMPL_TARGET} PRIVATE Threads::Threads ${LINKER_FLAGS} ${EXTRA_LIBS}
        ${MATH_LIB} $<BUILD_LOCAL_INTERFACE:alsoft::fmt>)

    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND DEFINED CMAKE_OSX_DEPLOYMENT_TARGET
        AND CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "10.13")
        # The static library doesn't link with alsoft::common, so needs this
        # compile flag set for itself.
        target_compile_options(${IMPL_TARGET} PRIVATE "-faligned-allocation")
    endif()

    if(WIN32)
        # This option is for static linking OpenAL Soft into another project
        # that already defines the IDs. It is up to that project to ensure all
        # required IDs are defined.
        option(ALSOFT_NO_UID_DEFS "Do not define GUIDs, IIDs, CLSIDs, or PropertyKeys" OFF)
        if(ALSOFT_NO_UID_DEFS)
            target_compile_definitions(${IMPL_TARGET} PRIVATE AL_NO_UID_DEFS)
        endif()
    endif()
else()
    set(RC_CONFIG resources/openal32.rc)
    if(WIN32 AND ALSOFT_BUILD_ROUTER)
        set(ROUTER_MODULES_TARGET )
        if(HAVE_CXXMODULES)
            add_library(alsoft.router-modules OBJECT EXCLUDE_FROM_ALL)
            target_sources(alsoft.router-modules PUBLIC FILE_SET CXX_MODULES FILES
                router/router.cppm)
            target_compile_definitions(alsoft.router-modules PRIVATE AL_ALEXT_PROTOTYPES
                "ALC_API=${EXPORT_DECL}" "AL_API=${EXPORT_DECL}" ${CPP_DEFS})
            target_compile_options(alsoft.router-modules PRIVATE ${C_FLAGS})
            target_link_libraries(alsoft.router-modules PRIVATE Threads::Threads alsoft::fmt
                PUBLIC alsoft::buildapi-modules alsoft::common)
            set_target_properties(alsoft.router-modules PROPERTIES ${ALSOFT_STD_VERSION_PROPS}
                POSITION_INDEPENDENT_CODE TRUE)
            set(ROUTER_MODULES_TARGET alsoft.router-modules)
            list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/router/router.cppm")
        endif()

        add_library(OpenAL SHARED)
        if(CMAKE_VERSION GREATER_EQUAL 3.23)
            target_sources(OpenAL
                PRIVATE resources/router.rc router/router.cpp router/alc.cpp router/al.cpp
                PUBLIC FILE_SET public_headers TYPE HEADERS
                    BASE_DIRS "${OpenAL_SOURCE_DIR}/include" FILES ${TARGET_PUBLIC_HEADERS})
            if(NOT HAVE_CXXMODULES)
                target_sources(OpenAL PRIVATE FILE_SET internal_headers TYPE HEADERS
                    FILES router/router.h)
            endif()
        else()
            target_sources(OpenAL PRIVATE resources/router.rc router/router.cpp router/router.h
                router/alc.cpp router/al.cpp)
        endif()
        target_compile_definitions(OpenAL
            PRIVATE AL_BUILD_LIBRARY AL_ALEXT_PROTOTYPES "ALC_API=${EXPORT_DECL}"
            "AL_API=${EXPORT_DECL}" ${CPP_DEFS})
        target_link_libraries(OpenAL PRIVATE alsoft::common ${ROUTER_MODULES_TARGET})
        target_include_directories(OpenAL
            PUBLIC
                $<BUILD_INTERFACE:${OpenAL_SOURCE_DIR}/include>
                $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
            PRIVATE
                ${OpenAL_SOURCE_DIR}/common
                ${OpenAL_BINARY_DIR}
        )
        set_target_properties(OpenAL PROPERTIES ${ALSOFT_STD_VERSION_PROPS} PREFIX ""
            OUTPUT_NAME ${LIBNAME})
        if(TARGET alsoft.build_version)
            add_dependencies(OpenAL alsoft.build_version)
        endif()
        set(HAS_ROUTER 1)

        set(LIBNAME "soft_oal")
        set(IMPL_TARGET soft_oal)
        set(RC_CONFIG resources/soft_oal.rc)
    endif()

    add_library(${IMPL_TARGET} SHARED)
    if(CMAKE_VERSION GREATER_EQUAL 3.23)
        target_sources(${IMPL_TARGET}
            PRIVATE ${OPENAL_SRCS} ${ALC_SRCS} ${CORE_SRCS} ${RC_CONFIG}
            PRIVATE FILE_SET internal_headers TYPE HEADERS
                FILES ${OPENAL_HDRS} ${ALC_HDRS} ${CORE_HDRS}
            PUBLIC FILE_SET public_headers TYPE HEADERS
                BASE_DIRS "${OpenAL_SOURCE_DIR}/include" FILES ${TARGET_PUBLIC_HEADERS})
        # FIXME: Why can't I do this without CMake complaining that the private
        # alsoft.common and alsoft.fmt libs aren't in some export set? Yet
        # adding alsoft.core-modules as another lib that has the modules works
        # without error?
        #if(HAVE_CXXMODULES)
        #    target_sources(${IMPL_TARGET} PRIVATE FILE_SET CXX_MODULES FILES ${CORE_MODS})
        #endif()
    else()
        target_sources(${IMPL_TARGET} PRIVATE ${OPENAL_SRCS} ${OPENAL_HDRS} ${ALC_SRCS} ${ALC_HDRS}
            ${CORE_SRCS} ${CORE_HDRS} ${RC_CONFIG} ${TARGET_PUBLIC_HEADERS})
    endif()

    if(WIN32)
        set_target_properties(${IMPL_TARGET} PROPERTIES PREFIX "")
    endif()
    target_link_libraries(${IMPL_TARGET} PRIVATE alsoft::common ${EXTRA_LIBS} ${MATH_LIB})
    # FIXME: Can't have the modules as part of ${IMPL_TARGET} directly for some
    # reason, causing problems with the private alsoft.common and alsoft.fmt
    # libs, so they're added through this target to work around the bug.
    if(HAVE_CXXMODULES)
        target_link_libraries(${IMPL_TARGET} PRIVATE alsoft::buildapi-modules alsoft.core-modules)
    endif()

    if(ALSOFT_UWP)
        find_package(cppwinrt CONFIG)
        if(TARGET Microsoft::CppWinRT)
            target_link_libraries(${IMPL_TARGET} PRIVATE Microsoft::CppWinRT)
        else()
            set(ALSOFT_CPPWINRT_VERSION "2.0.230706.1" CACHE STRING "The soft-oal default cppwinrt version")

            find_program(NUGET_EXE NAMES nuget)
            if(NOT NUGET_EXE)
                message("NUGET.EXE not found.")
                message(FATAL_ERROR "Please install this executable, and run CMake again.")
            endif()

            execute_process(COMMAND ${NUGET_EXE} install "Microsoft.Windows.CppWinRT"
                -Version ${ALSOFT_CPPWINRT_VERSION} -ExcludeVersion
                -OutputDirectory "${CMAKE_BINARY_DIR}/packages")

            set_target_properties(${IMPL_TARGET} PROPERTIES
                VS_PROJECT_IMPORT ${CMAKE_BINARY_DIR}/packages/Microsoft.Windows.CppWinRT/build/native/Microsoft.Windows.CppWinRT.props
            )
            target_link_libraries(${IMPL_TARGET} PRIVATE ${CMAKE_BINARY_DIR}/packages/Microsoft.Windows.CppWinRT/build/native/Microsoft.Windows.CppWinRT.targets)
        endif()
    endif()

    if(NOT WIN32 AND NOT APPLE)
        # FIXME: This doesn't put a dependency on the version script. Changing
        # the version script will not cause a relink as it should.
        target_link_options(${IMPL_TARGET} PRIVATE
            "-Wl,--version-script=${OpenAL_SOURCE_DIR}/libopenal.version")
    endif()

    if(APPLE AND ALSOFT_OSX_FRAMEWORK)
        # Sets framework name to soft_oal to avoid ambiguity with the system OpenAL.framework
        set(LIBNAME "soft_oal")
        if(GIT_FOUND)
            execute_process(COMMAND ${GIT_EXECUTABLE} rev-list --count HEAD
                TIMEOUT 5
                OUTPUT_VARIABLE BUNDLE_VERSION
                OUTPUT_STRIP_TRAILING_WHITESPACE)
        else()
            set(BUNDLE_VERSION 1)
        endif()

        # Build: Fix rpath in iOS shared libraries
        # If this flag is not set, the final dylib binary ld path will be
        # /User/xxx/*/soft_oal.framework/soft_oal, which can't be loaded by iOS devices.
        # See also: https://github.com/libjpeg-turbo/libjpeg-turbo/commit/c80ddef7a4ce21ace9e3ca0fd190d320cc8cdaeb
        if(NOT CMAKE_SHARED_LIBRARY_RUNTIME_C_FLAG)
            set(CMAKE_SHARED_LIBRARY_RUNTIME_C_FLAG "-Wl,-rpath,")
        endif()

        set(_alsoft_bundle_id "org.openal-soft.openal")
        set_target_properties(${IMPL_TARGET} PROPERTIES
            FRAMEWORK TRUE
            FRAMEWORK_VERSION C
            MACOSX_FRAMEWORK_NAME "${IMPL_TARGET}"
            MACOSX_FRAMEWORK_IDENTIFIER "${_alsoft_bundle_id}"
            MACOSX_FRAMEWORK_SHORT_VERSION_STRING "${OpenAL_VERSION}"
            MACOSX_FRAMEWORK_BUNDLE_VERSION "${BUNDLE_VERSION}"
            XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY ""
            XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
            XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO"
            XCODE_ATTRIBUTE_SKIP_INSTALL "YES"
            XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym"
            XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS "YES"
            XCODE_ATTRIBUTE_ENABLE_STDEBUG_INFORMATION_FORMAT "dwarf-with-dsym"
            XCODE_ATTRIBUTE_CONFIGURATION_BUILD_DIR "$(inherited)"
            XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${_alsoft_bundle_id}"
            PUBLIC_HEADER "${TARGET_PUBLIC_HEADERS}"
            MACOSX_RPATH TRUE)
    endif()
endif()

target_include_directories(${IMPL_TARGET}
    PUBLIC
        $<BUILD_INTERFACE:${OpenAL_SOURCE_DIR}/include>
    INTERFACE
        $<BUILD_INTERFACE:${OpenAL_SOURCE_DIR}/include/AL>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/AL>
    PRIVATE
        ${INC_PATHS}
        ${OpenAL_BINARY_DIR}
        ${OpenAL_SOURCE_DIR}
        ${OpenAL_SOURCE_DIR}/common
)

set_target_properties(${IMPL_TARGET} PROPERTIES ${ALSOFT_STD_VERSION_PROPS}
    OUTPUT_NAME ${LIBNAME}
    VERSION ${OpenAL_VERSION}
    SOVERSION ${OpenAL_VERSION_MAJOR}
)
target_compile_definitions(${IMPL_TARGET}
    PRIVATE AL_BUILD_LIBRARY AL_ALEXT_PROTOTYPES "ALC_API=${EXPORT_DECL}" "AL_API=${EXPORT_DECL}"
    ${CPP_DEFS})
target_compile_options(${IMPL_TARGET} PRIVATE ${C_FLAGS})

if(TARGET alsoft.build_version)
    add_dependencies(${IMPL_TARGET} alsoft.build_version)
endif()
add_dependencies(${IMPL_TARGET} ${HRTF_DATA_TARGETS})

if(WIN32 AND MINGW AND ALSOFT_BUILD_IMPORT_LIB AND NOT LIBTYPE STREQUAL "STATIC")
    find_program(SED_EXECUTABLE NAMES sed DOC "sed executable")
    if(NOT SED_EXECUTABLE OR NOT CMAKE_DLLTOOL)
        message(STATUS "")
        if(NOT SED_EXECUTABLE)
            message(STATUS "WARNING: Cannot find sed, disabling .def/.lib generation")
        endif()
        if(NOT CMAKE_DLLTOOL)
            message(STATUS "WARNING: Cannot find dlltool, disabling .def/.lib generation")
        endif()
    else()
        target_link_options(OpenAL PRIVATE "-Wl,--output-def,${PROJECT_BINARY_DIR}/OpenAL32.def")
        add_custom_command(TARGET OpenAL POST_BUILD
            COMMAND "${SED_EXECUTABLE}" -i -e "s/ @[^ ]*//" OpenAL32.def
            COMMAND "${CMAKE_DLLTOOL}" -d OpenAL32.def -l OpenAL32.lib -D OpenAL32.dll
            # Technically OpenAL32.def was created by the build, but cmake
            # doesn't recognize it due to -Wl,--output-def,OpenAL32.def being
            # manually specified. But declaring the file here allows it to be
            # properly cleaned, e.g. during make clean.
            BYPRODUCTS OpenAL32.def OpenAL32.lib
            COMMENT "Stripping ordinals from OpenAL32.def and generating OpenAL32.lib..."
            VERBATIM
        )
    endif()
endif()

message(STATUS "")
message(STATUS "STL hardening level: ${HARDENING_LEVEL}")

if(HAS_ROUTER)
    message(STATUS "")
    message(STATUS "Building DLL router")
endif()

message(STATUS "")
message(STATUS "Building OpenAL with support for the following backends:")
message(STATUS "   ${BACKENDS}")
message(STATUS "")
message(STATUS "Building with support for CPU extensions:")
message(STATUS "    ${CPU_EXTS}")
message(STATUS "")
if(FPMATH_SET)
    message(STATUS "Building with SSE${FPMATH_SET} codegen")
    message(STATUS "")
endif()
if(ALSOFT_UWP)
    message(STATUS "Building with UWP support")
    message(STATUS "")
endif()
if(ALSOFT_EAX)
    message(STATUS "Building with legacy EAX extension support")
    message(STATUS "")
endif()

if(ALSOFT_EMBED_HRTF_DATA)
    message(STATUS "Embedding HRTF datasets")
    message(STATUS "")
endif()

# An alias for sub-project builds
add_library(OpenAL::OpenAL ALIAS OpenAL)

# Install main library
if(ALSOFT_INSTALL)
    configure_package_config_file(OpenALConfig.cmake.in OpenALConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/OpenAL)
    if(CMAKE_VERSION GREATER_EQUAL 3.23)
        install(TARGETS OpenAL EXPORT OpenAL FILE_SET public_headers
            FRAMEWORK DESTINATION ${CMAKE_INSTALL_LIBDIR}
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} ${CMAKE_INSTALL_INCLUDEDIR}/AL)
    else()
        install(TARGETS OpenAL EXPORT OpenAL
            FRAMEWORK DESTINATION ${CMAKE_INSTALL_LIBDIR}
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} ${CMAKE_INSTALL_INCLUDEDIR}/AL)
        install(DIRECTORY include/AL TYPE INCLUDE)
    endif()
    export(TARGETS OpenAL
        NAMESPACE OpenAL::
        FILE OpenALTargets.cmake)
    install(EXPORT OpenAL
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/OpenAL
        NAMESPACE OpenAL::
        FILE OpenALTargets.cmake)
    install(FILES "${OpenAL_BINARY_DIR}/openal.pc"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig")
    install(FILES "${OpenAL_BINARY_DIR}/OpenALConfig.cmake"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/OpenAL")
    if(TARGET soft_oal)
        install(TARGETS soft_oal)
    endif()
    message(STATUS "Installing library and headers")
else()
    message(STATUS "NOT installing library and headers")
endif()

if(ALSOFT_INSTALL_CONFIG)
    install(FILES alsoftrc.sample
        DESTINATION ${CMAKE_INSTALL_DATADIR}/openal)
    message(STATUS "Installing sample configuration")
endif()
if(ALSOFT_INSTALL_HRTF_DATA)
    install(DIRECTORY hrtf
        DESTINATION ${CMAKE_INSTALL_DATADIR}/openal)
    message(STATUS "Installing HRTF data files")
endif()
if(ALSOFT_INSTALL_AMBDEC_PRESETS)
    install(DIRECTORY presets
        DESTINATION ${CMAKE_INSTALL_DATADIR}/openal)
    message(STATUS "Installing AmbDec presets")
endif()
message(STATUS "")

set(UNICODE_FLAG )
if(MINGW)
    set(UNICODE_FLAG ${UNICODE_FLAG} -municode)
endif()

macro(add_utf8_main target)
    if(CMAKE_VERSION GREATER_EQUAL 3.23)
        target_sources(${target}
            PRIVATE FILE_SET internal_headers TYPE HEADERS
            FILES common/win_main_utf8.h
        )
    else()
        target_sources(${target} PRIVATE common/win_main_utf8.h)
    endif()
endmacro()

if(ALSOFT_UTILS)
    add_executable(openal-info utils/openal-info.c)
    add_utf8_main(openal-info)
    target_include_directories(openal-info
        PRIVATE ${OpenAL_BINARY_DIR} ${OpenAL_SOURCE_DIR}/common)
    target_compile_options(openal-info PRIVATE ${C_FLAGS})
    target_link_libraries(openal-info PRIVATE Threads::Threads ${LINKER_FLAGS} OpenAL
        ${UNICODE_FLAG})
    set_target_properties(openal-info PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
    list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/utils/openal-info.c")
    if(ALSOFT_INSTALL_UTILS)
        install(TARGETS openal-info)
    endif()

    if(SNDFILE_FOUND)
        add_executable(uhjdecoder utils/uhjdecoder.cpp)
        add_utf8_main(uhjdecoder)
        target_link_libraries(uhjdecoder PRIVATE alsoft::common SndFile::SndFile ${UNICODE_FLAG})
        set_target_properties(uhjdecoder PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/utils/uhjdecoder.cpp")

        add_executable(uhjencoder utils/uhjencoder.cpp)
        add_utf8_main(uhjencoder)
        target_link_libraries(uhjencoder PRIVATE alsoft::common SndFile::SndFile ${UNICODE_FLAG})
        set_target_properties(uhjencoder PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/utils/uhjencoder.cpp")
    endif()

    if(MYSOFA_FOUND)
        add_library(alsoft.sofa-support STATIC EXCLUDE_FROM_ALL utils/sofa-support.cpp
            utils/sofa-support.h)
        target_include_directories(alsoft.sofa-support PUBLIC ${OpenAL_SOURCE_DIR}/utils)
        target_link_libraries(alsoft.sofa-support PUBLIC alsoft::common MySOFA::MySOFA)
        set_target_properties(alsoft.sofa-support PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/utils/sofa-support.cpp"
            "${OpenAL_SOURCE_DIR}/utils/sofa-support.h")

        add_executable(makemhr)
        if(CMAKE_VERSION GREATER_EQUAL 3.23)
            target_sources(makemhr
                PRIVATE utils/makemhr/loaddef.cpp utils/makemhr/loadsofa.cpp
                    utils/makemhr/makemhr.cpp
                PRIVATE FILE_SET internal_headers TYPE HEADERS
                FILES utils/makemhr/loaddef.h utils/makemhr/loadsofa.h
                    utils/makemhr/makemhr.h common/win_main_utf8.h
            )
            if(HAVE_CXXMODULES)
                target_sources(makemhr
                    PRIVATE FILE_SET CXX_MODULES FILES utils/makemhr/makemhr.cppm)
            endif()
        else()
            target_sources(${target} PRIVATE utils/makemhr/loaddef.cpp utils/makemhr/loadsofa.cpp
                utils/makemhr/makemhr.cpp utils/makemhr/loaddef.h utils/makemhr/loadsofa.h
                utils/makemhr/makemhr.h common/win_main_utf8.h)
        endif()
        target_link_libraries(makemhr PRIVATE alsoft::common alsoft.sofa-support ${UNICODE_FLAG})
        set_target_properties(makemhr PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/utils/makemhr/loaddef.cpp"
            "${OpenAL_SOURCE_DIR}/utils/makemhr/loaddef.h"
            "${OpenAL_SOURCE_DIR}/utils/makemhr/loadsofa.cpp"
            "${OpenAL_SOURCE_DIR}/utils/makemhr/loadsofa.h"
            "${OpenAL_SOURCE_DIR}/utils/makemhr/makemhr.cpp"
            "${OpenAL_SOURCE_DIR}/utils/makemhr/makemhr.h")
        if(ALSOFT_INSTALL_UTILS)
            install(TARGETS makemhr)
        endif()

        add_executable(sofa-info utils/sofa-info.cpp)
        add_utf8_main(sofa-info)
        target_link_libraries(sofa-info PRIVATE alsoft::common alsoft.sofa-support ${UNICODE_FLAG})
        set_target_properties(sofa-info PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/utils/sofa-info.cpp")
    endif()
    message(STATUS "Building utility programs")

    if(NOT ALSOFT_NO_CONFIG_UTIL)
        add_subdirectory(utils/alsoft-config)
        if(TARGET alsoft-config)
            target_compile_definitions(alsoft-config PRIVATE ${CPP_DEFS})
            target_compile_options(alsoft-config PRIVATE ${C_FLAGS})
            # Don't include LINKER_FLAGS, which can unnecessarily static link
            # libgcc, libwinpthreads, and libstdc++, since Qt will dynamic link
            # them regardless.
            set_target_properties(alsoft-config PROPERTIES ${ALSOFT_STD_VERSION_PROPS}
                RUNTIME_OUTPUT_DIRECTORY ${OpenAL_BINARY_DIR})

            message(STATUS "Building configuration program")

            if(ALSOFT_INSTALL_UTILS)
                install(TARGETS alsoft-config)
            endif()
        endif()
    endif()
    message(STATUS "")
endif()


# Add a static library with common functions used by multiple example targets
add_library(alsoft.excommon STATIC EXCLUDE_FROM_ALL)
if(CMAKE_VERSION GREATER_EQUAL 3.23)
    target_sources(alsoft.excommon PRIVATE examples/common/alhelpers.c
        PUBLIC FILE_SET HEADERS FILES examples/common/alhelpers.h examples/common/alhelpers.hpp
            common/win_main_utf8.h)
    if(HAVE_CXXMODULES)
        target_sources(alsoft.excommon
            PUBLIC FILE_SET CXX_MODULES FILES examples/common/alhelpers.cppm)
    endif()
else()
    target_sources(alsoft.excommon PRIVATE examples/common/alhelpers.c
        PUBLIC examples/common/alhelpers.h examples/common/alhelpers.hpp common/win_main_utf8.h)
endif()
target_compile_definitions(alsoft.excommon PUBLIC ${CPP_DEFS})
target_include_directories(alsoft.excommon PUBLIC ${OpenAL_BINARY_DIR} ${OpenAL_SOURCE_DIR}/common)
target_compile_options(alsoft.excommon PUBLIC ${C_FLAGS})
target_link_libraries(alsoft.excommon PUBLIC Threads::Threads OpenAL
    PRIVATE ${RT_LIB} ${MODULES_TARGET} alsoft::common)
set_target_properties(alsoft.excommon PROPERTIES ${ALSOFT_STD_VERSION_PROPS})

if(ALSOFT_EXAMPLES)
    list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/common/alhelpers.c"
        "${OpenAL_SOURCE_DIR}/examples/common/alhelpers.h")

    add_executable(altonegen examples/altonegen.c)
    target_link_libraries(altonegen PRIVATE ${LINKER_FLAGS} ${MATH_LIB} alsoft.excommon
        ${UNICODE_FLAG})
    set_target_properties(altonegen PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
    list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/altonegen.c")

    add_executable(alrecord examples/alrecord.c)
    target_link_libraries(alrecord PRIVATE ${LINKER_FLAGS} alsoft.excommon ${UNICODE_FLAG})
    set_target_properties(alrecord PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
    list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/alrecord.c")

    add_executable(aldebug examples/aldebug.cpp)
    target_link_libraries(aldebug PRIVATE alsoft::common alsoft.excommon ${UNICODE_FLAG}
        ${MODULES_TARGET})
    set_target_properties(aldebug PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
    list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/aldebug.cpp")

    add_executable(allafplay examples/allafplay.cpp)
    target_link_libraries(allafplay PRIVATE alsoft::common alsoft.excommon ${UNICODE_FLAG}
        ${MODULES_TARGET})
    set_target_properties(allafplay PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
    list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/allafplay.cpp")

    if(ALSOFT_INSTALL_EXAMPLES)
        install(TARGETS altonegen alrecord aldebug allafplay)
    endif()

    message(STATUS "Building example programs")

    if(SNDFILE_FOUND)
        add_executable(alplay examples/alplay.c)
        target_link_libraries(alplay PRIVATE ${LINKER_FLAGS} SndFile::SndFile alsoft.excommon
            ${UNICODE_FLAG})
        set_target_properties(alplay PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/alplay.c")

        add_executable(alstream examples/alstream.c)
        target_link_libraries(alstream PRIVATE ${LINKER_FLAGS} SndFile::SndFile alsoft.excommon
            ${UNICODE_FLAG})
        set_target_properties(alstream PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/alstream.c")

        add_executable(alreverb examples/alreverb.c)
        target_link_libraries(alreverb PRIVATE ${LINKER_FLAGS} SndFile::SndFile alsoft.excommon
            ${UNICODE_FLAG})
        set_target_properties(alreverb PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/alreverb.c")

        add_executable(almultireverb examples/almultireverb.c)
        target_link_libraries(almultireverb
            PRIVATE ${LINKER_FLAGS} SndFile::SndFile alsoft.excommon ${MATH_LIB} ${UNICODE_FLAG})
        set_target_properties(almultireverb PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/almultireverb.c")

        add_executable(allatency examples/allatency.c)
        target_link_libraries(allatency PRIVATE ${LINKER_FLAGS} SndFile::SndFile alsoft.excommon
            ${UNICODE_FLAG})
        set_target_properties(allatency PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/allatency.c")

        add_executable(alhrtf examples/alhrtf.c)
        target_link_libraries(alhrtf
            PRIVATE ${LINKER_FLAGS} SndFile::SndFile alsoft.excommon ${MATH_LIB} ${UNICODE_FLAG})
        set_target_properties(alhrtf PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/alhrtf.c")

        add_executable(alstreamcb examples/alstreamcb.cpp)
        target_link_libraries(alstreamcb PRIVATE SndFile::SndFile alsoft::common alsoft.excommon
            ${UNICODE_FLAG} ${MODULES_TARGET})
        set_target_properties(alstreamcb PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/alstreamcb.cpp")

        add_executable(aldirect examples/aldirect.cpp)
        target_link_libraries(aldirect PRIVATE SndFile::SndFile alsoft::common alsoft.excommon
            ${UNICODE_FLAG} ${MODULES_TARGET})
        set_target_properties(aldirect PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/aldirect.cpp")

        add_executable(alconvolve examples/alconvolve.c)
        target_link_libraries(alconvolve PRIVATE SndFile::SndFile alsoft.excommon ${UNICODE_FLAG})
        set_target_properties(alconvolve PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/alconvolve.c")

        if(ALSOFT_INSTALL_EXAMPLES)
            install(TARGETS alplay alstream alreverb almultireverb allatency alhrtf aldirect)
        endif()

        message(STATUS "Building SndFile example programs")
    endif()

    # Can't safely use SDL3 and SDL2 together
    if(SDL3_FOUND AND NOT HAVE_SDL2)
        message(STATUS "Building SDL3 example programs")

        add_executable(alloopback examples/alloopback.c)
        target_link_libraries(alloopback PRIVATE ${LINKER_FLAGS} SDL3::SDL3 alsoft.excommon
            ${MATH_LIB})
        set_target_properties(alloopback PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
        list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/alloopback.c")

        if(ALSOFT_INSTALL_EXAMPLES)
            install(TARGETS alloopback)
        endif()

        set(FFVER_OK FALSE)
        if(FFMPEG_FOUND)
            set(FFVER_OK TRUE)
            if(AVFORMAT_VERSION VERSION_LESS "59.27.100")
                message(STATUS "libavformat is too old! (${AVFORMAT_VERSION}, wanted 59.27.100)")
                set(FFVER_OK FALSE)
            endif()
            if(AVCODEC_VERSION VERSION_LESS "59.37.100")
                message(STATUS "libavcodec is too old! (${AVCODEC_VERSION}, wanted 59.37.100)")
                set(FFVER_OK FALSE)
            endif()
            if(AVUTIL_VERSION VERSION_LESS "57.28.100")
                message(STATUS "libavutil is too old! (${AVUTIL_VERSION}, wanted 57.28.100)")
                set(FFVER_OK FALSE)
            endif()
            if(SWSCALE_VERSION VERSION_LESS "6.7.100")
                message(STATUS "libswscale is too old! (${SWSCALE_VERSION}, wanted 6.7.100)")
                set(FFVER_OK FALSE)
            endif()
            if(SWRESAMPLE_VERSION VERSION_LESS "4.7.100")
                message(STATUS "libswresample is too old! (${SWRESAMPLE_VERSION}, wanted 4.7.100)")
                set(FFVER_OK FALSE)
            endif()
        endif()
        if(FFVER_OK)
            add_executable(alffplay examples/alffplay.cpp)
            target_include_directories(alffplay PRIVATE ${FFMPEG_INCLUDE_DIRS})
            target_link_libraries(alffplay PRIVATE SDL3::SDL3 ${FFMPEG_LIBRARIES} alsoft::common
                alsoft.excommon ${MODULES_TARGET})
            set_target_properties(alffplay PROPERTIES ${ALSOFT_STD_VERSION_PROPS})
            list(APPEND NEED_ANALYZE_SOURCE_FILES "${OpenAL_SOURCE_DIR}/examples/alffplay.cpp")

            if(ALSOFT_INSTALL_EXAMPLES)
                install(TARGETS alffplay)
            endif()
            message(STATUS "Building SDL3+FFmpeg example programs")
        endif()
    endif()
    message(STATUS "")
endif()

set(CLANG_TIDY_EXECUTABLE "clang-tidy")
if(DEFINED ENV{CLANG_TIDY_EXECUTABLE})
    set(CLANG_TIDY_EXECUTABLE $ENV{CLANG_TIDY_EXECUTABLE})
endif()
add_custom_target(clang-tidy-check
    ${CLANG_TIDY_EXECUTABLE} -format-style=file -p ${CMAKE_BINARY_DIR}/compile_commands.json
        ${NEED_ANALYZE_SOURCE_FILES} ${HRTF_DATA_FILES}
    DEPENDS ${NEED_ANALYZE_SOURCE_FILES} ${HRTF_DATA_TARGETS})

if(ALSOFT_TESTS)
add_subdirectory(tests)
endif()
