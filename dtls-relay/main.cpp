#include <netinet/in.h>
#include <unistd.h>

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>

#include "hlog.h"
#include "hproto_types.h"
#include "hudpchannel.h"

#include <map>
#include <string>

static const char *kCert = "/Users/slujak/Git/wolfssl-examples/certs/server-cert.pem";
static const char *kKey = "/Users/slujak/Git/wolfssl-examples/certs/server-key.pem";

struct Session {
    HUdpChannel *channel = nullptr;
    WOLFSSL *ssl = nullptr;
    bool established = false;
};

extern "C" int dtls_relay_recv(WOLFSSL *ssl, char *buff, int sz, void *ctx)
{
    (void)ssl;
    auto *channel = static_cast<HUdpChannel *>(ctx);
    ssize_t n = channel->recv(buff, static_cast<size_t>(sz));
    if (n == -2)
        return WOLFSSL_CBIO_ERR_WANT_READ;
    if (n < 0)
        return WOLFSSL_CBIO_ERR_GENERAL;
    if (n == 0)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;
    return static_cast<int>(n);
}

extern "C" int dtls_relay_send(WOLFSSL *ssl, char *buff, int sz, void *ctx)
{
    (void)ssl;
    auto *channel = static_cast<HUdpChannel *>(ctx);
    ssize_t n = channel->write(buff, static_cast<size_t>(sz));
    if (n < 0)
        return WOLFSSL_CBIO_ERR_GENERAL;
    if (n == 0)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;
    return static_cast<int>(n);
}

static const char *ssl_reason(int err)
{
    const char *reason = wolfSSL_ERR_reason_error_string(err);
    return reason ? reason : "";
}

// Returns true when the session should be destroyed.
static bool drive(Session &session)
{
    if (!session.established) {
        int ret = wolfSSL_accept(session.ssl);
        if (ret != WOLFSSL_SUCCESS) {
            int err = wolfSSL_get_error(session.ssl, ret);
            if (err == WOLFSSL_ERROR_WANT_READ || err == WOLFSSL_ERROR_WANT_WRITE)
                return false;
            hLog() << "Handshake failed:" << err << ssl_reason(err);
            return true;
        }
        session.established = true;
        hLog() << "Handshake ok";
    }

    char buffer[4096];
    while (true) {
        int n = wolfSSL_read(session.ssl, buffer, sizeof(buffer));
        if (n <= 0) {
            int err = wolfSSL_get_error(session.ssl, n);
            if (err == WOLFSSL_ERROR_WANT_READ || err == WOLFSSL_ERROR_WANT_WRITE)
                return false;
            if (err == WOLFSSL_ERROR_ZERO_RETURN) {
                hLog() << "Peer closed";
                wolfSSL_shutdown(session.ssl);
            } else {
                hLog() << "Read failed:" << err << ssl_reason(err);
            }
            return true;
        }

        std::string text(buffer, buffer + n);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
            text.pop_back();

        std::string answer = text.empty() ? "nothing?" : "hello, " + text;
        hLog() << "got" << text << "answered" << answer;

        int wrote = wolfSSL_write(session.ssl, answer.data(), static_cast<int>(answer.size()));
        if (wrote != static_cast<int>(answer.size())) {
            int err = wolfSSL_get_error(session.ssl, wrote);
            hLog() << "Write failed:" << err << ssl_reason(err);
            return true;
        }
    }
}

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

    wolfSSL_CTX_SetIORecv(ctx, dtls_relay_recv);
    wolfSSL_CTX_SetIOSend(ctx, dtls_relay_send);

    std::map<HSocketAddress, Session> sessions;

    HUdpServer server(INADDR_ANY, 11111, [&sessions, ctx](HUdpChannel *channel) {
        WOLFSSL *ssl = wolfSSL_new(ctx);
        if (!ssl) {
            hLog() << "wolfSSL_new failed";
            channel->close();
            return;
        }

        wolfSSL_SetIOReadCtx(ssl, channel);
        wolfSSL_SetIOWriteCtx(ssl, channel);
        wolfSSL_dtls_set_using_nonblock(ssl, 1);

        sessions[channel->peer()] = {channel, ssl, false};
        hLog() << "Got new peer";

        channel->onDatagram([channel, &sessions]() {
            auto it = sessions.find(channel->peer());
            if (it == sessions.end())
                return;

            if (!drive(it->second))
                return;

            WOLFSSL *dead = it->second.ssl;
            HUdpChannel *udp = it->second.channel;
            sessions.erase(it);
            wolfSSL_free(dead);
            udp->close();
        });
    });

    if (!server.isValid())
        return 1;

    while (true)
        if (!server.processDatagram())
            break;

    for (auto &[peer, session] : sessions)
        wolfSSL_free(session.ssl);
    wolfSSL_CTX_free(ctx);
    wolfSSL_Cleanup();
}
