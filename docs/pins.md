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
| lz4-block | 1 | 4 KiB | 1.5215 | 1.5248 | 411.2 (317.5..474.3) | 391.0 (383.3..396.8) | -4.9% overlap | 2272.1 (2146.9..2395.2) | 2421.5 (2354.7..2871.7) | +6.6% overlap |
| zstd | 3 | 64 KiB | 2.8928 | 2.8928 | 173.4 (170.1..190.5) | 168.6 (165.0..171.3) | -2.8% overlap | 895.1 (884.2..1067.2) | 865.9 (818.8..922.6) | -3.3% overlap |
| zstd | 1 | 64 KiB | 2.8079 | 2.8079 | 266.8 (218.0..309.3) | 262.8 (261.7..309.4) | -1.5% overlap | 988.8 (984.4..1139.0) | 1002.6 (975.2..1070.7) | +1.4% overlap |
| zstd | -131072 | 64 KiB | 0.9998 | 0.9998 | 6920.8 (6300.7..8027.7) | 6330.6 (5997.2..8266.3) | -8.5% overlap | 12521.9 (10828.1..14657.4) | 11294.6 (10875.9..13434.9) | -9.8% overlap |
| zstd | -5 | 64 KiB | 1.7118 | 1.7118 | 357.0 (274.1..397.0) | 318.5 (317.3..382.5) | -10.8% overlap | 1299.2 (1293.2..1390.4) | 1242.7 (1230.2..1520.7) | -4.3% overlap |
| zstd | -1 | 64 KiB | 2.0867 | 2.0867 | 255.1 (251.8..310.1) | 248.9 (247.3..292.7) | -2.4% overlap | 1117.9 (1086.5..1252.5) | 1033.3 (1021.9..1263.9) | -7.6% overlap |
| zstd | 2 | 64 KiB | 2.8118 | 2.8118 | 237.3 (195.0..254.0) | 225.5 (180.2..247.0) | -5.0% overlap | 872.4 (841.1..941.4) | 818.0 (663.5..930.4) | -6.2% overlap |
| zstd | 4 | 64 KiB | 2.8158 | 2.8158 | 154.0 (126.7..182.9) | 152.3 (150.8..183.8) | -1.1% overlap | 755.6 (611.1..893.5) | 730.5 (632.4..878.5) | -3.3% overlap |
| zstd | 5 | 64 KiB | 2.8917 | 2.8917 | 93.2 (84.6..101.0) | 90.0 (80.7..101.7) | -3.4% overlap | 767.6 (610.5..899.7) | 720.9 (599.4..847.5) | -6.1% overlap |
| zstd | 6 | 64 KiB | 2.9694 | 2.9694 | 61.7 (50.1..63.0) | 62.6 (56.4..73.6) | +1.5% overlap | 810.6 (795.3..957.9) | 780.3 (757.9..917.9) | -3.7% overlap |
| zstd | 7 | 64 KiB | 3.0044 | 3.0044 | 47.9 (46.0..53.4) | 54.2 (41.9..57.5) | +13.2% overlap | 826.8 (819.7..972.5) | 899.0 (831.8..957.6) | +8.7% overlap |
| zstd | 8 | 64 KiB | 3.0139 | 3.0139 | 43.7 (40.7..48.3) | 45.5 (41.4..53.9) | +4.1% overlap | 859.5 (816.5..1017.3) | 828.3 (651.6..952.7) | -3.6% overlap |
| zstd | 9 | 64 KiB | 3.0192 | 3.0192 | 41.4 (37.1..49.0) | 46.4 (42.8..47.8) | +12.1% overlap | 843.2 (842.0..1004.1) | 866.8 (826.5..979.3) | +2.8% overlap |
| zstd | 10 | 64 KiB | 3.0215 | 3.0215 | 36.5 (30.0..41.6) | 38.5 (36.6..42.1) | +5.5% overlap | 867.7 (835.4..1029.7) | 826.4 (816.2..928.1) | -4.8% overlap |
| zstd | 11 | 64 KiB | 3.0361 | 3.0361 | 17.5 (16.4..20.4) | 17.8 (17.0..18.9) | +1.7% overlap | 996.6 (845.2..1031.0) | 823.4 (813.8..933.2) | -17.4% overlap |
| zstd | 12 | 64 KiB | 3.0362 | 3.0362 | 18.4 (15.8..19.3) | 16.9 (16.5..19.8) | -8.2% overlap | 971.2 (844.7..1007.7) | 818.4 (788.6..885.3) | -15.7% overlap |
| zstd | 13 | 64 KiB | 3.0817 | 3.0817 | 12.2 (11.4..13.2) | 12.1 (11.7..12.6) | -0.8% overlap | 879.3 (757.7..1029.3) | 858.7 (836.5..932.3) | -2.3% overlap |
| zstd | 14 | 64 KiB | 3.1069 | 3.1069 | 9.6 (8.7..10.2) | 9.7 (9.1..10.5) | +1.0% overlap | 938.5 (884.1..1028.5) | 846.7 (830.8..996.4) | -9.8% overlap |
| zstd | 15 | 64 KiB | 3.1130 | 3.1130 | 8.9 (8.5..9.7) | 8.6 (8.3..9.6) | -3.4% overlap | 873.9 (864.5..988.0) | 856.6 (833.6..973.5) | -2.0% overlap |
| zstd | 16 | 64 KiB | 3.1272 | 3.1272 | 6.8 (6.8..7.6) | 7.7 (6.8..7.8) | +13.2% overlap | 873.5 (852.3..998.2) | 822.9 (751.3..976.8) | -5.8% overlap |
| zstd | 17 | 64 KiB | 3.1274 | 3.1274 | 7.2 (6.8..7.3) | 6.9 (6.5..7.5) | -4.2% overlap | 980.2 (853.3..1038.1) | 846.4 (821.0..1009.8) | -13.7% overlap |
| zstd | 18 | 64 KiB | 3.1274 | 3.1274 | 7.1 (6.1..7.6) | 7.3 (6.4..7.6) | +2.8% overlap | 916.1 (859.9..1019.8) | 843.2 (821.3..996.0) | -8.0% overlap |
| zstd | 19 | 64 KiB | 3.1359 | 3.1359 | 3.7 (3.3..3.8) | 3.4 (3.2..3.8) | -8.1% overlap | 855.8 (816.1..861.9) | 826.1 (796.2..859.3) | -3.5% overlap |
| zstd | 20 | 64 KiB | 3.1360 | 3.1360 | 3.3 (3.3..3.7) | 3.4 (3.3..3.7) | +3.0% overlap | 862.6 (852.1..966.5) | 831.3 (807.7..953.2) | -3.6% overlap |
| zstd | 21 | 64 KiB | 3.1360 | 3.1360 | 3.7 (3.2..3.7) | 3.6 (3.4..3.9) | -2.7% overlap | 858.9 (822.1..1028.1) | 814.6 (805.6..950.3) | -5.2% overlap |
| zstd | 22 | 64 KiB | 3.1359 | 3.1359 | 3.5 (3.2..3.6) | 3.3 (3.3..3.8) | -5.7% overlap | 873.6 (834.3..993.8) | 816.4 (802.7..976.9) | -6.5% overlap |
| lz4-stream | 1 | 64 KiB | 1.8368 | 1.8452 | 362.0 (356.7..414.0) | 380.3 (365.4..422.8) | +5.1% overlap | 2269.1 (2177.8..2353.9) | 2138.2 (1740.6..2373.3) | -5.8% overlap |

What it shows:

- Ratio: zstd is unchanged at every level (the frames are the same bytes). LZ4 is 0.2% better on
  the corpus's 4 KiB blocks (1.5215 to 1.5248) and 0.5% better on 64 KiB streams, though 0.1% to
  1.7% worse on the fixed inputs above.
- Speed: no row moves outside this host's spread, which is often 10% to 25% within one side.
  At strata's rows, LZ4 4 KiB block compression is -4.9% and decompression +6.6%, zstd level 3
  -2.8% / -3.3% and level 1 -1.5% / +1.4%, all inside the noise.
- An earlier set of five rounds, at the same pins (2796cba), gave LZ4 block decompression +19.5%
  outside the spread, compression +15.8%, zstd level 3 decompression +12.9%, and zstd level 20
  decompression -15.6% outside the spread; this set reproduces none of those outside its spread.
  Neither set reproduces the 30% LZ4 block compression loss a single early run showed. zstd
  decompression medians here lean 2% to 17% slower at most levels, all inside the spread and
  several the other way in the earlier set. A quiet host would settle a few-percent difference;
  this one cannot.
