#include "lan_discovery.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#if _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace aoe {

namespace {

#if _WIN32
using SockFd = SOCKET;
static constexpr SockFd kInvalidSock = INVALID_SOCKET;
static void close_fd(SockFd s) { if (s != INVALID_SOCKET) closesocket(s); }
#else
using SockFd = int;
static constexpr SockFd kInvalidSock = -1;
static void close_fd(SockFd s) { if (s >= 0) ::close(s); }
#endif

static constexpr char kMagic[4] = {'D', 'O', 'A', '1'};

struct BeaconPacket {
	char magic[4];
	uint16_t tcp_port_be;
	uint16_t map_size_be;
	uint8_t human_count;
	uint8_t slot_count;
	uint8_t name_len;
	char name[48];
};

} // namespace

LanBeacon::~LanBeacon() {
	stop();
}

void LanBeacon::start(const std::string &name, uint16_t port, uint8_t humans, uint8_t slots, uint16_t map_sz) {
	stop();
	{
		std::lock_guard<std::mutex> lk(m);
		host_name = name;
		tcp_port = port;
		human_count = humans;
		slot_count = slots;
		map_size = map_sz;
	}
	running = true;
	worker = std::thread([this]() {
		SockFd s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (s == kInvalidSock)
			return;
		int yes = 1;
		setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&yes, sizeof yes);

		sockaddr_in dst{};
		dst.sin_family = AF_INET;
		dst.sin_port = htons(LAN_DISCOVERY_PORT);
		dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);

		while (running.load()) {
			BeaconPacket pkt{};
			std::memcpy(pkt.magic, kMagic, 4);
			{
				std::lock_guard<std::mutex> lk(m);
				pkt.tcp_port_be = htons(tcp_port);
				pkt.map_size_be = htons(map_size);
				pkt.human_count = human_count;
				pkt.slot_count = slot_count;
				size_t len = std::min<size_t>(host_name.size(), sizeof(pkt.name) - 1);
				pkt.name_len = (uint8_t)len;
				std::memcpy(pkt.name, host_name.data(), len);
			}
			::sendto(s, (const char*)&pkt, (int)sizeof(pkt), 0, (const sockaddr*)&dst, sizeof dst);

			for (int i = 0; i < 15 && running.load(); ++i)
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
		close_fd(s);
	});
}

void LanBeacon::update(const std::string &name, uint8_t humans, uint8_t slots, uint16_t map_sz) {
	std::lock_guard<std::mutex> lk(m);
	host_name = name;
	human_count = humans;
	slot_count = slots;
	map_size = map_sz;
}

void LanBeacon::stop() {
	running = false;
	if (worker.joinable())
		worker.join();
}

LanBrowser::~LanBrowser() {
	stop();
}

void LanBrowser::start() {
	if (running.load())
		return;
	running = true;
	worker = std::thread([this]() {
		SockFd s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (s == kInvalidSock)
			return;
		int yes = 1;
		setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof yes);
#ifdef SO_REUSEPORT
		setsockopt(s, SOL_SOCKET, SO_REUSEPORT, (const char*)&yes, sizeof yes);
#endif
		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_port = htons(LAN_DISCOVERY_PORT);
		addr.sin_addr.s_addr = htonl(INADDR_ANY);
		if (::bind(s, (const sockaddr*)&addr, sizeof addr) != 0) {
			close_fd(s);
			return;
		}

		while (running.load()) {
#if _WIN32
			WSAPOLLFD pfd{};
			pfd.fd = s;
			pfd.events = POLLRDNORM;
			int pr = WSAPoll(&pfd, 1, 250);
#else
			pollfd pfd{};
			pfd.fd = s;
			pfd.events = POLLIN;
			int pr = ::poll(&pfd, 1, 250);
#endif
			auto now = std::chrono::steady_clock::now();
			if (pr > 0) {
				BeaconPacket pkt{};
				sockaddr_in src{};
				socklen_t srclen = sizeof src;
				int n = (int)::recvfrom(s, (char*)&pkt, (int)sizeof(pkt), 0, (sockaddr*)&src, &srclen);
				if (n >= (int)sizeof(BeaconPacket) && std::memcmp(pkt.magic, kMagic, 4) == 0) {
					char ipbuf[INET_ADDRSTRLEN]{};
					if (inet_ntop(AF_INET, &src.sin_addr, ipbuf, sizeof ipbuf)) {
						uint16_t port = ntohs(pkt.tcp_port_be);
						uint16_t msz = ntohs(pkt.map_size_be);
						size_t nlen = std::min<size_t>(pkt.name_len, sizeof(pkt.name) - 1);
						std::string hname(pkt.name, nlen);
						if (hname.empty())
							hname = ipbuf;

						std::lock_guard<std::mutex> lk(m);
						bool updated = false;
						for (auto &g : games) {
							if (g.ip == ipbuf && g.tcp_port == port) {
								g.host_name = hname;
								g.human_count = pkt.human_count;
								g.slot_count = pkt.slot_count;
								g.map_size = msz;
								g.last_seen = now;
								updated = true;
								break;
							}
						}
						if (!updated) {
							LanGameInfo info;
							info.host_name = hname;
							info.ip = ipbuf;
							info.tcp_port = port;
							info.human_count = pkt.human_count;
							info.slot_count = pkt.slot_count;
							info.map_size = msz;
							info.last_seen = now;
							games.push_back(std::move(info));
						}
					}
				}
			}

			// Expire stale LAN games (>5s without beacon)
			std::lock_guard<std::mutex> lk(m);
			games.erase(std::remove_if(games.begin(), games.end(), [&](const LanGameInfo &g) {
				return std::chrono::duration_cast<std::chrono::seconds>(now - g.last_seen).count() > 5;
			}), games.end());
		}

		close_fd(s);
	});
}

void LanBrowser::stop() {
	running = false;
	if (worker.joinable())
		worker.join();
	std::lock_guard<std::mutex> lk(m);
	games.clear();
}

std::vector<LanGameInfo> LanBrowser::snapshot() const {
	std::lock_guard<std::mutex> lk(m);
	return games;
}

}
