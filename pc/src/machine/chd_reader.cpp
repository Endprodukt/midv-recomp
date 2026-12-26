// A read-only reader for MAME's CHD version 5 hard-disk images. Written for the port from MAME's src/lib/util chd.cpp
// (header, map, metadata, hunk reads), chdcodec.cpp (the zlib/lzma/huff/flac hunk codecs), huffman.cpp and bitstream.h
// (the canonical Huffman decoder and its MSB-first bit reader) and flac.cpp (how CHD feeds FLAC frames); all BSD-3-Clause,
// copyright-holders: Aaron Giles. The FLAC frame decoder below is written here from the FLAC format description; LZMA is
// Igor Pavlov's public-domain decoder (third_party/lzma), deflate is miniz's tinfl.
#include "machine/chd_reader.h"

#include <algorithm>
#include <bit>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

#include "miniz.h"
extern "C" {
#include "LzmaDec.h"
}

namespace {

constexpr uint32_t V5_HEADER_SIZE = 124;
constexpr uint32_t METADATA_HEADER_SIZE = 16;

enum : uint8_t
{
	COMPRESSION_TYPE_0 = 0, COMPRESSION_TYPE_1, COMPRESSION_TYPE_2, COMPRESSION_TYPE_3,
	COMPRESSION_NONE, COMPRESSION_SELF, COMPRESSION_PARENT,
	COMPRESSION_RLE_SMALL, COMPRESSION_RLE_LARGE, COMPRESSION_SELF_0, COMPRESSION_SELF_1,
	COMPRESSION_PARENT_SELF, COMPRESSION_PARENT_0, COMPRESSION_PARENT_1
};

constexpr uint32_t make_tag(char a, char b, char c, char d)
{
	return (uint32_t(uint8_t(a)) << 24) | (uint32_t(uint8_t(b)) << 16) | (uint32_t(uint8_t(c)) << 8) | uint8_t(d);
}
constexpr uint32_t CODEC_ZLIB = make_tag('z', 'l', 'i', 'b');
constexpr uint32_t CODEC_LZMA = make_tag('l', 'z', 'm', 'a');
constexpr uint32_t CODEC_HUFF = make_tag('h', 'u', 'f', 'f');
constexpr uint32_t CODEC_FLAC = make_tag('f', 'l', 'a', 'c');

inline uint16_t be16(const uint8_t *p) { return uint16_t((p[0] << 8) | p[1]); }
inline uint32_t be24(const uint8_t *p) { return (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2]; }
inline uint32_t be32(const uint8_t *p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }
inline uint64_t be48(const uint8_t *p) { return (uint64_t(be16(p)) << 32) | be32(p + 2); }
inline uint64_t be64(const uint8_t *p) { return (uint64_t(be32(p)) << 32) | be32(p + 4); }
inline void put_be16(uint8_t *p, uint16_t v) { p[0] = uint8_t(v >> 8); p[1] = uint8_t(v); }
inline void put_be24(uint8_t *p, uint32_t v) { p[0] = uint8_t(v >> 16); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v); }
inline void put_be48(uint8_t *p, uint64_t v) { for (int i = 0; i < 6; i++) p[i] = uint8_t(v >> (40 - 8 * i)); }

// CRC-16/CCITT (poly 0x1021, init 0xffff), MAME's crc16_creator
uint16_t crc16(const uint8_t *data, size_t len)
{
	static uint16_t table[256];
	static bool init = false;
	if (!init)
	{
		for (int i = 0; i < 256; i++)
		{
			uint16_t c = uint16_t(i << 8);
			for (int b = 0; b < 8; b++)
				c = (c & 0x8000) ? uint16_t((c << 1) ^ 0x1021) : uint16_t(c << 1);
			table[i] = c;
		}
		init = true;
	}
	uint16_t crc = 0xffff;
	for (size_t i = 0; i < len; i++)
		crc = uint16_t((crc << 8) ^ table[(crc >> 8) ^ data[i]]);
	return crc;
}

// MSB-first bit reader; reads past the end give zeros and set overflow (bitstream_in)
struct BitIn
{
	const uint8_t *p;
	size_t len;
	size_t pos = 0;
	uint64_t acc = 0;
	int bits = 0;

	BitIn(const uint8_t *data, size_t length) : p(data), len(length) {}

	void fill()
	{
		while (bits <= 56)
		{
			uint64_t b = pos < len ? p[pos] : 0;
			pos++;
			acc |= b << (56 - bits);
			bits += 8;
		}
	}
	uint32_t peek(int n)   // n <= 32
	{
		if (n == 0)
			return 0;
		if (bits < n)
			fill();
		return uint32_t(acc >> (64 - n));
	}
	void remove(int n) { acc <<= n; bits -= n; }
	uint32_t read(int n) { uint32_t v = peek(n); remove(n); return v; }
	uint64_t read64(int n)
	{
		if (n <= 32)
			return read(n);
		uint64_t hi = read(n - 32);
		return (hi << 32) | read(32);
	}
	int32_t read_signed(int n)
	{
		if (n == 0)
			return 0;
		uint32_t v = read(n);
		if (n < 32 && (v & (1u << (n - 1))))
			v |= ~0u << n;
		return int32_t(v);
	}
	// count of zero bits before the next one bit (consumes the one)
	bool unary(uint32_t &q)
	{
		q = 0;
		for (;;)
		{
			if (bits == 0)
				fill();
			int lz = acc ? std::countl_zero(acc) : 64;
			if (lz < bits)
			{
				q += uint32_t(lz);
				remove(lz + 1);
				return true;
			}
			q += uint32_t(bits);
			acc = 0;
			bits = 0;
			if (pos > len + 8)
				return false;
		}
	}
	void align() { remove(bits & 7); }
	size_t consumed() const { return pos - size_t(bits / 8); }
	bool overflow() const { return consumed() > len; }
};

