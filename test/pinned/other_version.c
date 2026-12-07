/* The version function of another release, for the copy test/pinned links ahead of compressors:
 * the pinned sources rename their own (other_codec in CMakeLists.txt). */
#if defined(OTHER_ZSTD)
unsigned ZSTD_versionNumber(void) { return 10507; }
#else
int LZ4_versionNumber(void) { return 11000; }
#endif
