#include "hotspotchat.h"

#include "hproto.h"
#include "hproto_router.h"
#include "hproto_types.h"

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>
#include <wolfssl/wolfcrypt/asn_public.h>
#include <wolfssl/wolfcrypt/ecc.h>
#include <wolfssl/wolfcrypt/random.h>

#include <QFile>
#include <QTemporaryFile>
#include <QStandardPaths>
#include <QGuiApplication>
#include <QDateTime>
#include <QHostAddress>

#include <cstring>

HotspotChat::HotspotChat(QObject *parent)
    : QObject{parent}
    , m_server(INADDR_ANY, 0, [this](HUdpChannel *channel) {
        onUdp(channel);
    })
{
    if (wolfSSL_Init() != WOLFSSL_SUCCESS) {
        hLog() << "wolfSSL_Init failed";
        return;
    }

    m_ctx = wolfSSL_CTX_new(wolfDTLSv1_3_method());
    if (!m_ctx) {
        hLog() << "wolfSSL_CTX_new failed";
        return;
    }
    if (wolfSSL_CTX_load_verify_locations(m_ctx, HOTSPOT_SERVER_CERT, nullptr) != WOLFSSL_SUCCESS)
        hLog() << "Server certificate loading failed";
    if (!installEphemeralCert())
        hLog() << "Ephemeral certificate generation failed";

    auto *notifier = new QSocketNotifier(m_server.sockfd(), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated,
        this, [this](){
            m_server.processDatagram();
        });
}

HotspotChat::~HotspotChat() {
    m_currentConnection.reset();
    for (auto &entry : m_links)
        if (entry.second.channel)
            entry.second.channel->close();
    m_links.clear();
    if (m_ctx) {
        wolfSSL_CTX_free(m_ctx);
        m_ctx = nullptr;
    }
    wolfSSL_Cleanup();
}

bool HotspotChat::installEphemeralCert()
{
    WC_RNG rng;
    if (wc_InitRng(&rng) != 0)
        return false;

    ecc_key key;
    wc_ecc_init(&key);
    bool ok = false;
    if (wc_ecc_make_key(&rng, 32, &key) == 0) {
        Cert cert;
        wc_InitCert(&cert);
        cert.sigType = CTC_SHA256wECDSA;
        cert.daysValid = 1;
        cert.selfSigned = 1;
        std::strncpy(cert.subject.commonName, "hotspot", sizeof(cert.subject.commonName) - 1);
        std::strncpy(cert.issuer.commonName, "hotspot", sizeof(cert.issuer.commonName) - 1);

        unsigned char der[4096];
        int bodySz = wc_MakeCert(&cert, der, sizeof(der), nullptr, &key, &rng);
        int derSz = bodySz > 0 ? wc_SignCert(bodySz, cert.sigType, der, sizeof(der), nullptr, &key, &rng) : bodySz;
        unsigned char keyDer[1024];
        int keySz = derSz > 0 ? wc_EccKeyToDer(&key, keyDer, sizeof(keyDer)) : -1;
        if (keySz > 0
            && wolfSSL_CTX_use_certificate_buffer(m_ctx, der, derSz, WOLFSSL_FILETYPE_ASN1) == WOLFSSL_SUCCESS
            && wolfSSL_CTX_use_PrivateKey_buffer(m_ctx, keyDer, keySz, WOLFSSL_FILETYPE_ASN1) == WOLFSSL_SUCCESS) {
            ok = true;
            hLog() << "Generated client certificate";
        }
    }

    wc_ecc_free(&key);
    wc_FreeRng(&rng);
    return ok;
}

quint16 HotspotChat::port() {
    return m_server.address().port();
}

QUrl HotspotChat::url() const {
    return m_url;
}

void HotspotChat::setUrl(const QUrl &newUrl) {
    if (m_url == newUrl)
        return;

    m_url = newUrl;
    emit urlChanged();

    std::variant<std::monostate, RouterCreateWaitroomRequest> var = RouterCreateWaitroomRequest{ m_server.address() };
    QByteArray arr(hproto_size(var), Qt::Uninitialized);
    hproto_write(var, arr.data());

    HSocketAddress peer(QHostAddress(m_url.host()).toIPv4Address(), m_url.port());
    HSocketAddress local = m_server.address();
    m_verifyPeer = !m_gotRedirect;
    m_outboundAccept = m_gotRedirect && local < peer;

    if (m_currentConnection) {
        m_currentConnection->close();
        m_links.erase(m_currentPeer);
        m_currentConnection.reset();
    }

    m_currentPeer = peer;
    m_server.channelToAddress(peer);
    auto it = m_links.find(peer);
    if (it == m_links.end())
        return;
    m_currentConnection = it->second.channel;
    m_currentConnection->write(arr.data(), arr.size());
}

bool HotspotChat::connected() {
    return m_connectionState == ConnectedToPeer;
}