// MAME's canonical Huffman decoder (huffman_decoder<NumCodes, MaxBits>)
struct Huffman
{
	int numcodes, maxbits;
	std::vector<uint8_t> nbits;
	std::vector<uint32_t> code;
	std::vector<uint16_t> lookup;   // (symbol << 5) | length

	Huffman(int n, int m) : numcodes(n), maxbits(m), nbits(size_t(n)), code(size_t(n)), lookup(size_t(1) << m) {}

	bool assign_canonical_codes()
	{
		uint32_t bithisto[33] = {};
		for (int c = 0; c < numcodes; c++)
		{
			if (nbits[size_t(c)] > maxbits)
				return false;
			bithisto[nbits[size_t(c)]]++;
		}
		uint32_t curstart = 0;
		for (int len = 32; len > 0; len--)
		{
			uint32_t nextstart = (curstart + bithisto[len]) >> 1;
			if (len != 1 && nextstart * 2 != curstart + bithisto[len])
				return false;
			bithisto[len] = curstart;
			curstart = nextstart;
		}
		for (int c = 0; c < numcodes; c++)
			if (nbits[size_t(c)] > 0)
				code[size_t(c)] = bithisto[nbits[size_t(c)]]++;
		return true;
	}
	bool build_lookup()
	{
		std::fill(lookup.begin(), lookup.end(), uint16_t(0));
		for (int c = 0; c < numcodes; c++)
		{
			int nb = nbits[size_t(c)];
			if (nb == 0)
				continue;
			int shift = maxbits - nb;
			size_t first = size_t(code[size_t(c)]) << shift;
			size_t last = ((size_t(code[size_t(c)]) + 1) << shift) - 1;
			if (last >= lookup.size())
				return false;
			uint16_t v = uint16_t((c << 5) | (nb & 0x1f));
			for (size_t i = first; i <= last; i++)
				lookup[i] = v;
		}
		return true;
	}
	uint32_t decode_one(BitIn &b)
	{
		uint16_t v = lookup[b.peek(maxbits)];
		b.remove(v & 0x1f);
		return v >> 5;
	}
	bool import_tree_rle(BitIn &b)
	{
		int numbits = maxbits >= 16 ? 5 : maxbits >= 8 ? 4 : 3;
		int cur = 0;
		while (cur < numcodes)
		{
			int nodebits = int(b.read(numbits));
			if (nodebits != 1)
				nbits[size_t(cur++)] = uint8_t(nodebits);
			else
			{
				nodebits = int(b.read(numbits));
				if (nodebits == 1)
					nbits[size_t(cur++)] = uint8_t(nodebits);
				else
				{
					int rep = int(b.read(numbits)) + 3;
					while (rep--)
					{
						if (cur >= numcodes)
							return false;
						nbits[size_t(cur++)] = uint8_t(nodebits);
					}
				}
			}
		}
		return assign_canonical_codes() && build_lookup() && !b.overflow();
	}
	bool import_tree_huffman(BitIn &b)
	{
		Huffman small(24, 6);
		small.nbits[0] = uint8_t(b.read(3));
		int start = int(b.read(3)) + 1;
		int count = 0;
		for (int i = 1; i < 24; i++)
		{
			if (i < start || count == 7)
				small.nbits[size_t(i)] = 0;
			else
			{
				count = int(b.read(3));
				small.nbits[size_t(i)] = uint8_t(count == 7 ? 0 : count);
			}
		}
		if (!small.assign_canonical_codes() || !small.build_lookup())
			return false;
		uint32_t temp = uint32_t(numcodes - 9);
		int rlefullbits = 0;
		while (temp != 0)
			temp >>= 1, rlefullbits++;
		int last = 0, cur = 0;
		while (cur < numcodes)
		{
			int value = int(small.decode_one(b));
			if (value != 0)
				nbits[size_t(cur++)] = uint8_t(last = value - 1);
			else
			{
				int n = int(b.read(3)) + 2;
				if (n == 7 + 2)
					n += int(b.read(rlefullbits));
				for (; n != 0 && cur < numcodes; n--)
					nbits[size_t(cur++)] = uint8_t(last);
			}
			if (b.overflow())
				return false;
		}
		return assign_canonical_codes() && build_lookup() && !b.overflow();
	}
};

// ---- FLAC frame decoder (16-bit output; CHD gives 2 channels, block size from the hunk size) ----

