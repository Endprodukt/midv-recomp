// chdtest: prints a CHD's header and metadata; --verify decodes every hunk and checks the SHA-1 of the logical data against
// the header's data (raw) SHA-1; --dump <lba> <count> <out.bin> writes 512-byte sectors to a file.
#include "machine/chd_reader.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

// SHA-1 (FIPS 180-1)
struct Sha1
{
	uint32_t h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
	uint8_t buf[64];
	size_t buflen = 0;
	uint64_t total = 0;

	static uint32_t rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

	void block(const uint8_t *p)
	{
		uint32_t w[80];
		for (int i = 0; i < 16; i++)
			w[i] = (uint32_t(p[4 * i]) << 24) | (uint32_t(p[4 * i + 1]) << 16) | (uint32_t(p[4 * i + 2]) << 8) | p[4 * i + 3];
		for (int i = 16; i < 80; i++)
			w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
		uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
		for (int i = 0; i < 80; i++)
		{
			uint32_t f, k;
			if (i < 20) f = (b & c) | (~b & d), k = 0x5a827999;
			else if (i < 40) f = b ^ c ^ d, k = 0x6ed9eba1;
			else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8f1bbcdc;
			else f = b ^ c ^ d, k = 0xca62c1d6;
			uint32_t t = rol(a, 5) + f + e + k + w[i];
			e = d; d = c; c = rol(b, 30); b = a; a = t;
		}
		h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
	}
	void update(const uint8_t *p, size_t n)
	{
		total += n;
		if (buflen)
		{
			size_t take = std::min<size_t>(64 - buflen, n);
			std::memcpy(buf + buflen, p, take);
			buflen += take; p += take; n -= take;
			if (buflen == 64)
				block(buf), buflen = 0;
		}
		while (n >= 64)
			block(p), p += 64, n -= 64;
		if (n)
			std::memcpy(buf, p, n), buflen = n;
	}
	void finish(uint8_t out[20])
	{
		uint64_t bits = total * 8;
		uint8_t pad = 0x80;
		update(&pad, 1);
		uint8_t zero = 0;
		while (buflen != 56)
			update(&zero, 1);
		uint8_t len[8];
		for (int i = 0; i < 8; i++)
			len[i] = uint8_t(bits >> (56 - 8 * i));
		update(len, 8);
		for (int i = 0; i < 5; i++)
			for (int j = 0; j < 4; j++)
				out[4 * i + j] = uint8_t(h[i] >> (24 - 8 * j));
	}
};

std::string hex(const uint8_t *p, int n)
{
	static const char *d = "0123456789abcdef";
	std::string s;
	for (int i = 0; i < n; i++)
		s += d[p[i] >> 4], s += d[p[i] & 15];
	return s;
}

