#pragma once

#include "hsocket.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>

#include "hchannel.h"
#include "hproto_types.h"

class HUdpServer;

class HUdpChannel : public HChannel {
public:
    HUdpChannel(HUdpServer *server, HSocketAddress peer,
                const std::function<void(HUdpChannel *)> &handler);
    ~HUdpChannel() override;

    HUdpChannel(const HUdpChannel&) = delete;
    HUdpChannel& operator=(const HUdpChannel&) = delete;

    void close() override;

    void onReadable(std::function<void()> handler) override;
    ssize_t read(char *data, size_t size) override;
    bool readable() const override;

    ssize_t write(const char *data, size_t size) override;

    HSocketAddress peer() const;

    bool hasReader() const;
    void notifyReadable();

private:
    std::function<void()> m_onReadable;

    HSocketAddress m_peer;
    HUdpServer *m_server;
};

class HUdpServer {
public:
    HUdpServer(uint32_t addr, uint16_t port,
               std::function<void(HUdpChannel *)> newHandler);
    ~HUdpServer();

    bool isValid();
    HSocketAddress address();
    bool processDatagram();
    HSocket sockfd();

    std::shared_ptr<HUdpChannel> channelToAddress(HSocketAddress address);
    void closeChannel(HUdpChannel *channel);

    bool readable(HSocketAddress peer) const;
    ssize_t read(HSocketAddress peer, char *data, size_t size);
    ssize_t write(const char *data, size_t size, HSocketAddress addr);

private:

    bool m_valid = false;
    bool m_socketsReady = false;
    HSocket m_sockfd = kInvalidSocket;
    bool m_pending = false;
    HSocketAddress m_pendingPeer;

    std::function<void(HUdpChannel *)> m_handler;
    std::map<HSocketAddress, std::shared_ptr<HUdpChannel>> m_chans;
};