QVariantList HotspotChat::messages() const {
    return m_messages;
}

void HotspotChat::send(QString text) {
    if (!m_currentConnection)
        return;

    std::variant<std::monostate, std::string> var = text.toStdString();
    QByteArray arr(hproto_size(var), Qt::Uninitialized);
    hproto_write(var, arr.data());

    m_currentConnection->write(arr.data(), arr.size());

    m_messages.append(QVariantMap({{"from", "local"}, {"type", "text"}, {"path", ""}, {"text", text}}));
    emit messagesChanged();
}

void HotspotChat::sendFile(QUrl url) {
    if (!m_currentConnection)
        return;

    if (url.scheme() != "file")
        return;

    QFile file(url.toLocalFile());
    if (!file.open(QFile::ReadOnly))
        return;

    QByteArray content = file.readAll();
    file.close();
    std::vector<char> contentVector(content.begin(), content.end());

    QString name = file.fileName();
    name = name.mid(name.lastIndexOf("/")+1);
    std::variant<std::monostate, HotspotFile> var = HotspotFile{name.toStdString(), contentVector};
    QByteArray arr(hproto_size(var), Qt::Uninitialized);
    hproto_write(var, arr.data());

    m_currentConnection->write(arr.data(), arr.size());

    m_messages.append(QVariantMap({{"from", "local"}, {"type", "file"}, {"path", "file://" + file.fileName()}, {"text", name}}));
    emit messagesChanged();
}

HotspotChat::ConnectionState HotspotChat::connectionState() const
{
    return m_connectionState;
}

void HotspotChat::setConnectionState(ConnectionState newConnectionState)
{
    if (m_connectionState == newConnectionState)
        return;
    m_connectionState = newConnectionState;
    emit connectionStateChanged();
}

void HotspotChat::onUdp(HUdpChannel *udp) {
    if (!m_ctx)
        return;

    auto dtls = std::make_shared<HDtlsChannel>(udp, m_ctx);
    auto &link = m_links[udp->peer()];
    link.channel = dtls;

    HSocketAddress peer = udp->peer();
    dtls->onReadable([this, peer, dtls]() {
        for (;;) {
            auto it = m_links.find(peer);
            if (it == m_links.end())
                return;
            ssize_t n = dtls->read(it->second.buffer, sizeof(it->second.buffer));
            if (n == -2)
                return;
            handlePlaintext(peer, n);
            if (n <= 0)
                return;
        }
    });

    if (udp->readable() || m_outboundAccept) {
        dtls->accept();
    } else {
        if (m_verifyPeer)
            dtls->setVerifyPeer(true);
        dtls->connect();
    }
}

void HotspotChat::handlePlaintext(HSocketAddress peer, ssize_t n) {
    auto it = m_links.find(peer);
    if (it == m_links.end())
        return;

    std::shared_ptr<HDtlsChannel> channel = it->second.channel;
    if (n <= 0) {
        if (m_currentPeer == peer)
            m_currentConnection.reset();
        m_links.erase(it);
        channel->close();
        return;
    }

    hLog() << "Got new data";
    std::variant<std::monostate, std::string, RouterRedirectAnswer, HotspotFile, RouterGreet> var = hproto_read<decltype(var)>(it->second.buffer);
    if (std::string *string = std::get_if<std::string>(&var)) {
        QString text = QString::fromStdString(*string);
        m_messages.append(QVariantMap({{"from", "remote"}, {"type", "text"}, {"path", ""}, {"text", text}}));
        emit messagesChanged();
    } else if (RouterRedirectAnswer *answer = std::get_if<RouterRedirectAnswer>(&var)) {
        QHostAddress addr(answer->peerAddress.ip());
        QUrl url;
        url.setScheme("h");
        url.setHost(addr.toString());
        url.setPort(answer->peerAddress.port());

        if (url.isValid()) {
            m_gotRedirect = true;
            emit redirected(url);
        }
    } else if (HotspotFile *file = std::get_if<HotspotFile>(&var)) {
        QString name = QString::fromStdString(file->name);
        QFile tmpFile(QStandardPaths::standardLocations(QStandardPaths::DownloadLocation).first()+"/"+name.first(name.lastIndexOf("."))+QDateTime::currentDateTime().toString("HH:mm:ss")+name.mid(name.lastIndexOf(".")));
        if (!tmpFile.open(QFile::WriteOnly))
            return;
        std::vector<char> contents = file->data;
        tmpFile.write(contents.data(), contents.size());
        tmpFile.close();
        m_messages.append(QVariantMap({{"from", "remote"}, {"type", "file"}, {"path", "file://" + tmpFile.fileName()}, {"text", name}}));
        emit messagesChanged();
    } else if (std::get_if<RouterGreet>(&var)) {
        qWarning() << "got greet";
    } else {
        qWarning() << "got trash";
    }
}
