// The launcher's updates: see update.h.
//
// What is trusted: GitHub's own answer over HTTPS, and of it only packages of this project's releases. A package is
// installed when its size and its SHA-256 are the ones GitHub names for it.
//
// Where: a folder "midv-update" beside the programs, so that putting the files in place is a renaming on one disk. The new
// files are all there before the first old one is touched; the old ones go into midv-update/old (Windows lets a running
// program be renamed, not overwritten) and come back if any step fails. The next start removes them. The player's own
// files - settings, saves, roms, textures, bezels - are never touched, whatever a package holds.
#include "update.h"
#include "../../assets/version.h"
#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>
#include <thread>

#include <windows.h>
#ifdef _WIN32
#include <winhttp.h>
#else
#include "../platform/linux/base.h"
#endif

namespace fs = std::filesystem;

namespace update {
namespace {

constexpr const char *kFeed = "https://api.github.com/repos/Endprodukt/midv-recomp/releases?per_page=20";
constexpr const char *kPackages = "https://github.com/Endprodukt/midv-recomp/releases/download/";
constexpr const char *kPage = "https://github.com/Endprodukt/midv-recomp/releases";
#ifdef _WIN32
constexpr const char *kPackageEnd = "-Windows-x64.zip", *kProgram = "MidV Recomp Launcher.exe";
#else
constexpr const char *kPackageEnd = "-Linux-x64.tar.gz", *kProgram = "MidV Recomp Launcher";
#endif

// (never destroyed: the thread that asks GitHub may outlive the launcher's window)
struct Shared
{
	std::mutex lock;
	Info info;
	std::string url, sha256;     // the package
	std::atomic<uint64_t> done{0};
	std::atomic<bool> stop{false};
	std::thread installer;
};
Shared &shared() { static Shared *s = new Shared; return *s; }

const char *env(const char *name) { const char *v = std::getenv(name); return v && *v ? v : nullptr; }
// (a test's own server, on this PC only)
const char *test_feed() { const char *v = env("CRUISN_UPDATE_FEED"); return v && std::strncmp(v, "http://127.0.0.1:", 17) == 0 ? v : nullptr; }

// the program's file, as it was at the start (on Linux a running program's name follows its renaming)
const std::string &program_file()
{
	static const std::string file = [] { char p[MAX_PATH * 4]; const DWORD n = GetModuleFileNameA(nullptr, p, DWORD(sizeof p)); return std::string(p, n < sizeof p ? n : 0); }();
	return file;
}
fs::path home() { return fs::path(program_file()).parent_path(); }
fs::path work() { return home() / "midv-update"; }

FILE *open_file(const fs::path &p, bool write)
{
#ifdef _WIN32
	return _wfopen(p.c_str(), write ? L"wb" : L"rb");
#else
	return std::fopen(p.c_str(), write ? "wb" : "rb");
#endif
}

// ---- the web: the answer's bytes go to `take` as they come; it returns false to end the transfer
using Take = std::function<bool(const char *, size_t)>;
bool fetch(const std::string &url, const Take &take, std::string &error)
{
#ifndef _WIN32
	int status = 0;
	if (!midv_download(url, take, status)) { error = "no connection"; return false; }
	if (status != 200) error = "the answer was " + std::to_string(status);
	return status == 200;
#else
	const std::wstring wurl(url.begin(), url.end());   // (plain ASCII, as GitHub gives it)
	URL_COMPONENTS u{};
	u.dwStructSize = sizeof u;
	wchar_t host[256] = {}, path[2048] = {};
	u.lpszHostName = host; u.dwHostNameLength = 255;
	u.lpszUrlPath = path; u.dwUrlPathLength = 2047;
	if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &u)) { error = "not a web address"; return false; }
	HINTERNET ses = WinHttpOpen(L"MidVRecomp", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	HINTERNET con = ses ? WinHttpConnect(ses, host, u.nPort, 0) : nullptr;
	HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
	bool ok = false;
	error = "no connection";
	if (req)
	{
		WinHttpSetTimeouts(req, 6000, 6000, 10000, 15000);
		if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(req, nullptr))
		{
			DWORD status = 0, len = sizeof status;
			WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
			if (status != 200) error = "the answer was " + std::to_string(status);
			else
			{
				std::vector<char> buf(65536);
				DWORD got = 0;
				while ((ok = WinHttpReadData(req, buf.data(), DWORD(buf.size()), &got) != FALSE) && got)
					if (!take(buf.data(), got)) break;
				if (!ok) error = "the connection was lost";
			}
		}
	}
	if (req) WinHttpCloseHandle(req);
	if (con) WinHttpCloseHandle(con);
	if (ses) WinHttpCloseHandle(ses);
	if (ok) error.clear();
	return ok;
#endif
}

