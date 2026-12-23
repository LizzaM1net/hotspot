#pragma once

#include "hchannel.h"
#include "hproto_types.h"
#include "hsocket.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

class HTcpServer;

class HTcpChannel : public HChannel {
public:
    ~HTcpChannel() override;

    HTcpChannel(const HTcpChannel&) = delete;
    HTcpChannel& operator=(const HTcpChannel&) = delete;

    void onReadable(std::function<void()> handler) override;
    ssize_t read(char *data, size_t size) override;
    bool readable() const override;

    void notifyReadable();

    ssize_t write(const char *data, size_t size) override;
    void close() override;

    HSocket fd() const { return m_fd; }
    HSocketAddress peer() const { return m_peer; }

private:
    friend class HTcpServer;
    friend std::shared_ptr<HTcpChannel> htcp_connect(const std::string &host, uint16_t port);

    HTcpChannel(HSocket fd, HSocketAddress peer,
                const std::function<void(HTcpChannel *)> &handler);
    static std::shared_ptr<HTcpChannel> open(HSocket fd, HSocketAddress peer,
                                             const std::function<void(HTcpChannel *)> &handler);

    std::function<void()> m_onReadable;
    HSocket m_fd = kInvalidSocket;
    HSocketAddress m_peer;
    bool m_closed = false;
};

class HTcpServer {
public:
    HTcpServer(uint32_t addr, uint16_t port);
    ~HTcpServer();

    HTcpServer(const HTcpServer&) = delete;
    HTcpServer& operator=(const HTcpServer&) = delete;

    bool isValid() const;
    HSocket sockfd() const;
    HSocketAddress address();

    std::shared_ptr<HTcpChannel> accept(const std::function<void(HTcpChannel *)> &handler);

private:
    HSocket m_sockfd = kInvalidSocket;
    bool m_socketsReady = false;
    bool m_valid = false;
};

std::shared_ptr<HTcpChannel> htcp_connect(const std::string &host, uint16_t port);
