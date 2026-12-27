// The Linux build's web requests and network cards (src/net/room.cpp). The requests go through the system's libcurl,
// loaded when it is needed: a system without it plays, but finds no lobby and no address.
#include "base.h"

#include <arpa/inet.h>
#include <dlfcn.h>
#include <ifaddrs.h>
#include <net/if.h>

#include <mutex>

namespace {
struct Curl
{
	void *(*init)() = nullptr;
	int (*setopt)(void *, int, ...) = nullptr;
	int (*perform)(void *) = nullptr;
	int (*getinfo)(void *, int, ...) = nullptr;
	void (*cleanup)(void *) = nullptr;
	void *(*append)(void *, const char *) = nullptr;
	void (*free_list)(void *) = nullptr;
	bool ok = false;
	Curl()
	{
		void *h = nullptr;
		for (const char *n : {"libcurl.so.4", "libcurl-gnutls.so.4"}) if (!h) h = ::dlopen(n, RTLD_NOW | RTLD_LOCAL);
		if (!h) return;
		auto get = [&](auto &fn, const char *name) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(::dlsym(h, name)); return fn != nullptr; };
		int (*global)(long) = nullptr;
		ok = get(global, "curl_global_init") && get(init, "curl_easy_init") && get(setopt, "curl_easy_setopt") && get(perform, "curl_easy_perform") &&
		     get(getinfo, "curl_easy_getinfo") && get(cleanup, "curl_easy_cleanup") && get(append, "curl_slist_append") && get(free_list, "curl_slist_free_all") && global(3) == 0;
	}
};
// (the numbers of curl.h, part of the library's fixed interface)
constexpr int kWriteData = 10001, kUrl = 10002, kPostFields = 10015, kUserAgent = 10018, kHttpHeader = 10023, kCustomRequest = 10036, kWriteFunction = 20011,
              kLowSpeedLimit = 19, kLowSpeedTime = 20, kFailOnError = 45, kFollow = 52, kPostFieldSize = 60, kNoSignal = 99, kTimeoutMs = 155, kConnectTimeoutMs = 156, kResponseCode = 0x200002,
              kNoProgress = 43, kProgressData = 10057, kProgressFunction = 20219;
size_t take(char *data, size_t one, size_t n, void *to)
{
	auto *body = static_cast<std::string *>(to);
	body->append(data, one * n);
	return body->size() > 65536 ? 0 : one * n;
}
size_t pass_on(char *data, size_t one, size_t n, void *to)
{
	return (*static_cast<const std::function<bool(const char *, size_t)> *>(to))(data, one * n) ? one * n : 0;
}
}

static const Curl &curl() { static const Curl c; return c; }

bool midv_http(const std::string &verb, const std::string &url, const std::string &headers, const std::string &send, std::string &body, int &status)
{
	const Curl &c = curl();
	status = 0;
	void *h = c.ok ? c.init() : nullptr;
	if (!h) return false;
	void *list = nullptr;
	for (size_t at = 0; at < headers.size();)
	{
		size_t end = headers.find("\r\n", at);
		if (end == std::string::npos) end = headers.size();
		if (end > at) list = c.append(list, headers.substr(at, end - at).c_str());
		at = end + 2;
	}
	c.setopt(h, kUrl, url.c_str());
	c.setopt(h, kUserAgent, "MidVRecomp");
	c.setopt(h, kNoSignal, 1L);
	c.setopt(h, kFollow, 1L);
	c.setopt(h, kConnectTimeoutMs, 4000L);
	c.setopt(h, kTimeoutMs, 12000L);
	if (list) c.setopt(h, kHttpHeader, list);
	if (!send.empty()) { c.setopt(h, kPostFields, send.data()); c.setopt(h, kPostFieldSize, long(send.size())); }
	c.setopt(h, kCustomRequest, verb.c_str());
	c.setopt(h, kWriteFunction, take);
	c.setopt(h, kWriteData, &body);
	c.perform(h);   // (cut off at 64 KB is an answer too: what counts is the server's code)
	long code = 0;
	c.getinfo(h, kResponseCode, &code);
	c.cleanup(h);
	if (list) c.free_list(list);
	status = int(code);
	return code != 0;
}

bool midv_download(const std::string &url, const std::function<bool(const char *, size_t)> &take, int &status)
{
	const Curl &c = curl();
	status = 0;
	void *h = c.ok ? c.init() : nullptr;
	if (!h) return false;
	c.setopt(h, kUrl, url.c_str());
	c.setopt(h, kUserAgent, "MidVRecomp");
	c.setopt(h, kNoSignal, 1L);
	c.setopt(h, kFollow, 1L);
	c.setopt(h, kFailOnError, 1L);
	c.setopt(h, kConnectTimeoutMs, 6000L);
	c.setopt(h, kLowSpeedLimit, 1000L);   // (no limit for the whole: a line that gives nothing for 15 seconds is dead)
	c.setopt(h, kLowSpeedTime, 15L);
	c.setopt(h, kWriteFunction, pass_on);
	c.setopt(h, kWriteData, &take);
	const int result = c.perform(h);
	long code = 0;
	c.getinfo(h, kResponseCode, &code);
	c.cleanup(h);
	status = int(code);
	return result == 0 || (code != 0 && code != 200);
}

// an answer without an end: until `take` or `stop` ends it, or nothing has come for 80 seconds
bool midv_stream(const std::string &url, const std::function<bool(const char *, size_t)> &take, const std::atomic<bool> *stop, int &status)
{
	const Curl &c = curl();
	status = 0;
	void *h = c.ok ? c.init() : nullptr;
	if (!h) return false;
	c.setopt(h, kUrl, url.c_str());
	c.setopt(h, kUserAgent, "MidVRecomp");
	c.setopt(h, kNoSignal, 1L);
	c.setopt(h, kFailOnError, 1L);
	c.setopt(h, kConnectTimeoutMs, 6000L);
	c.setopt(h, kLowSpeedLimit, 1L);
	c.setopt(h, kLowSpeedTime, 80L);
	c.setopt(h, kNoProgress, 0L);
	c.setopt(h, kProgressFunction, +[](void *s, long long, long long, long long, long long) { return static_cast<const std::atomic<bool> *>(s)->load() ? 1 : 0; });
	c.setopt(h, kProgressData, stop);
	c.setopt(h, kWriteFunction, pass_on);
	c.setopt(h, kWriteData, &take);
	c.perform(h);
	long code = 0;
	c.getinfo(h, kResponseCode, &code);
	c.cleanup(h);
	status = int(code);
	return code != 0;
}

std::vector<std::string> midv_adapter_ips()
{
	std::vector<std::string> ips;
	ifaddrs *all = nullptr;
	if (::getifaddrs(&all) != 0) return ips;
	for (const ifaddrs *a = all; a; a = a->ifa_next)
	{
		if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || !(a->ifa_flags & IFF_UP) || (a->ifa_flags & IFF_LOOPBACK)) continue;
		// (networks inside this machine: containers and virtual machines)
		const std::string name = a->ifa_name;
		bool inside = false;
		for (const char *k : {"docker", "virbr", "veth", "br-", "vboxnet", "vmnet", "podman"}) inside |= name.rfind(k, 0) == 0;
		char text[64] = {};
		if (!inside && ::inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in *>(a->ifa_addr)->sin_addr, text, sizeof text)) ips.push_back(text);
	}
	::freeifaddrs(all);
	return ips;
}
