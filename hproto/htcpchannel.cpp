#include "htcpchannel.h"

#include "hlog.h"

#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>

#include <cstring>

namespace {

constexpr int kWritePollTimeoutMs = 500;

bool setNonBlocking(HSocket fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

ssize_t writeAll(HSocket fd, const char *data, size_t size) {
    size_t sent = 0;
    while (sent < size) {
        const ssize_t n = ::send(fd, data + sent, size - sent, 0);
        if (n > 0) {
            sent += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            pollfd pfd{fd, POLLOUT, 0};
            if (::poll(&pfd, 1, kWritePollTimeoutMs) <= 0)
                return -1;
            continue;
        }
        return -1;
    }
    return static_cast<ssize_t>(sent);
}

} // namespace

HTcpChannel::HTcpChannel(HSocket fd, HSocketAddress peer,
                         const std::function<void(HTcpChannel *)> &handler)
    : m_fd(fd)
    , m_peer(peer) {
    setNonBlocking(m_fd);
    handler(this);
}

HTcpChannel::~HTcpChannel() {
    if (!m_closed && hsocket_valid(m_fd))
        hsocket_close(m_fd);
}

std::shared_ptr<HTcpChannel> HTcpChannel::open(HSocket fd, HSocketAddress peer,
                                               const std::function<void(HTcpChannel *)> &handler) {
    return std::shared_ptr<HTcpChannel>(new HTcpChannel(fd, peer, handler));
}

void HTcpChannel::onReadable(std::function<void()> handler) {
    m_onReadable = std::move(handler);
}

void HTcpChannel::notifyReadable() {
    if (!m_onReadable)
        return;
    std::function<void()> handler = m_onReadable;
    handler();
}

bool HTcpChannel::readable() const {
    pollfd pfd{m_fd, POLLIN, 0};
    return ::poll(&pfd, 1, 0) > 0 && (pfd.revents & (POLLIN | POLLHUP)) != 0;
}

ssize_t HTcpChannel::read(char *data, size_t size) {
    const ssize_t n = ::recv(m_fd, data, size, 0);
    if (n > 0)
        return n;
    if (n == 0)
        return 0;
    const int error = errno;
    if (error == EAGAIN || error == EWOULDBLOCK)
        return -2;
    return -1;
}

ssize_t HTcpChannel::write(const char *data, size_t size) {
    return writeAll(m_fd, data, size);
}

void HTcpChannel::close() {
    if (m_closed)
        return;
    m_closed = true;
    m_onReadable = nullptr;
    if (hsocket_valid(m_fd))
        hsocket_close(m_fd);
    m_fd = kInvalidSocket;
}

HTcpServer::HTcpServer(uint32_t addr, uint16_t port) {
    if (!hsocket_startup()) {
        hLog() << "Cannot initialize sockets";
        return;
    }
    m_socketsReady = true;

    m_sockfd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (!hsocket_valid(m_sockfd)) {
        hLog() << "Cannot create listen socket";
        return;
    }

    int reuse = 1;
    ::setsockopt(m_sockfd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    sockaddr_in sockAddr{};
    sockAddr.sin_family = AF_INET;
    sockAddr.sin_port = htons(port);
    sockAddr.sin_addr.s_addr = addr;
    if (::bind(m_sockfd, reinterpret_cast<sockaddr *>(&sockAddr), sizeof(sockAddr)) != 0
        || ::listen(m_sockfd, 8) != 0) {
        hLog() << "Cannot bind listen socket to port";
        hsocket_close(m_sockfd);
        m_sockfd = kInvalidSocket;
        return;
    }
    setNonBlocking(m_sockfd);
    m_valid = true;
}

HTcpServer::~HTcpServer() {
    if (hsocket_valid(m_sockfd))
        hsocket_close(m_sockfd);
    if (m_socketsReady)
        hsocket_cleanup();
}

bool HTcpServer::isValid() const {
    return m_valid;
}

HSocket HTcpServer::sockfd() const {
    return m_sockfd;
}

HSocketAddress HTcpServer::address() {
    sockaddr_in sin{};
    HSocketLength len = sizeof(sin);
    if (getsockname(m_sockfd, reinterpret_cast<sockaddr *>(&sin), &len) != 0) {
        hLog() << "getsockname failed:" << hsocket_last_error();
    }

    return {sin};
}

std::shared_ptr<HTcpChannel> HTcpServer::accept(
    const std::function<void(HTcpChannel *)> &handler) {
    sockaddr_in peer{};
    HSocketLength len = sizeof(peer);
    const HSocket fd = ::accept(m_sockfd, reinterpret_cast<sockaddr *>(&peer), &len);
    if (!hsocket_valid(fd))
        return nullptr;
    return HTcpChannel::open(fd, HSocketAddress(peer), handler);
}

std::shared_ptr<HTcpChannel> htcp_connect(const std::string &host, uint16_t port) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *list = nullptr;
    if (::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &list) != 0 || !list) {
        hLog() << "Cannot resolve tcp host" << host.c_str();
        return nullptr;
    }

    HSocket fd = ::socket(list->ai_family, list->ai_socktype, list->ai_protocol);
    if (!hsocket_valid(fd)) {
        ::freeaddrinfo(list);
        return nullptr;
    }

    if (::connect(fd, list->ai_addr, list->ai_addrlen) != 0) {
        hLog() << "Cannot connect tcp";
        hsocket_close(fd);
        ::freeaddrinfo(list);
        return nullptr;
    }
    ::freeaddrinfo(list);

    sockaddr_in local{};
    HSocketLength len = sizeof(local);
    if (::getsockname(fd, reinterpret_cast<sockaddr *>(&local), &len) != 0)
        ::memset(&local, 0, sizeof(local));

    return HTcpChannel::open(fd, HSocketAddress(local), [](HTcpChannel *) {});
}