class FlacDecoder
{
public:
	// Decode frames from src until num_samples samples per channel are out; interleave into dst (2 channels).
	bool decode(const uint8_t *src, size_t len, uint8_t *dst, uint32_t num_samples, bool big_endian_out)
	{
		BitIn b(src, len);
		uint32_t done = 0;
		while (done < num_samples)
		{
			uint32_t blocksize = 0, channels = 0;
			if (!decode_frame(b, blocksize, channels))
				return false;
			if (channels != 2 || blocksize > num_samples - done)
				return false;
			const int32_t *l = m_ch[0].data(), *r = m_ch[1].data();
			uint8_t *out = dst + size_t(done) * 4;
			for (uint32_t i = 0; i < blocksize; i++)
			{
				uint16_t a = uint16_t(l[i]), c = uint16_t(r[i]);
				if (big_endian_out)
					out[0] = uint8_t(a >> 8), out[1] = uint8_t(a), out[2] = uint8_t(c >> 8), out[3] = uint8_t(c);
				else
					out[0] = uint8_t(a), out[1] = uint8_t(a >> 8), out[2] = uint8_t(c), out[3] = uint8_t(c >> 8);
				out += 4;
			}
			done += blocksize;
		}
		return !b.overflow();
	}

private:
	std::vector<int32_t> m_ch[8];

	bool decode_frame(BitIn &b, uint32_t &blocksize, uint32_t &channels)
	{
		b.align();
		uint32_t sync = b.read(16);
		if ((sync & 0xfffe) != 0xfff8)
			return false;
		uint32_t bscode = b.read(4);
		uint32_t srcode = b.read(4);
		uint32_t chassign = b.read(4);
		uint32_t sscode = b.read(3);
		b.read(1);
		// UTF-8 coded frame/sample number
		uint32_t first = b.read(8);
		int extra = 0;
		if (first & 0x80)
		{
			int ones = std::countl_one(uint8_t(first));
			if (ones < 2 || ones > 7)
				return false;
			extra = ones - 1;
		}
		for (int i = 0; i < extra; i++)
			if ((b.read(8) & 0xc0) != 0x80)
				return false;
		switch (bscode)
		{
			case 0: return false;
			case 1: blocksize = 192; break;
			case 2: case 3: case 4: case 5: blocksize = 576u << (bscode - 2); break;
			case 6: blocksize = b.read(8) + 1; break;
			case 7: blocksize = b.read(16) + 1; break;
			default: blocksize = 256u << (bscode - 8); break;
		}
		if (srcode == 12)
			b.read(8);
		else if (srcode == 13 || srcode == 14)
			b.read(16);
		else if (srcode == 15)
			return false;
		uint32_t bps;
		switch (sscode)
		{
			case 0: bps = 16; break;   // "from STREAMINFO": CHD's is 16 bits
			case 1: bps = 8; break;
			case 2: bps = 12; break;
			case 4: bps = 16; break;
			case 5: bps = 20; break;
			case 6: bps = 24; break;
			case 7: bps = 32; break;
			default: return false;
		}
		if (bps != 16)
			return false;
		b.read(8);   // CRC-8 of the header (the CHD's CRC-16 of the hunk covers the result)

		channels = chassign < 8 ? chassign + 1 : chassign <= 10 ? 2 : 0;
		if (channels == 0)
			return false;
		for (uint32_t c = 0; c < channels; c++)
		{
			uint32_t sbps = bps;
			if ((chassign == 8 && c == 1) || (chassign == 9 && c == 0) || (chassign == 10 && c == 1))
				sbps++;
			if (m_ch[c].size() < blocksize)
				m_ch[c].resize(blocksize);
			if (!decode_subframe(b, m_ch[c].data(), blocksize, sbps))
				return false;
		}
		int32_t *l = m_ch[0].data(), *r = m_ch[1].data();
		switch (chassign)
		{
			case 8:   // left/side
				for (uint32_t i = 0; i < blocksize; i++)
					r[i] = l[i] - r[i];
				break;
			case 9:   // side/right
				for (uint32_t i = 0; i < blocksize; i++)
					l[i] += r[i];
				break;
			case 10:  // mid/side
				for (uint32_t i = 0; i < blocksize; i++)
				{
					int32_t side = r[i];
					int32_t mid = int32_t((uint32_t(l[i]) << 1) | uint32_t(side & 1));
					l[i] = (mid + side) >> 1;
					r[i] = (mid - side) >> 1;
				}
				break;
			default:
				break;
		}
		b.align();
		b.read(16);   // frame CRC-16
		return !b.overflow();
	}

