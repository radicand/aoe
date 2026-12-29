#include "webrtc_transport.hpp"

#include "../server.hpp"
#ifdef close
#undef close
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <random>
#include <thread>

#ifdef AOE_ENABLE_WEBRTC
#include <rtc/rtc.hpp>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#endif

namespace aoe {

std::string generate_room_code() {
	static const char *words[] = {
		"STONE", "BRONZE", "IRON", "EGYPT", "GREEK", "ROMAN",
		"MINOAN", "SUMER", "SHANG", "YAMATO", "PERSIA", "SPARTA",
		"ATHENS", "THEBES", "TYRE", "BABYL", "HITTITE", "CHOSON",
	};
	std::random_device rd;
	std::mt19937 gen(rd());
	std::uniform_int_distribution<size_t> wdist(0, sizeof(words) / sizeof(words[0]) - 1);
	std::uniform_int_distribution<unsigned> ndist(1000, 9999);
	return std::string(words[wdist(gen)]) + "-" + std::to_string(ndist(gen));
}

#ifndef AOE_ENABLE_WEBRTC

struct WebRtcHost::Impl {
	WebRtcStatus st;
};

bool webrtc_p2p_supported() noexcept { return false; }

WebRtcHost::WebRtcHost() : impl(std::make_unique<Impl>()) {}
WebRtcHost::~WebRtcHost() = default;

bool WebRtcHost::start(Server &, const std::string &room_code, const WebRtcConfig &, std::string &out_err) {
	impl->st.state = WebRtcState::failed;
	impl->st.room_code = room_code;
	impl->st.detail = "WebRTC P2P not enabled in this build (build with -DENABLE_WEBRTC_P2P=ON)";
	out_err = impl->st.detail;
	return false;
}

void WebRtcHost::stop() {
	if (impl)
		impl->st = WebRtcStatus{};
}

WebRtcStatus WebRtcHost::status() const {
	return impl ? impl->st : WebRtcStatus{};
}

std::shared_ptr<IClientChannel> webrtc_dial_room(
	const std::string &,
	const WebRtcConfig &,
	std::function<void(const std::string&)>,
	std::string &out_err,
	unsigned)
{
	out_err = "Online Room Code P2P is not enabled in this build (use Direct TCP/IP or rebuild with -DENABLE_WEBRTC_P2P=ON)";
	return nullptr;
}

#else // AOE_ENABLE_WEBRTC

bool webrtc_p2p_supported() noexcept { return true; }

namespace {

static std::string normalize_code(const std::string &raw) {
	std::string out;
	for (unsigned char c : raw) {
		if (!std::isspace(c))
			out.push_back((char)std::toupper(c));
	}
	return out;
}

static std::string random_hex(size_t bytes) {
	std::vector<uint8_t> buf(bytes);
	if (RAND_bytes(buf.data(), (int)bytes) != 1) {
		std::random_device rd;
		for (auto &b : buf) b = (uint8_t)(rd() & 0xFF);
	}
	static const char hex[] = "0123456789abcdef";
	std::string out;
	out.reserve(bytes * 2);
	for (uint8_t b : buf) {
		out.push_back(hex[b >> 4]);
		out.push_back(hex[b & 0xF]);
	}
	return out;
}

static std::array<uint8_t, 32> sha256_bytes(const std::string &s) {
	std::array<uint8_t, 32> digest{};
	SHA256(reinterpret_cast<const unsigned char*>(s.data()), s.size(), digest.data());
	return digest;
}

static std::string room_topic_id(const std::string &code) {
	auto d = sha256_bytes("doa-topic-v1:" + code);
	static const char hex[] = "0123456789abcdef";
	std::string out;
	out.reserve(16);
	for (int i = 0; i < 8; ++i) {
		out.push_back(hex[d[i] >> 4]);
		out.push_back(hex[d[i] & 0xF]);
	}
	return out;
}

static std::array<uint8_t, 32> room_aes_key(const std::string &code) {
	return sha256_bytes("doa-key-v1:" + code);
}

// End-to-end AES-256-GCM encryption for signaling payloads so public brokers never see IPs/SDPs.
// Wire format: [12-byte IV][16-byte GCM tag][ciphertext]
static std::vector<uint8_t> aes_gcm_encrypt(const std::array<uint8_t, 32> &key, const std::string &plain) {
	std::vector<uint8_t> out(12 + 16 + plain.size());
	uint8_t *iv = out.data();
	uint8_t *tag = out.data() + 12;
	uint8_t *ct = out.data() + 28;

	RAND_bytes(iv, 12);

	EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
	if (!ctx) return {};

	int len = 0, total = 0;
	bool ok = EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
		&& EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1
		&& EVP_EncryptInit_ex(ctx, nullptr, nullptr, key.data(), iv) == 1
		&& EVP_EncryptUpdate(ctx, ct, &len, reinterpret_cast<const unsigned char*>(plain.data()), (int)plain.size()) == 1;
	total = len;
	if (ok) {
		ok = EVP_EncryptFinal_ex(ctx, ct + total, &len) == 1;
		total += len;
	}
	if (ok)
		ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag) == 1;

