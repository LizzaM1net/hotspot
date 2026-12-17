#pragma once

#include "hchannel.h"
#include "hudpchannel.h"

#include <functional>
#include <memory>
#include <vector>

struct WOLFSSL;
struct WOLFSSL_CTX;

extern "C" int hdtls_io_recv(WOLFSSL *ssl, char *buf, int sz, void *ctx);
extern "C" int hdtls_io_send(WOLFSSL *ssl, char *buf, int sz, void *ctx);

class HDtlsChannel : public HChannel, public std::enable_shared_from_this<HDtlsChannel> {
    friend int hdtls_io_recv(WOLFSSL *ssl, char *buf, int sz, void *ctx);
    friend int hdtls_io_send(WOLFSSL *ssl, char *buf, int sz, void *ctx);
public:
    HDtlsChannel(HUdpChannel *udp, WOLFSSL_CTX *ctx);
    ~HDtlsChannel() override;

    HDtlsChannel(const HDtlsChannel&) = delete;
    HDtlsChannel& operator=(const HDtlsChannel&) = delete;

    void accept();
    void connect();
    void setVerifyPeer(bool verify);

    void read(char *data, size_t size, std::function<void(ssize_t)> handler) override;
    ssize_t write(const char *data, size_t size) override;
    void close() override;

private:
    enum class State {
        Idle,
        Accepting,
        Connecting,
        Established,
        Dead,
    };

    void drive();
    void flushQueued();
    void fail(ssize_t n);

    HUdpChannel *m_udp = nullptr;
    WOLFSSL *m_ssl = nullptr;
    State m_state = State::Idle;

    char *m_data = nullptr;
    size_t m_size = 0;
    std::function<void(ssize_t)> m_handler;
    std::vector<std::vector<char>> m_queued;
};