	bool decode_subframe(BitIn &b, int32_t *s, uint32_t n, uint32_t bps)
	{
		if (b.read(1) != 0)
			return false;
		uint32_t type = b.read(6);
		uint32_t wasted = 0;
		if (b.read(1))
		{
			uint32_t k;
			if (!b.unary(k))
				return false;
			wasted = k + 1;
			if (wasted >= bps)
				return false;
			bps -= wasted;
		}
		if (type == 0)
		{
			int32_t v = b.read_signed(int(bps));
			for (uint32_t i = 0; i < n; i++)
				s[i] = v;
		}
		else if (type == 1)
		{
			for (uint32_t i = 0; i < n; i++)
				s[i] = b.read_signed(int(bps));
		}
		else if (type >= 8 && type <= 12)
		{
			uint32_t order = type - 8;
			if (order > n)
				return false;
			for (uint32_t i = 0; i < order; i++)
				s[i] = b.read_signed(int(bps));
			if (!residual(b, s, n, order))
				return false;
			switch (order)
			{
				case 0: break;
				case 1: for (uint32_t i = 1; i < n; i++) s[i] += s[i - 1]; break;
				case 2: for (uint32_t i = 2; i < n; i++) s[i] += 2 * s[i - 1] - s[i - 2]; break;
				case 3: for (uint32_t i = 3; i < n; i++) s[i] += 3 * s[i - 1] - 3 * s[i - 2] + s[i - 3]; break;
				case 4: for (uint32_t i = 4; i < n; i++) s[i] += 4 * s[i - 1] - 6 * s[i - 2] + 4 * s[i - 3] - s[i - 4]; break;
			}
		}
		else if (type >= 32)
		{
			uint32_t order = (type & 31) + 1;
			if (order > n)
				return false;
			for (uint32_t i = 0; i < order; i++)
				s[i] = b.read_signed(int(bps));
			uint32_t precision = b.read(4) + 1;
			if (precision == 16)
				return false;
			int32_t shift = b.read_signed(5);
			if (shift < 0)
				return false;
			int32_t coef[32];
			for (uint32_t i = 0; i < order; i++)
				coef[i] = b.read_signed(int(precision));
			if (!residual(b, s, n, order))
				return false;
			for (uint32_t i = order; i < n; i++)
			{
				int64_t sum = 0;
				for (uint32_t j = 0; j < order; j++)
					sum += int64_t(coef[j]) * s[i - j - 1];
				s[i] += int32_t(sum >> shift);
			}
		}
		else
			return false;
		if (wasted)
			for (uint32_t i = 0; i < n; i++)
				s[i] = int32_t(uint32_t(s[i]) << wasted);
		return !b.overflow();
	}

	bool residual(BitIn &b, int32_t *s, uint32_t n, uint32_t order)
	{
		uint32_t method = b.read(2);
		if (method > 1)
			return false;
		int parambits = method == 0 ? 4 : 5;
		uint32_t escape = method == 0 ? 15 : 31;
		uint32_t porder = b.read(4);
		uint32_t parts = 1u << porder;
		if ((n >> porder) << porder != n || (n >> porder) < order)
			return false;
		uint32_t idx = order;
		for (uint32_t p = 0; p < parts; p++)
		{
			uint32_t count = (n >> porder) - (p == 0 ? order : 0);
			uint32_t k = b.read(parambits);
			if (k == escape)
			{
				uint32_t raw = b.read(5);
				for (uint32_t i = 0; i < count; i++)
					s[idx++] = b.read_signed(int(raw));
			}
			else
			{
				for (uint32_t i = 0; i < count; i++)
				{
					uint32_t q;
					if (!b.unary(q))
						return false;
					uint32_t u = (q << k) | b.read(int(k));
					s[idx++] = int32_t(u >> 1) ^ -int32_t(u & 1);
				}
			}
		}
		return !b.overflow();
	}
};

void *lzma_alloc(ISzAllocPtr, size_t size) { return std::malloc(size); }
void lzma_free(ISzAllocPtr, void *addr) { std::free(addr); }
const ISzAlloc g_lzma_alloc = { lzma_alloc, lzma_free };

} // namespace

struct ChdReader::Codecs
{
	CLzmaDec lzma;
	bool lzma_ready = false;
	FlacDecoder flac;

	Codecs() { LzmaDec_Construct(&lzma); }
	~Codecs()
	{
		if (lzma_ready)
			LzmaDec_Free(&lzma, &g_lzma_alloc);
	}

	// MAME's chd_lzma_decompressor takes the properties the compressor would have used: level 6, reduceSize = hunk
	// bytes (lc 3, lp 0, pb 2; dictionary = hunk bytes, at least 4 KiB, at most level 6's 16 MiB).
	bool init_lzma(uint32_t hunkbytes)
	{
		if (lzma_ready)
			return true;
		uint32_t dict = uint32_t(1) << 24;
		if (dict > hunkbytes)
			dict = std::max<uint32_t>(hunkbytes, 1u << 12);
		uint8_t props[LZMA_PROPS_SIZE] = { uint8_t((2 * 5 + 0) * 9 + 3), uint8_t(dict), uint8_t(dict >> 8), uint8_t(dict >> 16), uint8_t(dict >> 24) };
		if (LzmaDec_Allocate(&lzma, props, LZMA_PROPS_SIZE, &g_lzma_alloc) != SZ_OK)
			return false;
		lzma_ready = true;
		return true;
	}

