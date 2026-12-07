cmake_minimum_required(VERSION 3.14)
project(compressors LANGUAGES CXX)

include(FetchContent)

# Each backend can be left out, with its dependency, by consumers that need only some.
option(COMPRESSORS_DEFLATE "Build the deflate backend (zlib)" ON)
option(COMPRESSORS_LZ4 "Build the LZ4 backend" ON)
option(COMPRESSORS_ZSTD "Build the Zstandard backend" ON)
# Different zstd versions may compress the same input to different (valid) bytes, so a
# consumer that needs byte-identical output on every platform builds the pinned release.
option(COMPRESSORS_ZSTD_PINNED "Build zstd from its pinned release, ignoring the system's" OFF)
# The same for LZ4, whose versions may also compress one input to different valid bytes.
option(COMPRESSORS_LZ4_PINNED "Build LZ4 from its pinned release, ignoring the system's" OFF)
if(NOT COMPRESSORS_DEFLATE AND NOT COMPRESSORS_LZ4 AND NOT COMPRESSORS_ZSTD)
  message(FATAL_ERROR "compressors: enable at least one of COMPRESSORS_DEFLATE, COMPRESSORS_LZ4, COMPRESSORS_ZSTD")
endif()

# --- Dependency: zlib (deflate backend) ---
# zlib ships a CMake module finder with CMake itself, so find_package(ZLIB) is
# the canonical discovery. On macOS with Homebrew, point CMAKE_PREFIX_PATH at
# $(brew --prefix) so keg-only zlib is found.
if(COMPRESSORS_DEFLATE)
  find_package(ZLIB REQUIRED)
endif()

# --- Pinned releases ---
# By commit, so a moved tag cannot change the bytes; each version is checked against the fetched
# header, so a consumer's earlier FetchContent declaration or source override cannot change it either.
set(COMPRESSORS_LZ4_PIN_VERSION 1.11.1)
set(COMPRESSORS_LZ4_PIN_COMMIT aa4647fad575d01a874aaaadcdbe8e6a40e072f5)
set(COMPRESSORS_ZSTD_PIN_VERSION 1.6.0)
set(COMPRESSORS_ZSTD_PIN_COMMIT 916e8e70b33317d469a41ee837e47317807815c8)

# Sets <out> to the MAJOR.MINOR.RELEASE that <header> defines with <prefix>_VERSION_*.
function(compressors_header_version out header prefix)
  file(STRINGS "${header}" lines REGEX "^#define[ \t]+${prefix}_VERSION_(MAJOR|MINOR|RELEASE)[ \t]+[0-9]+")
  foreach(part MAJOR MINOR RELEASE)
    string(REGEX MATCH "${prefix}_VERSION_${part}[ \t]+([0-9]+)" _ "${lines}")
    set(${part} "${CMAKE_MATCH_1}")
  endforeach()
  set(${out} "${MAJOR}.${MINOR}.${RELEASE}" PARENT_SCOPE)
endfunction()

# Checks that a fetched library is its pin, and that its static target exists. Unpinned, a fetch
# that is not the pin is reported; pinned, it stops the configure.
function(compressors_check_fetched name pinned header prefix version target)
  compressors_header_version(found "${header}" ${prefix})
  if(NOT found STREQUAL version)
    if(pinned)
      message(FATAL_ERROR "compressors: ${name} is pinned at ${version}, but ${header} is ${found} "
        "(an earlier FetchContent declaration or FETCHCONTENT_SOURCE_DIR override took its place)")
    endif()
    message(WARNING "compressors: fetched ${name} ${found}, not ${version}")
  endif()
  if(NOT TARGET ${target})
    message(FATAL_ERROR "compressors: fetched ${name} ${found} has no ${target} target")
  endif()
endfunction()

# --- Dependency: lz4 (lz4 backend) ---
# lz4 does not install a CMake package config in most distributions (Homebrew
# included), so there is no find_package(lz4). Discover the header and the
# library by hand; if either is missing, fetch the pinned release (lz4/lz4) and
# build its static library, as COMPRESSORS_LZ4_PINNED always does, whatever the
# consumer found or defined before. compressors links `compressors_lz4_target`; `lz4::lz4`
# names the same library for consumers unless they defined it themselves.
if(COMPRESSORS_LZ4)
if(NOT COMPRESSORS_LZ4_PINNED)
  find_path(LZ4_INCLUDE_DIR lz4.h)
  find_library(LZ4_LIBRARY NAMES lz4 liblz4)
