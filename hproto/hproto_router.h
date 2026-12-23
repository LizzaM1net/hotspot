#pragma once

#include "hproto.h"
#include "hbuffer.h"
#include "hproto_types.h"

#include <vector>

struct RouterCreateWaitroomRequest {
    HSocketAddress localAddress;
};

struct RouterRedirectAnswer {
    HSocketAddress peerAddress;
    HSocketAddress observedAddress;
    std::string peerHash;
};

// Newline-separated "hash device" lines for the peers connected right now.
// Addresses are not included. Relay-only: consumed by the chat module.
struct RelayPeerList {
    std::string hashes;
};

struct LobbyConnectRequest {
    std::string peerHash;
};

struct LobbyConnectOffer {
    std::string peerHash;
};

struct LobbyConnectAccept {
    std::string peerHash;
};

struct LobbyHeartbeat {};

// laptop, desktop, or phone.
struct LobbyDevice {
    std::string kind;
};

struct RouterGreet {};

struct HotspotFile {
    std::string name;
    std::vector<char> data;
};
