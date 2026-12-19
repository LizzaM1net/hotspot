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

void HUdpChannel::onReadable(std::function<void()> handler) {
    m_onReadable = std::move(handler);
}

bool HUdpChannel::readable() const {
    return m_server->readable(m_peer);
}

ssize_t HUdpChannel::read(char *data, size_t size) {
    return m_server->read(m_peer, data, size);
}

ssize_t HUdpChannel::write(const char *data, size_t size) {
    return m_server->write(data, size, peer());
}

bool HUdpChannel::hasReader() const {
    return static_cast<bool>(m_onReadable);
}

void HUdpChannel::notifyReadable() {
    if (!m_onReadable)
        return;
    std::function<void()> handler = m_onReadable;
    handler();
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
        if (errno == EINTR || errno == EWOULDBLOCK || errno == EAGAIN)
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

    if (m_pending && m_pendingPeer == channel->peer())
        channel->notifyReadable();

    if (m_pending && m_pendingPeer == channel->peer()) {
        hLog() << "Dropping datagram with no consumer";
        ::recv(m_sockfd, dummy, sizeof(dummy), 0);
        m_pending = false;
        if (!channel->hasReader())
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

bool HUdpServer::readable(HSocketAddress peer) const {
    return m_pending && m_pendingPeer == peer;
}

ssize_t HUdpServer::read(HSocketAddress peer, char *data, size_t size) {
    if (!m_pending || !(m_pendingPeer == peer))
        return -2;

    ssize_t n = ::recv(m_sockfd, data, size, 0);
    if (n >= 0)
        m_pending = false;
    return n;
}

ssize_t HUdpServer::write(const char *data, size_t size, HSocketAddress addr) {
    sockaddr_in address = addr.sockaddr();
    return sendto(m_sockfd, data, size, 0,
                  reinterpret_cast<const sockaddr *>(&address),
                  sizeof(address));
}
