#include "nat.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <vector>

#if _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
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

static bool wait_readable(SockFd s, int timeout_ms) {
#if _WIN32
	WSAPOLLFD pfd{};
	pfd.fd = s;
	pfd.events = POLLRDNORM;
	return WSAPoll(&pfd, 1, timeout_ms) > 0 && (pfd.revents & POLLRDNORM);
#else
	pollfd pfd{};
	pfd.fd = s;
	pfd.events = POLLIN;
	return ::poll(&pfd, 1, timeout_ms) > 0 && (pfd.revents & POLLIN);
#endif
}

static bool parse_url(const std::string &url, std::string &host, uint16_t &port, std::string &path) {
	const std::string prefix = "http://";
	if (url.rfind(prefix, 0) != 0)
		return false;
	std::string rest = url.substr(prefix.size());
	size_t slash = rest.find('/');
	std::string hostport = (slash == std::string::npos) ? rest : rest.substr(0, slash);
	path = (slash == std::string::npos) ? "/" : rest.substr(slash);

	size_t colon = hostport.rfind(':');
	if (colon != std::string::npos) {
		host = hostport.substr(0, colon);
		port = (uint16_t)std::clamp(std::atoi(hostport.substr(colon + 1).c_str()), 1, 65535);
	} else {
		host = hostport;
		port = 80;
	}
	return !host.empty();
}

static std::string http_request(const std::string &host, uint16_t port, const std::string &req, int timeout_ms = 2500) {
	addrinfo hints{};
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	addrinfo *res = nullptr;
	char port_str[16];
	snprintf(port_str, sizeof port_str, "%u", (unsigned)port);
	if (getaddrinfo(host.c_str(), port_str, &hints, &res) != 0 || !res)
		return {};

	SockFd s = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
	if (s == kInvalidSock) {
		freeaddrinfo(res);
		return {};
	}

#if _WIN32
	DWORD tv = (DWORD)timeout_ms;
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
	setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof tv);
#else
	timeval tv{ timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#ifdef SO_NOSIGPIPE
	int yes = 1;
	setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
#endif

	if (::connect(s, res->ai_addr, (int)res->ai_addrlen) != 0) {
		freeaddrinfo(res);
		close_fd(s);
		return {};
	}
	freeaddrinfo(res);

	size_t sent = 0;
	while (sent < req.size()) {
		int n = (int)::send(s, req.data() + sent, (int)(req.size() - sent), 0);
		if (n <= 0) {
			close_fd(s);
			return {};
		}
		sent += (size_t)n;
	}

	std::string resp;
	char buf[2048];
	auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
	while (std::chrono::steady_clock::now() < deadline && resp.size() < 65536) {
		if (!wait_readable(s, 400))
			break;
		int n = (int)::recv(s, buf, sizeof buf, 0);
		if (n <= 0)
			break;
		resp.append(buf, (size_t)n);
	}
	close_fd(s);
	return resp;
}

static std::string extract_xml_tag(const std::string &xml, const std::string &tag) {
	std::string open = "<" + tag + ">";
	std::string close = "</" + tag + ">";
	size_t a = xml.find(open);
	if (a == std::string::npos) {
		// Try namespace-prefixed or attribute-bearing open tag
		std::string open_pfx = "<" + tag + " ";
		a = xml.find(open_pfx);
		if (a == std::string::npos)
			return {};
		a = xml.find('>', a);
		if (a == std::string::npos)
			return {};
		a += 1;
	} else {
		a += open.size();
	}
	size_t b = xml.find(close, a);
	if (b == std::string::npos)
		return {};
	return xml.substr(a, b - a);
}

static std::string find_upnp_service(const std::string &xml, std::string &out_service_type) {
	static const char *types[] = {
		"urn:schemas-upnp-org:service:WANIPConnection:2",
		"urn:schemas-upnp-org:service:WANIPConnection:1",
		"urn:schemas-upnp-org:service:WANPPPConnection:1",
	};
	for (const char *stype : types) {
		size_t pos = xml.find(stype);
		if (pos == std::string::npos)
			continue;
		size_t end_svc = xml.find("</service>", pos);
		if (end_svc == std::string::npos)
			end_svc = std::min(xml.size(), pos + 1024);
		std::string chunk = xml.substr(pos, end_svc - pos);
		std::string ctrl = extract_xml_tag(chunk, "controlURL");
		if (!ctrl.empty()) {
			out_service_type = stype;
			return ctrl;
		}
	}
	return {};
}

