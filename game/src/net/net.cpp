#include "net.hpp"

#include <cstdio>
#include <cassert>

#include <atomic>
#include <string>

#include <minmax.hpp>

#if _WIN32
#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>

#pragma comment(lib, "ws2_32.lib")
static int close(SOCKET sock)
{
	return ::closesocket(sock);
}
#else
#include <arpa/inet.h> // inet_pton
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
#endif

#include <tracy/Tracy.hpp>

// TODO merge common errors
// TODO localise errors

namespace aoe {

#if _WIN32
static std::string wsa_parse_error(const char *prefix="", int code=WSAGetLastError())
{
	std::string msg(prefix);

	switch (code) {
	case WSANOTINITIALISED:
		msg += "winsock not ready";
		break;
	case WSAENETDOWN:
		msg += "network subsystem error";
		break;
	case WSAEINPROGRESS:
		msg += "waiting for network to become ready";
		break;
	case WSAENOBUFS:
		msg += "out of memory";
		break;
	case WSAENOTSOCK:
		msg += "invalid socket";
		break;
	case WSAEOPNOTSUPP:
		msg += "operation not supported";
		break;
	case WSAEFAULT:
		msg += "argument address fault";
		break;
	case WSAEACCES:
		msg += "access denied";
		break;
	case WSAEADDRINUSE:
		msg += "socket address still in use";
		break;
	case WSAEADDRNOTAVAIL:
		msg += "invalid address";
		break;
	case WSAEINVAL:
		msg += "invalid state or invalid value specified";
		break;
	default:
		msg += "unknown error code " + std::to_string(code);
		break;
	}

	return msg;
}

// process and throw error message. always throws
static void wsa_generic_error(const char *prefix, int code) noexcept(false)
{
	throw std::runtime_error(wsa_parse_error(prefix, code));
}

std::atomic<unsigned> initnet(0);

void set_nonblocking(SOCKET s, bool nonbl) {
	u_long arg = !!nonbl;
	if (ioctlsocket(s, FIONBIO, &arg))
		throw std::runtime_error(wsa_parse_error());
}

Net::Net() {
	WORD version = MAKEWORD(2, 2);
	WSADATA wsa = { 0 };

	// https://docs.microsoft.com/en-us/windows/win32/api/winsock/nf-winsock-wsastartup
	int r = WSAStartup(version, &wsa);
	switch (r) {
		case WSASYSNOTREADY:
			throw std::runtime_error("tcp: winsock not ready");
		case WSAVERNOTSUPPORTED:
			throw std::runtime_error("tcp: winsock version not supported");
		case WSAEINPROGRESS:
			throw std::runtime_error("tcp: winsock blocked");
		case WSAEPROCLIM:
			throw std::runtime_error("tcp: winsock process limit reached");
		case WSAEFAULT:
			throw std::runtime_error("tcp: wsadata bogus pointer");
		default:
			if (r)
				throw std::runtime_error(std::string("tcp: winsock error code ") + std::to_string(r));
			else
				++initnet;
			break;
	}
}

Net::~Net() {
	// https://docs.microsoft.com/en-us/windows/win32/api/winsock/nf-winsock-wsacleanup
	int r = WSACleanup();

	if (r == 0) {
		--initnet;
		return;
	}

	if (r == SOCKET_ERROR)
		// https://docs.microsoft.com/en-us/windows/win32/api/winsock/nf-winsock-wsacleanup
		fprintf(stderr, "%s: %s\n", __func__, wsa_parse_error("").c_str());
	else
		fprintf(stderr, "%s: unexpected error code %d\n", __func__, r);
}

TcpSocket::TcpSocket() : s((int)INVALID_SOCKET) {
	SOCKET sock;
	// https://docs.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-socket
	if ((sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) == INVALID_SOCKET)
		throw std::runtime_error("socket failed");

	s.store(sock);
}

TcpSocket::~TcpSocket() {
	// https://docs.microsoft.com/en-us/windows/win32/api/winsock/nf-winsock-closesocket
	closesocket(s);
}

void TcpSocket::open() {
	SOCKET sock;

	if ((sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) == INVALID_SOCKET)
		throw std::runtime_error("socket failed");

	closesocket(s);
	s.store(sock);
}

void TcpSocket::close() {
	if (!closesocket((int)s))
		s = INVALID_SOCKET;
}

void TcpSocket::shutdown() {
	SOCKET fd = s.load();
	if (fd != INVALID_SOCKET)
		::shutdown(fd, SD_BOTH);
}

SOCKET TcpSocket::accept() {
	return ::accept(s, NULL, NULL);
}

SOCKET TcpSocket::accept(sockaddr &a, int &sz) {
	return ::accept(s, &a, &sz);
}

void TcpSocket::bind(const char *address, uint16_t port, bool reuse) {
	const auto sock = s.load(std::memory_order_relaxed);
	sockaddr_in dst{ 0 };

	int af = AF_INET;
	dst.sin_family = af;
	dst.sin_port = htons(port);

	if (reuse) {
		int yes = 1;
		setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (char*)&yes, sizeof yes);
	}

