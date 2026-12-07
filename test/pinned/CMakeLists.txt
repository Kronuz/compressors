# A consumer that found or defined another zstd and LZ4 before adding compressors with the pins
# on (PINNED_DECOYS=cache or targets): compressors must still compile and link the pinned
# releases. The decoy headers stop any compile that reaches them; the decoy libraries do not
# exist. PINNED_DECOYS=linked-zstd or linked-lz4 links another copy ahead of compressors, which
# the pinned code must refuse at startup. PINNED_DECOYS=none adds no decoys, for the
# source-override checks.
cmake_minimum_required(VERSION 3.14)
project(compressors_pinned LANGUAGES C CXX)

set(decoy "${CMAKE_CURRENT_SOURCE_DIR}/decoy")
if(PINNED_DECOYS STREQUAL "cache")
  # Found cache entries, as a consumer's own find_path/find_library leaves them.
  set(ZSTD_INCLUDE_DIR "${decoy}" CACHE PATH "" FORCE)
  set(ZSTD_LIBRARY "${decoy}/libzstd.a" CACHE FILEPATH "" FORCE)
  set(LZ4_INCLUDE_DIR "${decoy}" CACHE PATH "" FORCE)
  set(LZ4_LIBRARY "${decoy}/liblz4.a" CACHE FILEPATH "" FORCE)
elseif(PINNED_DECOYS STREQUAL "targets")
  # The normalized targets and a found package, as a consumer's own find_package leaves them.
  set(zstd_FOUND TRUE)
  foreach(name zstd::libzstd lz4::lz4)
    add_library(${name} INTERFACE IMPORTED)
    set_target_properties(${name} PROPERTIES
      INTERFACE_INCLUDE_DIRECTORIES "${decoy}"
      INTERFACE_LINK_LIBRARIES "${decoy}/libdecoy.a")
  endforeach()
elseif(NOT PINNED_DECOYS MATCHES "^(none|linked-zstd|linked-lz4)$")
  message(FATAL_ERROR "PINNED_DECOYS is cache, targets, linked-zstd, linked-lz4 or none")
endif()
if(PINNED_DECOYS MATCHES "^(cache|targets)$")
  # The decoys' directory on every target's include path.
  include_directories("${decoy}")
endif()

set(COMPRESSORS_DEFLATE OFF CACHE BOOL "" FORCE)
set(COMPRESSORS_ZSTD_PINNED ON CACHE BOOL "" FORCE)
set(COMPRESSORS_LZ4_PINNED ON CACHE BOOL "" FORCE)
add_subdirectory("${COMPRESSORS_SOURCE_DIR}" compressors)

get_target_property(links compressors LINK_LIBRARIES)
if(NOT links STREQUAL "lz4_static;libzstd_static")
  message(FATAL_ERROR "compressors links '${links}', not the pinned lz4_static and libzstd_static")
endif()

# MAJOR.MINOR.RELEASE as the libraries' VERSION_NUMBER macros spell it.
function(version_number out version)
  string(REPLACE "." ";" parts "${version}")
  list(GET parts 0 major)
  list(GET parts 1 minor)
  list(GET parts 2 release)
  math(EXPR number "${major} * 10000 + ${minor} * 100 + ${release}")
  set(${out} ${number} PARENT_SCOPE)
endfunction()
version_number(zstd_version "${EXPECT_ZSTD_VERSION}")
version_number(lz4_version "${EXPECT_LZ4_VERSION}")

add_executable(compressors_pinned_frames "${COMPRESSORS_SOURCE_DIR}/test/test_frames.cc")
# The consumer's own file sees only what compressors gives it, not the decoys' directory.
set_property(TARGET compressors_pinned_frames PROPERTY INCLUDE_DIRECTORIES "")

if(PINNED_DECOYS MATCHES "^linked-(zstd|lz4)$")
  # Another copy of one codec, linked ahead of compressors as a program that also links the
  # system's does: the pinned sources as a shared library whose version function reports another
  # release (the sources' own is renamed away).
  set(other ${CMAKE_MATCH_1})
  include(FetchContent)
  FetchContent_GetProperties(${other})
  if(other STREQUAL "zstd")
    file(GLOB other_sources "${zstd_SOURCE_DIR}/lib/common/*.c" "${zstd_SOURCE_DIR}/lib/compress/*.c"
      "${zstd_SOURCE_DIR}/lib/decompress/*.c")
    set(other_include "${zstd_SOURCE_DIR}/lib")
    set(other_defines ZSTD_versionNumber=ZSTD_versionNumber_pinned ZSTD_DISABLE_ASM)
  else()
    set(other_sources "${lz4_SOURCE_DIR}/lib/lz4.c")
    set(other_include "${lz4_SOURCE_DIR}/lib")
    set(other_defines LZ4_versionNumber=LZ4_versionNumber_pinned)
  endif()
  set_source_files_properties(${other_sources} PROPERTIES COMPILE_DEFINITIONS "${other_defines}")
  add_library(other_codec SHARED ${other_sources} other_version.c)
  set_property(TARGET other_codec PROPERTY INCLUDE_DIRECTORIES "${other_include}")
  string(TOUPPER ${other} OTHER_UPPER)
  target_compile_definitions(other_codec PRIVATE OTHER_${OTHER_UPPER})
  target_link_libraries(compressors_pinned_frames PRIVATE other_codec compressors)
else()
  target_link_libraries(compressors_pinned_frames PRIVATE compressors)
endif()
target_compile_definitions(compressors_pinned_frames PRIVATE
  COMPRESSORS_TEST_ZSTD_VERSION=${zstd_version}
  COMPRESSORS_TEST_LZ4_VERSION=${lz4_version})