// ---- JSON, as much as GitHub's list needs
struct Json
{
	enum Type { Null, Bool, Number, String, Array, Object } type = Null;
	bool b = false;
	double n = 0;
	std::string s;
	std::vector<Json> a;
	std::vector<std::pair<std::string, Json>> o;
	const Json &operator[](const char *key) const
	{
		static const Json none;
		for (const auto &e : o) if (e.first == key) return e.second;
		return none;
	}
};
struct JsonReader
{
	const char *p, *end;
	bool ok = true;
	void space() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; }
	bool word(const char *w) { const size_t n = std::strlen(w); if (size_t(end - p) < n || std::strncmp(p, w, n) != 0) return ok = false; p += n; return true; }
	unsigned hex4()
	{
		unsigned v = 0;
		for (int i = 0; i < 4; i++, p++)
		{
			if (p >= end || !std::isxdigit((unsigned char)*p)) { ok = false; return 0; }
			v = v * 16 + unsigned(*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
		}
		return v;
	}
	std::string text()
	{
		std::string t;
		for (p++; ok; p++)
		{
			if (p >= end) { ok = false; break; }
			if (*p == '"') { p++; break; }
			if (*p != '\\') { t += *p; continue; }
			if (++p >= end) { ok = false; break; }
			if (*p != 'u') { t += *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'r' ? '\r' : *p == 'b' || *p == 'f' ? ' ' : *p; continue; }
			p++;
			unsigned v = hex4();
			if (v >= 0xd800 && v < 0xdc00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') { p += 2; v = 0x10000 + ((v - 0xd800) << 10) + ((hex4() - 0xdc00) & 0x3ff); }
			p--;
			if (v < 0x80) t += char(v);
			else if (v < 0x800) { t += char(0xc0 | v >> 6); t += char(0x80 | (v & 63)); }
			else if (v < 0x10000) { t += char(0xe0 | v >> 12); t += char(0x80 | (v >> 6 & 63)); t += char(0x80 | (v & 63)); }
			else { t += char(0xf0 | (v >> 18 & 7)); t += char(0x80 | (v >> 12 & 63)); t += char(0x80 | (v >> 6 & 63)); t += char(0x80 | (v & 63)); }
		}
		return t;
	}
	Json value(int depth = 0)
	{
		Json j;
		space();
		if (p >= end || depth > 32) { ok = false; return j; }
		if (*p == '"') { j.type = Json::String; j.s = text(); }
		else if (*p == '{' || *p == '[')
		{
			const char close = *p == '{' ? '}' : ']';
			j.type = close == '}' ? Json::Object : Json::Array;
			p++;
			space();
			if (p < end && *p == close) { p++; return j; }
			while (ok)
			{
				space();
				std::string key;
				if (close == '}')
				{
					if (p >= end || *p != '"') { ok = false; break; }
					key = text();
					space();
					if (p >= end || *p != ':') { ok = false; break; }
					p++;
				}
				Json v = value(depth + 1);
				if (close == '}') j.o.emplace_back(std::move(key), std::move(v)); else j.a.push_back(std::move(v));
				space();
				if (p >= end) { ok = false; break; }
				if (*p == ',') { p++; continue; }
				if (*p == close) { p++; break; }
				ok = false;
			}
		}
		else if (*p == 't') { j.type = Json::Bool; j.b = word("true"); }
		else if (*p == 'f') { j.type = Json::Bool; word("false"); }
		else if (*p == 'n') word("null");
		else
		{
			std::string t;
			while (p < end && (std::isdigit((unsigned char)*p) || std::strchr("+-.eE", *p))) t += *p++;
			if (t.empty()) ok = false;
			j.type = Json::Number;
			j.n = std::atof(t.c_str());
		}
		return j;
	}
};

// ---- SHA-256 (FIPS 180-4)
struct Sha256
{
	uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
	uint8_t block[64];
	size_t fill = 0;
	uint64_t bytes = 0;
	void turn(const uint8_t *d)
	{
		static const uint32_t k[64] = {
			0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
			0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
			0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
			0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
		auto r = [](uint32_t v, int n) { return v >> n | v << (32 - n); };
		uint32_t w[64], s[8];
		for (int i = 0; i < 16; i++) w[i] = uint32_t(d[i * 4]) << 24 | uint32_t(d[i * 4 + 1]) << 16 | uint32_t(d[i * 4 + 2]) << 8 | d[i * 4 + 3];
		for (int i = 16; i < 64; i++) w[i] = w[i - 16] + (r(w[i - 15], 7) ^ r(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (r(w[i - 2], 17) ^ r(w[i - 2], 19) ^ w[i - 2] >> 10);
		std::memcpy(s, h, sizeof s);
		for (int i = 0; i < 64; i++)
		{
			const uint32_t t1 = s[7] + (r(s[4], 6) ^ r(s[4], 11) ^ r(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i];
			const uint32_t t2 = (r(s[0], 2) ^ r(s[0], 13) ^ r(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
			s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3] + t1; s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; s[0] = t1 + t2;
		}
		for (int i = 0; i < 8; i++) h[i] += s[i];
	}
	void add(const void *data, size_t n)
	{
		auto *d = static_cast<const uint8_t *>(data);
		bytes += n;
		while (n)
		{
			const size_t k = std::min(n, sizeof block - fill);
			std::memcpy(block + fill, d, k);
			fill += k; d += k; n -= k;
			if (fill == sizeof block) { turn(block); fill = 0; }
		}
	}
	std::string text()
	{
		const uint64_t bits = bytes * 8;
		const uint8_t one = 0x80, zero = 0;
		add(&one, 1);
		while (fill != 56) add(&zero, 1);
		uint8_t len[8];
		for (int i = 0; i < 8; i++) len[i] = uint8_t(bits >> (56 - i * 8));
		add(len, 8);
		char t[65];
		for (int i = 0; i < 8; i++) std::snprintf(t + i * 8, 9, "%08x", h[i]);
		return t;
	}
};

// ---- versions and release notes
std::array<int, 4> numbers(const std::string &version)   // ("v0.7.0", "0.7")
{
	std::array<int, 4> v{};
	size_t at = version.find_first_of("0123456789");
	for (int i = 0; i < 4 && at != std::string::npos && at < version.size() && std::isdigit((unsigned char)version[at]); i++)
	{
		v[size_t(i)] = std::atoi(version.c_str() + at);
		while (at < version.size() && std::isdigit((unsigned char)version[at])) at++;
		if (at < version.size() && version[at] == '.') at++; else break;
	}
	return v;
}

// a line of the notes without its marks: **bold**, `code`, [text](address)
std::string plain(const std::string &line)
{
	std::string t;
	for (size_t i = 0; i < line.size(); i++)
	{
		if (line.compare(i, 2, "**") == 0) { i++; continue; }
		if (line[i] == '`') continue;
		if (line[i] == '[')
			if (const size_t mid = line.find("](", i); mid != std::string::npos)
				if (const size_t close = line.find(')', mid); close != std::string::npos && line.find('[', i + 1) > mid) { t += plain(line.substr(i + 1, mid - i - 1)); i = close; continue; }
		t += line[i];
	}
	return t;
}

// What a release brings: the part of its notes under the heading "New since ..." (or "What's new", "Changes"), up to the
// next heading of that size; all of them where there is no such part. Tables and pictures are left out.
void add_news(const std::string &body, std::vector<Line> &out)
{
	std::vector<std::string> lines;
	for (size_t at = 0; at <= body.size();)
	{
		size_t end = body.find('\n', at);
		if (end == std::string::npos) end = body.size();
		std::string l = body.substr(at, end - at);
		while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
		while (!l.empty() && (l[0] == ' ' || l[0] == '>')) l.erase(0, 1);
		lines.push_back(l);
		at = end + 1;
	}
	size_t first = 0, last = lines.size();
	for (size_t i = 0; i < lines.size(); i++)
	{
		std::string l = lines[i];
		for (char &c : l) c = char(std::tolower((unsigned char)c));
		if (l.rfind("## ", 0) != 0 || (l.rfind("new", 3) != 3 && l.find("what's new") == std::string::npos && l.rfind("changes", 3) != 3)) continue;
		first = i + 1;
		for (last = first; last < lines.size() && lines[last].rfind("## ", 0) != 0 && lines[last].rfind("# ", 0) != 0;) last++;
		break;
	}
	for (size_t i = first; i < last; i++)
	{
		const std::string &l = lines[i];
		if (l.empty() || l[0] == '|' || l.rfind("![", 0) == 0 || l.rfind("---", 0) == 0) continue;
		const bool bold = l.size() > 4 && l.rfind("**", 0) == 0 && l.find("**", 2) == l.size() - 2;
		if (l[0] == '#') { const size_t at = l.find_first_not_of("# "); if (at != std::string::npos) out.push_back({Line::Heading, plain(l.substr(at))}); }
		else if (bold) out.push_back({Line::Heading, plain(l)});
		else if (l.rfind("- ", 0) == 0 || l.rfind("* ", 0) == 0) out.push_back({Line::Bullet, plain(l.substr(2))});
		else out.push_back({Line::Text, plain(l)});
	}
}

void look()
{
	Shared &s = shared();
	auto failed = [&](const std::string &why) { std::lock_guard<std::mutex> g(s.lock); s.info.state = State::Failed; s.info.error = why; };
	std::string body, error;
	const std::string feed = test_feed() ? test_feed() : kFeed, from = test_feed() ? "http://127.0.0.1:" : kPackages;
	if (!fetch(feed, [&](const char *d, size_t n) { body.append(d, n); return body.size() < (8u << 20); }, error)) return failed("GitHub could not be asked: " + error + ".");
	JsonReader r{body.data(), body.data() + body.size()};
	const Json list = r.value();
	if (!r.ok || list.type != Json::Array) return failed("GitHub's answer was not understood.");

	struct Release { std::array<int, 4> number; const Json *j; };
	std::vector<Release> newer;
	const auto own = numbers(own_version());
	for (const Json &j : list.a)
		if (!j["draft"].b && !j["prerelease"].b)
			if (const auto n = numbers(j["tag_name"].s); n > own) newer.push_back({n, &j});
	std::sort(newer.begin(), newer.end(), [](const Release &a, const Release &b) { return a.number > b.number; });
	for (size_t i = 0; i < newer.size(); i++)
		for (const Json &a : (*newer[i].j)["assets"].a)
		{
			const std::string &name = a["name"].s, &url = a["browser_download_url"].s, &digest = a["digest"].s;
			const size_t end = std::strlen(kPackageEnd);
			if (name.size() <= end || name.compare(name.size() - end, end, kPackageEnd) != 0 || url.rfind(from, 0) != 0) continue;
			if (digest.rfind("sha256:", 0) != 0 || digest.size() != 7 + 64 || a["size"].n <= 0) continue;   // (nothing to check it by)
			std::vector<Line> news;
			for (size_t k = i; k < newer.size(); k++)
			{
				// (several releases at once: each under its number)
				if (newer.size() - i > 1) news.push_back({Line::Heading, "Version " + (*newer[k].j)["tag_name"].s.substr((*newer[k].j)["tag_name"].s.find_first_of("0123456789"))});
				add_news((*newer[k].j)["body"].s, news);
			}
			std::lock_guard<std::mutex> g(s.lock);
			const std::string &tag = (*newer[i].j)["tag_name"].s, &page = (*newer[i].j)["html_url"].s;
			s.url = url;
			s.sha256 = digest.substr(7);
			s.info.version = tag.substr(tag.find_first_of("0123456789"));
			s.info.page = page.rfind(kPage, 0) == 0 ? page : kPage;
			s.info.total = uint64_t(a["size"].n);
			s.info.news = std::move(news);
			s.info.state = State::Available;
			return;
		}
	std::lock_guard<std::mutex> g(s.lock);
	s.info.state = State::UpToDate;
}

// ---- the package's files. Their names come from outside: only names below the folder are taken, and none of the player's.
bool wanted(std::string &name)
{
	for (char &c : name) if (c == '\\') c = '/';
	if (name.empty() || name.back() == '/' || name[0] == '/' || name.find(':') != std::string::npos) return false;
	for (size_t at = 0; at < name.size();)
	{
		size_t end = name.find('/', at);
		if (end == std::string::npos) end = name.size();
		const std::string part = name.substr(at, end - at);
		if (part.empty() || part == "." || part == "..") return false;
		at = end + 1;
	}
	return true;
}
bool players(const std::string &name)   // (`name` below the programs' folder)
{
	std::string l = name;
	for (char &c : l) c = char(std::tolower((unsigned char)c));
	for (const char *d : {"roms/", "nvram/", "textures/", "bezels/", "screenshots/", "midv-update/"}) if (l.rfind(d, 0) == 0) return true;
	return l.size() > 4 && (l.compare(l.size() - 4, 4, ".ini") == 0 || l.compare(l.size() - 4, 4, ".log") == 0);
}

struct Unpacker
{
	fs::path to;
	std::string error;
	FILE *out = nullptr;
	~Unpacker() { if (out) std::fclose(out); }
	bool begin(const std::string &name)
	{
		std::error_code e;
		const fs::path p = to / fs::path(name);
		fs::create_directories(p.parent_path(), e);
		if (out) std::fclose(out);
		out = open_file(p, true);
		if (!out) error = name + " could not be written";
		return out != nullptr;
	}
	bool write(const void *d, size_t n)
	{
		if (shared().stop) { error = "cancelled"; return false; }
		shared().done += n;
		if (std::fwrite(d, 1, n, out) == n) return true;
		error = "the disk is full, or the folder cannot be written";
		return false;
	}
	bool close(const std::string &name, unsigned mode)
	{
		const bool ok = std::fclose(out) == 0;
		out = nullptr;
#ifndef _WIN32
		std::error_code e;
		fs::permissions(to / fs::path(name), fs::perms(mode & 0777) | fs::perms::owner_read | fs::perms::owner_write, e);
#else
		(void)mode;
#endif
		if (!ok) error = name + " could not be written";
		return ok;
	}
};

bool unpack_zip(const fs::path &file, uint64_t size, Unpacker &u)
{
	FILE *f = open_file(file, false);
	mz_zip_archive z{};
	if (!f || !mz_zip_reader_init_cfile(&z, f, size, 0)) { if (f) std::fclose(f); u.error = "the package cannot be read"; return false; }
	uint64_t all = 0;
	const mz_uint count = mz_zip_reader_get_num_files(&z);
	mz_zip_archive_file_stat st{};
	for (mz_uint i = 0; i < count; i++) if (mz_zip_reader_file_stat(&z, i, &st)) all += st.m_uncomp_size;
	{ std::lock_guard<std::mutex> g(shared().lock); shared().info.total = all; }
	bool ok = true;
	for (mz_uint i = 0; ok && i < count; i++)
	{
		if (!mz_zip_reader_file_stat(&z, i, &st)) { ok = false; break; }
		std::string name = st.m_filename;
		if (st.m_is_directory || !wanted(name)) continue;
		ok = u.begin(name) &&
		     mz_zip_reader_extract_to_callback(&z, i, [](void *to, mz_uint64, const void *d, size_t n) -> size_t { return static_cast<Unpacker *>(to)->write(d, n) ? n : 0; }, &u, 0) &&
		     u.close(name, 0);
	}
	if (!ok && u.error.empty()) u.error = "the package is damaged";
	mz_zip_reader_end(&z);
	std::fclose(f);
	return ok;
}

// a tar as it comes out of the gzip: blocks of 512 bytes, a file's head and then its contents
struct Tar
{
	Unpacker &u;
	uint8_t head[512];
	size_t have = 0;
	uint64_t left = 0, skip = 0;      // of the entry's contents; what fills its last block
	std::string name, long_name;
	unsigned mode = 0;
	enum { Head, File, LongName, Other } what = Head;
	bool take(const uint8_t *d, size_t n)
	{
		while (n)
		{
			if (what == Head)
			{
				const size_t k = std::min(n, sizeof head - have);
				std::memcpy(head + have, d, k);
				have += k; d += k; n -= k;
				if (have < sizeof head) return true;
				have = 0;
				if (head[0] == 0) continue;   // (the end's empty blocks)
				auto field = [&](size_t at, size_t len) { const char *c = reinterpret_cast<const char *>(head) + at; return std::string(c, strnlen(c, len)); };
				const char type = char(head[156]);
				name = !long_name.empty() ? long_name : (std::memcmp(head + 257, "ustar\0", 6) == 0 && head[345] ? field(345, 155) + "/" : std::string()) + field(0, 100);
				mode = unsigned(std::strtoul(field(100, 8).c_str(), nullptr, 8));
				left = std::strtoull(field(124, 12).c_str(), nullptr, 8);
				skip = (512 - left % 512) % 512;
				if (type == 'L') { what = LongName; long_name.clear(); }
				else
				{
					long_name.clear();
					what = (type == '0' || type == 0) && wanted(name) ? File : Other;
					if (what == File && !u.begin(name)) return false;
				}
				if (left == 0 && !end_entry()) return false;
				continue;
			}
			const size_t k = size_t(std::min<uint64_t>(n, left ? left : skip));
			if (left)
			{
				if (what == File && !u.write(d, k)) return false;
				if (what == LongName) long_name.append(reinterpret_cast<const char *>(d), k);
				left -= k;
			}
			else skip -= k;
			d += k; n -= k;
			if (left == 0 && skip == 0 && !end_entry()) return false;
		}
		return true;
	}
	bool end_entry()
	{
		const bool ok = what != File || u.close(name, mode);
		if (what == LongName) long_name.resize(strnlen(long_name.c_str(), long_name.size()));
		what = Head;
		return ok;
	}
};

bool unpack_tar_gz(const fs::path &file, Unpacker &u)
{
	FILE *f = open_file(file, false);
	if (!f) { u.error = "the package cannot be read"; return false; }
	// (the size of what is in it: the last four bytes)
	uint8_t tail[4] = {};
	std::fseek(f, -4, SEEK_END);
	if (std::fread(tail, 1, 4, f) == 4) { std::lock_guard<std::mutex> g(shared().lock); shared().info.total = tail[0] | tail[1] << 8 | tail[2] << 16 | uint64_t(tail[3]) << 24; }
	std::fseek(f, 0, SEEK_SET);
	uint8_t h[10];
	bool ok = std::fread(h, 1, 10, f) == 10 && h[0] == 0x1f && h[1] == 0x8b && h[2] == 8;
	if (ok && (h[3] & 4)) { const int lo = std::fgetc(f), hi = std::fgetc(f); std::fseek(f, lo + hi * 256, SEEK_CUR); }
	for (const int flag : {8, 16}) if (ok && (h[3] & flag)) for (int c; (c = std::fgetc(f)) != 0 && c != EOF;) {}
	if (ok && (h[3] & 2)) std::fseek(f, 2, SEEK_CUR);
	mz_stream z{};
	const bool begun = ok && mz_inflateInit2(&z, -MZ_DEFAULT_WINDOW_BITS) == MZ_OK;
	ok = begun;
	std::vector<uint8_t> in(1 << 16), out(1 << 18);
	Tar tar{u};
	int state = MZ_OK;
	while (ok && state != MZ_STREAM_END)
	{
		if (z.avail_in == 0) { z.next_in = in.data(); z.avail_in = unsigned(std::fread(in.data(), 1, in.size(), f)); if (z.avail_in == 0) { ok = false; break; } }
		z.next_out = out.data(); z.avail_out = unsigned(out.size());
		state = mz_inflate(&z, MZ_NO_FLUSH);
		ok = (state == MZ_OK || state == MZ_STREAM_END) && tar.take(out.data(), out.size() - z.avail_out);
	}
	if (!ok && u.error.empty()) u.error = "the package is damaged";
	if (begun) mz_inflateEnd(&z);
	std::fclose(f);
	return ok;
}

// (a virus scanner may hold a file for a moment after it was written)
bool move_file(const fs::path &from, const fs::path &to)
{
	std::error_code e;
	for (int i = 0; i < 25; i++)
	{
		fs::rename(from, to, e);
		if (!e) return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
	}
	return false;
}

void remove_work()
{
	// (only what an update puts there)
	std::error_code e;
	bool gone = true;
	for (const char *n : {"package", "new", "old"}) { fs::remove_all(work() / n, e); gone &= !fs::exists(work() / n, e); }
	if (!gone) return;   // (the mark stays: the next start tries again)
	fs::remove(work() / "done", e);
	fs::remove(work(), e);
}

// the new files into the place of the old ones: all of them, or none
bool put_in_place(std::string &error)
{
	std::error_code e;
	// (a package may hold its files in a folder of its own: where the program is, is the top)
	fs::path top;
	for (const auto &f : fs::recursive_directory_iterator(work() / "new", e))
		if (f.is_regular_file() && f.path().filename() == fs::path(kProgram) && (top.empty() || f.path().parent_path().native().size() < top.native().size())) top = f.path().parent_path();
	if (top.empty()) { error = "the package has no " + std::string(kProgram) + " in it"; return false; }
	std::vector<fs::path> files;
	for (const auto &f : fs::recursive_directory_iterator(top, e))
		if (f.is_regular_file())
			if (const fs::path rel = f.path().lexically_relative(top); !players(rel.generic_string())) files.push_back(rel);
	if (e) { error = "the unpacked package cannot be read"; return false; }

	struct Step { fs::path name; bool had; };
	std::vector<Step> steps;
	const fs::path old = work() / "old";
	for (const fs::path &f : files)
	{
		fs::create_directories((home() / f).parent_path(), e);
		fs::create_directories((old / f).parent_path(), e);
		const bool had = fs::exists(home() / f, e);
		if (had && !move_file(home() / f, old / f)) { error = f.string() + " could not be replaced (is it in use?)"; break; }
		steps.push_back({f, had});
		if (!move_file(top / f, home() / f)) { error = f.string() + " could not be written"; break; }
	}
	if (error.empty()) return true;
	for (auto s = steps.rbegin(); s != steps.rend(); ++s)
	{
		fs::remove(home() / s->name, e);
		if (s->had) move_file(old / s->name, home() / s->name);
	}
	return false;
}

void fetch_and_install()
{
	Shared &s = shared();
	std::string url, sha, error, version;
	uint64_t size;
	{ std::lock_guard<std::mutex> g(s.lock); url = s.url; sha = s.sha256; size = s.info.total; version = s.info.version; }
	auto state = [&](State t) { std::lock_guard<std::mutex> g(s.lock); s.done = 0; s.info.state = t; };
	std::error_code e;
	remove_work();
	fs::create_directories(work(), e);
	const fs::path file = work() / "package";
	FILE *f = open_file(file, true);
	if (!f) error = "the programs' folder cannot be written. Move it out of a protected place such as Program Files";
	// (the package, what is in it - about four times its size - and the files it replaces, which stay on the disk until the next start)
	else if (const auto room = fs::space(home(), e); !e && room.available < size * 5) error = "there is not enough room on the disk (" + std::to_string(size * 5 >> 20) + " MB are needed)";
	if (error.empty())
	{
		Sha256 sum;
		uint64_t got = 0;
		bool disk = true;
		const bool ok = fetch(url, [&](const char *d, size_t n) {
			got += n;
			if (s.stop || got > size) return false;
			sum.add(d, n);
			s.done = got;
			return disk = std::fwrite(d, 1, n, f) == n;
		}, error);
		disk &= std::fclose(f) == 0;
		f = nullptr;
		if (s.stop) error = "cancelled";
		else if (!disk) error = "the disk is full, or the folder cannot be written";
		else if (!ok) error = "the download did not come through: " + error;
		else if (got < size) error = "the download broke off";
		else if (got != size || sum.text() != sha) error = "the download is damaged (its checksum is not the one GitHub names)";
	}
	if (f) std::fclose(f);
	if (error.empty())
	{
		state(State::Unpacking);
		Unpacker u{work() / "new"};
		const std::string end = kPackageEnd;
		if (!(end.compare(end.size() - 4, 4, ".zip") == 0 ? unpack_zip(file, size, u) : unpack_tar_gz(file, u))) error = u.error;
	}
	fs::remove(file, e);
	if (error.empty() && s.stop) error = "cancelled";
	if (error.empty() && put_in_place(error))
	{
		if (FILE *done = open_file(work() / "done", true)) std::fclose(done);
		fs::remove_all(work() / "new", e);
		return state(State::Ready);
	}
	remove_work();
	std::lock_guard<std::mutex> g(s.lock);
	s.info.total = size;
	s.info.error = error;
	s.info.state = s.stop ? State::Available : State::Failed;
	s.info.installing = !s.stop;
}
} // namespace

const char *own_version() { static const char *const v = env("CRUISN_UPDATE_HAVE") ? env("CRUISN_UPDATE_HAVE") : MIDV_VERSION_TEXT; return v; }
bool testing() { return env("CRUISN_UPDATE_HAVE") || test_feed(); }
bool allowed() { const char *r = env("RECOMPLAUNCHER"); return !(r && std::strcmp(r, "1") == 0); }

Info info()
{
	Shared &s = shared();
	std::lock_guard<std::mutex> g(s.lock);
	Info i = s.info;
	i.done = s.done;
	return i;
}

void check()
{
	Shared &s = shared();
	{
		std::lock_guard<std::mutex> g(s.lock);
		const State t = s.info.state;
		if (t == State::Checking || t == State::Downloading || t == State::Unpacking || t == State::Ready) return;
		s.info = Info{};
		s.info.state = State::Checking;
	}
	std::thread(look).detach();
}

void install()
{
	Shared &s = shared();
	{
		std::lock_guard<std::mutex> g(s.lock);
		if ((s.info.state != State::Available && s.info.state != State::Failed) || s.url.empty()) return;
		s.info.state = State::Downloading;
		s.info.error.clear();
		s.info.installing = false;
		s.done = 0;
		s.stop = false;
	}
	if (s.installer.joinable()) s.installer.join();
	s.installer = std::thread(fetch_and_install);
}
void cancel() { shared().stop = true; }
void finish() { if (shared().installer.joinable()) shared().installer.join(); }

void clean_up()
{
	program_file();
	std::error_code e;
	// (without the mark: what a download left that ended with its program - not one that another launcher is making now)
	if (!fs::exists(work() / "done", e))
	{
		const auto made = fs::last_write_time(work(), e);
		if (e || fs::file_time_type::clock::now() - made < std::chrono::hours(24)) return;
	}
	// (the program that made the update may still be ending)
	std::thread([] {
		std::error_code e2;
		for (int i = 0; i < 40 && fs::exists(work(), e2); i++) { std::this_thread::sleep_for(std::chrono::milliseconds(500)); remove_work(); }
	}).detach();
}

bool restart(const std::string &args)
{
	const std::string &file = program_file();
	std::string cmd = "\"" + file + "\" " + args;
	STARTUPINFOA si{};
	si.cb = sizeof si;
	PROCESS_INFORMATION pi{};
	// (out of the job of a game's starter, which ends with this program: platform/game_starter.cpp)
	if (!CreateProcessA(file.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &si, &pi) &&
	    !CreateProcessA(file.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return true;
}

} // namespace update
