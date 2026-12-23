#pragma once

#include "hchannel.h"
#include "htcpchannel.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

struct WOLFSSL;
struct WOLFSSL_CTX;

extern "C" int htls_io_recv(WOLFSSL *ssl, char *buf, int sz, void *ctx);
extern "C" int htls_io_send(WOLFSSL *ssl, char *buf, int sz, void *ctx);

class HTlsChannel : public HChannel, public std::enable_shared_from_this<HTlsChannel> {
    friend int htls_io_recv(WOLFSSL *ssl, char *buf, int sz, void *ctx);
    friend int htls_io_send(WOLFSSL *ssl, char *buf, int sz, void *ctx);
public:
    HTlsChannel(HTcpChannel *tcp, WOLFSSL_CTX *ctx);
    ~HTlsChannel() override;

    HTlsChannel(const HTlsChannel&) = delete;
    HTlsChannel& operator=(const HTlsChannel&) = delete;

    void accept();
    void connect();
    void setVerifyPeer(bool verify);
    void acceptAnyPeerCertificate();
    bool established() const;
    std::string peerCertificateHash() const;

    void onReadable(std::function<void()> handler) override;
    ssize_t read(char *data, size_t size) override;
    bool readable() const override;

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

    bool handshake();
    void fillInput();
    void flushQueued();
    void notifyReadable();

    HTcpChannel *m_tcp = nullptr;
    WOLFSSL *m_ssl = nullptr;
    State m_state = State::Idle;
    ssize_t m_result = -2;

    std::function<void()> m_onReadable;
    std::vector<std::vector<char>> m_queued;
    std::vector<char> m_in;
};
