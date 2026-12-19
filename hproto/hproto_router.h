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

// Newline-separated SHA-256 hashes of the peers connected right now.
// Addresses are not included.
struct LobbyPeerList {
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

struct RouterGreet {};

struct HotspotFile {
    std::string name;
    std::vector<char> data;
};
