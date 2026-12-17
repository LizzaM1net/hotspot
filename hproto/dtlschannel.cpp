#include "dtlschannel.h"

#include "hlog.h"

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>

#include <utility>

extern "C" int hdtls_io_recv(WOLFSSL *ssl, char *buf, int sz, void *ctx)
{
    (void)ssl;
    auto *self = static_cast<HDtlsChannel *>(ctx);
    if (!self->m_udp)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;

    ssize_t n = self->m_udp->recv(buf, static_cast<size_t>(sz));
    if (n == -2)
        return WOLFSSL_CBIO_ERR_WANT_READ;
    if (n < 0)
        return WOLFSSL_CBIO_ERR_GENERAL;
    if (n == 0)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;
    return static_cast<int>(n);
}

extern "C" int hdtls_io_send(WOLFSSL *ssl, char *buf, int sz, void *ctx)
{
    (void)ssl;
    auto *self = static_cast<HDtlsChannel *>(ctx);
    if (!self->m_udp)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;

    ssize_t n = self->m_udp->write(buf, static_cast<size_t>(sz));
    if (n < 0)
        return WOLFSSL_CBIO_ERR_GENERAL;
    if (n == 0)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;
    return static_cast<int>(n);
}

HDtlsChannel::HDtlsChannel(HUdpChannel *udp, WOLFSSL_CTX *ctx)
    : m_udp(udp)
    , m_ssl(wolfSSL_new(ctx))
{
    if (!m_ssl) {
        hLog() << "wolfSSL_new failed";
        return;
    }

    wolfSSL_SSLSetIORecv(m_ssl, hdtls_io_recv);
    wolfSSL_SSLSetIOSend(m_ssl, hdtls_io_send);
    wolfSSL_SetIOReadCtx(m_ssl, this);
    wolfSSL_SetIOWriteCtx(m_ssl, this);
    wolfSSL_dtls_set_using_nonblock(m_ssl, 1);
}

HDtlsChannel::~HDtlsChannel()
{
    m_state = State::Dead;
    m_handler = nullptr;
    m_udp = nullptr;
    if (m_ssl) {
        wolfSSL_free(m_ssl);
        m_ssl = nullptr;
    }
}

void HDtlsChannel::setVerifyPeer(bool verify)
{
    if (!m_ssl)
        return;
    wolfSSL_set_verify(m_ssl, verify ? SSL_VERIFY_PEER : SSL_VERIFY_NONE, nullptr);
}

void HDtlsChannel::accept()
{
    if (!m_ssl || !m_udp || m_state == State::Dead)
        return;

    m_state = State::Accepting;
    std::shared_ptr<HDtlsChannel> self = shared_from_this();
    m_udp->onDatagram([self]() { self->drive(); });
}

void HDtlsChannel::connect()
{
    if (!m_ssl || !m_udp || m_state == State::Dead)
        return;

    m_state = State::Connecting;
    std::shared_ptr<HDtlsChannel> self = shared_from_this();
    m_udp->onDatagram([self]() { self->drive(); });
    drive();
}

void HDtlsChannel::read(char *data, size_t size, std::function<void(ssize_t)> handler)
{
    m_data = data;
    m_size = size;
    m_handler = std::move(handler);
}

ssize_t HDtlsChannel::write(const char *data, size_t size)
{
    if (!m_ssl || m_state == State::Dead)
        return -1;

    if (m_state != State::Established) {
        m_queued.emplace_back(data, data + size);
        return static_cast<ssize_t>(size);
    }

    int n = wolfSSL_write(m_ssl, data, static_cast<int>(size));
    return n < 0 ? -1 : n;
}

void HDtlsChannel::close()
{
    if (m_state == State::Dead && !m_udp)
        return;

    m_state = State::Dead;
    m_handler = nullptr;
    if (m_udp) {
        HUdpChannel *udp = m_udp;
        m_udp = nullptr;
        udp->close();
    }
}

void HDtlsChannel::flushQueued()
{
    for (const std::vector<char> &msg : m_queued) {
        int n = wolfSSL_write(m_ssl, msg.data(), static_cast<int>(msg.size()));
        if (n != static_cast<int>(msg.size())) {
            int err = wolfSSL_get_error(m_ssl, n);
            const char *reason = wolfSSL_ERR_reason_error_string(err);
            hLog() << "Queued write failed:" << err << (reason ? reason : "");
        }
    }
    m_queued.clear();
}

void HDtlsChannel::fail(ssize_t n)
{
    std::function<void(ssize_t)> handler = std::move(m_handler);
    m_state = State::Dead;
    if (handler)
        handler(n);
}

void HDtlsChannel::drive()
{
    if (!m_ssl || m_state == State::Dead || m_state == State::Idle)
        return;

    if (m_state == State::Accepting || m_state == State::Connecting) {
        int ret = m_state == State::Accepting ? wolfSSL_accept(m_ssl) : wolfSSL_connect(m_ssl);
        if (ret != WOLFSSL_SUCCESS) {
            int err = wolfSSL_get_error(m_ssl, ret);
            if (err == WOLFSSL_ERROR_WANT_READ || err == WOLFSSL_ERROR_WANT_WRITE)
                return;
            const char *reason = wolfSSL_ERR_reason_error_string(err);
            hLog() << "Handshake failed:" << err << (reason ? reason : "");
            fail(-1);
            return;
        }
        m_state = State::Established;
        hLog() << "Handshake ok";
        flushQueued();
        if (m_state == State::Dead)
            return;
    }

    if (m_state != State::Established || !m_handler || !m_data)
        return;

    while (true) {
        int n = wolfSSL_read(m_ssl, m_data, static_cast<int>(m_size));
        if (n > 0) {
            std::function<void(ssize_t)> handler = m_handler;
            handler(n);
            if (m_state == State::Dead)
                return;
            continue;
        }

        int err = wolfSSL_get_error(m_ssl, n);
        if (err == WOLFSSL_ERROR_WANT_READ || err == WOLFSSL_ERROR_WANT_WRITE)
            return;
        if (err == WOLFSSL_ERROR_ZERO_RETURN) {
            hLog() << "Peer closed";
            wolfSSL_shutdown(m_ssl);
            fail(0);
        } else {
            const char *reason = wolfSSL_ERR_reason_error_string(err);
            hLog() << "Read failed:" << err << (reason ? reason : "");
            fail(-1);
        }
        return;
    }
}
