#include "hsocket.h"

#include <atomic>
#include <cerrno>

#ifdef _WIN32
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#else
#include <poll.h>
#endif

namespace {

std::atomic<int> g_socketUsers{0};

}

bool hsocket_startup()
{
#ifdef _WIN32
    if (g_socketUsers.fetch_add(1) == 0) {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
            g_socketUsers.fetch_sub(1);
            return false;
        }
    }
#endif
    return true;
}

void hsocket_cleanup()
{
#ifdef _WIN32
    if (g_socketUsers.fetch_sub(1) == 1)
        WSACleanup();
#endif
}

bool hsocket_valid(HSocket sock)
{
#ifdef _WIN32
    return sock != INVALID_SOCKET;
#else
    return sock >= 0;
#endif
}

void hsocket_close(HSocket sock)
{
    if (!hsocket_valid(sock))
        return;
#ifdef _WIN32
    closesocket(sock);
#else
    close(sock);
#endif
}

int hsocket_last_error()
{
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

bool hsocket_retryable(int error)
{
#ifdef _WIN32
    return error == WSAEINTR
        || error == WSAEWOULDBLOCK
        || error == WSAETIMEDOUT
        || error == WSAECONNRESET;
#else
    return error == EINTR || error == EWOULDBLOCK || error == EAGAIN;
#endif
}

bool hsocket_set_recv_timeout(HSocket sock, int timeoutMs)
{
#ifdef _WIN32
    DWORD timeout = static_cast<DWORD>(timeoutMs);
    return setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO,
                      reinterpret_cast<const char *>(&timeout),
                      sizeof(timeout)) == 0;
#else
    timeval timeout{
        timeoutMs / 1000,
        (timeoutMs % 1000) * 1000
    };
    return setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0;
#endif
}

bool hsocket_wait_readable(HSocket sock, int timeoutMs)
{
#ifdef _WIN32
    WSAPOLLFD pfd{};
    pfd.fd = sock;
    pfd.events = POLLIN;
    int n = WSAPoll(&pfd, 1, timeoutMs);
    return n > 0 && (pfd.revents & POLLIN);
#else
    pollfd pfd{sock, POLLIN, 0};
    int n = poll(&pfd, 1, timeoutMs);
    return n > 0 && (pfd.revents & POLLIN);
#endif
}

void hsocket_disable_udp_connreset(HSocket sock)
{
#ifdef _WIN32
    BOOL disable = FALSE;
    DWORD bytes = 0;
    WSAIoctl(sock, SIO_UDP_CONNRESET, &disable, sizeof(disable),
             nullptr, 0, &bytes, nullptr, nullptr);
#else
    (void)sock;
#endif
}
