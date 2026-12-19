#include <catch2/catch_test_macros.hpp>

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>

#include <dtlschannel.h>
#include <hudpchannel.h>

#include <poll.h>

#include <memory>
#include <string>

namespace {

constexpr uint32_t kLocalhost = 0x7f000001;

bool waitReadable(int fd, int timeoutMs) {
    pollfd pfd { fd, POLLIN, 0 };
    return poll(&pfd, 1, timeoutMs) > 0 && (pfd.revents & POLLIN);
}

void pump(HUdpServer &a, HUdpServer &b, int rounds) {
    for (int i = 0; i < rounds; ++i) {
        if (waitReadable(a.sockfd(), 20))
            REQUIRE(a.processDatagram());
        if (waitReadable(b.sockfd(), 20))
            REQUIRE(b.processDatagram());
    }
}

WOLFSSL_CTX *serverCtx() {
    WOLFSSL_CTX *ctx = wolfSSL_CTX_new(wolfDTLSv1_3_server_method());
    REQUIRE(ctx != nullptr);
    REQUIRE(wolfSSL_CTX_use_certificate_file(ctx, HOTSPOT_SERVER_CERT, WOLFSSL_FILETYPE_PEM) == WOLFSSL_SUCCESS);
    REQUIRE(wolfSSL_CTX_use_PrivateKey_file(ctx, HOTSPOT_SERVER_KEY, WOLFSSL_FILETYPE_PEM) == WOLFSSL_SUCCESS);
    return ctx;
}

WOLFSSL_CTX *clientCtx(bool trustServer) {
    WOLFSSL_CTX *ctx = wolfSSL_CTX_new(wolfDTLSv1_3_method());
    REQUIRE(ctx != nullptr);
    REQUIRE(wolfSSL_CTX_use_certificate_file(ctx, HOTSPOT_SERVER_CERT, WOLFSSL_FILETYPE_PEM) == WOLFSSL_SUCCESS);
    REQUIRE(wolfSSL_CTX_use_PrivateKey_file(ctx, HOTSPOT_SERVER_KEY, WOLFSSL_FILETYPE_PEM) == WOLFSSL_SUCCESS);
    if (trustServer)
        REQUIRE(wolfSSL_CTX_load_verify_locations(ctx, HOTSPOT_SERVER_CERT, nullptr) == WOLFSSL_SUCCESS);
    return ctx;
}

struct Side {
    std::shared_ptr<HDtlsChannel> dtls;
    std::string got;
    ssize_t last = -2;
};

void arm(Side &side, HUdpChannel *udp, WOLFSSL_CTX *ctx, bool accept, bool verify) {
    side.dtls = std::make_shared<HDtlsChannel>(udp, ctx);
    side.dtls->onReadable([&side]() {
        char buf[256];
        for (;;) {
            ssize_t n = side.dtls->read(buf, sizeof(buf));
            side.last = n;
            if (n == -2)
                return;
            if (n <= 0)
                return;
            side.got.append(buf, buf + n);
        }
    });
    if (accept) {
        side.dtls->accept();
    } else {
        side.dtls->setVerifyPeer(verify);
        side.dtls->connect();
    }
}

} // namespace

TEST_CASE("dtls handshake delivers plaintext both ways", "[dtls]") {
    REQUIRE(wolfSSL_Init() == WOLFSSL_SUCCESS);
    WOLFSSL_CTX *server = serverCtx();
    WOLFSSL_CTX *client = clientCtx(true);

    Side accepted;
    Side connected;
    HUdpServer acceptor(INADDR_ANY, 0, [&](HUdpChannel *udp) {
        arm(accepted, udp, server, true, false);
    });
    HUdpServer connector(INADDR_ANY, 0, [&](HUdpChannel *udp) {
        arm(connected, udp, client, false, true);
    });
    REQUIRE(acceptor.isValid());
    REQUIRE(connector.isValid());

    HSocketAddress peer(kLocalhost, acceptor.address().port());
    connector.channelToAddress(peer);
    REQUIRE(connected.dtls);
    REQUIRE(connected.dtls->write("ping", 4) == 4);

    for (int i = 0; i < 40 && accepted.got != "ping"; ++i)
        pump(acceptor, connector, 1);
    REQUIRE(accepted.got == "ping");
    REQUIRE(accepted.dtls->write("ok", 2) == 2);

    for (int i = 0; i < 40 && connected.got != "ok"; ++i)
        pump(acceptor, connector, 1);
    REQUIRE(connected.got == "ok");

    wolfSSL_CTX_free(server);
    wolfSSL_CTX_free(client);
    wolfSSL_Cleanup();
}