	int r = InetPton(af, address, &dst.sin_addr);
	if (r != 1) {
		if (r == 0)
			throw SocketError(
				std::string("tcp: InetPton: invalid address \"") + address + "\"",
				std::string("Invalid address \"") + address + "\""
			);

		if (r != -1)
			throw SocketError(
				std::string("tcp: InetPton: unexpected error code ") + std::to_string(r),
				std::string("Unexpected error for address \"") + address + "\""
			);

		throw std::runtime_error(wsa_parse_error("", r));
	}

	// https://docs.microsoft.com/en-us/windows/win32/api/winsock/nf-winsock-bind
	r = ::bind(sock, (const sockaddr*)&dst, sizeof dst);
	if (r != 0)
		throw std::runtime_error(wsa_parse_error("tcp: bind failed: "));
}

void TcpSocket::listen(int backlog) {
	if (backlog < 1)
		throw std::runtime_error("listen failed: backlog must be positive");

	SOCKET sock = s.load(std::memory_order_relaxed);
	// https://docs.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-listen
	int r = ::listen(sock, backlog);
	if (r == 0)
		return;

	if (r != SOCKET_ERROR)
		throw std::runtime_error(std::string("tcp: listen failed: unknown return code ") + std::to_string(r));

	int err = WSAGetLastError();

	switch (err) {
		case WSANOTINITIALISED:
			throw std::runtime_error("tcp: listen failed: winsock not ready");
		case WSAENETDOWN:
			throw std::runtime_error("tcp: listen failed: network subsystem error");
		case WSAEADDRINUSE:
			throw std::runtime_error("tcp: listen failed: socket address still in use");
		case WSAEINPROGRESS:
			throw std::runtime_error("tcp: listen failed: in progress");
		case WSAEINVAL:
			throw std::runtime_error("tcp: listen failed: socket not bound");
		case WSAEISCONN:
			throw std::runtime_error("tcp: listen failed: socket is connected and cannot listen");
		case WSAEMFILE:
			throw std::runtime_error("tcp: listen failed: out of socket resources");
		default:
			throw std::runtime_error(std::string("tcp: listen failed: code ") + std::to_string(err));
	}
}

void TcpSocket::set_nodelay(bool on) {
	SOCKET sock = s.load(std::memory_order_relaxed);
	if (sock == INVALID_SOCKET)
		return;
	int yes = on ? 1 : 0;
	setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char*)&yes, sizeof yes);
}

void TcpSocket::set_keepalive(bool on) {
	SOCKET sock = s.load(std::memory_order_relaxed);
	if (sock == INVALID_SOCKET)
		return;
	int yes = on ? 1 : 0;
	setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, (const char*)&yes, sizeof yes);
}

void TcpSocket::set_nosigpipe() {
#ifdef SO_NOSIGPIPE
	SOCKET sock = s.load(std::memory_order_relaxed);
	if (sock == INVALID_SOCKET)
		return;
	int yes = 1;
	setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
}

void TcpSocket::connect(const char *address, uint16_t port, unsigned timeout_ms) {
	addrinfo hints{};
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_protocol = IPPROTO_TCP;

	char port_str[16];
	snprintf(port_str, sizeof port_str, "%u", (unsigned)port);

	addrinfo *res = nullptr;
	int gai = getaddrinfo(address, port_str, &hints, &res);
	if (gai != 0 || !res) {
		throw SocketError(
			std::string("tcp: connect failed: invalid address \"") + address + "\"",
			std::string("Could not resolve host \"") + address + "\"");
	}

	int last_err = 0;
	bool connected = false;
	for (addrinfo *ai = res; ai; ai = ai->ai_next) {
		SOCKET nsock = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (nsock == INVALID_SOCKET)
			continue;

		aoe::set_nonblocking(nsock, true);
		int r = ::connect(nsock, ai->ai_addr, (int)ai->ai_addrlen);
		if (r == 0) {
			aoe::set_nonblocking(nsock, false);
			closesocket(s.load(std::memory_order_relaxed));
			s.store(nsock);
			set_nodelay(true);
			set_keepalive(true);
			set_nosigpipe();
			connected = true;
			break;
		}

		int err = WSAGetLastError();
		if (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS) {
			WSAPOLLFD pfd{};
			pfd.fd = nsock;
			pfd.events = POLLWRNORM;
			int pr = WSAPoll(&pfd, 1, (int)timeout_ms);
			if (pr > 0) {
				int so_err = 0;
				int so_len = sizeof so_err;
				if (getsockopt(nsock, SOL_SOCKET, SO_ERROR, (char*)&so_err, &so_len) == 0 && so_err == 0) {
					aoe::set_nonblocking(nsock, false);
					closesocket(s.load(std::memory_order_relaxed));
					s.store(nsock);
					set_nodelay(true);
					set_keepalive(true);
					set_nosigpipe();
					connected = true;
					break;
				}
				last_err = so_err;
			} else {
				last_err = WSAETIMEDOUT;
			}
		} else {
			last_err = err;
		}
		closesocket(nsock);
	}

	freeaddrinfo(res);
	if (connected)
		return;

	if (last_err == WSAETIMEDOUT)
		throw SocketError("tcp: connect timed out", std::string("Connection to ") + address + ":" + port_str + " timed out");
	if (last_err == WSAECONNREFUSED)
		throw SocketError("tcp: connection refused", std::string("Connection refused by ") + address + ":" + port_str);
	wsa_generic_error("tcp: connect failed: ", last_err);
}