static std::string soap_post(
	const std::string &host,
	uint16_t port,
	const std::string &path,
	const std::string &service_type,
	const std::string &action,
	const std::string &body_xml)
{
	std::ostringstream soap;
	soap << "<?xml version=\"1.0\"?>\r\n"
		 << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
		 << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
		 << "<s:Body><u:" << action << " xmlns:u=\"" << service_type << "\">"
		 << body_xml
		 << "</u:" << action << "></s:Body></s:Envelope>";
	std::string payload = soap.str();

	std::ostringstream req;
	req << "POST " << path << " HTTP/1.1\r\n"
		<< "Host: " << host << ":" << port << "\r\n"
		<< "Content-Type: text/xml; charset=\"utf-8\"\r\n"
		<< "Content-Length: " << payload.size() << "\r\n"
		<< "SOAPACTION: \"" << service_type << "#" << action << "\"\r\n"
		<< "Connection: close\r\n\r\n"
		<< payload;

	return http_request(host, port, req.str(), 2500);
}

static std::string guess_gateway_ipv4(const std::string &local_ip) {
	// Common heuristic for NAT-PMP if we only know local_ip: a.b.c.1
	size_t dot = local_ip.rfind('.');
	if (dot == std::string::npos)
		return {};
	return local_ip.substr(0, dot + 1) + "1";
}

} // namespace

std::string get_local_ipv4() {
	// Connect a UDP socket to a public IP (no packets are sent) to ask the OS which local interface routes out.
	SockFd s = ::socket(AF_INET, SOCK_DGRAM, 0);
	if (s != kInvalidSock) {
		sockaddr_in dst{};
		dst.sin_family = AF_INET;
		dst.sin_port = htons(53);
		inet_pton(AF_INET, "1.1.1.1", &dst.sin_addr);
		if (::connect(s, (const sockaddr*)&dst, sizeof dst) == 0) {
			sockaddr_in name{};
			socklen_t namelen = sizeof name;
			if (::getsockname(s, (sockaddr*)&name, &namelen) == 0) {
				char buf[INET_ADDRSTRLEN]{};
				if (inet_ntop(AF_INET, &name.sin_addr, buf, sizeof buf) && std::strcmp(buf, "127.0.0.1") != 0 && std::strcmp(buf, "0.0.0.0") != 0) {
					close_fd(s);
					return buf;
				}
			}
		}
		close_fd(s);
	}
	return "127.0.0.1";
}

NatMapper::~NatMapper() {
	stop_and_unmap();
}

NatInfo NatMapper::snapshot() const {
	std::lock_guard<std::mutex> lk(m);
	return info;
}

void NatMapper::start_map_tcp(uint16_t port, const char *description) {
	stop_and_unmap();
	stop_flag = false;
	{
		std::lock_guard<std::mutex> lk(m);
		info = NatInfo{};
		info.status = NatStatus::probing;
		info.detail = "Opening router port via UPnP / NAT-PMP...";
	}
	std::string desc = description ? description : "Dawn of Antiquity";
	worker = std::thread([this, port, desc]() {
		if (try_upnp(port, desc.c_str()))
			return;
		if (stop_flag.load())
			return;
		if (try_natpmp(port))
			return;
		std::lock_guard<std::mutex> lk(m);
		if (info.status == NatStatus::probing) {
			info.status = NatStatus::failed;
			info.detail = "Router UPnP/NAT-PMP unavailable (manual port forward or Online Room Code recommended)";
		}
	});
}

void NatMapper::stop_and_unmap() {
	stop_flag = true;
	if (worker.joinable())
		worker.join();
	if (mapped_via_upnp) {
		unmap_upnp();
		mapped_via_upnp = false;
	}
	if (mapped_via_natpmp) {
		unmap_natpmp();
		mapped_via_natpmp = false;
	}
	std::lock_guard<std::mutex> lk(m);
	info = NatInfo{};
}