	EVP_CIPHER_CTX_free(ctx);
	if (!ok) return {};
	out.resize(28 + (size_t)total);
	return out;
}

static bool aes_gcm_decrypt(const std::array<uint8_t, 32> &key, const uint8_t *data, size_t len, std::string &out_plain) {
	if (len < 28)
		return false;
	const uint8_t *iv = data;
	const uint8_t *tag = data + 12;
	const uint8_t *ct = data + 28;
	size_t ct_len = len - 28;

	std::string plain(ct_len, '\0');
	EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
	if (!ctx) return false;

	int n = 0, total = 0;
	bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
		&& EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1
		&& EVP_DecryptInit_ex(ctx, nullptr, nullptr, key.data(), iv) == 1
		&& EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char*>(plain.data()), &n, ct, (int)ct_len) == 1;
	total = n;
	if (ok)
		ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, const_cast<uint8_t*>(tag)) == 1;
	if (ok) {
		ok = EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char*>(plain.data()) + total, &n) == 1;
		total += n;
	}
	EVP_CIPHER_CTX_free(ctx);
	if (!ok) return false;
	plain.resize((size_t)total);
	out_plain = std::move(plain);
	return true;
}

// ============================================================================
// Minimal MQTT 3.1.1 over WebSocket framing helpers (CONNECT, SUBSCRIBE, PUBLISH, PINGREQ)
// ============================================================================

static void mqtt_push_varint(std::vector<uint8_t> &buf, size_t v) {
	do {
		uint8_t b = (uint8_t)(v & 0x7F);
		v >>= 7;
		if (v > 0) b |= 0x80;
		buf.push_back(b);
	} while (v > 0);
}

static void mqtt_push_str(std::vector<uint8_t> &buf, const std::string &s) {
	uint16_t n = (uint16_t)s.size();
	buf.push_back((uint8_t)(n >> 8));
	buf.push_back((uint8_t)(n & 0xFF));
	buf.insert(buf.end(), s.begin(), s.end());
}

static rtc::binary to_rtc_binary(const std::vector<uint8_t> &v) {
	rtc::binary b(v.size());
	if (!v.empty())
		std::memcpy(b.data(), v.data(), v.size());
	return b;
}

static std::vector<uint8_t> mqtt_build_connect(const std::string &client_id) {
	std::vector<uint8_t> body;
	mqtt_push_str(body, "MQTT");
	body.push_back(4);    // protocol level 3.1.1
	body.push_back(0x02); // CleanSession
	body.push_back(0);    // keepalive hi (30s)
	body.push_back(30);   // keepalive lo
	mqtt_push_str(body, client_id);

	std::vector<uint8_t> pkt;
	pkt.push_back(0x10); // CONNECT
	mqtt_push_varint(pkt, body.size());
	pkt.insert(pkt.end(), body.begin(), body.end());
	return pkt;
}

static std::vector<uint8_t> mqtt_build_subscribe(uint16_t pid, const std::string &topic) {
	std::vector<uint8_t> body;
	body.push_back((uint8_t)(pid >> 8));
	body.push_back((uint8_t)(pid & 0xFF));
	mqtt_push_str(body, topic);
	body.push_back(0x00); // QoS 0

	std::vector<uint8_t> pkt;
	pkt.push_back(0x82); // SUBSCRIBE
	mqtt_push_varint(pkt, body.size());
	pkt.insert(pkt.end(), body.begin(), body.end());
	return pkt;
}

static std::vector<uint8_t> mqtt_build_publish(const std::string &topic, const std::vector<uint8_t> &payload) {
	std::vector<uint8_t> body;
	mqtt_push_str(body, topic);
	body.insert(body.end(), payload.begin(), payload.end());

	std::vector<uint8_t> pkt;
	pkt.push_back(0x30); // PUBLISH QoS 0
	mqtt_push_varint(pkt, body.size());
	pkt.insert(pkt.end(), body.begin(), body.end());
	return pkt;
}

static std::vector<uint8_t> mqtt_build_pingreq() {
	return { 0xC0, 0x00 };
}

struct MqttPublish {
	std::string topic;
	std::vector<uint8_t> payload;
};