int TcpSocket::send(const void *ptr, int len, unsigned tries) {
	int out = try_send(ptr, len, tries);

	if (out != SOCKET_ERROR && out >= 0)
		return out;

	int err = WSAGetLastError();

	switch (err) {
		case 0:
			throw std::runtime_error(std::string("tcp: send failed: unknown return code ") + std::to_string(out));
		default:
			wsa_generic_error("tcp: send failed", err);
			break;
	}

	return out;
}

int TcpSocket::recv(void *dst, int len, unsigned tries) {
	int in = try_recv(dst, len, tries);

	if (in != SOCKET_ERROR && in >= 0)
		return in;

	int err = WSAGetLastError();

	if (!err && in < 0)
		throw std::runtime_error(std::string("tcp: recv failed: unknown return code ") + std::to_string(in));

	wsa_generic_error("tcp: recv failed", err);

	return in;
}
#else
Net::Net() {}
Net::~Net() {}

void set_nonblocking(int fd, bool nonbl) {
	int flags = fcntl(fd, F_GETFL, 0);
	if (flags == -1)
		throw std::runtime_error(std::string("cannot change non-blocking mode: fcntl F_GETFL failed: ") + strerror(errno));

	flags = nonbl ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
	if (fcntl(fd, F_SETFL, flags))
		throw std::runtime_error(std::string("cannot change non-blocking mode: fcntl F_SETFL failed: ") + strerror(errno));
}

TcpSocket::TcpSocket() : s(INVALID_SOCKET) {
	int sock;

	if ((sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) == -1)
		throw std::runtime_error(std::string("socket failed: ") + strerror(errno));

	s.store(sock);

}

TcpSocket::~TcpSocket() {
	::close(s.load());
}

void TcpSocket::open() {
	int sock;

	if ((sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) == -1)
		throw std::runtime_error(std::string("socket failed: ") + strerror(errno));

	::close(s.load());
	s.store(sock);
}

void TcpSocket::close() {
	SOCKET fd = s.exchange((int)INVALID_SOCKET);
	if (fd != INVALID_SOCKET)
		::close(fd);
}

void TcpSocket::shutdown() {
	SOCKET fd = s.load();
	if (fd != INVALID_SOCKET) {
#if _WIN32
		::shutdown(fd, SD_BOTH);
#else
		::shutdown(fd, SHUT_RDWR);
#endif
	}
}

TcpSocket &TcpSocket::operator=(TcpSocket &&other) noexcept {
	if (this != &other) {
		SOCKET old = s.exchange(other.s.exchange((int)INVALID_SOCKET));
		if (old != INVALID_SOCKET)
			::close(old);
	}
	return *this;
}

int TcpSocket::accept() {
	return ::accept(s, NULL, NULL);
}

int TcpSocket::accept(sockaddr &a, int &sz) {
	socklen_t len = sz;
	int ret = ::accept(s, &a, &len);
	sz = len;
	return ret;
}

void TcpSocket::bind(const char *address, uint16_t port, bool reuse) {
	const int sock = s.load(std::memory_order_relaxed);
	sockaddr_in dst{ 0 };

	dst.sin_family = AF_INET;
	dst.sin_port = htons(port);

	if (inet_pton(AF_INET, address, &dst.sin_addr.s_addr) != 1)
		throw std::runtime_error(std::string("bind failed: invalid address"));

	// allow rebinding a port stuck in TIME_WAIT (server restart); BSD/macOS is
	// stricter than Linux here so without this rebinding the same port fails
	if (reuse) {
		int yes = 1;
		setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
	}

	int r = ::bind(sock, (const sockaddr *)&dst, sizeof dst);

	if (r == 0)
		return;

	if (r != -1)
		throw std::runtime_error(std::string("bind failed: unknown return code ") + std::to_string(r));

	int err = errno;

	if (err)
		throw std::runtime_error(std::string("bind failed: ") + strerror(err));
	else
		throw std::runtime_error(std::string("bind failed: unknown error code ") + std::to_string(err));
}

void TcpSocket::listen(int backlog) {
	if (backlog < 1)
		throw std::runtime_error("listen failed: backlog must be positive");

	const auto sock = s.load(std::memory_order_relaxed);
	int r = ::listen(sock, backlog);

	if (r == 0)
		return;

	if (r != -1)
		throw std::runtime_error(std::string("listen failed: unknown return code ") + std::to_string(r));

	int err = errno;

	if (err)
		throw std::runtime_error(std::string("listen failed: ") + strerror(err));
	else
		throw std::runtime_error(std::string("listen failed: unknown error code ") + std::to_string(err));
}

