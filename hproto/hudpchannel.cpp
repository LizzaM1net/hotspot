#include "hudpchannel.h"

#include "hlog.h"
#include "hproto_types.h"

#include <cstring>
#include <memory>
#include <netinet/in.h>
#include <unistd.h>
#include <utility>

HUdpChannel::HUdpChannel(HUdpServer *server, HSocketAddress peer,
                         const std::function<void(HUdpChannel *)> &handler)
    : m_peer(peer)
    , m_server(server) {
    handler(this);
}

HUdpChannel::~HUdpChannel() {
}

void HUdpChannel::close() {
    m_server->closeChannel(this);
}

void HUdpChannel::read(char *data, size_t size, std::function<void(ssize_t)> handler) {
    m_mode = Mode::Push;
    m_handler = std::move(handler);
    m_pullHandler = nullptr;
    m_data = data;
    m_size = size;
}

void HUdpChannel::onDatagram(std::function<void()> handler) {
    m_mode = Mode::Pull;
    m_pullHandler = std::move(handler);
    m_handler = nullptr;
    m_data = nullptr;
    m_size = 0;
}

bool HUdpChannel::datagramPending() const {
    return m_server->m_pending && m_server->m_pendingPeer == m_peer;
}

ssize_t HUdpChannel::recv(char *data, size_t size) {
    if (!m_server->m_pending || !(m_server->m_pendingPeer == m_peer))
        return -2;

    ssize_t n = ::recv(m_server->m_sockfd, data, size, 0);
    if (n >= 0)
        m_server->m_pending = false;
    return n;
}

ssize_t HUdpChannel::write(const char *data, size_t size) {
    return m_server->write(data, size, peer());
}

HSocketAddress HUdpChannel::peer() const {
    return m_peer;
}

HUdpServer::HUdpServer(in_addr_t addr, uint16_t port,
           std::function<void(HUdpChannel *)> handler) {
    m_handler = handler;

    m_sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (m_sockfd < 0) {
        hLog() << "Cannot create socket";
        return;
    }

    struct sockaddr_in sockAddr = {
        .sin_family = AF_INET,
        .sin_port   = htons(port),
        .sin_addr = { .s_addr = addr }
    };
    if (bind(m_sockfd, (struct sockaddr*)&sockAddr, sizeof(sockAddr)) < 0) {
        hLog() << "Cannot bind socket to port";
        close(m_sockfd);
        return;
    }
    m_valid = true;
}

HUdpServer::~HUdpServer() {
    if (m_valid)
        close(m_sockfd);
}

bool HUdpServer::isValid() {
    return m_valid;
}

HSocketAddress HUdpServer::address() {
    struct sockaddr_in sin;
    socklen_t len = sizeof(sin);
    if (getsockname(m_sockfd, (struct sockaddr *)&sin, &len) == -1) {
        perror("getsockname");
        // TODO: workaround exception here
    }

    return {sin};
}

bool HUdpServer::processDatagram() {
    struct sockaddr_in sender;
    socklen_t sender_len = sizeof(sender);
    char dummy[1];

    if (recvfrom(m_sockfd, dummy, sizeof(dummy),
                MSG_PEEK,
                (struct sockaddr *)&sender, &sender_len) < 0) {
        if (errno == EINTR || errno == EWOULDBLOCK)
            return true;
        hLog() << "Fatal socket error:" << strerror(errno);
        return false;
    }

    m_pending = true;
    m_pendingPeer = sender;

    std::shared_ptr<HUdpChannel> channel = m_chans[sender];
    if (!channel) {
        channel = std::make_shared<HUdpChannel>(this, sender, m_handler);
        m_chans[sender] = channel;
    }

    if (m_pending && m_pendingPeer == channel->peer()) {
        if (channel->m_mode == HUdpChannel::Mode::Pull && channel->m_pullHandler) {
            std::function<void()> handler = channel->m_pullHandler;
            handler();
        } else if (channel->m_mode == HUdpChannel::Mode::Push && channel->m_handler) {
            ssize_t n = ::recv(m_sockfd, channel->m_data, channel->m_size, 0);
            m_pending = false;
            std::function<void(ssize_t)> handler = channel->m_handler;
            handler(n);
        }
    }

    if (m_pending && m_pendingPeer == channel->peer()) {
        hLog() << "Dropping datagram with no consumer";
        ::recv(m_sockfd, dummy, sizeof(dummy), 0);
        m_pending = false;
        if (channel->m_mode == HUdpChannel::Mode::Idle)
            m_chans.erase(channel->peer());
    }

    return true;
}

int HUdpServer::sockfd() {
    return m_sockfd;
}

std::shared_ptr<HUdpChannel> HUdpServer::channelToAddress(HSocketAddress address) {
    std::shared_ptr<HUdpChannel> channel = m_chans[address];
    if (!channel) {
        channel = std::make_shared<HUdpChannel>(this, address, m_handler);
        m_chans[address] = channel;
    }
    return channel;
}

void HUdpServer::closeChannel(HUdpChannel *channel) {
    m_chans.erase(channel->peer());
}

ssize_t HUdpServer::write(const char *data, size_t size, HSocketAddress addr) {
    sockaddr_in address = addr.sockaddr();
    return sendto(m_sockfd, data, size, 0,
                  reinterpret_cast<const sockaddr *>(&address),
                  sizeof(address));
}