static bool mqtt_parse_packets(std::vector<uint8_t> &buf, bool &out_connack, std::vector<MqttPublish> &out_pubs) {
	size_t pos = 0;
	while (pos + 2 <= buf.size()) {
		uint8_t hdr = buf[pos];
		size_t mult = 1, rem = 0, idx = pos + 1;
		bool got_len = false;
		while (idx < buf.size() && idx < pos + 5) {
			uint8_t enc = buf[idx++];
			rem += (size_t)(enc & 0x7F) * mult;
			if ((enc & 0x80) == 0) {
				got_len = true;
				break;
			}
			mult *= 128;
		}
		if (!got_len) {
			if (idx == pos + 5) {
				buf.clear();
				return false;
			}
			break;
		}
		if (idx + rem > buf.size())
			break;

		uint8_t ptype = hdr >> 4;
		if (ptype == 2 && rem >= 2) { // CONNACK
			if (buf[idx + 1] == 0)
				out_connack = true;
		} else if (ptype == 3 && rem >= 2) { // PUBLISH
			uint16_t tlen = (uint16_t)((buf[idx] << 8) | buf[idx + 1]);
			size_t tpos = idx + 2;
			if (tpos + tlen <= idx + rem) {
				MqttPublish pub;
				pub.topic.assign(reinterpret_cast<const char*>(buf.data() + tpos), tlen);
				size_t ppos = tpos + tlen;
				uint8_t qos = (hdr >> 1) & 0x03;
				if (qos > 0 && ppos + 2 <= idx + rem)
					ppos += 2; // skip packet id
				pub.payload.assign(buf.begin() + ppos, buf.begin() + idx + rem);
				out_pubs.push_back(std::move(pub));
			}
		}
		pos = idx + rem;
	}
	if (pos > 0)
		buf.erase(buf.begin(), buf.begin() + pos);
	return true;
}

static rtc::Configuration make_rtc_config(const WebRtcConfig &cfg) {
	rtc::Configuration rcfg;
	if (!cfg.stun_server.empty())
		rcfg.iceServers.emplace_back(cfg.stun_server);
	else
		rcfg.iceServers.emplace_back("stun:stun.l.google.com:19302");
	rcfg.iceServers.emplace_back("stun:stun.cloudflare.com:3478");
	if (!cfg.turn_server.empty())
		rcfg.iceServers.emplace_back(cfg.turn_server);
	return rcfg;
}

static std::string classify_connection(const std::shared_ptr<rtc::PeerConnection> &pc) {
	rtc::Candidate local, remote;
	if (pc && pc->getSelectedCandidatePair(&local, &remote)) {
		if (local.type() == rtc::Candidate::Type::Relayed || remote.type() == rtc::Candidate::Type::Relayed)
			return "Online P2P (Relayed)";
		if (local.type() == rtc::Candidate::Type::Host && remote.type() == rtc::Candidate::Type::Host)
			return "Online P2P (Direct LAN)";
		return "Online P2P (Direct NAT)";
	}
	return "Online P2P";
}

struct WebRtcChannelState {
	std::mutex m;
	std::condition_variable cv;
	std::deque<std::vector<uint8_t>> inbox;
	bool closed = false;
};

// Framed IClientChannel backed by an open rtc::DataChannel
class WebRtcClientChannel final : public IClientChannel {
	std::shared_ptr<rtc::PeerConnection> pc;
	std::shared_ptr<rtc::DataChannel> dc;
	std::shared_ptr<WebRtcChannelState> st;
	std::string lbl;

public:
	WebRtcClientChannel(std::shared_ptr<rtc::PeerConnection> pc_in, std::shared_ptr<rtc::DataChannel> dc_in,
		std::shared_ptr<WebRtcChannelState> state_in = nullptr)
		: pc(std::move(pc_in)), dc(std::move(dc_in)), st(state_in ? std::move(state_in) : std::make_shared<WebRtcChannelState>())
	{
		lbl = classify_connection(pc);
		if (!state_in) {
			auto ch_st = st;
			dc->onMessage([ch_st](rtc::message_variant data) {
				if (auto *bin = std::get_if<rtc::binary>(&data)) {
					std::vector<uint8_t> v(bin->size());
					if (!bin->empty())
						std::memcpy(v.data(), bin->data(), bin->size());
					{
						std::lock_guard<std::mutex> lk(ch_st->m);
						ch_st->inbox.push_back(std::move(v));
					}
					ch_st->cv.notify_one();
				}
			});
			dc->onClosed([ch_st]() {
				{
					std::lock_guard<std::mutex> lk(ch_st->m);
					ch_st->closed = true;
				}
				ch_st->cv.notify_all();
			});
		}
	}

