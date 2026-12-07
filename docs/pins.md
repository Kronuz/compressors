# Pinned zstd and LZ4

With `COMPRESSORS_ZSTD_PINNED` and `COMPRESSORS_LZ4_PINNED`, compressors builds and links
exactly these releases, statically, whatever the system has or the consumer found. A program that
also links another copy ahead of them stops at startup, naming both versions, rather than
running that copy:

| Library | Version | Commit | Note |
|---|---|---|---|
| zstd | 1.6.0 | `916e8e70b33317d469a41ee837e47317807815c8` | the commit the annotated tag `v1.6.0` (tag object `f51e6be603b4`) names |
| LZ4 | 1.11.1 | `aa4647fad575d01a874aaaadcdbe8e6a40e072f5` | the lightweight tag `v1.11.1` |

The previous pins were zstd 1.5.7 (`f8745da6ff1a`) and LZ4 1.10.0 (`ebb370ca83af`).
`docs/API.md` says what a pin holds against and which tests check it.

## Bytes

`test/frames/golden.txt` records the size and FNV-1a digest of every frame the pins write for
seven fixed inputs (`test/test_frames.cc`: JSON records of 16 KiB and 4 KiB, 4 KiB of text, 8 KiB
of ascending 32-bit ids, 512 noise bytes, a short string, empty) at zstd levels -131072, -5, -1
and 1 to 22, and in LZ4's stream (`compress_lz4`) and raw-block (`compress_lz4_block`) formats.
`compressors_pinned` compares them on every CI job: macOS arm64 and x86_64, Linux x86_64 (GCC,
Clang), Linux arm64, FreeBSD, ASan/UBSan and TSan.

From the old pins to the new ones:

- zstd: no frame changed, at any level, for any input.
- LZ4: 6 of the 14 frames changed, all for compressible text; `ids8k`, `noise512`, `small` and
  `empty` write the same bytes.

| Format | Input | Bytes, 1.10.0 | Bytes, 1.11.1 |
|---|---|---|---|
| lz4-stream | records16k | 8257 | 8320 |
| lz4-stream | records4k | 2408 | 2422 |
| lz4-stream | text4k | 2453 | 2466 |
| lz4-block | records16k | 8957 | 8964 |
| lz4-block | records4k | 2479 | 2479 (other bytes) |
| lz4-block | text4k | 2514 | 2557 |

Frames the old pins wrote (`test/frames/zstd-1.5.7.frames`, `lz4-1.10.0.frames`, one record per
distinct frame) decode byte-exact with the new pins (`compressors_pinned`) and with the system's
codecs (`compressors_frames`).

## Ratio and speed

`compressors_bench_codecs` (`test/bench_codecs.cc`) on the first 8 MiB of the search-benchmark
corpus (Wikipedia JSON lines, 20,000 documents) cut as strata cuts stored blocks: 64 KiB zstd
frames at every level, 4 KiB raw LZ4 blocks, and 64 KiB LZ4 streams for comparison. Each row is
the median pass of at least 3 passes and 1 second. Five rounds, each one strict job running the
old build and the new build back to back, the order alternating between rounds
(`test/bench_codecs_ab.sh`); `test/bench_codecs_summary.py` gives each row's median over the
rounds with its min..max, and marks rows whose old and new ranges overlap. Release, Apple clang,
Intel(R) Core(TM) i9-9980HK CPU @ 2.40GHz (x86_64), macOS, on a shared host.

strata's rows come first: 4 KiB LZ4 blocks (the document layout) and 64 KiB zstd at levels 3
(flush) and 1 (merge).

