#include "htlschannel.h"

#include "hlog.h"

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>
#include <wolfssl/wolfcrypt/sha256.h>

#include <cstring>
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

constexpr size_t kFrameHeader = 4;
constexpr size_t kMaxFrame = 65536;

void appendFrameLength(std::vector<char> &out, size_t size)
{
    const uint32_t length = static_cast<uint32_t>(size);
    out.insert(out.end(),
               reinterpret_cast<const char *>(&length),
               reinterpret_cast<const char *>(&length) + kFrameHeader);
}

} // namespace

extern "C" int htls_io_recv(WOLFSSL *ssl, char *buf, int sz, void *ctx)
{
    (void)ssl;
    auto *self = static_cast<HTlsChannel *>(ctx);
    if (!self->m_tcp)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;

    const ssize_t n = self->m_tcp->read(buf, static_cast<size_t>(sz));
    if (n == -2)
        return WOLFSSL_CBIO_ERR_WANT_READ;
    if (n < 0)
        return WOLFSSL_CBIO_ERR_GENERAL;
    if (n == 0)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;
    return static_cast<int>(n);
}

extern "C" int htls_io_send(WOLFSSL *ssl, char *buf, int sz, void *ctx)
{
    (void)ssl;
    auto *self = static_cast<HTlsChannel *>(ctx);
    if (!self->m_tcp)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;

    const ssize_t n = self->m_tcp->write(buf, static_cast<size_t>(sz));
    if (n < 0)
        return WOLFSSL_CBIO_ERR_GENERAL;
    if (n == 0)
        return WOLFSSL_CBIO_ERR_CONN_CLOSE;
    return static_cast<int>(n);
}

HTlsChannel::HTlsChannel(HTcpChannel *tcp, WOLFSSL_CTX *ctx)
    : m_tcp(tcp)
    , m_ssl(wolfSSL_new(ctx))
{
    if (!m_ssl) {
        hLog() << "wolfSSL_new failed";
        return;
    }

    wolfSSL_SSLSetIORecv(m_ssl, htls_io_recv);
    wolfSSL_SSLSetIOSend(m_ssl, htls_io_send);
    wolfSSL_SetIOReadCtx(m_ssl, this);
    wolfSSL_SetIOWriteCtx(m_ssl, this);
    m_in.reserve(4096);
}

HTlsChannel::~HTlsChannel()
{
    m_state = State::Dead;
    m_onReadable = nullptr;
    m_tcp = nullptr;
    if (m_ssl) {
        wolfSSL_free(m_ssl);
        m_ssl = nullptr;
    }
}

void HTlsChannel::setVerifyPeer(bool verify)
{
    if (!m_ssl)
        return;
    wolfSSL_set_verify(m_ssl, verify ? SSL_VERIFY_PEER : SSL_VERIFY_NONE, nullptr);
}

void HTlsChannel::acceptAnyPeerCertificate()
{
    if (!m_ssl)
        return;
    wolfSSL_set_verify(m_ssl, WOLFSSL_VERIFY_PEER, acceptAnyCertificate);
}

bool HTlsChannel::established() const
{
    return m_state == State::Established;
}

std::string HTlsChannel::peerCertificateHash() const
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

void HTlsChannel::accept()
{
    if (!m_ssl || !m_tcp || m_state == State::Dead)
        return;

    m_state = State::Accepting;
    std::shared_ptr<HTlsChannel> self = shared_from_this();
    m_tcp->onReadable([self]() { self->notifyReadable(); });
}

void HTlsChannel::connect()
{
    if (!m_ssl || !m_tcp || m_state == State::Dead)
        return;

    m_state = State::Connecting;
    std::shared_ptr<HTlsChannel> self = shared_from_this();
    m_tcp->onReadable([self]() { self->notifyReadable(); });
    handshake();
}

void HTlsChannel::onReadable(std::function<void()> handler)
{
    m_onReadable = std::move(handler);
}

bool HTlsChannel::readable() const
{
    if (m_state == State::Dead)
        return m_result != -2;
    if (m_state != State::Established || !m_ssl)
        return false;
    if (m_in.size() >= kFrameHeader)
        return true;
    return wolfSSL_pending(m_ssl) > 0;
}

void HTlsChannel::notifyReadable()
{
    if (m_onReadable)
        m_onReadable();
}

