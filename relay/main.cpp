#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>

#include "dtlschannel.h"
#include "hlog.h"
#include "hproto.h"
#include "hproto_router.h"
#include "hproto_types.h"
#include "hudpchannel.h"

#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

int acceptAnyCertificate(int, WOLFSSL_X509_STORE_CTX *)
{
    return 1;
}

void sendVariant(HDtlsChannel *channel, const auto &message)
{
    std::variant<std::monostate, std::decay_t<decltype(message)>> packet = message;
    std::vector<char> buf(hproto_size(packet));
    hproto_write(packet, buf.data());
    channel->write(buf.data(), buf.size());
}

struct Session {
    std::shared_ptr<HDtlsChannel> channel;
    std::string keyHash;
    std::string device;
    std::string requestedPeer;
    bool ready = false;
    std::chrono::steady_clock::time_point seen = std::chrono::steady_clock::now();
    char buffer[8192] = {};
};

Session *sessionByHash(std::map<HSocketAddress, Session> &sessions, const std::string &hash)
{
    for (auto &entry : sessions) {
        if (entry.second.ready && entry.second.keyHash == hash)
            return &entry.second;
    }
    return nullptr;
}

HSocketAddress addressByHash(std::map<HSocketAddress, Session> &sessions, const std::string &hash)
{
    for (auto &entry : sessions) {
        if (entry.second.ready && entry.second.keyHash == hash)
            return entry.first;
    }
    return {};
}

void broadcastPeerLists(std::map<HSocketAddress, Session> &sessions)
{
    for (auto &recipient : sessions) {
        if (!recipient.second.ready || !recipient.second.channel)
            continue;

        std::string hashes;
        for (auto &peer : sessions) {
            if (!peer.second.ready || peer.second.keyHash == recipient.second.keyHash)
                continue;
            if (!hashes.empty())
                hashes.push_back('\n');
            hashes += peer.second.keyHash;
            hashes.push_back(' ');
            hashes += peer.second.device.empty() ? "desktop" : peer.second.device;
        }
        sendVariant(recipient.second.channel.get(), LobbyPeerList{hashes});
    }
}

void redirectPair(std::map<HSocketAddress, Session> &sessions, const std::string &leftHash, const std::string &rightHash)
{
    Session *left = sessionByHash(sessions, leftHash);
    Session *right = sessionByHash(sessions, rightHash);
    if (!left || !right || !left->channel || !right->channel)
        return;

    HSocketAddress leftAddress = addressByHash(sessions, leftHash);
    HSocketAddress rightAddress = addressByHash(sessions, rightHash);
    // Addresses leave the relay only after both peers have agreed to talk.
    sendVariant(left->channel.get(), RouterRedirectAnswer{rightAddress, leftAddress, rightHash});
    sendVariant(right->channel.get(), RouterRedirectAnswer{leftAddress, rightAddress, leftHash});
    left->requestedPeer.clear();
    right->requestedPeer.clear();
    hLog() << "Redirected" << leftHash << rightHash;
}

} // namespace

