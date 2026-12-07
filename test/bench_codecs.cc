// Ratio and speed of the linked zstd and LZ4 on strata-shaped blocks of a corpus file:
// 64 KiB zstd frames at every level, 4 KiB raw LZ4 blocks, and 64 KiB LZ4 streams.
//
//   compressors_bench_codecs CORPUS [MIB]
//
// Reads the first MIB MiB of CORPUS (default 8), checks every block round-trips, then times
// passes over all blocks until a codec has run at least 3 passes and 1 second, and prints the
// median pass as MB/s of uncompressed bytes, one tab-separated row per codec and level.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <lz4.h>
#include <zstd.h>

#include "compressor_lz4.h"
#include "compressor_zstd.h"

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); std::abort(); } } while (0)

namespace {

enum class Codec { zstd, lz4_block, lz4_stream };

struct Run {
	Codec codec;
	int level;
	std::size_t block;
};

struct Frames {
	std::vector<std::string> packed;
	std::size_t bytes = 0;
};

// Compresses one block into `out`; returns the frame's size.
std::size_t compress_one(const Run& r, std::string_view src, std::string& out) {
	std::size_t n = 0;
	switch (r.codec) {
		case Codec::zstd:
			out.resize(zstd_frame_bound(src.size()));
			n = compress_zstd_into(src, out.data(), out.size(), r.level);
			break;
		case Codec::lz4_block:
			out.resize(lz4_block_bound(src.size()));
			n = compress_lz4_block(src, out.data(), out.size());
			break;
		case Codec::lz4_stream:
			out = compress_lz4(src);
			n = out.size();
			break;
	}
	CHECK(n != 0);
	return n;
}

Frames compress_all(const Run& r, const std::vector<std::string_view>& blocks, std::vector<std::string>& scratch) {
	Frames f;
	for (std::size_t i = 0; i < blocks.size(); ++i) {
		const std::size_t n = compress_one(r, blocks[i], scratch[i]);
		f.packed.emplace_back(scratch[i].data(), n);
		f.bytes += n;
	}
	return f;
}

void decompress_all(const Run& r, const Frames& f, const std::vector<std::string_view>& blocks, std::vector<std::string>& scratch) {
	for (std::size_t i = 0; i < blocks.size(); ++i) {
		std::string& out = scratch[i];
		switch (r.codec) {
			case Codec::zstd:
				out.resize(blocks[i].size());
				CHECK(decompress_zstd_into(f.packed[i], out.data(), out.size()));
				break;
			case Codec::lz4_block:
				out.resize(blocks[i].size());
				CHECK(decompress_lz4_block(f.packed[i], out.data(), out.size()));
				break;
			case Codec::lz4_stream:
				out = decompress_lz4(f.packed[i]);
				break;
		}
	}
}

// The median pass, in seconds, of at least 3 passes and 1 second.
template <class F>
double median_pass(F&& pass) {
	std::vector<double> times;
	double total = 0;
	while (times.size() < 3 || total < 1.0) {
		const auto start = std::chrono::steady_clock::now();
		pass();
		const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		times.push_back(t);
		total += t;
	}
	std::sort(times.begin(), times.end());
	return times[times.size() / 2];
}

const char* codec_name(Codec c) {
	switch (c) {
		case Codec::zstd: return "zstd";
		case Codec::lz4_block: return "lz4-block";
		case Codec::lz4_stream: return "lz4-stream";
	}
	return "?";
}

}  // namespace

int main(int argc, char** argv) {
	if (argc < 2) {
		std::fprintf(stderr, "usage: %s CORPUS [MIB]\n", argv[0]);
		return 2;
	}
	const std::size_t limit = (argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 8) << 20;
	std::ifstream f(argv[1], std::ios::binary);
	CHECK(f.good());
	std::string corpus{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
	if (corpus.size() > limit) { corpus.resize(limit); }

	std::vector<Run> runs;
	for (int level : {-131072, -5, -1}) { runs.push_back({Codec::zstd, level, 64 << 10}); }
	for (int level = 1; level <= 22; ++level) { runs.push_back({Codec::zstd, level, 64 << 10}); }
	runs.push_back({Codec::lz4_block, 1, 4 << 10});
	runs.push_back({Codec::lz4_stream, 1, 64 << 10});

	std::printf("# zstd %s, lz4 %s, %zu bytes of %s\n", ZSTD_versionString(), LZ4_versionString(), corpus.size(), argv[1]);
	std::printf("codec\tlevel\tblock\tratio\tcompress_MBps\tdecompress_MBps\n");
	for (const Run& r : runs) {
		std::vector<std::string_view> blocks;
		for (std::size_t at = 0; at < corpus.size(); at += r.block) {
			blocks.push_back(std::string_view(corpus).substr(at, r.block));
		}
		std::vector<std::string> scratch(blocks.size());
		const Frames frames = compress_all(r, blocks, scratch);
		decompress_all(r, frames, blocks, scratch);
		for (std::size_t i = 0; i < blocks.size(); ++i) { CHECK(scratch[i] == blocks[i]); }
		const double ct = median_pass([&] {
			for (std::size_t i = 0; i < blocks.size(); ++i) { compress_one(r, blocks[i], scratch[i]); }
		});
		const double dt = median_pass([&] { decompress_all(r, frames, blocks, scratch); });
		const double mb = static_cast<double>(corpus.size()) / 1e6;
		std::printf("%s\t%d\t%zu\t%.4f\t%.1f\t%.1f\n", codec_name(r.codec), r.level, r.block,
			static_cast<double>(corpus.size()) / static_cast<double>(frames.bytes), mb / ct, mb / dt);
		std::fflush(stdout);
	}
	return 0;
}