	~WebRtcClientChannel() override {
		shutdown();
	}

	void send_frame(const uint8_t *data, size_t len) override {
		if (!dc || !dc->isOpen())
			throw SocketClosedError("p2p: datachannel closed");
		rtc::binary b(len);
		if (len)
			std::memcpy(b.data(), data, len);
		dc->send(std::move(b));
	}

	bool recv_frame(std::vector<uint8_t> &out) override {
		std::unique_lock<std::mutex> lk(st->m);
		st->cv.wait(lk, [&]() { return st->closed || !st->inbox.empty(); });
		if (st->inbox.empty())
			return false;
		out = std::move(st->inbox.front());
		st->inbox.pop_front();
		return true;
	}

	void shutdown() override {
		{
			std::lock_guard<std::mutex> lk(st->m);
			st->closed = true;
		}
		st->cv.notify_all();
		if (dc) {
			try { dc->resetCallbacks(); dc->close(); } catch (...) {}
		}
		if (pc) {
			try { pc->resetCallbacks(); pc->close(); } catch (...) {}
		}
	}

	std::string label() const override {
		return lbl;
	}
};

} // namespace

// ============================================================================
// Host-Side Decentralized WebRTC Bridge
// ============================================================================

struct WebRtcHost::Impl {
	Server *srv = nullptr;
	WebRtcConfig cfg;
	std::string code;
	std::string topic_id;
	std::array<uint8_t, 32> key{};

	mutable std::mutex m_status;
	WebRtcStatus st;

	std::shared_ptr<rtc::WebSocket> ws;
	std::mutex m_ws;
	std::vector<uint8_t> mqtt_buf;
	bool connack = false;
	std::condition_variable cv_ws;

	std::atomic<bool> stopping{false};
	std::thread keepalive_thread;

	struct PeerEntry {
		SOCKET synth_sock;
		std::shared_ptr<rtc::PeerConnection> pc;
		std::shared_ptr<rtc::DataChannel> dc;
		bool registered = false;
	};
	std::mutex m_peers;
	std::map<SOCKET, std::shared_ptr<PeerEntry>> peers_by_sock;
	std::map<std::string, std::shared_ptr<PeerEntry>> peers_by_cid;
	std::atomic<int> next_sock_id{1000};

	void set_status(WebRtcState s, const std::string &d) {
		std::lock_guard<std::mutex> lk(m_status);
		st.state = s;
		st.room_code = code;
		st.detail = d;
	}

	void update_peer_count() {
		unsigned n = 0;
		{
			std::lock_guard<std::mutex> lk(m_peers);
			for (const auto &kv : peers_by_sock)
				if (kv.second->registered) ++n;
		}
		std::lock_guard<std::mutex> lk(m_status);
		st.p2p_peers = n;
	}

	void handle_offer(const std::string &client_id, const std::string &sdp) {
		if (stopping.load() || !srv)
			return;

		SOCKET sock_id = (SOCKET)(-(next_sock_id.fetch_add(1)));
		auto entry = std::make_shared<PeerEntry>();
		entry->synth_sock = sock_id;

		rtc::Configuration rcfg = make_rtc_config(cfg);
		auto pc = std::make_shared<rtc::PeerConnection>(rcfg);
		entry->pc = pc;

		{
			std::lock_guard<std::mutex> lk(m_peers);
			peers_by_sock[sock_id] = entry;
			peers_by_cid[client_id] = entry;
		}

		auto sent_answer = std::make_shared<std::atomic<bool>>(false);
		pc->onGatheringStateChange([this, pc, client_id, sent_answer](rtc::PeerConnection::GatheringState gs) {
			if (gs == rtc::PeerConnection::GatheringState::Complete && !sent_answer->exchange(true)) {
				auto desc = pc->localDescription();
				if (!desc.has_value())
					return;
				std::string answer_sdp = std::string(*desc);
				auto enc = aes_gcm_encrypt(key, answer_sdp);
				if (enc.empty())
					return;
				std::string ans_topic = "doa/v1/" + topic_id + "/answer/" + client_id;
				auto pkt = mqtt_build_publish(ans_topic, enc);
				std::lock_guard<std::mutex> lk(m_ws);
				if (ws && ws->isOpen())
					ws->send(to_rtc_binary(pkt));
			}
		});

		pc->onDataChannel([this, entry, client_id](std::shared_ptr<rtc::DataChannel> dc) {
			entry->dc = dc;
			dc->onOpen([this, entry, client_id]() {
				if (stopping.load() || !srv)
					return;
				entry->registered = true;
				if (!srv->external_incoming(entry->synth_sock, "p2p-" + client_id.substr(0, 6))) {
					try { entry->dc->close(); } catch (...) {}
					return;
				}
				update_peer_count();
			});
			dc->onMessage([this, entry](rtc::message_variant data) {
				if (stopping.load() || !srv || !entry->registered)
					return;
				if (auto *bin = std::get_if<rtc::binary>(&data)) {
					if (!srv->external_recv(entry->synth_sock, reinterpret_cast<const uint8_t*>(bin->data()), bin->size())) {
						try { entry->dc->close(); } catch (...) {}
					}
				}
			});
			dc->onClosed([this, entry, client_id]() {
				bool was_reg = entry->registered;
				entry->registered = false;
				if (was_reg && srv && !stopping.load())
					srv->external_dropped(entry->synth_sock);
				{
					std::lock_guard<std::mutex> lk(m_peers);
					peers_by_sock.erase(entry->synth_sock);
					peers_by_cid.erase(client_id);
				}
				update_peer_count();
			});
		});

		try {
			pc->setRemoteDescription(rtc::Description(sdp, rtc::Description::Type::Offer));
		} catch (const std::exception &e) {
			fprintf(stderr, "webrtc host: bad offer from %s: %s\n", client_id.c_str(), e.what());
			{
				std::lock_guard<std::mutex> lk(m_peers);
				peers_by_sock.erase(sock_id);
				peers_by_cid.erase(client_id);
			}
			try { pc->close(); } catch (...) {}
		}
	}