bool NatMapper::try_upnp(uint16_t port, const char *description) {
	SockFd s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s == kInvalidSock)
		return false;

	sockaddr_in mcast{};
	mcast.sin_family = AF_INET;
	mcast.sin_port = htons(1900);
	inet_pton(AF_INET, "239.255.255.250", &mcast.sin_addr);

	static const char *targets[] = {
		"urn:schemas-upnp-org:device:InternetGatewayDevice:1",
		"urn:schemas-upnp-org:device:InternetGatewayDevice:2",
		"urn:schemas-upnp-org:service:WANIPConnection:1",
	};

	for (const char *st : targets) {
		std::ostringstream ss;
		ss << "M-SEARCH * HTTP/1.1\r\n"
		   << "HOST: 239.255.255.250:1900\r\n"
		   << "MAN: \"ssdp:discover\"\r\n"
		   << "MX: 1\r\n"
		   << "ST: " << st << "\r\n\r\n";
		std::string msg = ss.str();
		::sendto(s, msg.data(), (int)msg.size(), 0, (const sockaddr*)&mcast, sizeof mcast);
	}

	std::vector<std::string> locations;
	auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1400);
	char buf[2048];
	while (!stop_flag.load() && std::chrono::steady_clock::now() < deadline) {
		if (!wait_readable(s, 250))
			continue;
		int n = (int)::recv(s, buf, sizeof(buf) - 1, 0);
		if (n <= 0)
			continue;
		buf[n] = '\0';
		std::string resp(buf, (size_t)n);
		std::istringstream lines(resp);
		std::string line;
		while (std::getline(lines, line)) {
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			std::string lower = line;
			std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
			if (lower.rfind("location:", 0) == 0) {
				std::string url = line.substr(9);
				while (!url.empty() && (url.front() == ' ' || url.front() == '\t'))
					url.erase(url.begin());
				if (!url.empty() && std::find(locations.begin(), locations.end(), url) == locations.end())
					locations.push_back(url);
			}
		}
	}
	close_fd(s);

	std::string local_ip = get_local_ipv4();
	if (local_ip == "127.0.0.1")
		return false;

	for (const std::string &loc : locations) {
		if (stop_flag.load())
			return false;
		std::string host, path;
		uint16_t hport = 80;
		if (!parse_url(loc, host, hport, path))
			continue;

		std::ostringstream get_req;
		get_req << "GET " << path << " HTTP/1.1\r\n"
				<< "Host: " << host << ":" << hport << "\r\n"
				<< "Connection: close\r\n\r\n";
		std::string xml = http_request(host, hport, get_req.str(), 2000);
		if (xml.empty())
			continue;

		std::string stype;
		std::string ctrl = find_upnp_service(xml, stype);
		if (ctrl.empty())
			continue;

		std::string ctrl_host = host;
		uint16_t ctrl_port = hport;
		std::string ctrl_path = ctrl;
		if (ctrl.rfind("http://", 0) == 0) {
			if (!parse_url(ctrl, ctrl_host, ctrl_port, ctrl_path))
				continue;
		} else if (!ctrl.empty() && ctrl[0] != '/') {
			ctrl_path = "/" + ctrl;
		}

		std::ostringstream body;
		body << "<NewRemoteHost></NewRemoteHost>"
			 << "<NewExternalPort>" << port << "</NewExternalPort>"
			 << "<NewProtocol>TCP</NewProtocol>"
			 << "<NewInternalPort>" << port << "</NewInternalPort>"
			 << "<NewInternalClient>" << local_ip << "</NewInternalClient>"
			 << "<NewEnabled>1</NewEnabled>"
			 << "<NewPortMappingDescription>" << description << "</NewPortMappingDescription>"
			 << "<NewLeaseDuration>3600</NewLeaseDuration>";

		std::string map_resp = soap_post(ctrl_host, ctrl_port, ctrl_path, stype, "AddPortMapping", body.str());
		if (map_resp.find("200 OK") == std::string::npos)
			continue;

		std::string ip_resp = soap_post(ctrl_host, ctrl_port, ctrl_path, stype, "GetExternalIPAddress", "");
		std::string ext_ip = extract_xml_tag(ip_resp, "NewExternalIPAddress");

		upnp_host = ctrl_host;
		upnp_port = ctrl_port;
		upnp_control_path = ctrl_path;
		upnp_service_type = stype;
		mapped_internal_port = port;
		mapped_via_upnp = true;

		std::lock_guard<std::mutex> lk(m);
		info.status = NatStatus::mapped_upnp;
		info.external_ip = ext_ip;
		info.external_port = port;
		info.detail = ext_ip.empty()
			? ("UPnP port " + std::to_string(port) + " mapped")
			: ("UPnP open: " + ext_ip + ":" + std::to_string(port));
		return true;
	}
	return false;
}

