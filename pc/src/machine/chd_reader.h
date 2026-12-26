// A read-only reader for MAME's CHD version 5 hard-disk images ("Compressed Hunks of Data"), written for the port from
// MAME's chd.cpp, chdcodec.cpp, huffman.cpp, bitstream.h and flac.cpp (src/lib/util, BSD-3-Clause, copyright-holders:
// Aaron Giles). Codecs: lzma (Igor Pavlov's LZMA SDK decoder, public domain, third_party/lzma), zlib (raw deflate through
// miniz), huff (MAME's 8-bit Huffman) and flac (a compact FLAC frame decoder written here after the FLAC format, as
// MAME's chd_flac_decompressor feeds libFLAC: frames without a stream header, a first byte 'L'/'B' for the sample order).
// Hunks stored uncompressed, copies of other hunks (COMPRESSION_SELF) and the V5 Huffman-coded map are handled; a CHD
// that needs a parent is refused when a hunk asks for it. One reader belongs to one thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

class ChdReader
{
public:
	ChdReader();
	~ChdReader();
	ChdReader(const ChdReader &) = delete;
	ChdReader &operator=(const ChdReader &) = delete;

	bool open(const std::string &path, std::string &err);
	void close();
	bool is_open() const { return m_file != nullptr; }
	// Hunks read one after the other are decoded ahead on a thread with a reader of its own (Rush 2049 streams its music
	// from the disk in a race: 5 % of its time went into the lzma decoder). The bytes read are the same; without it, or for a
	// hunk not ready, read_hunk decodes as ever.
	void start_ahead();

	uint64_t logical_bytes() const { return m_logical; }
	uint32_t hunk_bytes() const { return m_hunkbytes; }
	uint32_t unit_bytes() const { return m_unitbytes; }
	uint32_t hunk_count() const { return m_hunkcount; }
	uint32_t version() const { return m_version; }
	bool compressed() const { return m_codec[0] != 0; }
	bool needs_parent() const;
	uint32_t codec(int index) const { return m_codec[index & 3]; }   // FourCC, e.g. 'lzma'; 0 = none
	static std::string fourcc(uint32_t tag);

	// One hunk, hunk_bytes() bytes (the last hunk is zero-padded past logical_bytes()).
	bool read_hunk(uint32_t hunk, uint8_t *dst, std::string *err = nullptr);
	// Any byte range inside logical_bytes(), across hunks.
	bool read_bytes(uint64_t offset, void *dst, size_t len, std::string *err = nullptr);
	// One 512-byte sector.
	bool read_sector(uint32_t lba, uint8_t *dst512);

	// Map entry type of a hunk: 0..3 codec slot, 4 uncompressed, 5 self, 6 parent (after resolving pseudo types).
	uint8_t hunk_type(uint32_t hunk) const;

	// Metadata: the text/bytes of the index-th entry with this tag ('GDDD' for hard-disk geometry); empty if none.
	std::string metadata(uint32_t tag, uint32_t index = 0) const;
	bool metadata_raw(uint32_t tag, uint32_t index, std::vector<uint8_t> &out, uint32_t *tag_out = nullptr) const;
	// Hard-disk geometry from 'GDDD'; false if absent or malformed.
	bool geometry(uint32_t &cyls, uint32_t &heads, uint32_t &secs, uint32_t &bps) const;

	const uint8_t *sha1() const { return m_sha1; }          // of data and metadata
	const uint8_t *raw_sha1() const { return m_rawsha1; }   // of the logical data only
	const uint8_t *parent_sha1() const { return m_parentsha1; }

	// Counters since open (for tools): hunks decoded per map type 0..6.
	uint64_t decoded_count(int type) const { return (type >= 0 && type < 7) ? m_decoded[type] : 0; }

	static constexpr uint32_t TAG_GDDD = 0x47444444u;   // 'GDDD'

private:
	struct Codecs;
	bool file_read(uint64_t offset, void *dst, size_t len) const;
	bool decode_map(std::string &err);
	bool read_hunk_uncached(uint32_t hunk, uint8_t *dst, std::string &err, int depth);

	std::FILE *m_file = nullptr;
	uint64_t m_filesize = 0;
	uint32_t m_version = 0;
	uint64_t m_logical = 0, m_mapoffset = 0, m_metaoffset = 0;
	uint32_t m_hunkbytes = 0, m_unitbytes = 0, m_hunkcount = 0;
	uint32_t m_codec[4] = {};
	uint8_t m_sha1[20] = {}, m_rawsha1[20] = {}, m_parentsha1[20] = {};
	std::vector<uint8_t> m_map;   // 12 bytes per hunk when compressed (type, len24, off48, crc16), else 4 bytes
	std::vector<uint8_t> m_comp;  // compressed-hunk buffer
	std::unique_ptr<Codecs> m_codecs;
	struct Ahead;
	std::unique_ptr<Ahead> m_ahead;
	std::string m_path;
	uint32_t m_last_hunk = ~0u;
	uint64_t m_decoded[7] = {};

	// small LRU cache of decoded hunks (the IDE side reads sector by sector)
	static constexpr int CACHE_SLOTS = 16;
	std::vector<uint8_t> m_cache;
	uint32_t m_cache_hunk[CACHE_SLOTS];
	uint64_t m_cache_age[CACHE_SLOTS];
	uint64_t m_cache_clock = 0;
};