void HTlsChannel::fillInput()
{
    char tmp[16384];
    for (;;) {
        const int n = wolfSSL_read(m_ssl, tmp, static_cast<int>(sizeof(tmp)));
        if (n > 0) {
            m_in.insert(m_in.end(), tmp, tmp + n);
            continue;
        }

        const int err = wolfSSL_get_error(m_ssl, n);
        if (err == WOLFSSL_ERROR_WANT_READ || err == WOLFSSL_ERROR_WANT_WRITE)
            return;
        if (err == WOLFSSL_ERROR_ZERO_RETURN) {
            hLog() << "Tcp peer closed";
            wolfSSL_shutdown(m_ssl);
            m_state = State::Dead;
            m_result = 0;
            return;
        }

        const char *reason = wolfSSL_ERR_reason_error_string(err);
        hLog() << "Tcp read failed:" << err << (reason ? reason : "");
        m_state = State::Dead;
        m_result = -1;
        return;
    }
}

ssize_t HTlsChannel::read(char *data, size_t size)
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

    fillInput();
    if (m_state == State::Dead)
        return m_result;

    if (m_in.size() < kFrameHeader)
        return -2;

    uint32_t length = 0;
    std::memcpy(&length, m_in.data(), kFrameHeader);
    if (length == 0 || length > kMaxFrame) {
        hLog() << "Tcp frame size out of range:" << length;
        m_state = State::Dead;
        m_result = -1;
        return -1;
    }
    if (m_in.size() < kFrameHeader + length)
        return -2;

    const size_t delivered = std::min<size_t>(length, size);
    std::memcpy(data, m_in.data() + kFrameHeader, delivered);
    m_in.erase(m_in.begin(), m_in.begin() + static_cast<long>(kFrameHeader + length));
    return static_cast<ssize_t>(length);
}

ssize_t HTlsChannel::write(const char *data, size_t size)
{
    if (!m_ssl || m_state == State::Dead)
        return -1;

    if (m_state != State::Established) {
        m_queued.emplace_back(data, data + size);
        return static_cast<ssize_t>(size);
    }

    if (size > kMaxFrame) {
        hLog() << "Tcp write too large:" << size;
        return -1;
    }

    std::vector<char> frame;
    frame.reserve(kFrameHeader + size);
    appendFrameLength(frame, size);
    frame.insert(frame.end(), data, data + size);

    const int n = wolfSSL_write(m_ssl, frame.data(), static_cast<int>(frame.size()));
    return n < 0 ? -1 : static_cast<ssize_t>(size);
}

void HTlsChannel::flushQueued()
{
    for (const std::vector<char> &msg : m_queued) {
        std::vector<char> frame;
        frame.reserve(kFrameHeader + msg.size());
        appendFrameLength(frame, msg.size());
        frame.insert(frame.end(), msg.begin(), msg.end());

        const int n = wolfSSL_write(m_ssl, frame.data(), static_cast<int>(frame.size()));
        if (n != static_cast<int>(frame.size())) {
            const int err = wolfSSL_get_error(m_ssl, n);
            const char *reason = wolfSSL_ERR_reason_error_string(err);
            hLog() << "Queued tcp write failed:" << err << (reason ? reason : "");
            m_state = State::Dead;
            m_result = -1;
            m_queued.clear();
            return;
        }
    }
    m_queued.clear();
}

void HTlsChannel::close()
{
    if (m_state == State::Dead && !m_tcp)
        return;

    m_state = State::Dead;
    m_onReadable = nullptr;
    if (m_result == -2)
        m_result = -1;
    if (m_tcp) {
        HTcpChannel *tcp = m_tcp;
        m_tcp = nullptr;
        tcp->close();
    }
}

bool HTlsChannel::handshake()
{
    if (!m_ssl || !m_tcp || m_state == State::Dead)
        return false;

    int ret = 0;
    if (m_state == State::Accepting)
        ret = wolfSSL_accept(m_ssl);
    else if (m_state == State::Connecting)
        ret = wolfSSL_connect(m_ssl);
    else
        return m_state == State::Established;

    if (ret == WOLFSSL_SUCCESS) {
        const bool wasEstablished = m_state == State::Established;
        m_state = State::Established;
        if (!wasEstablished)
            flushQueued();
        return true;
    }

    const int err = wolfSSL_get_error(m_ssl, ret);
    if (err == WOLFSSL_ERROR_WANT_READ || err == WOLFSSL_ERROR_WANT_WRITE)
        return false;

    const char *reason = wolfSSL_ERR_reason_error_string(err);
    hLog() << "Tcp handshake failed:" << err << (reason ? reason : "");
    m_state = State::Dead;
    m_result = -1;
    return false;
}