void TcpSocket::set_nodelay(bool on) {
	int sock = s.load(std::memory_order_relaxed);
	if (sock == INVALID_SOCKET)
		return;
	int yes = on ? 1 : 0;
	setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
}

void TcpSocket::set_keepalive(bool on) {
	int sock = s.load(std::memory_order_relaxed);
	if (sock == INVALID_SOCKET)
		return;
	int yes = on ? 1 : 0;
	setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, &yes, sizeof yes);
}

void TcpSocket::set_nosigpipe() {
#ifdef SO_NOSIGPIPE
	int sock = s.load(std::memory_order_relaxed);
	if (sock == INVALID_SOCKET)
		return;
	int yes = 1;
	setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
}

void TcpSocket::connect(const char *address, uint16_t port, unsigned timeout_ms) {
	addrinfo hints{};
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_protocol = IPPROTO_TCP;

	char port_str[16];
	snprintf(port_str, sizeof port_str, "%u", (unsigned)port);

	addrinfo *res = nullptr;
	int gai = getaddrinfo(address, port_str, &hints, &res);
	if (gai != 0 || !res) {
		throw SocketError(
			std::string("tcp: connect failed: invalid address \"") + address + "\"",
			std::string("Could not resolve host \"") + address + "\"");
	}

	int last_err = 0;
	bool connected = false;
	for (addrinfo *ai = res; ai; ai = ai->ai_next) {
		int nsock = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (nsock == -1)
			continue;

		aoe::set_nonblocking(nsock, true);
		int r = ::connect(nsock, ai->ai_addr, ai->ai_addrlen);
		if (r == 0) {
			aoe::set_nonblocking(nsock, false);
			::close(s.load(std::memory_order_relaxed));
			s.store(nsock);
			set_nodelay(true);
			set_keepalive(true);
			set_nosigpipe();
			connected = true;
			break;
		}

		int err = errno;
		if (err == EINPROGRESS || err == EWOULDBLOCK) {
			pollfd pfd{};
			pfd.fd = nsock;
			pfd.events = POLLOUT;
			int pr = ::poll(&pfd, 1, (int)timeout_ms);
			if (pr > 0) {
				int so_err = 0;
				socklen_t so_len = sizeof so_err;
				if (getsockopt(nsock, SOL_SOCKET, SO_ERROR, &so_err, &so_len) == 0 && so_err == 0) {
					aoe::set_nonblocking(nsock, false);
					::close(s.load(std::memory_order_relaxed));
					s.store(nsock);
					set_nodelay(true);
					set_keepalive(true);
					set_nosigpipe();
					connected = true;
					break;
				}
				last_err = so_err ? so_err : ECONNREFUSED;
			} else if (pr == 0) {
				last_err = ETIMEDOUT;
			} else {
				last_err = errno;
			}
		} else {
			last_err = err;
		}
		::close(nsock);
	}

	freeaddrinfo(res);
	if (connected)
		return;

	if (last_err == ETIMEDOUT)
		throw SocketError("tcp: connect timed out", std::string("Connection to ") + address + ":" + port_str + " timed out");
	if (last_err == ECONNREFUSED)
		throw SocketError("tcp: connection refused", std::string("Connection refused by ") + address + ":" + port_str);
	if (last_err)
		throw std::runtime_error(std::string("connect failed: ") + strerror(last_err));
	throw std::runtime_error("connect failed: unknown error");
}

int TcpSocket::send(const void *ptr, int len, unsigned tries) {
	int out = try_send(ptr, len, tries);

	if (out != -1 && out >= 0)
		return out;

	int err = errno;

	if (err == 0)
		throw std::runtime_error(std::string("send failed: unknown return code ") + std::to_string(out));
	else
		throw std::runtime_error(std::string("send failed: ") + strerror(err));
}

int TcpSocket::recv(void *dst, int len, unsigned tries) {
	int in = try_recv(dst, len, tries);

	if (in != -1 && in >= 0)
		return in;

	int err = errno;

	if (!err && in < 0)
		throw std::runtime_error(std::string("recv failed: unknown return code ") + std::to_string(in));
	else
		throw std::runtime_error(std::string("recv failed: ") + strerror(err));
}
#endif

int TcpSocket::try_send(const void *ptr, int len, unsigned tries) noexcept {
	const auto sock = s.load(std::memory_order_relaxed);
	int written = 0;
#ifdef MSG_NOSIGNAL
	const int flags = MSG_NOSIGNAL;
#else
	const int flags = 0;
#endif

	while (written < len) {
		int rem = len - written;
		int out = ::send(sock, (const char *)ptr + written, rem, flags);

		if (out <= 0) {
#if !_WIN32
			if (out < 0 && errno == EINTR)
				continue;
#endif
			if (!written)
				return out; // probably an error
			break;
		}

		written += out;

		if (tries && !--tries)
			break;
	}

	return written;
}

void TcpSocket::send_fully(const void *ptr, int len) {
	int out;

	if ((out = send(ptr, len, 0)) == len)
		return;

	if (!out)
		throw SocketClosedError("tcp: send_fully failed: connection closed");

	if (out < 0)
		out = 0;

	throw std::runtime_error(std::string("tcp: send_fully failed: ") + std::to_string(out) + (out == 1 ? " byte written out of " : " bytes written out of ") + std::to_string(len));
}