	bool decompress(uint32_t codec, const uint8_t *src, uint32_t complen, uint8_t *dst, uint32_t destlen)
	{
		switch (codec)
		{
			case CODEC_ZLIB:
			{
				size_t got = tinfl_decompress_mem_to_mem(dst, destlen, src, complen, 0);
				return got == destlen;
			}
			case CODEC_LZMA:
			{
				if (!init_lzma(destlen))
					return false;
				LzmaDec_Init(&lzma);
				SizeT consumed = complen, decoded = destlen;
				ELzmaStatus status;
				SRes res = LzmaDec_DecodeToBuf(&lzma, dst, &decoded, src, &consumed, LZMA_FINISH_END, &status);
				return res == SZ_OK && consumed == complen && decoded == destlen;
			}
			case CODEC_HUFF:
			{
				BitIn b(src, complen);
				Huffman h(256, 16);
				if (!h.import_tree_huffman(b))
					return false;
				for (uint32_t i = 0; i < destlen; i++)
					dst[i] = uint8_t(h.decode_one(b));
				return !b.overflow();
			}
			case CODEC_FLAC:
			{
				if (complen < 1 || (src[0] != 'L' && src[0] != 'B') || destlen % 4 != 0)
					return false;
				return flac.decode(src + 1, complen - 1, dst, destlen / 4, src[0] == 'B');
			}
			default:
				return false;
		}
	}
};

ChdReader::ChdReader()
{
	std::fill(std::begin(m_cache_hunk), std::end(m_cache_hunk), ~0u);
	std::fill(std::begin(m_cache_age), std::end(m_cache_age), 0);
}

ChdReader::~ChdReader() { close(); }

void ChdReader::close()
{
	m_ahead.reset();
	m_last_hunk = ~0u;
	if (m_file)
		std::fclose(m_file);
	m_file = nullptr;
	m_map.clear();
	m_comp.clear();
	m_cache.clear();
	m_codecs.reset();
	std::fill(std::begin(m_cache_hunk), std::end(m_cache_hunk), ~0u);
	std::fill(std::begin(m_decoded), std::end(m_decoded), 0);
	m_version = 0;
	m_logical = 0;
	m_hunkbytes = m_unitbytes = m_hunkcount = 0;
}

std::string ChdReader::fourcc(uint32_t tag)
{
	if (tag == 0)
		return "none";
	std::string s;
	for (int i = 3; i >= 0; i--)
	{
		char c = char(tag >> (8 * i));
		s += (c >= 32 && c < 127) ? c : '?';
	}
	return s;
}

bool ChdReader::needs_parent() const
{
	for (uint8_t v : m_parentsha1)
		if (v)
			return true;
	return false;
}

bool ChdReader::file_read(uint64_t offset, void *dst, size_t len) const
{
	if (!m_file || offset > m_filesize || len > m_filesize - offset)
		return false;
#ifdef _WIN32
	if (_fseeki64(m_file, int64_t(offset), SEEK_SET) != 0)
		return false;
#else
	if (fseeko(m_file, off_t(offset), SEEK_SET) != 0)
		return false;
#endif
	return std::fread(dst, 1, len, m_file) == len;
}

bool ChdReader::open(const std::string &path, std::string &err)
{
	close();
	m_file = std::fopen(path.c_str(), "rb");
	if (!m_file)
	{
		err = "cannot open " + path;
		return false;
	}
	m_path = path;
	std::setvbuf(m_file, nullptr, _IOFBF, 1 << 16);
#ifdef _WIN32
	_fseeki64(m_file, 0, SEEK_END);
	m_filesize = uint64_t(_ftelli64(m_file));
#else
	fseeko(m_file, 0, SEEK_END);
	m_filesize = uint64_t(ftello(m_file));
#endif

	uint8_t h[V5_HEADER_SIZE];
	if (!file_read(0, h, sizeof(h)) || std::memcmp(h, "MComprHD", 8) != 0)
	{
		err = "not a CHD file";
		close();
		return false;
	}
	m_version = be32(h + 12);
	if (m_version != 5)
	{
		err = "unsupported CHD version " + std::to_string(m_version) + " (only version 5 is read)";
		close();
		return false;
	}
	if (be32(h + 8) != V5_HEADER_SIZE)
	{
		err = "bad V5 header length";
		close();
		return false;
	}
	for (int i = 0; i < 4; i++)
		m_codec[i] = be32(h + 16 + 4 * i);
	m_logical = be64(h + 32);
	m_mapoffset = be64(h + 40);
	m_metaoffset = be64(h + 48);
	m_hunkbytes = be32(h + 56);
	m_unitbytes = be32(h + 60);
	std::memcpy(m_rawsha1, h + 64, 20);
	std::memcpy(m_sha1, h + 84, 20);
	std::memcpy(m_parentsha1, h + 104, 20);
	if (m_hunkbytes == 0 || m_unitbytes == 0 || m_hunkbytes > (1u << 24))
	{
		err = "bad hunk or unit size";
		close();
		return false;
	}
	uint64_t hunks = (m_logical + m_hunkbytes - 1) / m_hunkbytes;
	if (hunks > 0xffffffffull)
	{
		err = "too many hunks";
		close();
		return false;
	}
	m_hunkcount = uint32_t(hunks);
	for (int i = 0; i < 4; i++)
		if (m_codec[i] != 0 && m_codec[i] != CODEC_ZLIB && m_codec[i] != CODEC_LZMA && m_codec[i] != CODEC_HUFF && m_codec[i] != CODEC_FLAC)
		{
			err = "unsupported codec '" + fourcc(m_codec[i]) + "'";
			close();
			return false;
		}

	if (!decode_map(err))
	{
		close();
		return false;
	}
	m_codecs = std::make_unique<Codecs>();
	m_comp.resize(m_hunkbytes);
	m_cache.resize(size_t(m_hunkbytes) * CACHE_SLOTS);
	return true;
}

