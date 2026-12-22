#include "dtlschannel.h"

#include "hlog.h"

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>
#include <wolfssl/wolfcrypt/sha256.h>

#include <utility>

namespace {

int acceptAnyCertificate(int, WOLFSSL_X509_STORE_CTX *)
{
    return 1;
}

std::string sha256Hex(const unsigned char *data, int size)
{
    unsigned char digest[WC_SHA256_DIGEST_SIZE];
    if (size < 0 || wc_Sha256Hash(data, static_cast<word32>(size), digest) != 0)
        return {};

    static const char *hex = "0123456789abcdef";
    std::string out(WC_SHA256_DIGEST_SIZE * 2, '0');
    for (int i = 0; i < WC_SHA256_DIGEST_SIZE; ++i) {
        out[static_cast<size_t>(i) * 2] = hex[digest[i] >> 4];
        out[static_cast<size_t>(i) * 2 + 1] = hex[digest[i] & 0x0f];
    }
    return out;
}

}

extern "C" int hdtls_io_recv(WOLFSSL *ssl, char *buf, int sz, void *ctx)
{
    (void)ssl;
    auto *self = static_cast<HDtlsChannel *>(ctx);
    if (!self->m_udp)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;

    ssize_t n = self->m_udp->read(buf, static_cast<size_t>(sz));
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
    /* Default wolfSSL DTLS datagrams are 1400 bytes. This path drops UDP
       payloads above 1390, so keep handshake flights under that. */
    if (wolfSSL_dtls_set_mtu(m_ssl, 1280) != WOLFSSL_SUCCESS)
        hLog() << "wolfSSL_dtls_set_mtu failed";
}

HDtlsChannel::~HDtlsChannel()
{
    m_state = State::Dead;
    m_onReadable = nullptr;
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

void HDtlsChannel::acceptAnyPeerCertificate()
{
    if (!m_ssl)
        return;
    // Ephemeral peer certificates are self-signed. The caller checks the hash.
    wolfSSL_set_verify(m_ssl, WOLFSSL_VERIFY_PEER, acceptAnyCertificate);
}

bool HDtlsChannel::established() const
{
    return m_state == State::Established;
}

std::string HDtlsChannel::peerCertificateHash() const
{
    if (!m_ssl)
        return {};

    WOLFSSL_X509 *cert = wolfSSL_get_peer_certificate(m_ssl);
    if (!cert)
        return {};

    int size = 0;
    const unsigned char *der = wolfSSL_X509_get_der(cert, &size);
    std::string hash = der ? sha256Hex(der, size) : std::string();
    wolfSSL_X509_free(cert);
    return hash;
}

void HDtlsChannel::accept()
{
    if (!m_ssl || !m_udp || m_state == State::Dead)
        return;

    m_state = State::Accepting;
    std::shared_ptr<HDtlsChannel> self = shared_from_this();
    m_udp->onReadable([self]() { self->notifyReadable(); });
}

void HDtlsChannel::connect()
{
    if (!m_ssl || !m_udp || m_state == State::Dead)
        return;

    m_state = State::Connecting;
    std::shared_ptr<HDtlsChannel> self = shared_from_this();
    m_udp->onReadable([self]() { self->notifyReadable(); });
    if (!handshake() && m_state == State::Dead)
        notifyReadable();
}

void HDtlsChannel::retryHandshake()
{
    if (!m_ssl || (m_state != State::Connecting && m_state != State::Accepting))
        return;

#if defined(WOLFSSL_DTLS13) && !defined(WOLFSSL_LEANPSK)
    if (wolfSSL_dtls13_pending_work(m_ssl))
        wolfSSL_dtls13_do_scheduled_work(m_ssl);
#endif
    wolfSSL_dtls_got_timeout(m_ssl);
    if (handshake() && m_state == State::Established)
        notifyReadable();
}

void HDtlsChannel::onReadable(std::function<void()> handler)
{
    m_onReadable = std::move(handler);
}

bool HDtlsChannel::readable() const
{
    if (m_state == State::Dead)
        return m_result != -2;
    if (m_udp && m_udp->readable())
        return true;
    return m_ssl && m_state == State::Established && wolfSSL_pending(m_ssl) > 0;
}

void HDtlsChannel::notifyReadable()
{
    if (m_onReadable)
        m_onReadable();
}

ssize_t HDtlsChannel::read(char *data, size_t size)
{
    if (m_state == State::Dead)
        return m_result == -2 ? -1 : m_result;
    if (!m_ssl || m_state == State::Idle)
        return -1;

    if (m_state == State::Accepting || m_state == State::Connecting) {
        if (!handshake())
            return m_state == State::Dead ? m_result : -2;
    }

    if (m_state != State::Established)
        return -2;

    int n = wolfSSL_read(m_ssl, data, static_cast<int>(size));
    if (n > 0)
        return n;

    int err = wolfSSL_get_error(m_ssl, n);
    if (err == WOLFSSL_ERROR_WANT_READ || err == WOLFSSL_ERROR_WANT_WRITE)
        return -2;
    if (err == WOLFSSL_ERROR_ZERO_RETURN) {
        hLog() << "Peer closed";
        wolfSSL_shutdown(m_ssl);
        m_state = State::Dead;
        m_result = 0;
        return 0;
    }

    const char *reason = wolfSSL_ERR_reason_error_string(err);
    hLog() << "Read failed:" << err << (reason ? reason : "");
    m_state = State::Dead;
    m_result = -1;
    return -1;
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
    m_onReadable = nullptr;
    if (m_result == -2)
        m_result = -1;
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

bool HDtlsChannel::handshake()
{
    int ret = m_state == State::Accepting ? wolfSSL_accept(m_ssl) : wolfSSL_connect(m_ssl);
    if (ret != WOLFSSL_SUCCESS) {
        int err = wolfSSL_get_error(m_ssl, ret);
        if (err == WOLFSSL_ERROR_WANT_READ || err == WOLFSSL_ERROR_WANT_WRITE)
            return false;
        /* The peer can finish first and send application data while this
           side is still in wolfSSL_connect. The handshake is done; the
           bytes stay queued for the following wolfSSL_read. */
        if (err == APP_DATA_READY && wolfSSL_is_init_finished(m_ssl)) {
            m_state = State::Established;
            hLog() << "Handshake ok";
            flushQueued();
            return m_state == State::Established;
        }
        if (err == APP_DATA_READY)
            return false;
        const char *reason = wolfSSL_ERR_reason_error_string(err);
        hLog() << "Handshake failed:" << err << (reason ? reason : "");
        m_state = State::Dead;
        m_result = -1;
        return false;
    }

    m_state = State::Established;
    hLog() << "Handshake ok";
    flushQueued();
    return m_state == State::Established;
}
