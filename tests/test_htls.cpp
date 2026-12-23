#include <catch2/catch_test_macros.hpp>

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>

#include <htcpchannel.h>
#include <htlschannel.h>
#include <hsocket.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

int acceptAnyCertificate(int, WOLFSSL_X509_STORE_CTX *)
{
    return 1;
}

WOLFSSL_CTX *serverCtx() {
    WOLFSSL_CTX *ctx = wolfSSL_CTX_new(wolfTLSv1_3_server_method());
    REQUIRE(ctx != nullptr);
    REQUIRE(wolfSSL_CTX_use_certificate_file(ctx, HOTSPOT_SERVER_CERT, WOLFSSL_FILETYPE_PEM) == WOLFSSL_SUCCESS);
    REQUIRE(wolfSSL_CTX_use_PrivateKey_file(ctx, HOTSPOT_SERVER_KEY, WOLFSSL_FILETYPE_PEM) == WOLFSSL_SUCCESS);
    wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_PEER, acceptAnyCertificate);
    return ctx;
}

WOLFSSL_CTX *clientCtx() {
    WOLFSSL_CTX *ctx = wolfSSL_CTX_new(wolfTLSv1_3_method());
    REQUIRE(ctx != nullptr);
    REQUIRE(wolfSSL_CTX_use_certificate_file(ctx, HOTSPOT_SERVER_CERT, WOLFSSL_FILETYPE_PEM) == WOLFSSL_SUCCESS);
    REQUIRE(wolfSSL_CTX_use_PrivateKey_file(ctx, HOTSPOT_SERVER_KEY, WOLFSSL_FILETYPE_PEM) == WOLFSSL_SUCCESS);
    REQUIRE(wolfSSL_CTX_load_verify_locations(ctx, HOTSPOT_SERVER_CERT, nullptr) == WOLFSSL_SUCCESS);
    return ctx;
}

struct Side {
    std::shared_ptr<HTcpChannel> tcp;
    std::shared_ptr<HTlsChannel> tls;
    std::vector<std::string> frames;
};

void drain(Side &side) {
    char buf[8192];
    for (;;) {
        const ssize_t n = side.tls->read(buf, sizeof(buf));
        if (n == -2)
            return;
        REQUIRE(n > 0);
        side.frames.emplace_back(buf, buf + static_cast<size_t>(n));
    }
}

void pump(Side &accepted, Side &connected, int rounds) {
    for (int i = 0; i < rounds; ++i) {
        if (accepted.tcp && hsocket_wait_readable(accepted.tcp->fd(), 5)) {
            accepted.tcp->notifyReadable();
            if (accepted.tls->established())
                drain(accepted);
        }
        if (connected.tcp && hsocket_wait_readable(connected.tcp->fd(), 5)) {
            connected.tcp->notifyReadable();
            if (connected.tls->established())
                drain(connected);
        }
    }
}

void pumpUntilEstablished(Side &accepted, Side &connected) {
    for (int i = 0; i < 100 && !(accepted.tls->established() && connected.tls->established()); ++i)
        pump(accepted, connected, 1);
    REQUIRE(accepted.tls->established());
    REQUIRE(connected.tls->established());
    REQUIRE(accepted.tls->peerCertificateHash() == connected.tls->peerCertificateHash());
}

void bringUp(Side &accepted, Side &connected, HTcpServer &acceptor,
             WOLFSSL_CTX *server, WOLFSSL_CTX *client) {
    const HSocketAddress listenAddr = acceptor.address();

    std::shared_ptr<HTcpChannel> incoming;
    auto acceptOne = [&]() -> bool {
        incoming = acceptor.accept([](HTcpChannel *) {});
        if (!incoming)
            return false;
        accepted.tcp = incoming;
        accepted.tls = std::make_shared<HTlsChannel>(incoming.get(), server);
        accepted.tls->accept();
        accepted.tls->onReadable([&accepted]() { drain(accepted); });
        return true;
    };

    std::shared_ptr<HTcpChannel> outgoing = htcp_connect("127.0.0.1", listenAddr.port());
    REQUIRE(outgoing != nullptr);
    connected.tcp = outgoing;
    REQUIRE(hsocket_wait_readable(acceptor.sockfd(), 50));
    REQUIRE(acceptOne());

    connected.tls = std::make_shared<HTlsChannel>(outgoing.get(), client);
    connected.tls->setVerifyPeer(true);
    connected.tls->connect();
    connected.tls->onReadable([&connected]() { drain(connected); });

    pumpUntilEstablished(accepted, connected);
}

} // namespace

TEST_CASE("tls handshake delivers framed messages both ways", "[htls]") {
    REQUIRE(wolfSSL_Init() == WOLFSSL_SUCCESS);
    WOLFSSL_CTX *server = serverCtx();
    WOLFSSL_CTX *client = clientCtx();

    Side accepted;
    Side connected;
    HTcpServer acceptor(INADDR_ANY, 0);
    REQUIRE(acceptor.isValid());

    bringUp(accepted, connected, acceptor, server, client);

    connected.tls->write("ping", 4);
    pump(accepted, connected, 40);
    REQUIRE(accepted.frames.size() == 1);
    REQUIRE(accepted.frames[0] == "ping");

    accepted.tls->write("ok", 2);
    pump(accepted, connected, 40);
    REQUIRE(connected.frames.size() == 1);
    REQUIRE(connected.frames[0] == "ok");

    wolfSSL_CTX_free(server);
    wolfSSL_CTX_free(client);
    wolfSSL_Cleanup();
}

TEST_CASE("tls delivers frames larger than the dtls mtu", "[htls]") {
    REQUIRE(wolfSSL_Init() == WOLFSSL_SUCCESS);
    WOLFSSL_CTX *server = serverCtx();
    WOLFSSL_CTX *client = clientCtx();

    Side accepted;
    Side connected;
    HTcpServer acceptor(INADDR_ANY, 0);
    REQUIRE(acceptor.isValid());

    bringUp(accepted, connected, acceptor, server, client);

    std::string big(1880, 'x');
    for (size_t i = 0; i < big.size(); ++i)
        big[i] = static_cast<char>((i * 31 + 7) & 0xff);
    REQUIRE(connected.tls->write(big.data(), big.size()) == static_cast<ssize_t>(big.size()));

    pump(accepted, connected, 60);
    REQUIRE(accepted.frames.size() == 1);
    REQUIRE(accepted.frames[0].size() == big.size());
    REQUIRE(std::memcmp(accepted.frames[0].data(), big.data(), big.size()) == 0);

    accepted.tls->write("after", 5);
    pump(accepted, connected, 40);
    REQUIRE_FALSE(connected.frames.empty());
    REQUIRE(connected.frames.back() == "after");

    wolfSSL_CTX_free(server);
    wolfSSL_CTX_free(client);
    wolfSSL_Cleanup();
}