endif()

if(NOT COMPRESSORS_LZ4_PINNED AND LZ4_INCLUDE_DIR AND LZ4_LIBRARY)
  message(STATUS "compressors: found system lz4 (${LZ4_LIBRARY})")
  add_library(lz4::lz4 UNKNOWN IMPORTED)
  set_target_properties(lz4::lz4 PROPERTIES
    IMPORTED_LOCATION "${LZ4_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${LZ4_INCLUDE_DIR}")
  set(compressors_lz4_target lz4::lz4)
else()
  message(STATUS "compressors: fetching lz4/lz4 v${COMPRESSORS_LZ4_PIN_VERSION}")
  # Only the static library: no command-line programs.
  set(LZ4_BUILD_CLI OFF CACHE BOOL "" FORCE)
  set(LZ4_BUILD_LEGACY_LZ4C OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    lz4
    GIT_REPOSITORY https://github.com/lz4/lz4.git
    GIT_TAG        ${COMPRESSORS_LZ4_PIN_COMMIT}
    SOURCE_SUBDIR  build/cmake
  )
  FetchContent_MakeAvailable(lz4)
  set(compressors_lz4_include "${lz4_SOURCE_DIR}/lib")
  compressors_check_fetched(lz4 "${COMPRESSORS_LZ4_PINNED}" "${compressors_lz4_include}/lz4.h" LZ4
    ${COMPRESSORS_LZ4_PIN_VERSION} lz4_static)
  set(compressors_lz4_target lz4_static)
  if(NOT TARGET lz4::lz4)
    add_library(lz4::lz4 ALIAS lz4_static)
  endif()
endif()
endif()

# --- Dependency: zstd (zstd backend, the value-add) ---
# zstd does ship a CMake package config (zstdConfig.cmake), so prefer
# find_package. Homebrew installs it under $(brew --prefix zstd)/lib/cmake/zstd.
# Fall back to find_library, then to fetching the pinned release of facebook/zstd,
# which COMPRESSORS_ZSTD_PINNED always does, whatever the consumer found or defined
# before. compressors links `compressors_zstd_target`; `zstd::libzstd` names the same
# library for consumers unless they defined it themselves.
if(COMPRESSORS_ZSTD)
if(NOT COMPRESSORS_ZSTD_PINNED)
  find_package(zstd QUIET CONFIG)
  if(NOT zstd_FOUND)
    find_path(ZSTD_INCLUDE_DIR zstd.h)
    find_library(ZSTD_LIBRARY NAMES zstd libzstd)
  endif()
endif()
if(NOT COMPRESSORS_ZSTD_PINNED AND zstd_FOUND)
  message(STATUS "compressors: found zstd via CMake config")
  if(TARGET zstd::libzstd_shared AND NOT TARGET zstd::libzstd)
    add_library(zstd::libzstd ALIAS zstd::libzstd_shared)
  elseif(TARGET zstd::libzstd_static AND NOT TARGET zstd::libzstd)
    add_library(zstd::libzstd ALIAS zstd::libzstd_static)
  endif()
  set(compressors_zstd_target zstd::libzstd)
elseif(NOT COMPRESSORS_ZSTD_PINNED AND ZSTD_INCLUDE_DIR AND ZSTD_LIBRARY)
  message(STATUS "compressors: found system zstd (${ZSTD_LIBRARY})")
  add_library(zstd::libzstd UNKNOWN IMPORTED)
  set_target_properties(zstd::libzstd PROPERTIES
    IMPORTED_LOCATION "${ZSTD_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${ZSTD_INCLUDE_DIR}")
  set(compressors_zstd_target zstd::libzstd)
