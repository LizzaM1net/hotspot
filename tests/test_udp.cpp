#include <catch2/catch_test_macros.hpp>

#include <hudpchannel.h>

#include <poll.h>

#include <cstring>
#include <string>

namespace {

constexpr uint32_t kLocalhost = 0x7f000001;

bool waitReadable(int fd, int timeoutMs) {
    pollfd pfd { fd, POLLIN, 0 };
    return poll(&pfd, 1, timeoutMs) > 0 && (pfd.revents & POLLIN);
}

HSocketAddress loopback(HUdpServer &server) {
    return HSocketAddress(kLocalhost, server.address().port());
}

} // namespace

TEST_CASE("udp delivers a datagram to the channel callback", "[udp]") {
    std::string got;
    HUdpServer receiver(INADDR_ANY, 0, [&](HUdpChannel *channel) {
        channel->onReadable([channel, &got]() {
            char buf[64];
            ssize_t n = channel->read(buf, sizeof(buf));
            REQUIRE(n > 0);
            got.assign(buf, buf + n);
            REQUIRE(channel->read(buf, sizeof(buf)) == -2);
        });
    });
    REQUIRE(receiver.isValid());

    HUdpServer sender(INADDR_ANY, 0, [](HUdpChannel *) {});
    REQUIRE(sender.isValid());
    sender.channelToAddress(loopback(receiver))->write("hello", 5);

    REQUIRE(waitReadable(receiver.sockfd(), 1000));
    REQUIRE(receiver.processDatagram());
    REQUIRE(got == "hello");
}

TEST_CASE("udp read outside the callback does not take a datagram", "[udp]") {
    HUdpChannel *seen = nullptr;
    HUdpServer receiver(INADDR_ANY, 0, [&](HUdpChannel *channel) {
        seen = channel;
        channel->onReadable([channel]() {
            char buf[16];
            REQUIRE(channel->read(buf, sizeof(buf)) == 2);
        });
    });
    REQUIRE(receiver.isValid());

    HUdpServer sender(INADDR_ANY, 0, [](HUdpChannel *) {});
    sender.channelToAddress(loopback(receiver))->write("hi", 2);

    REQUIRE(waitReadable(receiver.sockfd(), 1000));
    REQUIRE(receiver.processDatagram());
    REQUIRE(seen != nullptr);
    char buf[16];
    REQUIRE(seen->read(buf, sizeof(buf)) == -2);
    REQUIRE_FALSE(seen->readable());
}

TEST_CASE("udp channel cannot read another peer's datagram", "[udp]") {
    HUdpChannel *first = nullptr;
    HUdpChannel *second = nullptr;
    ssize_t stolen = 0;

    HUdpServer receiver(INADDR_ANY, 0, [&](HUdpChannel *channel) {
        if (!first)
            first = channel;
        else
            second = channel;
        channel->onReadable([channel, &first, &second, &stolen]() {
            if (second && channel == second && first) {
                char buf[16];
                stolen = first->read(buf, sizeof(buf));
            }
            char buf[16];
            REQUIRE(channel->read(buf, sizeof(buf)) > 0);
        });
    });
    REQUIRE(receiver.isValid());

    HUdpServer a(INADDR_ANY, 0, [](HUdpChannel *) {});
    HUdpServer b(INADDR_ANY, 0, [](HUdpChannel *) {});
    a.channelToAddress(loopback(receiver))->write("a", 1);
    REQUIRE(waitReadable(receiver.sockfd(), 1000));
    REQUIRE(receiver.processDatagram());

    b.channelToAddress(loopback(receiver))->write("b", 1);
    REQUIRE(waitReadable(receiver.sockfd(), 1000));
    REQUIRE(receiver.processDatagram());

    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    REQUIRE(stolen == -2);
}

TEST_CASE("udp drops a datagram the callback did not read", "[udp]") {
    int callbacks = 0;
    std::string got;
    HUdpServer receiver(INADDR_ANY, 0, [&](HUdpChannel *channel) {
        channel->onReadable([channel, &callbacks, &got]() {
            callbacks++;
            if (callbacks == 1)
                return;
            char buf[16];
            ssize_t n = channel->read(buf, sizeof(buf));
            REQUIRE(n > 0);
            got.assign(buf, buf + n);
        });
    });
    REQUIRE(receiver.isValid());

    HUdpServer sender(INADDR_ANY, 0, [](HUdpChannel *) {});
    auto channel = sender.channelToAddress(loopback(receiver));
    channel->write("drop", 4);
    REQUIRE(waitReadable(receiver.sockfd(), 1000));
    REQUIRE(receiver.processDatagram());

    channel->write("keep", 4);
    REQUIRE(waitReadable(receiver.sockfd(), 1000));
    REQUIRE(receiver.processDatagram());
    REQUIRE(callbacks == 2);
    REQUIRE(got == "keep");
}

TEST_CASE("udp reply reaches the original sender", "[udp]") {
    std::string reply;
    HUdpServer receiver(INADDR_ANY, 0, [](HUdpChannel *channel) {
        channel->onReadable([channel]() {
            char buf[16];
            ssize_t n = channel->read(buf, sizeof(buf));
            REQUIRE(n == 4);
            REQUIRE(channel->write("pong", 4) == 4);
        });
    });
    HUdpServer sender(INADDR_ANY, 0, [&](HUdpChannel *channel) {
        channel->onReadable([channel, &reply]() {
            char buf[16];
            ssize_t n = channel->read(buf, sizeof(buf));
            REQUIRE(n > 0);
            reply.assign(buf, buf + n);
        });
    });
    REQUIRE(receiver.isValid());
    REQUIRE(sender.isValid());

    sender.channelToAddress(loopback(receiver))->write("ping", 4);
    REQUIRE(waitReadable(receiver.sockfd(), 1000));
    REQUIRE(receiver.processDatagram());
    REQUIRE(waitReadable(sender.sockfd(), 1000));
    REQUIRE(sender.processDatagram());
    REQUIRE(reply == "pong");
}