| Codec | Level | Block | Ratio old | Ratio new | Compress MB/s old | new | Change | Decompress MB/s old | new | Change |
|---|---|---|---|---|---|---|---|---|---|---|
| lz4-block | 1 | 4 KiB | 1.5215 | 1.5248 | 397.4 (391.1..406.1) | 460.1 (389.1..469.3) | +15.8% overlap | 2158.8 (2153.7..2276.2) | 2580.6 (2411.4..2972.1) | +19.5% |
| zstd | 3 | 64 KiB | 2.8928 | 2.8928 | 175.0 (158.6..176.5) | 176.2 (158.0..203.8) | +0.7% overlap | 918.5 (880.0..1073.3) | 1037.1 (894.6..1060.8) | +12.9% overlap |
| zstd | 1 | 64 KiB | 2.8079 | 2.8079 | 266.0 (215.9..271.4) | 270.5 (256.9..316.8) | +1.7% overlap | 990.0 (827.1..1001.1) | 977.4 (942.7..1147.3) | -1.3% overlap |
| zstd | -131072 | 64 KiB | 0.9998 | 0.9998 | 6338.0 (5546.2..8317.8) | 6430.0 (5762.4..8445.9) | +1.5% overlap | 12633.1 (9854.5..15440.6) | 12265.3 (10987.8..13132.9) | -2.9% overlap |
| zstd | -5 | 64 KiB | 1.7118 | 1.7118 | 338.3 (323.3..373.5) | 322.5 (314.9..323.9) | -4.7% overlap | 1318.4 (1040.0..1373.9) | 1235.5 (1227.3..1492.0) | -6.3% overlap |
| zstd | -1 | 64 KiB | 2.0867 | 2.0867 | 260.9 (258.2..266.4) | 251.1 (245.0..291.9) | -3.8% overlap | 1113.1 (1090.1..1120.1) | 1060.6 (1028.5..1129.7) | -4.7% overlap |
| zstd | 2 | 64 KiB | 2.8118 | 2.8118 | 226.0 (200.4..236.0) | 225.5 (215.6..264.9) | -0.2% overlap | 853.6 (703.1..867.3) | 819.1 (810.0..936.1) | -4.0% overlap |
| zstd | 4 | 64 KiB | 2.8158 | 2.8158 | 157.8 (137.5..176.6) | 174.9 (160.9..180.3) | +10.8% overlap | 781.0 (749.3..863.7) | 746.5 (608.4..885.7) | -4.4% overlap |
| zstd | 5 | 64 KiB | 2.8917 | 2.8917 | 88.1 (82.9..102.9) | 85.0 (77.7..97.7) | -3.5% overlap | 769.2 (756.1..913.4) | 728.5 (719.8..847.0) | -5.3% overlap |
| zstd | 6 | 64 KiB | 2.9694 | 2.9694 | 63.8 (53.3..71.9) | 64.6 (56.6..73.1) | +1.3% overlap | 808.3 (646.2..965.0) | 774.3 (686.4..942.4) | -4.2% overlap |
| zstd | 7 | 64 KiB | 3.0044 | 3.0044 | 53.6 (49.0..56.3) | 50.2 (41.1..59.6) | -6.3% overlap | 964.9 (844.7..1013.6) | 815.1 (665.5..962.4) | -15.5% overlap |
| zstd | 8 | 64 KiB | 3.0139 | 3.0139 | 48.1 (43.9..49.7) | 46.5 (45.8..52.5) | -3.3% overlap | 862.4 (852.2..1013.7) | 827.1 (804.7..986.7) | -4.1% overlap |
| zstd | 9 | 64 KiB | 3.0192 | 3.0192 | 42.3 (29.1..46.8) | 42.3 (41.0..48.7) | +0.0% overlap | 929.9 (849.5..1011.9) | 834.1 (825.1..994.2) | -10.3% overlap |
| zstd | 10 | 64 KiB | 3.0215 | 3.0215 | 39.3 (32.3..43.1) | 38.1 (37.3..43.2) | -3.1% overlap | 854.9 (721.9..927.2) | 839.7 (837.6..842.1) | -1.8% overlap |
| zstd | 11 | 64 KiB | 3.0361 | 3.0361 | 18.2 (17.6..19.6) | 17.3 (17.0..19.9) | -4.9% overlap | 866.3 (696.9..1055.8) | 923.7 (838.2..976.6) | +6.6% overlap |
| zstd | 12 | 64 KiB | 3.0362 | 3.0362 | 19.4 (17.4..20.2) | 17.7 (17.2..19.8) | -8.8% overlap | 965.0 (937.1..1029.7) | 819.1 (809.8..961.2) | -15.1% overlap |
| zstd | 13 | 64 KiB | 3.0817 | 3.0817 | 12.3 (11.9..12.8) | 12.7 (11.0..13.6) | +3.3% overlap | 894.5 (862.8..1025.5) | 907.9 (699.9..1030.9) | +1.5% overlap |
| zstd | 14 | 64 KiB | 3.1069 | 3.1069 | 9.5 (9.1..10.5) | 9.6 (9.2..10.7) | +1.1% overlap | 888.5 (861.9..950.0) | 946.2 (862.1..987.1) | +6.5% overlap |
| zstd | 15 | 64 KiB | 3.1130 | 3.1130 | 9.5 (8.5..10.0) | 9.8 (8.5..10.0) | +3.2% overlap | 968.3 (891.1..1031.2) | 858.9 (856.3..992.6) | -11.3% overlap |
| zstd | 16 | 64 KiB | 3.1272 | 3.1272 | 7.5 (6.3..7.7) | 7.6 (6.9..7.8) | +1.3% overlap | 906.5 (858.4..1017.8) | 929.6 (880.8..996.6) | +2.5% overlap |
| zstd | 17 | 64 KiB | 3.1274 | 3.1274 | 7.3 (6.7..7.6) | 7.3 (6.8..7.7) | +0.0% overlap | 945.5 (907.3..1037.1) | 874.3 (835.5..994.4) | -7.5% overlap |
| zstd | 18 | 64 KiB | 3.1274 | 3.1274 | 7.2 (6.7..7.7) | 7.3 (6.8..7.5) | +1.4% overlap | 994.2 (873.1..1057.5) | 975.5 (868.5..987.0) | -1.9% overlap |
| zstd | 19 | 64 KiB | 3.1359 | 3.1359 | 3.4 (3.3..3.8) | 3.8 (3.4..3.9) | +11.8% overlap | 859.6 (839.1..992.9) | 970.7 (831.0..996.3) | +12.9% overlap |
| zstd | 20 | 64 KiB | 3.1360 | 3.1360 | 3.5 (3.3..3.8) | 3.6 (3.5..3.9) | +2.9% overlap | 983.5 (859.6..1023.7) | 830.2 (820.2..846.5) | -15.6% |
| zstd | 21 | 64 KiB | 3.1360 | 3.1360 | 3.6 (3.4..3.8) | 3.6 (3.3..3.8) | +0.0% overlap | 971.2 (696.8..1032.9) | 977.4 (803.4..995.8) | +0.6% overlap |
| zstd | 22 | 64 KiB | 3.1359 | 3.1359 | 3.3 (3.2..3.8) | 3.7 (3.4..3.9) | +12.1% overlap | 862.5 (839.4..1025.9) | 919.6 (667.4..940.0) | +6.6% overlap |
| lz4-stream | 1 | 64 KiB | 1.8368 | 1.8452 | 357.3 (351.9..378.2) | 404.9 (369.6..442.8) | +13.3% overlap | 2233.0 (2089.6..2507.5) | 2257.8 (2085.2..2366.0) | +1.1% overlap |

What it shows:

- Ratio: zstd is unchanged at every level (the frames are the same bytes). LZ4 is 0.2% better on
  the corpus's 4 KiB blocks (1.5215 to 1.5248) and 0.5% better on 64 KiB streams, though 0.1% to
  1.7% worse on the fixed inputs above.
- LZ4 4 KiB blocks: decompression is 19.5% faster, outside the noise; compression's median is
  15.8% faster, inside it. A single earlier run had compression 30% slower (458 to 321 MB/s); the
  interleaved rounds do not reproduce it.
- zstd at strata's levels: no change outside the noise (level 3 decompression +12.9%, level 1
  within 2%).
- Elsewhere the host's spread (often 10% to 25% within one side) covers every row but one: zstd
  level 20 decompression, 15.6% slower. Levels 19, 21 and 22 move the other way on frames of
  nearly the same shape, so it does not read as a real regression; a quiet-host rerun would
  settle it.