bool ChdReader::decode_map(std::string &err)
{
	if (!compressed())
	{
		m_map.resize(size_t(m_hunkcount) * 4);
		if (!file_read(m_mapoffset, m_map.data(), m_map.size()))
		{
			err = "cannot read the map";
			return false;
		}
		return true;
	}

	m_map.assign(size_t(m_hunkcount) * 12, 0);
	if (m_mapoffset == 0)
	{
		err = "the map was never written";
		return false;
	}
	uint8_t raw[16];
	if (!file_read(m_mapoffset, raw, sizeof(raw)))
	{
		err = "cannot read the map header";
		return false;
	}
	uint32_t mapbytes = be32(raw);
	uint64_t firstoffs = be48(raw + 4);
	uint16_t mapcrc = be16(raw + 10);
	int lengthbits = raw[12], selfbits = raw[13], parentbits = raw[14];
	if (lengthbits > 32 || selfbits > 32 || parentbits > 48)
	{
		err = "bad map header";
		return false;
	}
	std::vector<uint8_t> comp(mapbytes);
	if (!file_read(m_mapoffset + 16, comp.data(), mapbytes))
	{
		err = "cannot read the map";
		return false;
	}
	BitIn b(comp.data(), comp.size());
	Huffman dec(16, 8);
	if (!dec.import_tree_rle(b))
	{
		err = "bad map Huffman tree";
		return false;
	}
	uint8_t lastcomp = 0;
	int repcount = 0;
	for (uint32_t hunk = 0; hunk < m_hunkcount; hunk++)
	{
		uint8_t *e = &m_map[size_t(hunk) * 12];
		if (repcount > 0)
			e[0] = lastcomp, repcount--;
		else
		{
			uint8_t val = uint8_t(dec.decode_one(b));
			if (val == COMPRESSION_RLE_SMALL)
				e[0] = lastcomp, repcount = 2 + int(dec.decode_one(b));
			else if (val == COMPRESSION_RLE_LARGE)
			{
				e[0] = lastcomp;
				repcount = 2 + 16 + (int(dec.decode_one(b)) << 4);
				repcount += int(dec.decode_one(b));
			}
			else
				e[0] = lastcomp = val;
		}
	}
	uint64_t curoffset = firstoffs;
	uint32_t last_self = 0;
	uint64_t last_parent = 0;
	for (uint32_t hunk = 0; hunk < m_hunkcount; hunk++)
	{
		uint8_t *e = &m_map[size_t(hunk) * 12];
		uint64_t offset = curoffset;
		uint32_t length = 0;
		uint16_t crc = 0;
		switch (e[0])
		{
			case COMPRESSION_TYPE_0: case COMPRESSION_TYPE_1: case COMPRESSION_TYPE_2: case COMPRESSION_TYPE_3:
				curoffset += length = b.read(lengthbits);
				crc = uint16_t(b.read(16));
				break;
			case COMPRESSION_NONE:
				curoffset += length = m_hunkbytes;
				crc = uint16_t(b.read(16));
				break;
			case COMPRESSION_SELF:
				last_self = uint32_t(offset = b.read(selfbits));
				break;
			case COMPRESSION_PARENT:
				offset = b.read64(parentbits);
				last_parent = offset;
				break;
			case COMPRESSION_SELF_1:
				last_self++;
				[[fallthrough]];
			case COMPRESSION_SELF_0:
				e[0] = COMPRESSION_SELF;
				offset = last_self;
				break;
			case COMPRESSION_PARENT_SELF:
				e[0] = COMPRESSION_PARENT;
				last_parent = offset = uint64_t(hunk) * m_hunkbytes / m_unitbytes;
				break;
			case COMPRESSION_PARENT_1:
				last_parent += m_hunkbytes / m_unitbytes;
				[[fallthrough]];
			case COMPRESSION_PARENT_0:
				e[0] = COMPRESSION_PARENT;
				offset = last_parent;
				break;
			default:
				err = "bad map entry type " + std::to_string(e[0]) + " at hunk " + std::to_string(hunk);
				return false;
		}
		put_be24(e + 1, length);
		put_be48(e + 4, offset);
		put_be16(e + 10, crc);
	}
	if (b.overflow())
	{
		err = "map data ran out";
		return false;
	}
	if (crc16(m_map.data(), m_map.size()) != mapcrc)
	{
		err = "map CRC mismatch";
		return false;
	}
	return true;
}

uint8_t ChdReader::hunk_type(uint32_t hunk) const
{
	if (hunk >= m_hunkcount)
		return 0xff;
	if (!compressed())
		return be32(&m_map[size_t(hunk) * 4]) ? COMPRESSION_NONE : COMPRESSION_PARENT;
	return m_map[size_t(hunk) * 12];
}