	bool connect_broker(const std::string &url, std::string &out_err) {
		rtc::WebSocket::Configuration wcfg;
		wcfg.protocols = { "mqtt" };
		ws = std::make_shared<rtc::WebSocket>(wcfg);
		connack = false;
		mqtt_buf.clear();

		struct ConnectState {
			std::string err_str;
			bool failed = false;
		};
		auto cst = std::make_shared<ConnectState>();

		ws->onOpen([this]() {
			auto pkt = mqtt_build_connect("doa-h-" + random_hex(6));
			std::lock_guard<std::mutex> lk(m_ws);
			if (ws && ws->isOpen())
				ws->send(to_rtc_binary(pkt));
		});
		ws->onError([this, cst](std::string e) {
			{
				std::lock_guard<std::mutex> lk(m_ws);
				cst->err_str = std::move(e);
				cst->failed = true;
			}
			cv_ws.notify_all();
		});
		ws->onClosed([this, cst]() {
			{
				std::lock_guard<std::mutex> lk(m_ws);
				cst->failed = true;
			}
			cv_ws.notify_all();
		});
		ws->onMessage([this](rtc::message_variant data) {
			auto *bin = std::get_if<rtc::binary>(&data);
			if (!bin) return;
			std::vector<MqttPublish> pubs;
			bool got_ack = false;
			{
				std::lock_guard<std::mutex> lk(m_ws);
				const uint8_t *p = reinterpret_cast<const uint8_t*>(bin->data());
				mqtt_buf.insert(mqtt_buf.end(), p, p + bin->size());
				mqtt_parse_packets(mqtt_buf, got_ack, pubs);
				if (got_ack && !connack) {
					connack = true;
					std::string sub_topic = "doa/v1/" + topic_id + "/offer/+";
					auto spkt = mqtt_build_subscribe(1, sub_topic);
					if (ws && ws->isOpen())
						ws->send(to_rtc_binary(spkt));
					cv_ws.notify_all();
				}
			}
			std::string offer_pfx = "doa/v1/" + topic_id + "/offer/";
			for (const auto &pub : pubs) {
				if (pub.topic.rfind(offer_pfx, 0) != 0)
					continue;
				std::string cid = pub.topic.substr(offer_pfx.size());
				if (cid.empty())
					continue;
				std::string sdp;
				if (aes_gcm_decrypt(key, pub.payload.data(), pub.payload.size(), sdp))
					handle_offer(cid, sdp);
			}
		});

		ws->open(url);

		std::unique_lock<std::mutex> lk(m_ws);
		cv_ws.wait_for(lk, std::chrono::milliseconds(5000), [&]() { return connack || cst->failed || stopping.load(); });
		if (!connack) {
			out_err = cst->err_str.empty() ? ("Could not connect to signaling broker " + url) : cst->err_str;
			auto old_ws = std::move(ws);
			lk.unlock();
			if (old_ws) {
				try { old_ws->resetCallbacks(); old_ws->close(); } catch (...) {}
			}
			return false;
		}
		return true;
	}
};

