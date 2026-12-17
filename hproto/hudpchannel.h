#pragma once

#include <netinet/in.h>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>

#include "hchannel.h"
#include "hproto_types.h"

class HUdpServer;

class HUdpChannel : public HChannel {
    friend class HUdpServer;
public:
    HUdpChannel(HUdpServer *server, HSocketAddress peer,
                const std::function<void(HUdpChannel *)> &handler);
    ~HUdpChannel() override;

    HUdpChannel(const HUdpChannel&) = delete;
    HUdpChannel& operator=(const HUdpChannel&) = delete;

    void close() override;

    // Armed until close() or the next read().
    void read(char *data, size_t size, std::function<void(ssize_t)> handler) override;
    ssize_t write(const char *data, size_t size) override;

    // Armed until close() or the next onDatagram(). The datagram stays in the
    // socket until recv(). A second recv() in the same turn returns -2.
    void onDatagram(std::function<void()> handler);
    ssize_t recv(char *data, size_t size);
    bool datagramPending() const;

    HSocketAddress peer() const;

private:
    enum class Mode {
        Idle,
        Push,
        Pull,
    };

    Mode m_mode = Mode::Idle;
    std::function<void(ssize_t)> m_handler;
    std::function<void()> m_pullHandler;
    char *m_data = nullptr;
    size_t m_size = 0;

    HSocketAddress m_peer;
    HUdpServer *m_server;
};

class HUdpServer {
    friend class HUdpChannel;
public:
    HUdpServer(in_addr_t addr, uint16_t port,
               std::function<void(HUdpChannel *)> newHandler);
    ~HUdpServer();

    bool isValid();
    HSocketAddress address();
    bool processDatagram();
    int sockfd();

    std::shared_ptr<HUdpChannel> channelToAddress(HSocketAddress address);
    void closeChannel(HUdpChannel *channel);

private:
    ssize_t write(const char *data, size_t size, HSocketAddress addr);

    bool m_valid = false;
    int m_sockfd = 0;
    bool m_pending = false;
    HSocketAddress m_pendingPeer;

    std::function<void(HUdpChannel *)> m_handler;
    std::map<HSocketAddress, std::shared_ptr<HUdpChannel>> m_chans;
};
