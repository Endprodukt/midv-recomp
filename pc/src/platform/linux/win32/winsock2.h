// Windows' sockets as the link, the rooms and the outputs use them, over Linux' own (see windows.h beside this file).
#pragma once
#include "windows.h"
#include <arpa/inet.h>
#include <cerrno>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

using SOCKET = uintptr_t;
#define INVALID_SOCKET (~SOCKET(0))
#define SOCKET_ERROR (-1)
#define SD_SEND SHUT_WR
#define SD_BOTH SHUT_RDWR
struct WSADATA { WORD wVersion; };
inline int WSAStartup(WORD, WSADATA *) { return 0; }
inline int WSACleanup() { return 0; }
// (a connection under way: Windows says "would block" for it)
inline int WSAGetLastError() { return errno == EINPROGRESS ? EWOULDBLOCK : errno; }
#define WSAEWOULDBLOCK EWOULDBLOCK
#define WSAECONNREFUSED ECONNREFUSED
#define WSAECONNRESET ECONNRESET
#define WSAECONNABORTED ECONNABORTED
#define WSAETIMEDOUT ETIMEDOUT
#define WSAEPROTOTYPE EPROTOTYPE
#define WSAEADDRINUSE EADDRINUSE
#define WSAEADDRNOTAVAIL EADDRNOTAVAIL
#define WSAEACCES EACCES
#define WSAENETUNREACH ENETUNREACH
#define WSAENETDOWN ENETDOWN
#define WSAEHOSTUNREACH EHOSTUNREACH
#define WSAENOTCONN ENOTCONN
#define WSAESHUTDOWN ESHUTDOWN
#define WSAEINVAL EINVAL
#define WSAEMSGSIZE EMSGSIZE
#define WSAENOBUFS ENOBUFS
inline int closesocket(SOCKET s) { return ::close(int(s)); }
inline int ioctlsocket(SOCKET s, long cmd, u_long *v) { int i = int(*v); const int r = ::ioctl(int(s), (unsigned long)cmd, &i); *v = u_long(i); return r; }
inline SOCKET accept(SOCKET s, sockaddr *a, int *len)
{
	socklen_t l = len ? socklen_t(*len) : 0;
	const int r = ::accept(int(s), a, len ? &l : nullptr);
	if (len) *len = int(l);
	return r < 0 ? INVALID_SOCKET : SOCKET(r);
}
inline SOCKET accept(SOCKET s, std::nullptr_t, std::nullptr_t) { const int r = ::accept(int(s), nullptr, static_cast<socklen_t *>(nullptr)); return r < 0 ? INVALID_SOCKET : SOCKET(r); }
inline int getsockname(SOCKET s, sockaddr *a, int *len) { socklen_t l = socklen_t(*len); const int r = ::getsockname(int(s), a, &l); *len = int(l); return r; }
inline int getpeername(SOCKET s, sockaddr *a, int *len) { socklen_t l = socklen_t(*len); const int r = ::getpeername(int(s), a, &l); *len = int(l); return r; }
inline int getsockopt(SOCKET s, int level, int what, char *v, int *len) { socklen_t l = socklen_t(*len); const int r = ::getsockopt(int(s), level, what, v, &l); *len = int(l); return r; }
inline int recvfrom(SOCKET s, char *b, size_t n, int flags, sockaddr *a, int *len) { socklen_t l = socklen_t(*len); const int r = int(::recvfrom(int(s), b, n, flags, a, &l)); *len = int(l); return r; }
// (Windows does not look at the first argument, Linux needs the highest number)
inline int midv_select(int, fd_set *r, fd_set *w, fd_set *e, timeval *t) { return ::select(FD_SETSIZE, r, w, e, t); }
#define select midv_select
#define IOC_VENDOR 0x18000000
#define _WSAIOW(x, y) (x | y)
inline int WSAIoctl(SOCKET, DWORD, LPVOID, DWORD, LPVOID, DWORD, DWORD *, LPVOID, LPVOID) { return 0; }   // (SIO_UDP_CONNRESET: Linux does not report it on an open socket)