WebRtcHost::WebRtcHost() : impl(std::make_unique<Impl>()) {}
WebRtcHost::~WebRtcHost() { stop(); }

bool WebRtcHost::start(Server &srv, const std::string &room_code, const WebRtcConfig &cfg, std::string &out_err) {
	stop();
	impl->stopping = false;
	impl->srv = &srv;
	impl->cfg = cfg;
	impl->code = normalize_code(room_code);
	impl->topic_id = room_topic_id(impl->code);
	impl->key = room_aes_key(impl->code);
	impl->set_status(WebRtcState::connecting_signaling, "Connecting to signaling network...");

	// Wire Server -> WebRTC DataChannel send & drop hooks
	srv.set_external_transport(
		[this](SOCKET sock, const uint8_t *data, size_t len) {
			std::shared_ptr<Impl::PeerEntry> entry;
			{
				std::lock_guard<std::mutex> lk(impl->m_peers);
				auto it = impl->peers_by_sock.find(sock);
				if (it != impl->peers_by_sock.end())
					entry = it->second;
			}
			if (entry && entry->dc && entry->dc->isOpen()) {
				rtc::binary b(len);
				if (len)
					std::memcpy(b.data(), data, len);
				try { entry->dc->send(std::move(b)); } catch (...) {}
			}
		},
		[this](SOCKET sock) {
			std::shared_ptr<Impl::PeerEntry> entry;
			{
				std::lock_guard<std::mutex> lk(impl->m_peers);
				auto it = impl->peers_by_sock.find(sock);
				if (it != impl->peers_by_sock.end())
					entry = it->second;
			}
			if (entry && entry->dc) {
				try { entry->dc->close(); } catch (...) {}
			}
		}
	);

	// Try primary broker, then fallback public broker
	std::vector<std::string> brokers;
	if (!cfg.signaling_broker.empty())
		brokers.push_back(cfg.signaling_broker);
	if (cfg.signaling_broker != "wss://broker.emqx.io:8084/mqtt")
		brokers.push_back("wss://broker.emqx.io:8084/mqtt");
	if (cfg.signaling_broker != "wss://broker.hivemq.com:8884/mqtt")
		brokers.push_back("wss://broker.hivemq.com:8884/mqtt");

	bool connected = false;
	for (const std::string &b : brokers) {
		if (impl->connect_broker(b, out_err)) {
			connected = true;
			break;
		}
	}

	if (!connected) {
		impl->set_status(WebRtcState::failed, out_err);
		return false;
	}

	impl->set_status(WebRtcState::listening, "Online P2P ready (share Room Code)");

	// Keep MQTT signaling WebSocket alive with periodic PINGREQ while hosting lobby
	impl->keepalive_thread = std::thread([this]() {
		while (!impl->stopping.load()) {
			for (int i = 0; i < 200 && !impl->stopping.load(); ++i)
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			if (impl->stopping.load())
				break;
			std::lock_guard<std::mutex> lk(impl->m_ws);
			if (impl->ws && impl->ws->isOpen()) {
				try { impl->ws->send(to_rtc_binary(mqtt_build_pingreq())); } catch (...) {}
			}
		}
	});

	return true;
}

void WebRtcHost::stop() {
	if (!impl)
		return;
	impl->stopping = true;
	impl->cv_ws.notify_all();
	if (impl->keepalive_thread.joinable())
		impl->keepalive_thread.join();
	std::shared_ptr<rtc::WebSocket> ws_close;
	{
		std::lock_guard<std::mutex> lk(impl->m_ws);
		ws_close = std::move(impl->ws);
	}
	if (ws_close) {
		try {
			ws_close->resetCallbacks();
			ws_close->close();
		} catch (...) {}
	}
	std::vector<std::shared_ptr<Impl::PeerEntry>> to_close;
	{
		std::lock_guard<std::mutex> lk(impl->m_peers);
		for (auto &kv : impl->peers_by_sock)
			to_close.push_back(kv.second);
		impl->peers_by_sock.clear();
		impl->peers_by_cid.clear();
	}
	for (auto &entry : to_close) {
		if (entry->dc) {
			try {
				entry->dc->resetCallbacks();
				entry->dc->close();
			} catch (...) {}
		}
		if (entry->pc) {
			try {
				entry->pc->resetCallbacks();
				entry->pc->close();
			} catch (...) {}
		}
	}
	if (impl->srv) {
		impl->srv->set_external_transport(nullptr, nullptr);
		impl->srv = nullptr;
	}
	impl->set_status(WebRtcState::idle, "");
}

WebRtcStatus WebRtcHost::status() const {
	if (!impl)
		return {};
	std::lock_guard<std::mutex> lk(impl->m_status);
	return impl->st;
}