bool ChdReader::read_hunk_uncached(uint32_t hunk, uint8_t *dst, std::string &err, int depth)
{
	if (hunk >= m_hunkcount)
	{
		err = "hunk " + std::to_string(hunk) + " out of range";
		return false;
	}
	if (depth > 64)
	{
		err = "self-reference loop at hunk " + std::to_string(hunk);
		return false;
	}
	if (!compressed())
	{
		uint64_t offs = uint64_t(be32(&m_map[size_t(hunk) * 4])) * m_hunkbytes;
		if (offs != 0)
		{
			if (!file_read(offs, dst, m_hunkbytes))
			{
				err = "read error at hunk " + std::to_string(hunk);
				return false;
			}
		}
		else if (needs_parent())
		{
			err = "hunk " + std::to_string(hunk) + " needs a parent CHD (not supported)";
			return false;
		}
		else
			std::memset(dst, 0, m_hunkbytes);
		m_decoded[COMPRESSION_NONE]++;
		return true;
	}

	const uint8_t *e = &m_map[size_t(hunk) * 12];
	uint32_t blocklen = be24(e + 1);
	uint64_t blockoffs = be48(e + 4);
	uint16_t blockcrc = be16(e + 10);
	switch (e[0])
	{
		case COMPRESSION_TYPE_0: case COMPRESSION_TYPE_1: case COMPRESSION_TYPE_2: case COMPRESSION_TYPE_3:
		{
			if (blocklen > m_comp.size())
				m_comp.resize(blocklen);
			if (!file_read(blockoffs, m_comp.data(), blocklen))
			{
				err = "read error at hunk " + std::to_string(hunk);
				return false;
			}
			uint32_t codec = m_codec[e[0]];
			if (!m_codecs->decompress(codec, m_comp.data(), blocklen, dst, m_hunkbytes))
			{
				err = "decompression error (" + fourcc(codec) + ") at hunk " + std::to_string(hunk);
				return false;
			}
			if (crc16(dst, m_hunkbytes) != blockcrc)
			{
				err = "CRC mismatch (" + fourcc(codec) + ") at hunk " + std::to_string(hunk);
				return false;
			}
			m_decoded[e[0]]++;
			return true;
		}
		case COMPRESSION_NONE:
			if (!file_read(blockoffs, dst, m_hunkbytes))
			{
				err = "read error at hunk " + std::to_string(hunk);
				return false;
			}
			if (crc16(dst, m_hunkbytes) != blockcrc)
			{
				err = "CRC mismatch (uncompressed) at hunk " + std::to_string(hunk);
				return false;
			}
			m_decoded[COMPRESSION_NONE]++;
			return true;
		case COMPRESSION_SELF:
			if (blockoffs >= m_hunkcount)
			{
				err = "bad self reference at hunk " + std::to_string(hunk);
				return false;
			}
			m_decoded[COMPRESSION_SELF]++;
			return read_hunk_uncached(uint32_t(blockoffs), dst, err, depth + 1);
		case COMPRESSION_PARENT:
			err = "hunk " + std::to_string(hunk) + " needs a parent CHD (not supported)";
			return false;
		default:
			err = "bad map entry at hunk " + std::to_string(hunk);
			return false;
	}
}

struct ChdReader::Ahead
{
	static constexpr uint32_t SLOTS = 64, AHEAD = 32;   // (hunks; a hunk's slot is its number modulo SLOTS)
	enum State { NONE, WANTED, DECODING, READY };
	struct Slot { uint32_t hunk = ~0u; State state = NONE; std::vector<uint8_t> data; };
	ChdReader reader;
	Slot slots[SLOTS];
	std::mutex mx;
	std::condition_variable work, done;
	bool stop = false;
	std::thread thread;

	~Ahead()
	{
		{ std::lock_guard<std::mutex> l(mx); stop = true; }
		work.notify_all();
		if (thread.joinable()) thread.join();
	}
	void want(uint32_t first, uint32_t end)
	{
		bool any = false;
		{
			std::lock_guard<std::mutex> l(mx);
			for (uint32_t h = first; h < end; h++)
			{
				Slot &s = slots[h % SLOTS];
				if (s.hunk == h || s.state == DECODING) continue;
				s.hunk = h;
				s.state = WANTED;
				any = true;
			}
		}
		if (any) work.notify_one();
	}
	bool take(uint32_t hunk, uint8_t *dst)
	{
		std::unique_lock<std::mutex> l(mx);
		Slot &s = slots[hunk % SLOTS];
		if (s.hunk != hunk) return false;
		done.wait(l, [&] { return s.state != DECODING; });
		if (s.state == WANTED) { s.state = NONE; s.hunk = ~0u; }   // (its turn has not come: decoded by the caller, sooner)
		if (s.state != READY) return false;
		std::memcpy(dst, s.data.data(), s.data.size());
		return true;
	}
	void run()
	{
		std::unique_lock<std::mutex> l(mx);
		while (!stop)
		{
			Slot *next = nullptr;
			for (Slot &s : slots)
				if (s.state == WANTED && (!next || s.hunk < next->hunk)) next = &s;
			if (!next) { work.wait(l); continue; }
			next->state = DECODING;
			const uint32_t hunk = next->hunk;
			l.unlock();
			const bool ok = reader.read_hunk(hunk, next->data.data());
			l.lock();
			next->state = ok ? READY : NONE;
			if (!ok) next->hunk = ~0u;
			done.notify_all();
		}
	}
};