int main() {
    hLog() << "Starting hotspot relay server";

    if (wolfSSL_Init() != WOLFSSL_SUCCESS) {
        hLog() << "wolfSSL_Init failed";
        return 1;
    }

    WOLFSSL_CTX *ctx = wolfSSL_CTX_new(wolfDTLSv1_3_server_method());
    if (!ctx) {
        hLog() << "wolfSSL_CTX_new failed";
        return 1;
    }
    if (wolfSSL_CTX_use_certificate_file(ctx, HOTSPOT_SERVER_CERT, WOLFSSL_FILETYPE_PEM) != WOLFSSL_SUCCESS) {
        hLog() << "Certificate loading failed";
        return 1;
    }
    if (wolfSSL_CTX_use_PrivateKey_file(ctx, HOTSPOT_SERVER_KEY, WOLFSSL_FILETYPE_PEM) != WOLFSSL_SUCCESS) {
        hLog() << "Private key loading failed";
        return 1;
    }
    // Clients present ephemeral certificates so the lobby can identify them by hash.
    wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_PEER, acceptAnyCertificate);

    std::map<HSocketAddress, Session> sessions;

    HUdpServer server(INADDR_ANY, 17171, [&sessions, ctx](HUdpChannel *udp) {
        auto dtls = std::make_shared<HDtlsChannel>(udp, ctx);
        auto &session = sessions[udp->peer()];
        session.channel = dtls;
        hLog() << "Got new peer";

        dtls->onReadable([udp, &sessions, dtls]() {
            for (;;) {
                auto it = sessions.find(udp->peer());
                if (it == sessions.end())
                    return;

                ssize_t n = dtls->read(it->second.buffer, sizeof(it->second.buffer));
                it->second.seen = std::chrono::steady_clock::now();
                if (!it->second.ready && dtls->established()) {
                    it->second.keyHash = dtls->peerCertificateHash();
                    it->second.ready = !it->second.keyHash.empty();
                    if (it->second.ready) {
                        hLog() << "Lobby peer" << it->second.keyHash;
                        broadcastPeerLists(sessions);
                    }
                }
                if (n == -2)
                    return;

                std::shared_ptr<HDtlsChannel> channel = it->second.channel;
                if (n <= 0) {
                    std::string gone = it->second.keyHash;
                    sessions.erase(it);
                    channel->close();
                    for (auto &entry : sessions) {
                        if (entry.second.requestedPeer == gone)
                            entry.second.requestedPeer.clear();
                    }
                    broadcastPeerLists(sessions);
                    return;
                }

                auto &session = it->second;
                std::variant<std::monostate, LobbyConnectRequest, LobbyConnectAccept, LobbyHeartbeat, LobbyDevice> var =
                    hproto_read<decltype(var)>(session.buffer);
                if (std::holds_alternative<LobbyHeartbeat>(var))
                    continue;

                if (auto *announced = std::get_if<LobbyDevice>(&var)) {
                    if (!announced->kind.empty() && session.device != announced->kind) {
                        session.device = announced->kind;
                        broadcastPeerLists(sessions);
                    }
                    continue;
                }

                if (auto *request = std::get_if<LobbyConnectRequest>(&var)) {
                    Session *target = sessionByHash(sessions, request->peerHash);
                    if (!target || request->peerHash == session.keyHash)
                        continue;

                    session.requestedPeer = request->peerHash;
                    if (target->requestedPeer == session.keyHash) {
                        redirectPair(sessions, session.keyHash, target->keyHash);
                        continue;
                    }

                    sendVariant(target->channel.get(), LobbyConnectOffer{session.keyHash});
                    hLog() << "Connect offer" << session.keyHash << request->peerHash;
                    continue;
                }

                if (auto *accept = std::get_if<LobbyConnectAccept>(&var)) {
                    Session *initiator = sessionByHash(sessions, accept->peerHash);
                    if (!initiator || initiator->requestedPeer != session.keyHash)
                        continue;
                    redirectPair(sessions, initiator->keyHash, session.keyHash);
                }
            }
        });
        dtls->accept();
    });

    if (!server.isValid())
        return 1;

    timeval timeout { 1, 0 };
    setsockopt(server.sockfd(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    while (true) {
        if (!server.processDatagram())
            break;

        const auto now = std::chrono::steady_clock::now();
        bool dropped = false;
        for (auto it = sessions.begin(); it != sessions.end();) {
            if (now - it->second.seen <= std::chrono::seconds(5)) {
                ++it;
                continue;
            }
            std::string gone = it->second.keyHash;
            if (it->second.channel)
                it->second.channel->close();
            it = sessions.erase(it);
            for (auto &entry : sessions) {
                if (entry.second.requestedPeer == gone)
                    entry.second.requestedPeer.clear();
            }
            dropped = true;
        }
        if (dropped)
            broadcastPeerLists(sessions);
    }

    for (auto &entry : sessions)
        if (entry.second.channel)
            entry.second.channel->close();
    sessions.clear();
    wolfSSL_CTX_free(ctx);
    wolfSSL_Cleanup();
}