int TcpSocket::try_recv(void *dst, int len, unsigned tries) noexcept {
	const auto sock = s.load(std::memory_order_relaxed);
	int read = 0;

	while (read < len) {
		int rem = len - read;
		int in = ::recv(sock, (char *)dst + read, rem, 0);

		if (in <= 0) {
#if !_WIN32
			if (in < 0 && errno == EINTR)
				continue;
#endif
			if (!read)
				return in; // probably an error
			break;
		}

		read += in;

		if (tries && !--tries)
			break;
	}

	return read;
}

void TcpSocket::recv_fully(void *ptr, int len) {
	int in;

	if ((in = recv(ptr, len, 0)) == len)
		return;

	if (!in)
		throw SocketClosedError("tcp: recv_fully failed: connection closed");

	if (in < 0)
		in = 0;

	throw std::runtime_error(std::string("tcp: recv_fully failed: ") + std::to_string(in) + (in == 1 ? " byte read out of " : " bytes read out of ") + std::to_string(len));
}

ServerSocket::ServerSocket()
	: s(), h(INVALID_HANDLE_VALUE), port(0), events(), peers(), peer_host(INVALID_SOCKET)
	, peer_ev_lock(), data_lock(), m_pending(), m_closing(), data_in(), data_out(), recvbuf(), sendbuf()
	, running(false), step(false), poll_us(50u * 1000ull), closing(), send_pending()
	, id(), m_state(), cv_done(), in_mainloop(false)
#if !_WIN32
	, m_wake(), wake_pipe{-1, -1}
#endif
	, m_ctl(), ctl(nullptr) {}

ServerSocket::~ServerSocket() { close(); }

void ServerSocket::wake() {
#if !_WIN32
	std::lock_guard<std::mutex> lk(m_wake);
	int wfd = wake_pipe[1];
	if (wfd >= 0) {
		char b = 1;
		(void)::write(wfd, &b, 1);
	}
#endif
}

void ServerSocket::drop_peer(SOCKET sock) {
	if (sock == INVALID_SOCKET)
		return;
	{
		std::lock_guard<std::mutex> lk(m_closing);
		closing.emplace_back(sock);
	}
	wake();
}

void ServerSocket::open(const char *addr, uint16_t port, unsigned backlog) {
	ZoneScoped;
	s.bind(addr, port);
	s.listen(backlog);
}

#if _WIN32
#define EPOLL_SOCK(ev) (ev).data.sock
#else
#define EPOLL_SOCK(ev) (ev).data.fd
#endif

void ServerSocket::stop() {
	ZoneScoped;
	running = false;
	wake();

	// Never close the listening socket from another thread while mainloop() uses it;
	// wait for mainloop() to exit and close its own resources instead.
	std::unique_lock<std::mutex> lk(m_state);
	if (!in_mainloop)
		return;
	if (std::this_thread::get_id() == id.load(std::memory_order_relaxed))
		return;
	cv_done.wait(lk, [this]() { return !in_mainloop; });
}

void ServerSocket::cleanup() {
	ZoneScoped;

	std::unique_lock<std::mutex> lk(peer_ev_lock);

	for (const auto &kv : peers) {
		SOCKET ps = kv.first;
		if (ps != INVALID_SOCKET) {
			if (h != INVALID_HANDLE_VALUE)
				del_fd(ps);
			closesocket(ps);
		}
	}

	peers.clear();
	events.clear();
	peer_host = INVALID_SOCKET;

	SOCKET ls = s.s.load(std::memory_order_relaxed);
	if (ls != INVALID_SOCKET && h != INVALID_HANDLE_VALUE)
		del_fd(ls);

#if !_WIN32
	int rfd = -1;
	{
		std::lock_guard<std::mutex> wlk(m_wake);
		rfd = wake_pipe[0];
		wake_pipe[0] = -1;
		int wfd = wake_pipe[1];
		wake_pipe[1] = -1;
		if (wfd >= 0)
			::close(wfd);
	}
	if (rfd >= 0) {
		if (h != INVALID_HANDLE_VALUE)
			del_fd(rfd);
		::close(rfd);
	}
#endif

	if (h != INVALID_HANDLE_VALUE) {
		epoll_close(h);
		h = INVALID_HANDLE_VALUE;
	}

	s.close();
	lk.unlock();

	{
		std::lock_guard<std::mutex> lk2(m_ctl);
		if (ctl) {
			ctl->stopped();
			ctl = nullptr;
		}
	}

	{
		std::lock_guard<std::mutex> slk(m_state);
		running = false;
		in_mainloop = false;
	}
	cv_done.notify_all();
}

void ServerSocket::close() {
	ZoneScoped;
	stop();
	std::lock_guard<std::mutex> lk(m_state);
	if (!in_mainloop)
		s.close();
}