void NatMapper::unmap_upnp() {
	if (upnp_host.empty() || !mapped_internal_port)
		return;
	std::ostringstream body;
	body << "<NewRemoteHost></NewRemoteHost>"
		 << "<NewExternalPort>" << mapped_internal_port << "</NewExternalPort>"
		 << "<NewProtocol>TCP</NewProtocol>";
	soap_post(upnp_host, upnp_port, upnp_control_path, upnp_service_type, "DeletePortMapping", body.str());
}

bool NatMapper::try_natpmp(uint16_t port) {
	std::string local_ip = get_local_ipv4();
	std::string gw = guess_gateway_ipv4(local_ip);
	if (gw.empty())
		return false;

	SockFd s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s == kInvalidSock)
		return false;

	sockaddr_in dst{};
	dst.sin_family = AF_INET;
	dst.sin_port = htons(5351);
	if (inet_pton(AF_INET, gw.c_str(), &dst.sin_addr) != 1) {
		close_fd(s);
		return false;
	}

	// RFC 6886: Request external IP (version 0, opcode 0)
	uint8_t ext_req[2] = { 0, 0 };
	::sendto(s, (const char*)ext_req, sizeof ext_req, 0, (const sockaddr*)&dst, sizeof dst);
	std::string ext_ip;
	if (wait_readable(s, 700)) {
		uint8_t resp[16]{};
		int n = (int)::recv(s, (char*)resp, sizeof resp, 0);
		if (n >= 12 && resp[0] == 0 && resp[1] == 128 && resp[2] == 0 && resp[3] == 0) {
			char ipbuf[INET_ADDRSTRLEN]{};
			in_addr addr{};
			std::memcpy(&addr, resp + 8, 4);
			if (inet_ntop(AF_INET, &addr, ipbuf, sizeof ipbuf))
				ext_ip = ipbuf;
		}
	}

	// RFC 6886: Map TCP port (version 0, opcode 2)
	uint8_t map_req[12]{};
	map_req[0] = 0; // version
	map_req[1] = 2; // TCP
	map_req[4] = (uint8_t)(port >> 8);
	map_req[5] = (uint8_t)(port & 0xFF);
	map_req[6] = (uint8_t)(port >> 8);
	map_req[7] = (uint8_t)(port & 0xFF);
	uint32_t lifetime = 3600;
	map_req[8]  = (uint8_t)(lifetime >> 24);
	map_req[9]  = (uint8_t)(lifetime >> 16);
	map_req[10] = (uint8_t)(lifetime >> 8);
	map_req[11] = (uint8_t)(lifetime & 0xFF);

	::sendto(s, (const char*)map_req, sizeof map_req, 0, (const sockaddr*)&dst, sizeof dst);
	bool ok = false;
	uint16_t ext_port = port;
	if (wait_readable(s, 700)) {
		uint8_t resp[16]{};
		int n = (int)::recv(s, (char*)resp, sizeof resp, 0);
		if (n >= 16 && resp[0] == 0 && resp[1] == 130 && resp[2] == 0 && resp[3] == 0) {
			ext_port = (uint16_t)((resp[10] << 8) | resp[11]);
			ok = true;
		}
	}
	close_fd(s);

	if (!ok)
		return false;

	natpmp_gateway = gw;
	mapped_internal_port = port;
	mapped_via_natpmp = true;

	std::lock_guard<std::mutex> lk(m);
	info.status = NatStatus::mapped_natpmp;
	info.external_ip = ext_ip;
	info.external_port = ext_port;
	info.detail = ext_ip.empty()
		? ("NAT-PMP port " + std::to_string(ext_port) + " mapped")
		: ("NAT-PMP open: " + ext_ip + ":" + std::to_string(ext_port));
	return true;
}

void NatMapper::unmap_natpmp() {
	if (natpmp_gateway.empty() || !mapped_internal_port)
		return;
	SockFd s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s == kInvalidSock)
		return;
	sockaddr_in dst{};
	dst.sin_family = AF_INET;
	dst.sin_port = htons(5351);
	if (inet_pton(AF_INET, natpmp_gateway.c_str(), &dst.sin_addr) == 1) {
		uint8_t req[12]{};
		req[0] = 0;
		req[1] = 2; // TCP
		req[4] = (uint8_t)(mapped_internal_port >> 8);
		req[5] = (uint8_t)(mapped_internal_port & 0xFF);
		// lifetime = 0 deletes the mapping
		::sendto(s, (const char*)req, sizeof req, 0, (const sockaddr*)&dst, sizeof dst);
	}
	close_fd(s);
}

}
