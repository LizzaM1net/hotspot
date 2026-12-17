#include <netinet/in.h>
#include <unistd.h>

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>

#include "dtlschannel.h"
#include "hlog.h"
#include "hudpchannel.h"

#include <map>
#include <string>

static const char *kCert = "/Users/slujak/Git/wolfssl-examples/certs/server-cert.pem";
static const char *kKey = "/Users/slujak/Git/wolfssl-examples/certs/server-key.pem";

struct Session {
    HDtlsChannel *channel = nullptr;
    char buffer[4096] = {};
};

int main()
{
    hLog() << "Starting dtls relay";

    if (wolfSSL_Init() != WOLFSSL_SUCCESS) {
        hLog() << "wolfSSL_Init failed";
        return 1;
    }

    WOLFSSL_CTX *ctx = wolfSSL_CTX_new(wolfDTLSv1_3_server_method());
    if (!ctx) {
        hLog() << "wolfSSL_CTX_new failed";
        return 1;
    }

    if (wolfSSL_CTX_use_certificate_file(ctx, kCert, WOLFSSL_FILETYPE_PEM) != WOLFSSL_SUCCESS) {
        hLog() << "Certificate loading failed";
        return 1;
    }
    if (wolfSSL_CTX_use_PrivateKey_file(ctx, kKey, WOLFSSL_FILETYPE_PEM) != WOLFSSL_SUCCESS) {
        hLog() << "Private key loading failed";
        return 1;
    }

    std::map<HSocketAddress, Session> sessions;

    HUdpServer server(INADDR_ANY, 11111, [&sessions, ctx](HUdpChannel *udp) {
        auto *dtls = new HDtlsChannel(udp, ctx);
        auto &session = sessions[udp->peer()];
        session.channel = dtls;
        hLog() << "Got new peer";

        dtls->read(session.buffer, sizeof(session.buffer), [udp, &sessions](ssize_t n) {
            auto it = sessions.find(udp->peer());
            if (it == sessions.end())
                return;

            HDtlsChannel *channel = it->second.channel;
            if (n <= 0) {
                sessions.erase(it);
                delete channel;
                return;
            }

            std::string text(it->second.buffer, it->second.buffer + n);
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
                text.pop_back();

            std::string answer = text.empty() ? "nothing?" : "hello, " + text;
            hLog() << "got" << text << "answered" << answer;
            if (channel->write(answer.data(), answer.size()) < 0)
                hLog() << "Write failed";
        });
        dtls->accept();
    });

    if (!server.isValid())
        return 1;

    while (true)
        if (!server.processDatagram())
            break;

    for (auto &entry : sessions)
        delete entry.second.channel;
    wolfSSL_CTX_free(ctx);
    wolfSSL_Cleanup();
}
