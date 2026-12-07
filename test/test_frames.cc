// Compressed bytes across zstd and LZ4 releases, on fixed inputs at every level compressors exposes.
//
//   compressors_frames DIR             decodes every DIR/*.frames fixture to its input
//   compressors_frames DIR --golden    also compresses the inputs and compares with DIR/golden.txt,
//                                      and checks that the linked releases are the pinned ones
//   compressors_frames DIR --write OUT writes OUT/<codec>-<version>.frames and OUT/golden.txt
//
// The fixtures hold frames an older release wrote, so a newer decoder must still read them; the
// golden digests hold what the pinned releases write, the same on every platform.
//
// CHECK aborts on failure even when NDEBUG removes assert().
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <utility>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <lz4.h>
#include <zstd.h>

#include "compressor_lz4.h"
#include "compressor_zstd.h"

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); std::abort(); } } while (0)

namespace {

// splitmix64: the inputs are the same bytes on every platform and compiler.
struct Rng {
	std::uint64_t s;
	std::uint64_t next() {
		std::uint64_t z = (s += 0x9E3779B97F4A7C15ull);
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		return z ^ (z >> 31);
	}
	std::uint32_t below(std::uint32_t n) { return static_cast<std::uint32_t>(((next() >> 32) * n) >> 32); }
	// Skewed toward small values, as word and term frequencies are.
	std::uint32_t skewed(std::uint32_t n) { return below(n) * below(n) / n; }
};

constexpr std::string_view words[] = {
	"the", "of", "and", "in", "to", "was", "is", "for", "on", "as", "by", "with", "he", "at", "from",
	"his", "an", "were", "are", "which", "also", "first", "new", "after", "its", "who", "has", "one",
	"two", "their", "time", "city", "school", "year", "states", "united", "state", "world", "war",
	"born", "national", "american", "county", "district", "film", "season", "team", "league", "album",
	"music", "university", "known", "river", "church", "village", "population", "game", "series",
	"book", "early", "family", "government", "member", "record", "released", "station", "north",
	"south", "england", "france", "japan", "india", "company", "football", "history",
	"located", "community", "unincorporated", "politician", "actress", "species", "genus",
	"railway", "election", "championship", "olympics", "province", "municipality", "census",
};
constexpr std::uint32_t word_count = std::size(words);

void append_words(std::string& out, Rng& rng, std::uint32_t n) {
	for (std::uint32_t i = 0; i < n; ++i) {
		if (i != 0) { out += ' '; }
		out += words[rng.skewed(word_count)];
	}
}

// Stored records as a search index keeps them: one JSON document per line.
std::string records(std::uint64_t seed, std::size_t size) {
	Rng rng{seed};
	std::string out;
	for (std::uint64_t id = 48687903; out.size() < size; id += 1 + rng.below(64)) {
		out += "{\"id\":";
		out += std::to_string(id);
		out += ",\"title\":\"";
		append_words(out, rng, 2 + rng.below(5));
		out += "\",\"text\":\"";
		append_words(out, rng, 20 + rng.below(120));
		out += "\",\"views\":";
		out += std::to_string(rng.skewed(1u << 20));
		out += ",\"tags\":[\"";
		out += words[rng.skewed(word_count)];
		out += "\",\"";
		out += words[rng.skewed(word_count)];
		out += "\"]}\n";
	}
	out.resize(size);
	return out;
}

std::string text(std::uint64_t seed, std::size_t size) {
	Rng rng{seed};
	std::string out;
	while (out.size() < size) {
		append_words(out, rng, 5 + rng.below(20));
		out += ". ";
	}
	out.resize(size);
	return out;
}

// Ascending 32-bit document ids, little-endian: a postings list's shape.
std::string ids(std::uint64_t seed, std::size_t size) {
	Rng rng{seed};
	std::string out;
	for (std::uint32_t id = 0; out.size() < size;) {
		id += 1 + rng.skewed(40);
		for (int b = 0; b < 32; b += 8) { out += static_cast<char>((id >> b) & 0xFF); }
	}
	out.resize(size);
	return out;
}

std::string noise(std::uint64_t seed, std::size_t size) {
	Rng rng{seed};
	std::string out(size, '\0');
	for (auto& c : out) { c = static_cast<char>(rng.next() >> 56); }
	return out;
}

struct Input {
	std::string_view name;
	std::string bytes;
};

std::vector<Input> inputs() {
	return {
		{"records16k", records(1, 16 << 10)},
		{"records4k", records(2, 4 << 10)},
		{"text4k", text(3, 4 << 10)},
		{"ids8k", ids(4, 8 << 10)},
		{"noise512", noise(5, 512)},
		{"small", "compressors pins its codecs"},
		{"empty", ""},
	};
}

enum class Codec : std::uint8_t { zstd = 1, lz4_stream = 2, lz4_block = 3 };

std::string_view codec_name(Codec c) {
	switch (c) {
		case Codec::zstd: return "zstd";
		case Codec::lz4_stream: return "lz4-stream";
		case Codec::lz4_block: return "lz4-block";
	}
	return "?";
}

struct Case {
	Codec codec;
	int level;  // zstd's; LZ4's acceleration is always 1
};

// Every zstd level, the fastest negative one and two between, and LZ4's two formats.
std::vector<Case> cases() {
	std::vector<Case> out;
	for (int level : {-131072, -5, -1}) { out.push_back({Codec::zstd, level}); }
	for (int level = 1; level <= 22; ++level) { out.push_back({Codec::zstd, level}); }
	out.push_back({Codec::lz4_stream, 1});
	out.push_back({Codec::lz4_block, 1});
	return out;
}

std::string compress(const Case& c, std::string_view src) {
	std::string out;
	switch (c.codec) {
		case Codec::zstd: {
			out.resize(zstd_frame_bound(src.size()));
			const std::size_t n = compress_zstd_into(src, out.data(), out.size(), c.level);
			CHECK(n != 0);
			out.resize(n);
			break;
		}
		case Codec::lz4_stream:
			out = compress_lz4(src);
			break;
		case Codec::lz4_block: {
			out.resize(lz4_block_bound(src.size()));
			const std::size_t n = compress_lz4_block(src, out.data(), out.size());
			CHECK(n != 0);
			out.resize(n);
			break;
		}
	}
	return out;
}

// Decodes `frame` every way compressors offers for its codec; each must give `expected`.
bool decodes_to(Codec codec, std::string_view frame, std::string_view expected) {
	std::string buf(expected.size(), '\0');
	switch (codec) {
		case Codec::zstd:
			return decompress_zstd(frame, expected.size()) == expected
				&& decompress_zstd_into(frame, buf.data(), buf.size()) && buf == expected;
		case Codec::lz4_stream:
			return decompress_lz4(frame) == expected;
		case Codec::lz4_block:
			return decompress_lz4_block(frame, buf.data(), buf.size()) && buf == expected;
	}
	return false;
}

std::string version_string(unsigned number) {
	return std::to_string(number / 10000) + "." + std::to_string(number / 100 % 100) + "." + std::to_string(number % 100);
}

std::uint64_t fnv1a64(std::string_view s) {
	std::uint64_t h = 0xCBF29CE484222325ull;
	for (unsigned char c : s) { h = (h ^ c) * 0x100000001B3ull; }
	return h;
}

std::string golden(const std::vector<Input>& ins) {
	std::ostringstream out;
	out << "# codec level input size fnv1a64, from zstd " << version_string(ZSTD_versionNumber())
		<< " and lz4 " << version_string(static_cast<unsigned>(LZ4_versionNumber())) << "\n";
	for (const Case& c : cases()) {
		for (const Input& in : ins) {
			const std::string frame = compress(c, in.bytes);
			char digest[17];
			std::snprintf(digest, sizeof digest, "%016llx", static_cast<unsigned long long>(fnv1a64(frame)));
			out << codec_name(c.codec) << ' ' << c.level << ' ' << in.name << ' ' << frame.size() << ' ' << digest << '\n';
		}
	}
	return out.str();
}

// Fixture file: "compressors-frames 1\n", then records of
// codec (u8), level (i32 LE), input index (u8), frame size (u32 LE), frame bytes; a frame
// identical to an earlier one for the same codec and input appears once, at its first level.
constexpr std::string_view magic = "compressors-frames 1\n";

void put_u32(std::string& out, std::uint32_t v) {
	for (int b = 0; b < 32; b += 8) { out += static_cast<char>((v >> b) & 0xFF); }
}

std::uint32_t get_u32(std::string_view& in) {
	CHECK(in.size() >= 4);
	std::uint32_t v = 0;
	for (int i = 0; i < 4; ++i) { v |= std::uint32_t(static_cast<unsigned char>(in[i])) << (8 * i); }
	in.remove_prefix(4);
	return v;
}

std::string read_file(const std::filesystem::path& path) {
	std::ifstream f(path, std::ios::binary);
	CHECK(f.good());
	return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void write_file(const std::filesystem::path& path, std::string_view bytes) {
	std::ofstream f(path, std::ios::binary);
	f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
	CHECK(f.good());
}

void write_fixtures(const std::filesystem::path& out, const std::vector<Input>& ins) {
	std::filesystem::create_directories(out);
	std::string zstd_file(magic), lz4_file(magic);
	std::set<std::string> seen;  // a frame another level already wrote for the input is left out
	for (const Case& c : cases()) {
		for (std::size_t i = 0; i < ins.size(); ++i) {
			const std::string frame = compress(c, ins[i].bytes);
			if (!seen.insert(std::string(1, static_cast<char>(c.codec)) + static_cast<char>(i) + frame).second) { continue; }
			std::string& file = c.codec == Codec::zstd ? zstd_file : lz4_file;
			file += static_cast<char>(c.codec);
			put_u32(file, static_cast<std::uint32_t>(c.level));
			file += static_cast<char>(i);
			put_u32(file, static_cast<std::uint32_t>(frame.size()));
			file += frame;
		}
	}
	write_file(out / ("zstd-" + version_string(ZSTD_versionNumber()) + ".frames"), zstd_file);
	write_file(out / ("lz4-" + version_string(static_cast<unsigned>(LZ4_versionNumber())) + ".frames"), lz4_file);
	write_file(out / "golden.txt", golden(ins));
	std::printf("wrote %s\n", out.string().c_str());
}

// The fixtures the test requires: frames the previous pins wrote.
constexpr std::string_view fixture_files[] = {"zstd-1.5.7.frames", "lz4-1.10.0.frames"};

// Decodes every record of every fixture in `dir`; returns how many. Each required file must be
// there, and hold a frame of every input for each codec it carries.
std::size_t check_fixtures(const std::filesystem::path& dir, const std::vector<Input>& ins) {
	std::size_t checked = 0;
	std::set<std::string> files;
	std::set<std::pair<int, std::size_t>> covered;  // (codec, input)
	std::set<int> codecs;
	for (const auto& entry : std::filesystem::directory_iterator(dir)) {
		if (entry.path().extension() != ".frames") { continue; }
		files.insert(entry.path().filename().string());
		const std::string bytes = read_file(entry.path());
		std::string_view in(bytes);
		CHECK(in.substr(0, magic.size()) == magic);
		in.remove_prefix(magic.size());
		while (!in.empty()) {
			CHECK(in.size() >= 1 + 4 + 1 + 4);
			const auto codec = static_cast<Codec>(in[0]);
			in.remove_prefix(1);
			const auto level = static_cast<std::int32_t>(get_u32(in));
			const auto input = static_cast<std::size_t>(static_cast<unsigned char>(in[0]));
			in.remove_prefix(1);
			const std::uint32_t size = get_u32(in);
			CHECK(input < ins.size() && in.size() >= size);
			if (!decodes_to(codec, in.substr(0, size), ins[input].bytes)) {
				std::fprintf(stderr, "%s: %s level %d input %s does not decode\n", entry.path().filename().string().c_str(),
					std::string(codec_name(codec)).c_str(), level, std::string(ins[input].name).c_str());
				std::abort();
			}
			in.remove_prefix(size);
			covered.insert({static_cast<int>(codec), input});
			codecs.insert(static_cast<int>(codec));
			++checked;
		}
	}
	for (std::string_view name : fixture_files) {
		if (files.count(std::string(name)) == 0) {
			std::fprintf(stderr, "FAIL fixture %s is missing from %s\n", std::string(name).c_str(), dir.string().c_str());
			std::abort();
		}
	}
	CHECK(codecs.size() == 3);
	for (int codec : codecs) {
		for (std::size_t i = 0; i < ins.size(); ++i) {
			if (covered.count({codec, i}) == 0) {
				std::fprintf(stderr, "FAIL no %s frame of input %s\n", std::string(codec_name(static_cast<Codec>(codec))).c_str(),
					std::string(ins[i].name).c_str());
				std::abort();
			}
		}
	}
	return checked;
}

// The headers this file compiled with and the libraries the program runs are the pins.
void check_versions() {
#if defined(COMPRESSORS_TEST_ZSTD_VERSION) && defined(COMPRESSORS_TEST_LZ4_VERSION)
	static_assert(ZSTD_VERSION_NUMBER == COMPRESSORS_TEST_ZSTD_VERSION);
	static_assert(LZ4_VERSION_NUMBER == COMPRESSORS_TEST_LZ4_VERSION);
	bool ok = true;
	if (ZSTD_versionNumber() != COMPRESSORS_TEST_ZSTD_VERSION) {
		std::printf("FAIL runs zstd %u, not the pinned %u, and nothing stopped it\n", ZSTD_versionNumber(), static_cast<unsigned>(COMPRESSORS_TEST_ZSTD_VERSION));
		ok = false;
	}
	if (LZ4_versionNumber() != COMPRESSORS_TEST_LZ4_VERSION) {
		std::printf("FAIL runs lz4 %d, not the pinned %d, and nothing stopped it\n", LZ4_versionNumber(), COMPRESSORS_TEST_LZ4_VERSION);
		ok = false;
	}
	std::fflush(stdout);
	CHECK(ok);
#else
	std::fprintf(stderr, "--golden needs COMPRESSORS_TEST_ZSTD_VERSION and COMPRESSORS_TEST_LZ4_VERSION\n");
	std::abort();
#endif
}

void check_golden(const std::filesystem::path& dir, const std::vector<Input>& ins) {
	const std::string expected = read_file(dir / "golden.txt");
	const std::string actual = golden(ins);
	if (actual != expected) {
		std::istringstream e(expected), a(actual);
		std::string el, al;
		for (;;) {
			el.clear();
			al.clear();
			const bool more_e = static_cast<bool>(std::getline(e, el));
			const bool more_a = static_cast<bool>(std::getline(a, al));
			if (!more_e && !more_a) { break; }
			if (el != al) { std::fprintf(stderr, "golden: expected '%s'\n        got      '%s'\n", el.c_str(), al.c_str()); }
		}
		std::abort();
	}
}

}  // namespace

int main(int argc, char** argv) {
	if (argc < 2) {
		std::fprintf(stderr, "usage: %s DIR [--golden | --write OUT]\n", argv[0]);
		return 2;
	}
	const std::filesystem::path dir = argv[1];
	const std::string_view mode = argc > 2 ? argv[2] : "";
	const std::vector<Input> ins = inputs();
	if (mode == "--golden") { check_versions(); }
	if (mode == "--write") {
		CHECK(argc > 3);
		write_fixtures(argv[3], ins);
		return 0;
	}
	const std::size_t checked = check_fixtures(dir, ins);
	if (mode == "--golden") {
		check_golden(dir, ins);
		std::printf("golden: %zu frames match zstd %s and lz4 %s\n", cases().size() * ins.size(),
			version_string(ZSTD_versionNumber()).c_str(), version_string(static_cast<unsigned>(LZ4_versionNumber())).c_str());
	}
	std::printf("all %zu fixture frames decode\n", checked);
	return 0;
}