void usage()
{
	std::printf("usage: chdtest <file.chd> [--verify] [--dump <lba> <count> <out.bin>]\n");
}

} // namespace

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		usage();
		return 2;
	}
	std::string path = argv[1];
	bool verify = false;
	bool dump = false;
	uint32_t dump_lba = 0, dump_count = 0;
	std::string dump_out;
	for (int i = 2; i < argc; i++)
	{
		std::string a = argv[i];
		if (a == "--verify")
			verify = true;
		else if (a == "--dump" && i + 3 < argc)
		{
			dump = true;
			dump_lba = uint32_t(std::strtoul(argv[i + 1], nullptr, 0));
			dump_count = uint32_t(std::strtoul(argv[i + 2], nullptr, 0));
			dump_out = argv[i + 3];
			i += 3;
		}
		else
		{
			usage();
			return 2;
		}
	}

	ChdReader chd;
	std::string err;
	if (!chd.open(path, err))
	{
		std::fprintf(stderr, "error: %s\n", err.c_str());
		return 1;
	}
	std::printf("file:          %s\n", path.c_str());
	std::printf("version:       %u\n", chd.version());
	std::printf("logical bytes: %llu\n", (unsigned long long)chd.logical_bytes());
	std::printf("hunk bytes:    %u\n", chd.hunk_bytes());
	std::printf("unit bytes:    %u\n", chd.unit_bytes());
	std::printf("hunks:         %u\n", chd.hunk_count());
	std::printf("codecs:        %s %s %s %s\n", ChdReader::fourcc(chd.codec(0)).c_str(), ChdReader::fourcc(chd.codec(1)).c_str(),
			ChdReader::fourcc(chd.codec(2)).c_str(), ChdReader::fourcc(chd.codec(3)).c_str());
	std::printf("data SHA1:     %s\n", hex(chd.raw_sha1(), 20).c_str());
	std::printf("SHA1:          %s\n", hex(chd.sha1(), 20).c_str());
	std::printf("parent SHA1:   %s%s\n", hex(chd.parent_sha1(), 20).c_str(), chd.needs_parent() ? "" : " (none)");

	for (uint32_t i = 0;; i++)
	{
		std::vector<uint8_t> data;
		uint32_t tag = 0;
		if (!chd.metadata_raw(0, i, data, &tag))
			break;
		bool text = true;
		for (size_t j = 0; j < data.size(); j++)
			if ((data[j] < 32 || data[j] >= 127) && !(data[j] == 0 && j + 1 == data.size()))
				text = false;
		if (text)
			std::printf("metadata '%s': %s\n", ChdReader::fourcc(tag).c_str(), std::string(data.begin(), data.end()).c_str());
		else
			std::printf("metadata '%s': %zu bytes binary\n", ChdReader::fourcc(tag).c_str(), data.size());
	}
	uint32_t cyls, heads, secs, bps;
	if (chd.geometry(cyls, heads, secs, bps))
		std::printf("geometry:      %u cylinders, %u heads, %u sectors, %u bytes/sector = %llu bytes\n", cyls, heads, secs, bps,
				(unsigned long long)cyls * heads * secs * bps);

	// map type histogram
	uint64_t types[7] = {};
	for (uint32_t h = 0; h < chd.hunk_count(); h++)
	{
		uint8_t t = chd.hunk_type(h);
		if (t < 7)
			types[t]++;
	}
	static const char *type_names[7] = { "codec0", "codec1", "codec2", "codec3", "uncompressed", "self", "parent" };
	std::printf("map:          ");
	for (int t = 0; t < 7; t++)
		if (types[t])
			std::printf(" %s%s%s=%llu", type_names[t], t < 4 ? "/" : "", t < 4 ? ChdReader::fourcc(chd.codec(t)).c_str() : "",
					(unsigned long long)types[t]);
	std::printf("\n");

	int rc = 0;
	if (dump)
	{
		std::FILE *f = std::fopen(dump_out.c_str(), "wb");
		if (!f)
		{
			std::fprintf(stderr, "error: cannot write %s\n", dump_out.c_str());
			return 1;
		}
		uint8_t sector[512];
		for (uint32_t i = 0; i < dump_count; i++)
		{
			if (!chd.read_sector(dump_lba + i, sector))
			{
				std::fprintf(stderr, "error: cannot read sector %u\n", dump_lba + i);
				std::fclose(f);
				return 1;
			}
			std::fwrite(sector, 1, 512, f);
		}
		std::fclose(f);
		std::printf("dumped %u sectors from LBA %u to %s\n", dump_count, dump_lba, dump_out.c_str());
	}

	if (verify)
	{
		auto t0 = std::chrono::steady_clock::now();
		Sha1 sha;
		std::vector<uint8_t> hunk(chd.hunk_bytes());
		uint64_t remaining = chd.logical_bytes();
		for (uint32_t h = 0; h < chd.hunk_count(); h++)
		{
			if (!chd.read_hunk(h, hunk.data(), &err))
			{
				std::fprintf(stderr, "error: %s\n", err.c_str());
				return 1;
			}
			size_t n = size_t(std::min<uint64_t>(remaining, chd.hunk_bytes()));
			sha.update(hunk.data(), n);
			remaining -= n;
			if ((h & 0xffff) == 0xffff)
			{
				std::fprintf(stderr, "\r%u / %u hunks", h + 1, chd.hunk_count());
				std::fflush(stderr);
			}
		}
		std::fprintf(stderr, "\r");
		uint8_t digest[20];
		sha.finish(digest);
		double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
		std::printf("decoded:      ");
		for (int t = 0; t < 7; t++)
			if (chd.decoded_count(t))
				std::printf(" %s%s%s=%llu", type_names[t], t < 4 ? "/" : "", t < 4 ? ChdReader::fourcc(chd.codec(t)).c_str() : "",
						(unsigned long long)chd.decoded_count(t));
		std::printf("\n");
		std::printf("computed SHA1: %s\n", hex(digest, 20).c_str());
		bool ok = std::memcmp(digest, chd.raw_sha1(), 20) == 0;
		std::printf("verify:        %s (%.1f s, %.1f MB/s)\n", ok ? "OK" : "FAILED", secs, chd.logical_bytes() / 1e6 / secs);
		rc = ok ? 0 : 1;
	}
	return rc;
}