TEST_CASE("dtls read returns -2 before a datagram arrives", "[dtls]") {
    REQUIRE(wolfSSL_Init() == WOLFSSL_SUCCESS);
    WOLFSSL_CTX *client = clientCtx(true);

    Side connected;
    HUdpServer acceptor(INADDR_ANY, 0, [](HUdpChannel *) {});
    HUdpServer connector(INADDR_ANY, 0, [&](HUdpChannel *udp) {
        arm(connected, udp, client, false, true);
    });
    REQUIRE(acceptor.isValid());
    REQUIRE(connector.isValid());

    connector.channelToAddress(HSocketAddress(kLocalhost, acceptor.address().port()));
    REQUIRE(connected.dtls);
    char buf[16];
    REQUIRE(connected.dtls->read(buf, sizeof(buf)) == -2);

    wolfSSL_CTX_free(client);
    wolfSSL_Cleanup();
}

TEST_CASE("dtls rejects a server certificate the client does not trust", "[dtls]") {
    REQUIRE(wolfSSL_Init() == WOLFSSL_SUCCESS);
    WOLFSSL_CTX *server = serverCtx();
    WOLFSSL_CTX *client = clientCtx(false);

    Side accepted;
    Side connected;
    HUdpServer acceptor(INADDR_ANY, 0, [&](HUdpChannel *udp) {
        arm(accepted, udp, server, true, false);
    });
    HUdpServer connector(INADDR_ANY, 0, [&](HUdpChannel *udp) {
        arm(connected, udp, client, false, true);
    });
    REQUIRE(acceptor.isValid());
    REQUIRE(connector.isValid());

    connector.channelToAddress(HSocketAddress(kLocalhost, acceptor.address().port()));
    REQUIRE(connected.dtls);
    connected.dtls->write("ping", 4);

    for (int i = 0; i < 40 && connected.last != -1 && accepted.last != -1; ++i)
        pump(acceptor, connector, 1);

    REQUIRE(connected.got.empty());
    REQUIRE(accepted.got.empty());
    REQUIRE((connected.last == -1 || accepted.last == -1));

    wolfSSL_CTX_free(server);
    wolfSSL_CTX_free(client);
    wolfSSL_Cleanup();
}

TEST_CASE("dtls queues a write until the handshake finishes", "[dtls]") {
    REQUIRE(wolfSSL_Init() == WOLFSSL_SUCCESS);
    WOLFSSL_CTX *server = serverCtx();
    WOLFSSL_CTX *client = clientCtx(true);

    Side accepted;
    Side connected;
    HUdpServer acceptor(INADDR_ANY, 0, [&](HUdpChannel *udp) {
        arm(accepted, udp, server, true, false);
    });
    HUdpServer connector(INADDR_ANY, 0, [&](HUdpChannel *udp) {
        arm(connected, udp, client, false, true);
    });
    REQUIRE(acceptor.isValid());
    REQUIRE(connector.isValid());

    connector.channelToAddress(HSocketAddress(kLocalhost, acceptor.address().port()));
    REQUIRE(connected.dtls->write("queued", 6) == 6);
    REQUIRE(accepted.got.empty());

    for (int i = 0; i < 40 && accepted.got != "queued"; ++i)
        pump(acceptor, connector, 1);
    REQUIRE(accepted.got == "queued");

    wolfSSL_CTX_free(server);
    wolfSSL_CTX_free(client);
    wolfSSL_Cleanup();
}