int ServerSocket::add_fd(SOCKET s) {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(peer_ev_lock);
	epoll_event ev{ 0 };

	events.emplace_back(ev);

	ev.events = EPOLLIN | EPOLLOUT | EPOLLRDHUP | EPOLLET;
	ev.data.fd = (int)s;

	int r = epoll_ctl(h, EPOLL_CTL_ADD, s, &ev);
#if _WIN32
	return r;
#else
	if (r) {
		perror("add_fd: epoll_ctl_add");
		fprintf(stderr, "add_fd: fd=%d\n", s);
	}
	return r;
#endif
}

int ServerSocket::del_fd(SOCKET s) {
	ZoneScoped;
	epoll_event ev{ 0 };
	ev.data.fd = (int)s;

	return epoll_ctl(h, EPOLL_CTL_DEL, s, &ev);
}

void ServerSocket::incoming() {
	ZoneScoped;

	while (1) {
		sockaddr in_addr;
		int in_len;
		SOCKET infd;
		char hbuf[NI_MAXHOST], sbuf[NI_MAXSERV];

		hbuf[0] = sbuf[0] = '\0';

		if ((infd = s.accept(in_addr, in_len = sizeof in_addr)) == INVALID_SOCKET) {
#if _WIN32
			int r = WSAGetLastError();

			if (r == WSAEINPROGRESS || r == WSAEWOULDBLOCK)
				return; // all peers have been accepted. stop

			wsa_generic_error("ssock incoming", r);
#else
			int r = errno;

			if (r == EINPROGRESS || r == EWOULDBLOCK)
				return; // all peers have been accepted. stop

			throw std::runtime_error(std::string("ssock incoming: ") + strerror(r));
#endif
		}

		if (getnameinfo(&in_addr, in_len, hbuf, sizeof hbuf, sbuf, sizeof sbuf, NI_NUMERICHOST | NI_NUMERICSERV)) {
			// force drop
			::close(infd);
			continue;
		}

		hbuf[NI_MAXHOST - 1] = sbuf[NI_MAXSERV - 1] = '\0';

		// set up peer
		printf("%s: descriptor %u: %s:%s\n", __func__, (unsigned)infd, hbuf, sbuf);
		set_nonblocking(infd);
		{
			int yes = 1;
			setsockopt(infd, IPPROTO_TCP, TCP_NODELAY, (const char*)&yes, sizeof yes);
			setsockopt(infd, SOL_SOCKET, SO_KEEPALIVE, (const char*)&yes, sizeof yes);
#ifdef SO_NOSIGPIPE
			setsockopt(infd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
		}
		if (add_fd(infd))
			throw std::runtime_error("ssock: add_fd failed");

		std::string host(hbuf);
		bool is_host = false;

		// check if peer is host (IPv4 or IPv6 loopback)
		if (peer_host == INVALID_SOCKET && (host == "127.0.0.1" || host == "::1")) {
			printf("%s: host joined at service %s\n", __func__, sbuf);
			peer_host = infd;
			is_host = true;
		}

		auto ins = peers.emplace(std::piecewise_construct, std::forward_as_tuple(infd), std::forward_as_tuple(infd, hbuf, sbuf, is_host));
		assert(ins.second);

		// now just let the controller know a new client has joined
		bool keep = false;
		{
			std::lock_guard<std::mutex> lk(m_ctl);

			if (ctl)
				keep = ctl->incoming(*this, ins.first->second);
		}

		// roll back if controller decided we need to drop the client
		if (!keep) {
			del_fd(infd);
			peers.erase(infd);
			::close(infd);

			if (is_host)
				peer_host = INVALID_SOCKET;
		}
	}
}

bool ServerSocket::io_step(int idx) {
	ZoneScoped;

	std::unique_lock<std::mutex> lk(peer_ev_lock);

	epoll_event &ev = events.at(idx);
	SOCKET s = EPOLL_SOCK(ev);

	auto it = peers.find(s);
	if (it == peers.end())
		return false;

	bool r = recv_step(it->second, s);

	lk.unlock();

	return r && send_step(s);
}

bool ServerSocket::recv_step(const Peer &p, SOCKET s) {
	ZoneScoped;

	while (1) {
		int count = ::recv(s, recvbuf.data(), recvbuf.size(), 0);
		if (count < 0) {
#if _WIN32
			int r = WSAGetLastError();

			if (r != WSAEWOULDBLOCK) {
				fprintf(stderr, "%s: recv failed: code %d\n", __func__, r);
				return false;
			}
#else
			int r = errno;

			if (r == EINTR)
				continue;
			if (r != EWOULDBLOCK) {
				fprintf(stderr, "%s: recv failed: %s\n", __func__, strerror(r));
				return false;
			}
#endif

			return true;
		}

		if (count == 0) {
			fprintf(stderr, "%s: nothing received for %s:%s\n", __func__, p.host.c_str(), p.server.c_str());
			return false; // peer send shutdown request or has closed socket
		}

		step = true;
		std::unique_lock<std::mutex> lk(data_lock);

		auto ins = data_in.try_emplace(s);
		auto it = ins.first;
		for (int i = 0; i < count; ++i)
			it->second.emplace_back(recvbuf[i]);

		std::unique_lock<std::mutex> lkctl(m_ctl);
		int processed = 0;

		while ((processed = ctl->proper_packet(*this, it->second)) > 0) {
			bool keep_alive = false;

			try {
				auto outs = data_out.try_emplace(s);
				auto out = outs.first;

				keep_alive = ctl->process_packet(*this, p, it->second, out->second, processed);
			} catch (const std::exception &e) {
				fprintf(stderr, "%s: failed to process for (%s,%s): %s\n", __func__, p.host.c_str(), p.server.c_str(), e.what());
			}

			if (!keep_alive)
				return false;
		}

		lkctl.unlock();

		// remove bytes if asked to do so
		for (; processed < 0 && !it->second.empty(); ++processed)
			it->second.pop_front();

		lk.unlock();
	}
}

bool ServerSocket::send_step(SOCKET s) {
	ZoneScoped;
	std::unique_lock<std::mutex> lk(data_lock);

	auto it = data_out.find(s);
	if (it == data_out.end())
		return true;

	auto &q = it->second;
	while (!q.empty()) {
		//printf("%s: try send %llu bytes to %d\n", __func__, (unsigned long long)q.size(), (int)s);
		int count;
		int out = (int)std::min(sendbuf.size(), q.size());

		for (int i = 0; i < out; ++i)
			sendbuf[i] = q[i];

		// s may be closed after this unlock, but this way, we give a brief moment for other threads to kick in
		lk.unlock();

#ifdef MSG_NOSIGNAL
		count = ::send(s, sendbuf.data(), out, MSG_NOSIGNAL);
#else
		count = ::send(s, sendbuf.data(), out, 0);
#endif
		if (count < 0) {
#if _WIN32
			int r = WSAGetLastError();

			if (r != WSAEWOULDBLOCK) {
				fprintf(stderr, "%s: send failed: code %d\n", __func__, r);
				return false;
			}
#else
			int r = errno;

			if (r == EINTR) {
				lk.lock();
				continue;
			}
			if (r != EWOULDBLOCK) {
				fprintf(stderr, "%s: send failed: %s\n", __func__, strerror(r));
				return false;
			}
#endif

			return true;
		}

		if (count == 0)
			return false; // peer send shutdown request or has closed socket

		step = true;
		lk.lock();
		// remove data from queue
		q.erase(q.begin(), q.begin() + count);
	}

	return true;
}

void ServerSocket::reset(ServerSocketController &ctl, unsigned recvbuf, unsigned sendbuf) {
	ZoneScoped;

	if (recvbuf < 1)
		throw std::runtime_error("recvbuf must be positive");

	if (sendbuf < 1)
		throw std::runtime_error("sendbuf must be positive");

	std::unique_lock<std::mutex> lk(peer_ev_lock, std::defer_lock), lk2(data_lock, std::defer_lock);
	std::lock(lk, lk2);

	assert(!running);
	events.clear();
	peers.clear();
	peer_host = INVALID_SOCKET;

	data_in.clear();
	data_out.clear();

	this->recvbuf.resize(recvbuf);
	this->sendbuf.resize(sendbuf);

	{
		std::lock_guard<std::mutex> clk(m_closing);
		closing.clear();
	}
	{
		std::lock_guard<std::mutex> slk(m_state);
		id = std::this_thread::get_id();
		in_mainloop = true;
		running = true;
	}

	std::lock_guard<std::mutex> lks(m_pending);
	send_pending.clear();

	std::lock_guard<std::mutex> lkctl(m_ctl);
	this->ctl = &ctl;
}

void ServerSocket::reduce_peers() {
	ZoneScoped;

	std::vector<SOCKET> to_close;
	{
		std::lock_guard<std::mutex> clk(m_closing);
		if (closing.empty())
			return;
		to_close.swap(closing);
	}

	std::unique_lock<std::mutex> plk(peer_ev_lock), dlk(data_lock), slk(m_pending);

	std::vector<Peer> dropped_peers;
	dropped_peers.reserve(to_close.size());
	for (SOCKET sock : to_close) {
		auto it = peers.find(sock);
		if (it == peers.end())
			continue;
		del_fd(sock);
		::close(sock);
		data_in.erase(sock);
		data_out.erase(sock);
		send_pending.erase(sock);
		dropped_peers.push_back(it->second);
		peers.erase(it);
	}

	const size_t want_events = peers.size() + 2;
	if (events.size() > want_events)
		events.resize(want_events);

	slk.unlock();
	dlk.unlock();
	plk.unlock();

	std::unique_lock<std::mutex> mctl(m_ctl);
	for (const Peer &dp : dropped_peers) {
		if (ctl)
			ctl->dropped(*this, dp);
	}
}

bool ServerSocket::event_step(int idx) {
	ZoneScoped;

	epoll_event *ev = &events[idx];
	//printf("events = %08X\n", ev->events);

#if !_WIN32
	if (wake_pipe[0] >= 0 && ev->data.fd == wake_pipe[0]) {
		char drain[64];
		while (::read(wake_pipe[0], drain, sizeof drain) > 0) {}
		return running.load();
	}
#endif

	if (ev->data.fd == s.s) {
		step = true;
		incoming();
	} else if (!io_step(idx)) {
		// error or done: close fd
		SOCKET s = EPOLL_SOCK(*ev);

		// if socket was host: terminate server
		if (s == peer_host)
			return false;

		// postpone closing socket to the end
		{
			std::lock_guard<std::mutex> clk(m_closing);
			closing.emplace_back(s);
		}
	}

	return true;
}

void ServerSocket::queue_out(const Peer &p, const void *ptr, int len) {
	SOCKET sock = p.sock;

	//printf("%s: %d bytes for %s:%s\n", __func__, len, p.host.c_str(), p.server.c_str());

	auto it = send_pending.find(sock);
	if (it == send_pending.end())
		it = send_pending.try_emplace(sock).first;

	std::deque<uint8_t> &out = it->second;

	const uint8_t *src = (const uint8_t*)ptr;

	for (int i = 0; i < len; ++i)
		out.emplace_back(src[i]);

	wake();
}

void ServerSocket::send(const Peer &p, const void *ptr, int len) {
	std::lock_guard<std::mutex> lk(m_pending);
	queue_out(p, ptr, len);
}

void ServerSocket::broadcast(const void *ptr, int len, bool include_host) {
	const auto id = this->id.load(std::memory_order_relaxed);

	std::unique_lock<std::mutex> lk(m_pending, std::defer_lock);
	std::unique_lock<std::mutex> plk(peer_ev_lock, std::defer_lock);

	// only lock if not ran from mainloop thread
	if (std::this_thread::get_id() != id)
		std::lock(lk, plk);
	else
		lk.lock();

	for (auto kv : peers) {
		const auto p = kv.second;

		if (!include_host && peer_host == p.sock)
			continue;

		queue_out(p, ptr, len);
	}
}

void ServerSocket::flush_queue() {
	std::vector<SOCKET> to_send;
	{
		std::unique_lock<std::mutex> lk(m_pending);

		if (send_pending.empty())
			return;

		std::unique_lock<std::mutex> dlk(data_lock);
		for (auto it = send_pending.begin(); it != send_pending.end();) {
			SOCKET sock = it->first;
			auto &q = it->second;

			// remove if nothing to send anymore
			if (q.empty()) {
				it = send_pending.erase(it);
				continue;
			}

			auto it2 = data_out.find(sock);
			std::deque<uint8_t> *q2 = nullptr;

			if (it2 == data_out.end()) {
				// no data_out item: use queue from send_pending
				q2 = &data_out.try_emplace(sock).first->second;
			} else {
				// data_out item present
				q2 = &it2->second;

				// this step is really important: if the out queue from send_step is not empty, there is no way we can guarantee that the api layer has sent a full message. so we have to wait for that queue to become depleted first.
				if (!q2->empty()) {
					++it;
					continue;
				}
			}

			// prepare to send
			std::swap(*q2, q);
			it = send_pending.erase(it);
			to_send.push_back(sock);
		}
	}

	for (SOCKET sock : to_send) {
		if (!send_step(sock))
			drop_peer(sock);
	}
}

int ServerSocket::mainloop(uint16_t port, int backlog, ServerSocketController &ctl, unsigned recvbuf, unsigned sendbuf) {
	ZoneScoped;
	reset(ctl, recvbuf, sendbuf);

	struct CleanupGuard {
		ServerSocket &self;
		explicit CleanupGuard(ServerSocket &self) : self(self) {}
		~CleanupGuard() { self.cleanup(); }
	} cleanup_guard(*this);

	s.bind("0.0.0.0", port, true);
	s.listen(backlog);

	// NOTE: on Windows, epoll(7) will call WSAStartup once
	if ((h = epoll_create1(0)) == INVALID_HANDLE_VALUE)
		return 1;

	if (add_fd(s.s))
		return 1;

#if !_WIN32
	int fds[2];
	if (::pipe(fds) == 0) {
		set_nonblocking(fds[0], true);
		set_nonblocking(fds[1], true);
		{
			std::lock_guard<std::mutex> wlk(m_wake);
			wake_pipe[0] = fds[0];
			wake_pipe[1] = fds[1];
		}
		add_fd(fds[0]);
	}
#endif

	s.set_nonblocking();
	step = false;

	if (!running.load())
		return 0;

	ctl.started();

	const int poll_ms = poll_us ? std::max(1, (int)(poll_us / 1000)) : 50;

	while (running.load()) {
		int nfds = epoll_wait(h, events.data(), events.size(), poll_ms);
		if (nfds < 0) {
#if !_WIN32
			if (errno == EINTR)
				continue;
#endif
			break;
		}

		for (int i = 0; i < nfds; ++i)
			if (!event_step(i))
				return 0;

		reduce_peers();
		flush_queue();

#if _WIN32
		unsigned long long dt = poll_us.load(std::memory_order_relaxed);

		if (!step && dt) {
			//puts("polling");
			std::this_thread::sleep_for(std::chrono::microseconds(dt));
		}
#endif
		step = false;
	}

	return 0;
}

}
