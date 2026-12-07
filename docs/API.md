# compressors API reference

## The three backends

| backend | library | format on the wire | use it for |
| --- | --- | --- | --- |
| `compress_deflate` | zlib | raw deflate (or gzip when `gzip=true`) | broad interop, gzip output |
| `compress_lz4` | lz4 | a sequence of `[uint16 len][LZ4 block]` records, ring-buffer streamed | speed, cheap to compress |
| `compress_zstd` | libzstd | a standard zstd frame (records content size) | best ratio, modern default |

They are genuinely independent formats. Each backend only decodes its own
output; the test cross-checks that the three encodings of the same input are
distinct byte streams.

The numbers from the round-trip test (`test/test.cc`), Homebrew LLVM 22, give a
feel for the ratios:

| input | original | deflate | lz4 | zstd |
| --- | --- | --- | --- | --- |
| 200 KB of one repeated byte | 200000 | 218 | 1861 | 26 |
| 100 KB repeated phrase | 100035 | 361 | 998 | 68 |
| 100 KB random (incompressible) | 100000 | 100041 | 100538 | 100012 |
| 18-byte string | 18 | 26 | 22 | 27 |

zstd wins the ratio on compressible data and adds the least overhead on
incompressible data; lz4 trades ratio for compression speed; deflate sits in
between and gives you gzip interop.

## The interface

All three backends expose the same surface. Taking deflate as the example
(`lz4` and `zstd` are identical except for the backend-specific tuning
parameter):

```cpp
// Free-function helpers (the common path).
std::string compress_deflate(std::string_view uncompressed);
std::string decompress_deflate(std::string_view compressed);

// The classes underneath, for when you want to iterate the output in blocks.
DeflateCompressData   c(data, size, /*gzip=*/false);
for (auto it = c.begin(); it; ++it) {
    out.append(*it);          // each *it is a compressed block
}
```

The third constructor argument is the backend's tuning knob:

- **deflate**: `bool gzip` — emit a gzip wrapper instead of raw deflate.
- **lz4**: `int seed` — the seed for the running XXH32 digest exposed via
  `get_digest()` (auxiliary, not part of the stream).
- **zstd**: `int level` — the zstd compression level (default 3).

Each class also has a `reset(data, size, ...)` to reuse the object for another
buffer without reallocating its scratch buffers.

`decompress_zstd(compressed, max_size)` decompresses one frame whose recorded content
size is at most `max_size` and throws otherwise, for input that may be corrupt or
hostile: the one-argument form allocates whatever size the frame claims.
`decompress_zstd(compressed, out)` decodes into a string you own, replacing its contents and
reusing its capacity, so a reader that decodes record after record allocates nothing once `out`
has held the largest; it throws what the returning form throws and leaves `out` unspecified
when it does.

`decompress_deflate` decodes a zlib stream. It stops at the stream's end, ignoring anything
after it, and at the end of the input: a truncated stream returns the bytes decoded so far,
and only damaged data throws `DeflateException`. Check the length or a checksum of the result
where truncation matters.

The CMake options `COMPRESSORS_DEFLATE`, `COMPRESSORS_LZ4`, and `COMPRESSORS_ZSTD`
(all `ON`) leave a backend and its dependency out of the build.

## One-shot blocks into the caller's buffer

For a storage layer that keeps each block's uncompressed size itself (a block index), LZ4
and zstd also compress and decompress one block straight into a buffer the caller owns,
with contexts reused per thread, so a steady stream of blocks allocates nothing:

```cpp
std::size_t lz4_block_bound(std::size_t n) noexcept;
std::size_t compress_lz4_block(std::string_view src, char* dst, std::size_t capacity) noexcept;
bool decompress_lz4_block(std::string_view src, char* dst, std::size_t dst_size) noexcept;

std::size_t zstd_frame_bound(std::size_t n) noexcept;
std::size_t compress_zstd_into(std::string_view src, char* dst, std::size_t capacity, int level);
bool decompress_zstd_into(std::string_view src, char* dst, std::size_t dst_size) noexcept;
```