else()
  message(STATUS "compressors: fetching facebook/zstd v${COMPRESSORS_ZSTD_PIN_VERSION}")
  FetchContent_Declare(
    zstd
    GIT_REPOSITORY https://github.com/facebook/zstd.git
    GIT_TAG        ${COMPRESSORS_ZSTD_PIN_COMMIT}
    SOURCE_SUBDIR  build/cmake
  )
  set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
  set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
  set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(zstd)
  set(compressors_zstd_include "${zstd_SOURCE_DIR}/lib")
  compressors_check_fetched(zstd "${COMPRESSORS_ZSTD_PINNED}" "${compressors_zstd_include}/zstd.h" ZSTD
    ${COMPRESSORS_ZSTD_PIN_VERSION} libzstd_static)
  set(compressors_zstd_target libzstd_static)
  if(NOT TARGET zstd::libzstd)
    add_library(zstd::libzstd ALIAS libzstd_static)
  endif()
endif()
endif()

# --- Library target ---
# A small static library carrying the three backends' .cc files plus the public
# headers and vendored utils. The include dir is the repo root, so a consumer
# includes "compressor_deflate.h" / "compressor_lz4.h" / "compressor_zstd.h".
add_library(compressors STATIC)
if(COMPRESSORS_DEFLATE)
  target_sources(compressors PRIVATE compressor_deflate.cc)
  target_link_libraries(compressors PUBLIC ZLIB::ZLIB)
endif()
# A fetched release's headers go first, so a directory include path the consumer set for
# another copy cannot pair its headers with the fetched library.
foreach(codec lz4 zstd)
  string(TOUPPER ${codec} CODEC_UPPER)
  if(COMPRESSORS_${CODEC_UPPER})
    target_sources(compressors PRIVATE compressor_${codec}.cc)
    target_link_libraries(compressors PUBLIC ${compressors_${codec}_target})
    if(compressors_${codec}_include)
      target_include_directories(compressors BEFORE PRIVATE "${compressors_${codec}_include}")
    endif()
    # The pinned release checks at startup that the program runs it (compressor_${codec}.cc).
    if(COMPRESSORS_${CODEC_UPPER}_PINNED)
      target_compile_definitions(compressors PRIVATE COMPRESSORS_${CODEC_UPPER}_PINNED=1)
    endif()
  endif()
