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
    chan->write(buf.data(), buf.size());
}

struct SessionData {
    HUdpChannel *channel;
    bool isAwaitingPeer = false;
    char buffer[1500] = {};
};

int main() {
    hLog() << "Starting hotspot relay server";

    std::map<HSocketAddress, SessionData> sessions;

    HUdpServer server(INADDR_ANY, 17171, [&sessions](HUdpChannel *channel) {
        sessions[channel->peer()] = {channel};

        hLog() << "Got new peer";

        auto &session = sessions[channel->peer()];
        channel->read(session.buffer, sizeof(session.buffer), [channel, &sessions](ssize_t n) {
            auto it = sessions.find(channel->peer());
            if (it == sessions.end() || n < 0)
                return;

            auto &session = it->second;
            std::variant<std::monostate, RouterCreateWaitroomRequest> var = hproto_read<decltype(var)>(session.buffer);
            if (std::get_if<RouterCreateWaitroomRequest>(&var)) {
                HUdpChannel *other = nullptr;
                for (auto& [sender, candidate] : sessions) {
                    if (sender == channel->peer()
                        || !candidate.isAwaitingPeer)
                        continue;

                    other = candidate.channel;
                    break;
                }

                if (!other) {
                    session.isAwaitingPeer = true;
                    return;
                }

                hLog() << "sending redirect";
                send_redirect(other, channel->peer());
                send_redirect(channel, other->peer());
                sessions.erase(other->peer());
                sessions.erase(channel->peer());
                other->close();
                channel->close();
                hLog() << "Redirected peers to each other";
            }
        });
    });

    if (!server.isValid())
        return 1;

    while (true)
        if (!server.processDatagram())
            break;
}