- `compress_lz4_block` writes the raw LZ4 block format, the bytes `LZ4_compress_default`
  writes, not `compress_lz4`'s record framing. `compress_zstd_into` writes a standard frame
  recording its content size, the bytes `ZSTD_compress` writes at that level (at level 3,
  `compress_zstd`'s). Both return the bytes written, or 0 when the capacity is too small;
  size the buffer with the bound.
- Both decoders take the exact uncompressed size and return false for a malformed block or
  one that decodes to any other size. They never read past `src` or write past `dst_size`,
  so they are safe on corrupt or hostile input.
- The LZ4 compression state and the zstd contexts are created on a thread's first call and
  freed when the thread ends. `compress_zstd` and `decompress_zstd` (and the bounded
  `decompress_zstd(compressed, max_size)`) run on the same zstd contexts. The one-shots also
  share one per-thread scratch block of up to 1 MB, kept for reuse.

## Dependencies and build options

### How the third-party libraries are found

- **zlib** — `find_package(ZLIB REQUIRED)`, the module finder that ships with
  CMake. Links `ZLIB::ZLIB`.
- **lz4** — lz4 does not install a CMake package config, so discovery is by hand:
  `find_path(lz4.h)` + `find_library(lz4)`. If either is missing it falls back to
  `FetchContent` of `lz4/lz4` (the pinned release, by commit, its `build/cmake` subdir) and
  links its static library. `lz4::lz4` names the library for consumers.
- **zstd** — zstd *does* ship a CMake config, so `find_package(zstd CONFIG)` is
  tried first; failing that, `find_path` + `find_library`; failing that,
  `FetchContent` of `facebook/zstd` (the pinned release, by commit) and its static library.
  `zstd::libzstd` names the library for consumers.

`CMakeLists.txt` names the pinned releases once (`COMPRESSORS_ZSTD_PIN_VERSION` and
`_COMMIT`, the same for LZ4): zstd 1.6.0 and LZ4 1.11.1. A fetched release's version is read
from its header and checked against the pin. [`docs/pins.md`](pins.md) records which bytes each
move of the pins changed, and their ratio and speed.

On macOS the three are keg-only Homebrew formulae, so point CMake at them:

```sh
cmake -B build -DCMAKE_PREFIX_PATH="$(brew --prefix)"
```

### Build options

- `COMPRESSORS_DEFLATE`, `COMPRESSORS_LZ4`, `COMPRESSORS_ZSTD` (all `ON`) leave a
  backend and its dependency out of the build. At least one must stay on; configuring with
  all three off stops with an error. The round-trip test covers whichever backends are
  built; the dispatch example needs all three.
- `COMPRESSORS_ZSTD_PINNED` (`OFF`) builds zstd from its pinned release instead of the
  system's and links it statically. Different zstd versions can compress the same input to
  different valid bytes, so a consumer that needs byte-identical output on every
  platform, such as strata's segment fixtures, turns it on.
- `COMPRESSORS_LZ4_PINNED` (`OFF`) does the same for LZ4, building its pinned release
  (the static library only) instead of the system's.

A pin holds whatever the consumer did before adding compressors: compressors ignores
`ZSTD_LIBRARY`/`ZSTD_INCLUDE_DIR` and `LZ4_LIBRARY`/`LZ4_INCLUDE_DIR` already in the cache, a
found zstd package, and `zstd::libzstd` or `lz4::lz4` targets the consumer defined; it links
the fetched `libzstd_static` and `lz4_static` by name and compiles against their headers
first, ahead of any directory include path. An earlier `FetchContent_Declare` of `zstd` or
`lz4`, or a `FETCHCONTENT_SOURCE_DIR_ZSTD`/`_LZ4` override, that is not the pinned version
stops the configure.

What the pin cannot control is the consumer's own link line and include path. A program that
links another zstd or LZ4 (a system library, `zstd::libzstd_shared`) ahead of compressors runs
that copy's code, since its symbols resolve first; under the pin, `compressor_zstd.cc` and
`compressor_lz4.cc` check at startup that the running library's version equals their pinned
header's, and otherwise print both versions and abort. The consumer's own files that include
`zstd.h` or `lz4.h`, directly or through `compressor_zstd.h` and `compressor_lz4.h` (whose inline
calls compile in the consumer's file), must not put another copy's directory ahead of the
pinned one; no check covers that side.

The tests check it: `compressors_pinned` and `compressors_pinned_targets` build a consumer
(`test/pinned`) that found decoy libraries first, with decoy headers that refuse to compile,
and run `test/test_frames.cc` against it, which checks the linked versions and that every
zstd level and both LZ4 formats write the bytes `test/frames/golden.txt` records; the
`_override` tests configure from a source tree of another version and expect the error; the
`_linked_zstd` and `_linked_lz4` tests link a shared copy whose version function reports
another release ahead of compressors and expect the startup error.
`compressors_frames` decodes the frames older releases wrote (`test/frames/*.frames`) with
whatever zstd and LZ4 the build links. `-DCOMPRESSORS_PINNED_TESTS=OFF` leaves out the
consumer builds and their download.
