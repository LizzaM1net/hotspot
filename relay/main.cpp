#include <netinet/in.h>
#include <unistd.h>

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>

#include "dtlschannel.h"
#include "hlog.h"
#include "hproto.h"
#include "hproto_router.h"
#include "hproto_types.h"
#include "hudpchannel.h"

#include <map>
#include <memory>
#include <vector>

static void send_redirect(HDtlsChannel *chan, HSocketAddress peer) {
    RouterRedirectAnswer answer { peer };
    std::variant<std::monostate, RouterRedirectAnswer> v = answer;

    std::vector<char> buf(hproto_size(v));
    hproto_write(v, buf.data());
    chan->write(buf.data(), buf.size());
}

struct Session {
    std::shared_ptr<HDtlsChannel> channel;
    bool isAwaitingPeer = false;
    char buffer[1500] = {};
};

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
                if (n == -2)
                    return;

                std::shared_ptr<HDtlsChannel> channel = it->second.channel;
                if (n <= 0) {
                    sessions.erase(it);
                    channel->close();
                    return;
                }

                auto &session = it->second;
                std::variant<std::monostate, RouterCreateWaitroomRequest> var = hproto_read<decltype(var)>(session.buffer);
                if (!std::get_if<RouterCreateWaitroomRequest>(&var))
                    continue;

                std::shared_ptr<HDtlsChannel> other;
                HSocketAddress otherPeer;
                for (auto& [sender, candidate] : sessions) {
                    if (sender == udp->peer() || !candidate.isAwaitingPeer)
                        continue;
                    other = candidate.channel;
                    otherPeer = sender;
                    break;
                }

                if (!other) {
                    session.isAwaitingPeer = true;
                    continue;
                }

                hLog() << "sending redirect";
                send_redirect(other.get(), udp->peer());
                send_redirect(channel.get(), otherPeer);
                sessions.erase(otherPeer);
                sessions.erase(udp->peer());
                other->close();
                channel->close();
                hLog() << "Redirected peers to each other";
                return;
            }
        });
        dtls->accept();
    });

    if (!server.isValid())
        return 1;

    while (true)
        if (!server.processDatagram())
            break;

    for (auto &entry : sessions)
        if (entry.second.channel)
            entry.second.channel->close();
    sessions.clear();
    wolfSSL_CTX_free(ctx);
    wolfSSL_Cleanup();
}