void ChdReader::start_ahead()
{
	if (m_ahead || !m_file || !compressed() || std::thread::hardware_concurrency() < 4) return;
	auto a = std::make_unique<Ahead>();
	std::string err;
	if (!a->reader.open(m_path, err)) return;
	for (Ahead::Slot &s : a->slots) s.data.resize(m_hunkbytes);
	a->thread = std::thread([p = a.get()] { p->run(); });
	m_ahead = std::move(a);
}

bool ChdReader::read_hunk(uint32_t hunk, uint8_t *dst, std::string *err)
{
	std::string local;
	std::string &e = err ? *err : local;
	if (!m_file)
	{
		e = "not open";
		return false;
	}
	if (hunk >= m_hunkcount)
	{
		e = "hunk " + std::to_string(hunk) + " out of range";
		return false;
	}
	const uint32_t asked = hunk;
	if (m_ahead && hunk != m_last_hunk)
	{
		if (hunk == m_last_hunk + 1) m_ahead->want(hunk + 1, std::min(hunk + 1 + Ahead::AHEAD, m_hunkcount));
		m_last_hunk = hunk;
	}
	// follow copies of other hunks first, so the cache holds the hunk they copy (one decode for many references)
	for (int depth = 0; compressed() && m_map[size_t(hunk) * 12] == COMPRESSION_SELF; depth++)
	{
		uint64_t target = be48(&m_map[size_t(hunk) * 12 + 4]);
		if (depth > 64 || target >= m_hunkcount)
		{
			e = "bad self reference at hunk " + std::to_string(hunk);
			return false;
		}
		m_decoded[COMPRESSION_SELF]++;
		hunk = uint32_t(target);
	}
	for (int i = 0; i < CACHE_SLOTS; i++)
		if (m_cache_hunk[i] == hunk)
		{
			m_cache_age[i] = ++m_cache_clock;
			std::memcpy(dst, &m_cache[size_t(i) * m_hunkbytes], m_hunkbytes);
			return true;
		}
	int victim = 0;
	for (int i = 1; i < CACHE_SLOTS; i++)
		if (m_cache_age[i] < m_cache_age[victim])
			victim = i;
	uint8_t *slot = &m_cache[size_t(victim) * m_hunkbytes];
	m_cache_hunk[victim] = ~0u;
	if (!(m_ahead && m_ahead->take(asked, slot)) && !read_hunk_uncached(hunk, slot, e, 0))
		return false;
	m_cache_hunk[victim] = hunk;
	m_cache_age[victim] = ++m_cache_clock;
	std::memcpy(dst, slot, m_hunkbytes);
	return true;
}

bool ChdReader::read_bytes(uint64_t offset, void *dst, size_t len, std::string *err)
{
	if (offset > m_logical || len > m_logical - offset)
	{
		if (err)
			*err = "read past the end of the image";
		return false;
	}
	uint8_t *out = static_cast<uint8_t *>(dst);
	std::vector<uint8_t> tmp;
	while (len > 0)
	{
		uint32_t hunk = uint32_t(offset / m_hunkbytes);
		uint32_t within = uint32_t(offset % m_hunkbytes);
		size_t n = std::min<size_t>(len, m_hunkbytes - within);
		if (within == 0 && n == m_hunkbytes)
		{
			if (!read_hunk(hunk, out, err))
				return false;
		}
		else
		{
			if (tmp.empty())
				tmp.resize(m_hunkbytes);
			if (!read_hunk(hunk, tmp.data(), err))
				return false;
			std::memcpy(out, tmp.data() + within, n);
		}
		out += n;
		offset += n;
		len -= n;
	}
	return true;
}

bool ChdReader::read_sector(uint32_t lba, uint8_t *dst512)
{
	return read_bytes(uint64_t(lba) * 512, dst512, 512, nullptr);
}

bool ChdReader::metadata_raw(uint32_t tag, uint32_t index, std::vector<uint8_t> &out, uint32_t *tag_out) const
{
	uint64_t offset = m_metaoffset;
	for (int guard = 0; offset != 0 && guard < 100000; guard++)
	{
		uint8_t h[METADATA_HEADER_SIZE];
		if (!file_read(offset, h, sizeof(h)))
			return false;
		uint32_t t = be32(h);
		uint32_t length = be24(h + 5);
		uint64_t next = be64(h + 8);
		if (tag == 0 || t == tag)   // tag 0 = any
		{
			if (index == 0)
			{
				out.resize(length);
				if (tag_out)
					*tag_out = t;
				return length == 0 || file_read(offset + METADATA_HEADER_SIZE, out.data(), length);
			}
			index--;
		}
		offset = next;
	}
	return false;
}

std::string ChdReader::metadata(uint32_t tag, uint32_t index) const
{
	std::vector<uint8_t> data;
	if (!metadata_raw(tag, index, data))
		return {};
	std::string s(data.begin(), data.end());
	while (!s.empty() && s.back() == '\0')
		s.pop_back();
	return s;
}

bool ChdReader::geometry(uint32_t &cyls, uint32_t &heads, uint32_t &secs, uint32_t &bps) const
{
	std::string g = metadata(TAG_GDDD);
	return !g.empty() && std::sscanf(g.c_str(), "CYLS:%u,HEADS:%u,SECS:%u,BPS:%u", &cyls, &heads, &secs, &bps) == 4;
}
