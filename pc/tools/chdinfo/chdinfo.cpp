// chdinfo: a CHD hard disk image's header, and raw sectors out of it (for looking at War Gods' disk)
//   chdinfo <file.chd>                         header
//   chdinfo <file.chd> <out.bin> <lba> <count> sectors lba..lba+count-1 (512 bytes each) into out.bin
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "libchdr/chd.h"

int main(int argc, char **argv)
{
	if (argc < 2) { std::fprintf(stderr, "usage: chdinfo <file.chd> [<out.bin> <lba> <count>]\n"); return 2; }
	chd_file *chd = nullptr;
	chd_error err = chd_open(argv[1], CHD_OPEN_READ, nullptr, &chd);
	if (err != CHDERR_NONE) { std::fprintf(stderr, "chdinfo: %s: %s\n", argv[1], chd_error_string(err)); return 1; }
	const chd_header *h = chd_get_header(chd);
	if (argc < 5)
	{
		std::printf("version %u, logical %llu bytes, hunk %u bytes, %u hunks, unit %u bytes\n", h->version,
		            (unsigned long long)h->logicalbytes, h->hunkbytes, h->totalhunks, h->unitbytes);
		char meta[256] = {};
		uint32_t len = 0;
		if (chd_get_metadata(chd, HARD_DISK_METADATA_TAG, 0, meta, sizeof(meta) - 1, &len, nullptr, nullptr) == CHDERR_NONE)
			std::printf("metadata: %s\n", meta);
		chd_close(chd);
		return 0;
	}
	const unsigned long long lba = std::strtoull(argv[3], nullptr, 0), count = std::strtoull(argv[4], nullptr, 0);
	std::vector<unsigned char> hunk(h->hunkbytes);
	FILE *out = std::fopen(argv[2], "wb");
	if (!out) { std::perror(argv[2]); return 1; }
	uint32_t cur = 0xffffffffu;
	for (unsigned long long s = lba; s < lba + count; s++)
	{
		const unsigned long long byte = s * 512ull;
		const uint32_t hn = uint32_t(byte / h->hunkbytes);
		if (hn != cur)
		{
			if ((err = chd_read(chd, hn, hunk.data())) != CHDERR_NONE) { std::fprintf(stderr, "chdinfo: hunk %u: %s\n", hn, chd_error_string(err)); return 1; }
			cur = hn;
		}
		std::fwrite(hunk.data() + byte % h->hunkbytes, 1, 512, out);
	}
	std::fclose(out);
	chd_close(chd);
	return 0;
}
