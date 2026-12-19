cmake_minimum_required(VERSION 3.16)

project(quirewise-heif
    VERSION 0.1.0
    DESCRIPTION "Quirewise HEIF container with AVIF and HEIC image codecs (standalone C11)"
    LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

option(QUIREWISE_HEIF_BUILD_STATIC "Build the static library" ON)
option(QUIREWISE_HEIF_BUILD_SHARED "Build the shared library" ON)
option(QUIREWISE_HEIF_BUILD_EXAMPLES "Build the direct-call example" ON)
option(QUIREWISE_HEIF_BUILD_TESTS "Build the test suite" ON)
option(QUIREWISE_HEIF_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if(NOT QUIREWISE_HEIF_BUILD_STATIC AND NOT QUIREWISE_HEIF_BUILD_SHARED)
    message(FATAL_ERROR "At least one of QUIREWISE_HEIF_BUILD_STATIC / QUIREWISE_HEIF_BUILD_SHARED must be ON")
endif()

# ------------------------------------------------------------------
# Dependencies: Quirewise AV1 (QuirewiseAv1 package) and Quirewise HEVC
# (quirewise-hevc package, exported targets Quirewise::Hevc / HevcStatic).
# Both are consumed only through their installed public headers and CMake
# packages; there is no dependency on Image, PDF, the SDK or the CLI.
# ------------------------------------------------------------------
find_package(QuirewiseAv1 0.1 CONFIG REQUIRED)
find_package(quirewise-hevc 0.1 CONFIG REQUIRED)

set(QUIREWISE_HEIF_SOURCES
    src/heif_api.c
    src/heif_codec_av1.c
    src/heif_codec_hevc.c
    src/heif_parse.c
    src/heif_props.c
    src/heif_transform.c
    src/heif_util.c
    src/heif_write.c
)

set(QUIREWISE_HEIF_PUBLIC_HEADERS
    include/quirewise/heif/heif.h
)

function(quirewise_heif_apply_flags target)
    target_compile_features(${target} PUBLIC c_std_11)
    target_include_directories(${target}
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
        if(QUIREWISE_HEIF_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes
            -Wmissing-prototypes -Wold-style-definition)
        if(QUIREWISE_HEIF_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
    set_target_properties(${target} PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
        POSITION_INDEPENDENT_CODE ON)
endfunction()

set(QUIREWISE_HEIF_TARGETS "")

# ------------------------------------------------------------------
# Static library: Quirewise::HeifStatic
# ------------------------------------------------------------------
if(QUIREWISE_HEIF_BUILD_STATIC)
    add_library(quirewise_heif_static STATIC ${QUIREWISE_HEIF_SOURCES})
    add_library(Quirewise::HeifStatic ALIAS quirewise_heif_static)
    quirewise_heif_apply_flags(quirewise_heif_static)
    target_compile_definitions(quirewise_heif_static PUBLIC QWHEIF_STATIC)
    target_link_libraries(quirewise_heif_static PRIVATE
        Quirewise::av1 Quirewise::HevcStatic)
    set_target_properties(quirewise_heif_static PROPERTIES
        OUTPUT_NAME quirewise_heif_static
        EXPORT_NAME HeifStatic
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
    list(APPEND QUIREWISE_HEIF_TARGETS quirewise_heif_static)
endif()

# ------------------------------------------------------------------
# Shared library: Quirewise::Heif
# ------------------------------------------------------------------
if(QUIREWISE_HEIF_BUILD_SHARED)
    add_library(quirewise_heif SHARED ${QUIREWISE_HEIF_SOURCES})
    add_library(Quirewise::Heif ALIAS quirewise_heif)
    quirewise_heif_apply_flags(quirewise_heif)
    target_compile_definitions(quirewise_heif PRIVATE QWHEIF_BUILDING_DLL)
    target_link_libraries(quirewise_heif PRIVATE
        Quirewise::av1-shared Quirewise::Hevc)
    set_target_properties(quirewise_heif PROPERTIES
        OUTPUT_NAME quirewise_heif
        EXPORT_NAME Heif
        C_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
    if(UNIX)
        set_target_properties(quirewise_heif PROPERTIES
            VERSION ${PROJECT_VERSION}
            SOVERSION ${PROJECT_VERSION_MAJOR})
    endif()
    # Reproducible shared binaries: omit toolchain build timestamps so two
    # builds from the same inputs produce byte-identical release archives.
    if(MINGW)
        target_link_options(quirewise_heif PRIVATE "-Wl,--no-insert-timestamp")
    elseif(MSVC)
        target_link_options(quirewise_heif PRIVATE "/Brepro")
    endif()
    list(APPEND QUIREWISE_HEIF_TARGETS quirewise_heif)
endif()

if(QUIREWISE_HEIF_BUILD_STATIC)
    set(QUIREWISE_HEIF_LOCAL_TARGET quirewise_heif_static)
else()
    set(QUIREWISE_HEIF_LOCAL_TARGET quirewise_heif)
endif()

# ------------------------------------------------------------------
# Direct-call example
# ------------------------------------------------------------------
if(QUIREWISE_HEIF_BUILD_EXAMPLES)
    add_executable(quirewise_heif_example examples/example_roundtrip.c)
    target_link_libraries(quirewise_heif_example PRIVATE ${QUIREWISE_HEIF_LOCAL_TARGET})
    target_compile_features(quirewise_heif_example PRIVATE c_std_11)
    if(NOT MSVC)
        target_compile_options(quirewise_heif_example PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    if(NOT WIN32)
        target_link_libraries(quirewise_heif_example PRIVATE m)
    endif()
    set_target_properties(quirewise_heif_example PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

# ------------------------------------------------------------------
# Tests
# ------------------------------------------------------------------
if(BUILD_TESTING AND QUIREWISE_HEIF_BUILD_TESTS)
    add_executable(quirewise_heif_tests
        tests/test_api.c
        tests/test_container.c
        tests/test_known.c
        tests/test_main.c
        tests/test_negative.c
        tests/test_orientation.c
        tests/test_roundtrip.c
        tests/test_util.c)
    target_link_libraries(quirewise_heif_tests PRIVATE ${QUIREWISE_HEIF_LOCAL_TARGET})
    if(NOT WIN32)
        target_link_libraries(quirewise_heif_tests PRIVATE m)
    endif()
    target_compile_features(quirewise_heif_tests PRIVATE c_std_11)
    target_compile_definitions(quirewise_heif_tests PRIVATE
        QWHEIF_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    target_include_directories(quirewise_heif_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    if(NOT MSVC)
        target_compile_options(quirewise_heif_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    set_target_properties(quirewise_heif_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    foreach(test_name api container known roundtrip orientation negative)
        add_test(NAME heif_${test_name}
                 COMMAND quirewise_heif_tests ${test_name}
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    endforeach()
endif()

# ------------------------------------------------------------------
# Installation and CMake package
# ------------------------------------------------------------------
install(TARGETS ${QUIREWISE_HEIF_TARGETS}
    EXPORT QuirewiseHeifTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(FILES ${QUIREWISE_HEIF_PUBLIC_HEADERS}
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/quirewise/heif)

install(FILES
    LICENSE
    README.md
    DEPENDENCIES.md
    THIRD_PARTY_NOTICES.md
    docs/CAPABILITY-MATRIX.md
    docs/PROVENANCE.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR})

set(QUIREWISE_HEIF_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseHeif")
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/QuirewiseHeifConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseHeifConfig.cmake"
    INSTALL_DESTINATION "${QUIREWISE_HEIF_CMAKE_INSTALL_DIR}"
    NO_SET_AND_CHECK_MACRO)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseHeifConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseHeifConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseHeifConfigVersion.cmake"
    DESTINATION "${QUIREWISE_HEIF_CMAKE_INSTALL_DIR}")
install(EXPORT QuirewiseHeifTargets
    NAMESPACE Quirewise::
    FILE QuirewiseHeifTargets.cmake
    DESTINATION "${QUIREWISE_HEIF_CMAKE_INSTALL_DIR}")
