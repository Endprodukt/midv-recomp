// Sealing what two launchers tell each other over a public board (reach.h): X25519 (RFC 7748) for the key they share, and
// ChaCha20-Poly1305 (RFC 8439) for the text and for every datagram of the connection. The arithmetic of X25519 follows
// TweetNaCl (Bernstein, van Gastel, Janssen, Lange, Schwabe, Smetsers; public domain).
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace seal {

using Key = std::array<uint8_t, 32>;

inline Key random_key()
{
	// (std::random_device: the system's generator, rand_s on Windows and getrandom on Linux)
	Key k;
	std::random_device rd;
	for (size_t i = 0; i < 32; i += 4) { const uint32_t v = rd(); std::memcpy(k.data() + i, &v, 4); }
	return k;
}

// ---- X25519
namespace x {
using Gf = int64_t[16];
inline void carry(Gf o)
{
	for (int i = 0; i < 16; i++)
	{
		o[i] += int64_t(1) << 16;
		const int64_t c = o[i] >> 16;
		o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
		o[i] -= c * 65536;
	}
}
inline void swap(Gf p, Gf q, int b)
{
	const int64_t c = ~(int64_t(b) - 1);
	for (int i = 0; i < 16; i++) { const int64_t t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; }
}
inline void add(Gf o, const Gf a, const Gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
inline void sub(Gf o, const Gf a, const Gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
inline void mul(Gf o, const Gf a, const Gf b)
{
	int64_t t[31] = {};
	for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
	for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
	for (int i = 0; i < 16; i++) o[i] = t[i];
	carry(o);
	carry(o);
}
inline void pack(uint8_t *o, const Gf n)
{
	Gf m, t;
	for (int i = 0; i < 16; i++) t[i] = n[i];
	carry(t); carry(t); carry(t);
	for (int j = 0; j < 2; j++)
	{
		m[0] = t[0] - 0xffed;
		for (int i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1); m[i - 1] &= 0xffff; }
		m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
		const int b = int((m[15] >> 16) & 1);
		m[14] &= 0xffff;
		swap(t, m, 1 - b);
	}
	for (int i = 0; i < 16; i++) { o[2 * i] = uint8_t(t[i]); o[2 * i + 1] = uint8_t(t[i] >> 8); }
}
}

// the key `mine` and the other side's public key make together
inline Key x25519(const Key &mine, const uint8_t *theirs)
{
	using namespace x;
	Key z = mine, q;
	Gf X, a = {1}, b, c = {}, d = {1}, e, f;
	const Gf k121665 = {0xDB41, 1};
	z[31] = uint8_t((z[31] & 127) | 64);
	z[0] &= 248;
	for (int i = 0; i < 16; i++) X[i] = theirs[2 * i] + (int64_t(theirs[2 * i + 1]) << 8);
	X[15] &= 0x7fff;
	for (int i = 0; i < 16; i++) b[i] = X[i];
	for (int i = 254; i >= 0; i--)
	{
		const int r = (z[size_t(i >> 3)] >> (i & 7)) & 1;
		swap(a, b, r); swap(c, d, r);
		add(e, a, c); sub(a, a, c); add(c, b, d); sub(b, b, d);
		mul(d, e, e); mul(f, a, a); mul(a, c, a); mul(c, b, e);
		add(e, a, c); sub(a, a, c); mul(b, a, a); sub(c, d, f);
		mul(a, c, k121665); add(a, a, d); mul(c, c, a); mul(a, d, f); mul(d, b, X); mul(b, e, e);
		swap(a, b, r); swap(c, d, r);
	}
	Gf inv;
	for (int i = 0; i < 16; i++) inv[i] = c[i];
	for (int i = 253; i >= 0; i--) { mul(inv, inv, inv); if (i != 2 && i != 4) mul(inv, inv, c); }
	mul(a, a, inv);
	pack(q.data(), a);
	return q;
}
inline Key public_key(const Key &mine) { uint8_t nine[32] = {9}; return x25519(mine, nine); }

// ---- ChaCha20
inline uint32_t load(const uint8_t *p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
inline void store(uint8_t *p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24); }
inline void rounds(uint32_t *s)
{
	const auto turn = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
	const auto quarter = [&](int a, int b, int c, int d) {
		s[a] += s[b]; s[d] = turn(s[d] ^ s[a], 16); s[c] += s[d]; s[b] = turn(s[b] ^ s[c], 12);
		s[a] += s[b]; s[d] = turn(s[d] ^ s[a], 8); s[c] += s[d]; s[b] = turn(s[b] ^ s[c], 7);
	};
	for (int i = 0; i < 10; i++)
	{
		quarter(0, 4, 8, 12); quarter(1, 5, 9, 13); quarter(2, 6, 10, 14); quarter(3, 7, 11, 15);
		quarter(0, 5, 10, 15); quarter(1, 6, 11, 12); quarter(2, 7, 8, 13); quarter(3, 4, 9, 14);
	}
}
inline void begin(uint32_t *s, const Key &k)
{
	s[0] = 0x61707865; s[1] = 0x3320646e; s[2] = 0x79622d32; s[3] = 0x6b206574;
	for (size_t i = 0; i < 8; i++) s[4 + i] = load(k.data() + 4 * i);
}
inline void block(uint8_t *out, const Key &k, uint32_t count, const uint8_t *nonce)
{
	uint32_t s[16], w[16];
	begin(s, k);
	s[12] = count;
	for (int i = 0; i < 3; i++) s[13 + i] = load(nonce + 4 * i);
	std::memcpy(w, s, sizeof w);
	rounds(w);
	for (int i = 0; i < 16; i++) store(out + 4 * i, w[i] + s[i]);
}
inline void stream(uint8_t *data, size_t n, const Key &k, uint32_t count, const uint8_t *nonce)
{
	uint8_t b[64];
	for (size_t at = 0; at < n; at += 64)
	{
		block(b, k, count++, nonce);
		for (size_t i = 0; i < 64 && at + i < n; i++) data[at + i] ^= b[i];
	}
}
// another key made from this one (HChaCha20) - with 16 bytes, or one for each use, named in up to 16 characters
inline Key derive(const Key &k, const uint8_t *in)
{
	uint32_t s[16];
	begin(s, k);
	for (int i = 0; i < 4; i++) s[12 + i] = load(in + 4 * i);
	rounds(s);
	Key o;
	for (size_t i = 0; i < 4; i++) { store(o.data() + 4 * i, s[i]); store(o.data() + 16 + 4 * i, s[12 + i]); }
	return o;
}
inline Key derive(const Key &k, const char *what)
{
	uint8_t in[16] = {};
	for (size_t i = 0; i < 16 && what[i]; i++) in[i] = uint8_t(what[i]);
	return derive(k, in);
}

// ---- Poly1305 (26-bit limbs)
struct Poly
{
	uint64_t r[5], h[5] = {};
	uint8_t s[16];
	explicit Poly(const uint8_t *key)
	{
		r[0] = load(key) & 0x3ffffff; r[1] = (load(key + 3) >> 2) & 0x3ffff03; r[2] = (load(key + 6) >> 4) & 0x3ffc0ff;
		r[3] = (load(key + 9) >> 6) & 0x3f03fff; r[4] = (load(key + 12) >> 8) & 0x00fffff;
		std::memcpy(s, key + 16, 16);
	}
	// (in ChaCha20-Poly1305 every part is filled up with zeros to 16 bytes, so each block is a whole one)
	void add(const uint8_t *m, size_t n)
	{
		for (size_t at = 0; at < n; at += 16)
		{
			uint8_t b[16] = {};
			std::memcpy(b, m + at, n - at < 16 ? n - at : 16);
			h[0] += load(b) & 0x3ffffff; h[1] += (load(b + 3) >> 2) & 0x3ffffff; h[2] += (load(b + 6) >> 4) & 0x3ffffff;
			h[3] += (load(b + 9) >> 6) & 0x3ffffff; h[4] += (load(b + 12) >> 8) | (1u << 24);
			uint64_t d[5];
			for (int i = 0; i < 5; i++)
			{
				d[i] = 0;
				for (int j = 0; j < 5; j++) d[i] += h[j] * (j <= i ? r[i - j] : 5 * r[5 + i - j]);
			}
			for (int i = 0; i < 4; i++) { d[i + 1] += d[i] >> 26; h[i] = d[i] & 0x3ffffff; }
			h[0] += (d[4] >> 26) * 5; h[4] = d[4] & 0x3ffffff;
			h[1] += h[0] >> 26; h[0] &= 0x3ffffff;
		}
	}
	void end(uint8_t *tag)
	{
		for (int k = 0; k < 2; k++) { for (int i = 0; i < 4; i++) { h[i + 1] += h[i] >> 26; h[i] &= 0x3ffffff; } h[0] += (h[4] >> 26) * 5; h[4] &= 0x3ffffff; }
		h[1] += h[0] >> 26; h[0] &= 0x3ffffff;
		uint64_t g[5], c = 5;
		for (int i = 0; i < 5; i++) { g[i] = h[i] + c; c = g[i] >> 26; g[i] &= 0x3ffffff; }
		if (c) for (int i = 0; i < 5; i++) h[i] = g[i];   // (h was 2^130 - 5 or more)
		const uint32_t w[4] = {uint32_t(h[0] | h[1] << 26), uint32_t(h[1] >> 6 | h[2] << 20), uint32_t(h[2] >> 12 | h[3] << 14), uint32_t(h[3] >> 18 | h[4] << 8)};
		uint64_t f = 0;
		for (int i = 0; i < 4; i++) { f = (f >> 32) + w[i] + load(s + 4 * i); store(tag + 4 * i, uint32_t(f)); }
	}
};

inline void tag_of(uint8_t *tag, const Key &k, const uint8_t *nonce, const uint8_t *head, size_t head_n, const uint8_t *data, size_t n)
{
	uint8_t first[64], len[16] = {};
	block(first, k, 0, nonce);
	Poly p(first);
	p.add(head, head_n);
	p.add(data, n);
	store(len, uint32_t(head_n)); store(len + 8, uint32_t(n));
	p.add(len, 16);
	p.end(tag);
}
// seals `data` in place; `head` is not hidden but protected. A nonce (12 bytes) is used once for a key.
inline void lock(uint8_t *data, size_t n, uint8_t *tag, const Key &k, const uint8_t *nonce, const uint8_t *head = nullptr, size_t head_n = 0)
{
	stream(data, n, k, 1, nonce);
	tag_of(tag, k, nonce, head, head_n, data, n);
}
// false: not sealed with this key, or changed on the way (`data` is left as it was)
inline bool unlock(uint8_t *data, size_t n, const uint8_t *tag, const Key &k, const uint8_t *nonce, const uint8_t *head = nullptr, size_t head_n = 0)
{
	uint8_t want[16], differ = 0;
	tag_of(want, k, nonce, head, head_n, data, n);
	for (int i = 0; i < 16; i++) differ |= uint8_t(want[i] ^ tag[i]);
	if (differ) return false;
	stream(data, n, k, 1, nonce);
	return true;
}

// ---- as text
inline std::string hex(const uint8_t *p, size_t n)
{
	std::string s;
	for (size_t i = 0; i < n; i++) { s += "0123456789abcdef"[p[i] >> 4]; s += "0123456789abcdef"[p[i] & 15]; }
	return s;
}
inline bool unhex(const std::string &s, std::vector<uint8_t> &out)
{
	out.clear();
	if (s.size() % 2) return false;
	const auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
	for (size_t i = 0; i < s.size(); i += 2)
	{
		const int a = v(s[i]), b = v(s[i + 1]);
		if (a < 0 || b < 0) return false;
		out.push_back(uint8_t(a << 4 | b));
	}
	return true;
}
inline bool key_of(const std::string &s, Key &k)
{
	std::vector<uint8_t> b;
	if (!unhex(s, b) || b.size() != 32) return false;
	std::memcpy(k.data(), b.data(), 32);
	return true;
}
// a sealed text: a random nonce, the tag, the text
inline std::string lock_text(const std::string &text, const Key &k)
{
	std::vector<uint8_t> b(28 + text.size());
	const Key r = random_key();
	std::memcpy(b.data(), r.data(), 12);
	std::memcpy(b.data() + 28, text.data(), text.size());
	lock(b.data() + 28, text.size(), b.data() + 12, k, b.data());
	return hex(b.data(), b.size());
}
inline bool unlock_text(const std::string &sealed, const Key &k, std::string &text)
{
	std::vector<uint8_t> b;
	if (!unhex(sealed, b) || b.size() < 28 || !unlock(b.data() + 28, b.size() - 28, b.data() + 12, k, b.data())) return false;
	text.assign(b.begin() + 28, b.end());
	return true;
}

}