endforeach()
target_include_directories(compressors PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(compressors PUBLIC cxx_std_20)

# Alias so consumers can link `compressors::compressors` whether they add this
# via add_subdirectory or FetchContent.
add_library(compressors::compressors ALIAS compressors)

# Only build the checks when this repo is the top-level project, so consumers (e.g. via
# FetchContent) don't build them. The round-trip test covers whichever backends are built;
# the example dispatches over all three.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  enable_testing()
  find_package(Threads REQUIRED)
  add_executable(compressors_test test/test.cc)
  target_link_libraries(compressors_test PRIVATE compressors Threads::Threads)
  target_compile_definitions(compressors_test PRIVATE
    COMPRESSORS_TEST_DEFLATE=$<BOOL:${COMPRESSORS_DEFLATE}>
    COMPRESSORS_TEST_LZ4=$<BOOL:${COMPRESSORS_LZ4}>
    COMPRESSORS_TEST_ZSTD=$<BOOL:${COMPRESSORS_ZSTD}>)
  add_test(NAME compressors COMMAND compressors_test)

  # Damaged compressed input: every decoder decodes it or throws its own error.
  add_executable(compressors_corrupt_test test/test_corrupt.cc)
  target_link_libraries(compressors_corrupt_test PRIVATE compressors)
  target_compile_definitions(compressors_corrupt_test PRIVATE
    COMPRESSORS_TEST_DEFLATE=$<BOOL:${COMPRESSORS_DEFLATE}>
    COMPRESSORS_TEST_LZ4=$<BOOL:${COMPRESSORS_LZ4}>
    COMPRESSORS_TEST_ZSTD=$<BOOL:${COMPRESSORS_ZSTD}>)
  add_test(NAME compressors_corrupt COMMAND compressors_corrupt_test)

  # The one-shot lz4 helpers against the stream classes: identical bytes, identical verdicts.
  if(COMPRESSORS_LZ4)
    add_executable(compressors_lz4_oneshot_test test/test_lz4_oneshot.cc)
    target_link_libraries(compressors_lz4_oneshot_test PRIVATE compressors Threads::Threads)
    add_test(NAME compressors_lz4_oneshot COMMAND compressors_lz4_oneshot_test)
  endif()

  # The one-shot zstd and deflate functions against the stream classes: identical bytes, identical
  # verdicts on damaged input, and the allocation budget that is their point.
  if(COMPRESSORS_ZSTD OR COMPRESSORS_DEFLATE)
    add_executable(compressors_oneshot_test test/test_oneshot.cc)
    target_link_libraries(compressors_oneshot_test PRIVATE compressors Threads::Threads)
    target_compile_definitions(compressors_oneshot_test PRIVATE
      COMPRESSORS_TEST_DEFLATE=$<BOOL:${COMPRESSORS_DEFLATE}>
      COMPRESSORS_TEST_ZSTD=$<BOOL:${COMPRESSORS_ZSTD}>)
    add_test(NAME compressors_oneshot COMMAND compressors_oneshot_test)
  endif()

  # Fixed inputs at every zstd level and in both LZ4 formats: frames older releases wrote
  # (test/frames) decode with the linked ones.
  if(COMPRESSORS_LZ4 AND COMPRESSORS_ZSTD)
    add_executable(compressors_frames_test test/test_frames.cc)
    target_link_libraries(compressors_frames_test PRIVATE compressors)
    add_test(NAME compressors_frames COMMAND compressors_frames_test "${CMAKE_CURRENT_SOURCE_DIR}/test/frames")
  endif()

  # The pins in a consumer's build (test/pinned), which downloads them: a consumer that found
  # or defined another zstd and LZ4 first still gets the pinned releases, compiled and linked,
  # and they write the golden bytes (test/frames/golden.txt) on every platform. A source
  # override that is not the pinned release stops the configure.
  option(COMPRESSORS_PINNED_TESTS "Test the pins in a consumer build (downloads zstd and LZ4)" ON)
  if(COMPRESSORS_PINNED_TESTS)
    set(pinned_options
      "-DCOMPRESSORS_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
      "-DEXPECT_ZSTD_VERSION=${COMPRESSORS_ZSTD_PIN_VERSION}"
      "-DEXPECT_LZ4_VERSION=${COMPRESSORS_LZ4_PIN_VERSION}"
      "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
      "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}")
    foreach(var CMAKE_BUILD_TYPE CMAKE_C_COMPILER CMAKE_OSX_SYSROOT CMAKE_OSX_ARCHITECTURES)
      if(${var})
        list(APPEND pinned_options "-D${var}=${${var}}")
      endif()
    endforeach()
    set(pinned_dir "${CMAKE_CURRENT_BINARY_DIR}/pinned")
    # The first consumer fetches the pins, or takes this build's fetch of them; the second reuses
    # its sources.
    if(zstd_SOURCE_DIR AND lz4_SOURCE_DIR)
      set(pinned_zstd "${zstd_SOURCE_DIR}")
      set(pinned_lz4 "${lz4_SOURCE_DIR}")
      set(pinned_fetch "-DFETCHCONTENT_SOURCE_DIR_ZSTD=${pinned_zstd}" "-DFETCHCONTENT_SOURCE_DIR_LZ4=${pinned_lz4}")
    else()
      set(pinned_zstd "${pinned_dir}/cache/_deps/zstd-src")
      set(pinned_lz4 "${pinned_dir}/cache/_deps/lz4-src")
      set(pinned_fetch)
    endif()
    add_test(NAME compressors_pinned
      COMMAND ${CMAKE_CTEST_COMMAND} --build-and-test "${CMAKE_CURRENT_SOURCE_DIR}/test/pinned" "${pinned_dir}/cache"
        --build-generator "${CMAKE_GENERATOR}" --build-makeprogram "${CMAKE_MAKE_PROGRAM}"
        --build-options ${pinned_options} ${pinned_fetch} -DPINNED_DECOYS=cache
        --test-command compressors_pinned_frames "${CMAKE_CURRENT_SOURCE_DIR}/test/frames" --golden)
    add_test(NAME compressors_pinned_targets
      COMMAND ${CMAKE_CTEST_COMMAND} --build-and-test "${CMAKE_CURRENT_SOURCE_DIR}/test/pinned" "${pinned_dir}/targets"
        --build-generator "${CMAKE_GENERATOR}" --build-makeprogram "${CMAKE_MAKE_PROGRAM}"
        --build-options ${pinned_options} -DPINNED_DECOYS=targets
          "-DFETCHCONTENT_SOURCE_DIR_ZSTD=${pinned_zstd}" "-DFETCHCONTENT_SOURCE_DIR_LZ4=${pinned_lz4}"
        --test-command compressors_pinned_frames "${CMAKE_CURRENT_SOURCE_DIR}/test/frames" --golden)
    set_tests_properties(compressors_pinned PROPERTIES FIXTURES_SETUP compressors_pinned_sources)
    set_tests_properties(compressors_pinned_targets PROPERTIES FIXTURES_REQUIRED compressors_pinned_sources)
    # A program that links another copy of a codec ahead of compressors stops at startup, naming
    # both versions, instead of running that copy.
    foreach(codec zstd lz4)
      add_test(NAME compressors_pinned_linked_${codec}
        COMMAND ${CMAKE_CTEST_COMMAND} --build-and-test "${CMAKE_CURRENT_SOURCE_DIR}/test/pinned" "${pinned_dir}/linked-${codec}"
          --build-generator "${CMAKE_GENERATOR}" --build-makeprogram "${CMAKE_MAKE_PROGRAM}"
          --build-options ${pinned_options} -DPINNED_DECOYS=linked-${codec}
            "-DFETCHCONTENT_SOURCE_DIR_ZSTD=${pinned_zstd}" "-DFETCHCONTENT_SOURCE_DIR_LZ4=${pinned_lz4}"
          --test-command compressors_pinned_frames "${CMAKE_CURRENT_SOURCE_DIR}/test/frames" --golden)
      set_tests_properties(compressors_pinned_linked_${codec} PROPERTIES
        FIXTURES_REQUIRED compressors_pinned_sources
        PASS_REGULAR_EXPRESSION "compressors: ${codec} is pinned at [0-9]+, but this program runs ${codec} [0-9]+"
        FAIL_REGULAR_EXPRESSION "FAIL ")
    endforeach()
    # Each override check configures only its own codec, from a source tree of another version.
    set(pinned_other_zstd LZ4)
    set(pinned_other_lz4 ZSTD)
    foreach(codec zstd lz4)
      string(TOUPPER ${codec} CODEC_UPPER)
      add_test(NAME compressors_pinned_${codec}_override
        COMMAND ${CMAKE_COMMAND} -S "${CMAKE_CURRENT_SOURCE_DIR}/test/pinned" -B "${pinned_dir}/${codec}-override"
          -G "${CMAKE_GENERATOR}" ${pinned_options} -DPINNED_DECOYS=none -DCOMPRESSORS_${pinned_other_${codec}}=OFF
          "-DFETCHCONTENT_SOURCE_DIR_${CODEC_UPPER}=${CMAKE_CURRENT_SOURCE_DIR}/test/pinned/decoy-src/${codec}")
      set_tests_properties(compressors_pinned_${codec}_override PROPERTIES
        PASS_REGULAR_EXPRESSION "${codec} is pinned at ${COMPRESSORS_${CODEC_UPPER}_PIN_VERSION}, but")
    endforeach()
  endif()

  # XXH32 against its definition on every host byte order (an emulated big-endian host included):
  # storage persists the digest, so it must not depend on the machine.
  add_executable(compressors_xxh32_test test/test_xxh32.cc)
  target_link_libraries(compressors_xxh32_test PRIVATE compressors)
  add_test(NAME compressors_xxh32 COMMAND compressors_xxh32_test)

  # Upstream xxHash, fetched here only (by commit, so a moved tag cannot change the oracle): the
  # XXH32 differential test and the XXH32 benchmark compare with it; the library never depends on it.
  # -DCOMPRESSORS_UPSTREAM_TESTS=OFF builds without the download and without that test.
  option(COMPRESSORS_UPSTREAM_TESTS "Test XXH32 against upstream xxHash (downloads it)" ON)
  option(COMPRESSORS_BENCH "Build the benchmarks" OFF)
  if(COMPRESSORS_UPSTREAM_TESTS OR COMPRESSORS_BENCH)
    FetchContent_Declare(xxhash_upstream GIT_REPOSITORY https://github.com/Cyan4973/xxHash.git
      GIT_TAG e626a72bc2321cd320e953a0ccf1584cad60f363)  # v0.8.3
    FetchContent_GetProperties(xxhash_upstream)
    if(NOT xxhash_upstream_POPULATED)
      FetchContent_Populate(xxhash_upstream)
    endif()
  endif()
  if(COMPRESSORS_UPSTREAM_TESTS)
    add_executable(compressors_xxh32_upstream_test test/test_xxh32_upstream.cc)
    target_link_libraries(compressors_xxh32_upstream_test PRIVATE compressors)
    target_include_directories(compressors_xxh32_upstream_test PRIVATE "${xxhash_upstream_SOURCE_DIR}")
    add_test(NAME compressors_xxh32_upstream COMMAND compressors_xxh32_upstream_test)
  endif()

  # Benchmarks (not built by default): cmake -DCOMPRESSORS_BENCH=ON. The XXH32 one compares with
  # upstream xxHash.
  if(COMPRESSORS_BENCH)
    if(COMPRESSORS_LZ4)
      add_executable(compressors_bench_lz4 bench/bench_lz4.cc)
      target_link_libraries(compressors_bench_lz4 PRIVATE compressors)
    endif()
    if(COMPRESSORS_ZSTD AND COMPRESSORS_DEFLATE)
      add_executable(compressors_bench_oneshot bench/bench_oneshot.cc)
      target_link_libraries(compressors_bench_oneshot PRIVATE compressors)
    endif()
    # zstd and LZ4 on strata-shaped blocks of a corpus, every level: the pins' ratio and speed.
    if(COMPRESSORS_LZ4 AND COMPRESSORS_ZSTD)
      add_executable(compressors_bench_codecs test/bench_codecs.cc)
      target_link_libraries(compressors_bench_codecs PRIVATE compressors)
    endif()
    add_executable(compressors_bench_xxh32 bench/bench_xxh32.cc)
    target_link_libraries(compressors_bench_xxh32 PRIVATE compressors)
    target_include_directories(compressors_bench_xxh32 PRIVATE "${xxhash_upstream_SOURCE_DIR}")
  endif()

  # libFuzzer targets, one per decoder (Clang): cmake -DCOMPRESSORS_FUZZ=ON -DCMAKE_CXX_COMPILER=clang++
  # Without it a replay driver runs the seed corpus and generated inputs through the same checks as a test.
  option(COMPRESSORS_FUZZ "Build the libFuzzer targets" OFF)
  foreach(codec lz4 zstd deflate)
    string(TOUPPER ${codec} CODEC_UPPER)
    if(COMPRESSORS_${CODEC_UPPER})
      if(COMPRESSORS_FUZZ)
        add_executable(compressors_fuzz_${codec} fuzz/fuzz_${codec}.cc)
        target_link_libraries(compressors_fuzz_${codec} PRIVATE compressors)
        target_compile_options(compressors_fuzz_${codec} PRIVATE -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all)
        target_link_options(compressors_fuzz_${codec} PRIVATE -fsanitize=fuzzer,address,undefined)
      else()
        add_executable(compressors_fuzz_${codec}_replay fuzz/fuzz_${codec}.cc fuzz/replay.cc)
        target_link_libraries(compressors_fuzz_${codec}_replay PRIVATE compressors)
        add_test(NAME compressors_fuzz_${codec}_replay
          COMMAND compressors_fuzz_${codec}_replay ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/${codec})
      endif()
    endif()
  endforeach()
endif()
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND COMPRESSORS_DEFLATE AND COMPRESSORS_LZ4 AND COMPRESSORS_ZSTD)

  # A realistic usage example that mirrors Xapiand's one-shot helpers, block
  # streaming classes, and LZ4-default codec dispatch. It self-checks and is
  # ALSO registered as a ctest test.
  add_executable(compressors_roundtrip examples/roundtrip.cc)
  target_link_libraries(compressors_roundtrip PRIVATE compressors)
  add_test(NAME compressors_roundtrip COMMAND compressors_roundtrip)
endif()
