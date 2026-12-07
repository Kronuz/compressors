# A consumer that found or defined another zstd and LZ4 before adding compressors with the pins
# on (PINNED_DECOYS=cache or targets): compressors must still compile and link the pinned
# releases. The decoy headers stop any compile that reaches them; the decoy libraries do not
# exist. PINNED_DECOYS=none adds no decoys, for the source-override checks.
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
elseif(NOT PINNED_DECOYS STREQUAL "none")
  message(FATAL_ERROR "PINNED_DECOYS is cache, targets or none")
endif()
if(NOT PINNED_DECOYS STREQUAL "none")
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
target_link_libraries(compressors_pinned_frames PRIVATE compressors)
target_compile_definitions(compressors_pinned_frames PRIVATE
  COMPRESSORS_TEST_ZSTD_VERSION=${zstd_version}
  COMPRESSORS_TEST_LZ4_VERSION=${lz4_version})
