#include <netinet/in.h>
#include <unistd.h>

#include "hproto.h"
#include "hlog.h"
#include "hproto_router.h"
#include "hproto_types.h"
#include "hudpchannel.h"

static void send_redirect(HUdpChannel *chan, HSocketAddress peer) {
    RouterRedirectAnswer answer { peer };
    std::variant<std::monostate, RouterRedirectAnswer> v = answer;

    std::vector<char> buf(hproto_size(v));
    hproto_write(v, buf.data());
    chan->write(buf.data(), sizeof(buf));
}

struct SessionData {
    HUdpChannel *channel;
    bool isAwaitingPeer = false;
};

int main() {
    hLog() << "Starting hotspot relay server";

    std::map<HSocketAddress, SessionData> sessions;

    HUdpServer server(INADDR_ANY, 17171, [&sessions](HUdpChannel *channel) -> Task {
        sessions[channel->peer()] = {channel};

        hLog() << "Got new peer";

        char buffer[1500];

        while (true) {
            co_await channel->readable();
            ssize_t n = channel->read(buffer, sizeof(buffer));
            if (n < 0)
                continue;

            std::variant<std::monostate, RouterCreateWaitroomRequest> var = hproto_read<decltype(var)>(buffer);
            if (RouterCreateWaitroomRequest* req = std::get_if<RouterCreateWaitroomRequest>(&var)) {
                HUdpChannel *other = nullptr;
                for (auto& [sender, candidate] : sessions) {
                    if (sender == channel->peer()
                        || !candidate.isAwaitingPeer)
                        continue;

                    other = candidate.channel;
                    break;
                }

                if (!other) {
                    sessions[channel->peer()].isAwaitingPeer = true;
                    continue;
                }

                send_redirect(other, channel->peer());
                send_redirect(channel, other->peer());
                sessions.erase(other->peer());
                sessions.erase(channel->peer());
                other->close();
                channel->close();
                hLog() << "Redirected peers to each other";
            }
        }
    });

    if (!server.isValid())
        return 1;

    while (true)
        if (!server.processDatagram())
            break;
}
