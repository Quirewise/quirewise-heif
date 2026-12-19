cmake_minimum_required(VERSION 3.16)
project(quirewise_heif_consumer LANGUAGES C)

# Minimal downstream project used to verify the installed package.  It only
# consumes the installed public header and the installed CMake package; it
# does not reference the quirewise-heif source tree, its tests or fixtures.
set(QWHEIF_CONSUMER_TARGET "Quirewise::HeifStatic" CACHE STRING
    "Imported target to link (Quirewise::HeifStatic or Quirewise::Heif)")
set(QWHEIF_CONSUMER_MODE "static" CACHE STRING "Label printed by the consumer")

find_package(QuirewiseHeif 0.1 CONFIG REQUIRED)

add_executable(qwheif_consumer main.c)
target_compile_features(qwheif_consumer PRIVATE c_std_11)
target_compile_definitions(qwheif_consumer PRIVATE
    QWHEIF_CONSUMER_MODE="${QWHEIF_CONSUMER_MODE}")
target_link_libraries(qwheif_consumer PRIVATE ${QWHEIF_CONSUMER_TARGET})
if(NOT MSVC)
    target_compile_options(qwheif_consumer PRIVATE -Wall -Wextra -Wpedantic)
endif()