// ============================================================================
// Client-Side Decentralized WebRTC Room Dialer
// ============================================================================

std::shared_ptr<IClientChannel> webrtc_dial_room(
	const std::string &room_code,
	const WebRtcConfig &cfg,
	std::function<void(const std::string&)> on_progress,
	std::string &out_err,
	unsigned timeout_ms)
{
	std::string code = normalize_code(room_code);
	if (code.empty()) {
		out_err = "Room code is empty";
		return nullptr;
	}
	std::string topic_id = room_topic_id(code);
	auto key = room_aes_key(code);
	std::string my_cid = random_hex(8);

	auto progress = [&](const std::string &s) {
		if (on_progress) on_progress(s);
	};

	progress("Gathering NAT / STUN candidates...");
	rtc::Configuration rcfg = make_rtc_config(cfg);
	auto pc = std::make_shared<rtc::PeerConnection>(rcfg);

	struct DialState {
		std::mutex m;
		std::condition_variable cv;
		bool ice_done = false;
		bool dc_open = false;
		bool dc_failed = false;
	};
	auto dst = std::make_shared<DialState>();
	auto ch_state = std::make_shared<WebRtcChannelState>();

	pc->onGatheringStateChange([dst](rtc::PeerConnection::GatheringState gs) {
		if (gs == rtc::PeerConnection::GatheringState::Complete) {
			{
				std::lock_guard<std::mutex> lk(dst->m);
				dst->ice_done = true;
			}
			dst->cv.notify_all();
		}
	});
	pc->onStateChange([dst](rtc::PeerConnection::State st) {
		if (st == rtc::PeerConnection::State::Failed || st == rtc::PeerConnection::State::Closed) {
			{
				std::lock_guard<std::mutex> lk(dst->m);
				dst->dc_failed = true;
			}
			dst->cv.notify_all();
		}
	});

	rtc::DataChannelInit dci;
	dci.reliability.unordered = false; // Reliable ordered channel matching TCP framing
	auto dc = pc->createDataChannel("aoe", dci);

	// Install message/close handlers BEFORE waiting for dc_open so initial lobby snapshots are never dropped.
	dc->onMessage([ch_state](rtc::message_variant data) {
		if (auto *bin = std::get_if<rtc::binary>(&data)) {
			std::vector<uint8_t> v(bin->size());
			if (!bin->empty())
				std::memcpy(v.data(), bin->data(), bin->size());
			{
				std::lock_guard<std::mutex> lk(ch_state->m);
				ch_state->inbox.push_back(std::move(v));
			}
			ch_state->cv.notify_one();
		}
	});
	dc->onClosed([ch_state, dst]() {
		{
			std::lock_guard<std::mutex> lk(ch_state->m);
			ch_state->closed = true;
		}
		ch_state->cv.notify_all();
		{
			std::lock_guard<std::mutex> lk(dst->m);
			dst->dc_failed = true;
		}
		dst->cv.notify_all();
	});
	dc->onOpen([dst]() {
		{
			std::lock_guard<std::mutex> lk(dst->m);
			dst->dc_open = true;
		}
		dst->cv.notify_all();
	});

	auto cleanup_pc = [&]() {
		try { dc->resetCallbacks(); dc->close(); } catch (...) {}
		try { pc->onStateChange(nullptr); pc->onGatheringStateChange(nullptr); pc->close(); } catch (...) {}
	};

	// Wait for full ICE candidate gathering (up to 4s)
	{
		std::unique_lock<std::mutex> lk(dst->m);
		dst->cv.wait_for(lk, std::chrono::milliseconds(4000), [&]() { return dst->ice_done; });
	}
	auto local_desc = pc->localDescription();
	if (!local_desc.has_value()) {
		out_err = "Failed to generate WebRTC offer";
		cleanup_pc();
		return nullptr;
	}
	std::string offer_sdp = std::string(*local_desc);
	auto enc_offer = aes_gcm_encrypt(key, offer_sdp);

	progress("Contacting host via decentralized signaling...");
	std::vector<std::string> brokers;
	if (!cfg.signaling_broker.empty())
		brokers.push_back(cfg.signaling_broker);
	if (cfg.signaling_broker != "wss://broker.emqx.io:8084/mqtt")
		brokers.push_back("wss://broker.emqx.io:8084/mqtt");
	if (cfg.signaling_broker != "wss://broker.hivemq.com:8884/mqtt")
		brokers.push_back("wss://broker.hivemq.com:8884/mqtt");

	std::string answer_sdp;
	std::string ans_topic = "doa/v1/" + topic_id + "/answer/" + my_cid;
	std::string off_topic = "doa/v1/" + topic_id + "/offer/" + my_cid;

	for (const std::string &broker : brokers) {
		rtc::WebSocket::Configuration wcfg;
		wcfg.protocols = { "mqtt" };
		auto ws = std::make_shared<rtc::WebSocket>(wcfg);

		struct WsState {
			std::mutex m;
			std::condition_variable cv;
			std::vector<uint8_t> mqtt_buf;
			std::string err;
			std::string answer_sdp;
			bool connack = false;
			bool ws_err = false;
			bool got_answer = false;
		};
		auto wst = std::make_shared<WsState>();

		ws->onOpen([ws, wst]() {
			auto pkt = mqtt_build_connect("doa-c-" + random_hex(6));
			std::lock_guard<std::mutex> lk(wst->m);
			if (ws->isOpen())
				ws->send(to_rtc_binary(pkt));
		});
		ws->onError([wst](std::string e) {
			{
				std::lock_guard<std::mutex> lk(wst->m);
				wst->err = std::move(e);
				wst->ws_err = true;
			}
			wst->cv.notify_all();
		});
		ws->onClosed([wst]() {
			{
				std::lock_guard<std::mutex> lk(wst->m);
				wst->ws_err = true;
			}
			wst->cv.notify_all();
		});
		ws->onMessage([ws, wst, ans_topic, off_topic, enc_offer, key](rtc::message_variant data) {
			auto *bin = std::get_if<rtc::binary>(&data);
			if (!bin) return;
			std::vector<MqttPublish> pubs;
			bool ack = false;
			{
				std::lock_guard<std::mutex> lk(wst->m);
				const uint8_t *p = reinterpret_cast<const uint8_t*>(bin->data());
				wst->mqtt_buf.insert(wst->mqtt_buf.end(), p, p + bin->size());
				mqtt_parse_packets(wst->mqtt_buf, ack, pubs);
				if (ack && !wst->connack) {
					wst->connack = true;
					auto sub = mqtt_build_subscribe(1, ans_topic);
					auto pub = mqtt_build_publish(off_topic, enc_offer);
					if (ws->isOpen()) {
						ws->send(to_rtc_binary(sub));
						ws->send(to_rtc_binary(pub));
					}
					wst->cv.notify_all();
				}
			}
			for (const auto &pub : pubs) {
				if (pub.topic != ans_topic) continue;
				std::string dec;
				if (aes_gcm_decrypt(key, pub.payload.data(), pub.payload.size(), dec)) {
					{
						std::lock_guard<std::mutex> lk(wst->m);
						wst->answer_sdp = std::move(dec);
						wst->got_answer = true;
					}
					wst->cv.notify_all();
					break;
				}
			}
		});

		ws->open(broker);

		{
			std::unique_lock<std::mutex> lk(wst->m);
			wst->cv.wait_for(lk, std::chrono::milliseconds(std::min(timeout_ms, 8000u)), [&]() {
				return wst->got_answer || wst->ws_err;
			});
		}
		try { ws->resetCallbacks(); ws->close(); } catch (...) {}

		std::lock_guard<std::mutex> lk(wst->m);
		if (wst->got_answer) {
			answer_sdp = std::move(wst->answer_sdp);
			break;
		}
		if (!wst->err.empty())
			out_err = wst->err;
	}

	if (answer_sdp.empty()) {
		out_err = "No host responded for room " + code + " (check Room Code or try Direct TCP/IP)";
		cleanup_pc();
		return nullptr;
	}

	progress("Punching through NAT router (direct P2P)...");
	try {
		pc->setRemoteDescription(rtc::Description(answer_sdp, rtc::Description::Type::Answer));
	} catch (const std::exception &e) {
		out_err = std::string("Invalid host answer: ") + e.what();
		cleanup_pc();
		return nullptr;
	}

	bool opened = false;
	{
		std::unique_lock<std::mutex> lk(dst->m);
		dst->cv.wait_for(lk, std::chrono::milliseconds(std::min(timeout_ms, 8000u)), [&]() {
			return dst->dc_open || dst->dc_failed;
		});
		opened = dst->dc_open;
	}

	if (!opened) {
		out_err = "NAT traversal timed out (strict symmetric NAT / CGNAT — configure a TURN server or use Direct TCP/IP)";
		cleanup_pc();
		return nullptr;
	}

	try { pc->onStateChange(nullptr); pc->onGatheringStateChange(nullptr); dc->onOpen(nullptr); } catch (...) {}
	return std::make_shared<WebRtcClientChannel>(pc, dc, ch_state);
}

#endif // AOE_ENABLE_WEBRTC

}
