#include "../../server.hpp"

#include <algorithm>
#include <except.hpp>

namespace aoe {

void NetPkg::set_chat_text(IdPoolRef ref, const std::string &s, ChatChannel ch, uint8_t sender_player) {
	PkgWriter out(*this, NetPkgType::chat_text);
	clear();
	size_t len = std::min(s.size(), MAX_CHAT_LEN);
	writef("2I2B240s", ref.first, ref.second, (uint8_t)ch, sender_player, len, s.c_str());
}

NetChatMessage NetPkg::chat_message() {
	read(NetPkgType::chat_text, "2I2B240s");
	NetChatMessage msg;
	msg.sender = IdPoolRef{ u32(0), u32(1) };
	msg.channel = (ChatChannel)u8(2);
	msg.sender_player = u8(3);
	msg.text = str(4);
	return msg;
}

std::pair<IdPoolRef, std::string> NetPkg::chat_text() {
	NetChatMessage msg = chat_message();
	return std::make_pair(msg.sender, msg.text);
}

}
