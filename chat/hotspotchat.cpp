#include "hotspotchat.h"

#include "hproto.h"
#include "hproto_router.h"
#include "hproto_types.h"

#include <wolfssl/options.h>
#include <wolfssl/ssl.h>
#include <wolfssl/wolfcrypt/asn_public.h>
#include <wolfssl/wolfcrypt/ecc.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/wolfcrypt/sha256.h>

#include <QFile>
#include <QStandardPaths>
#include <QDateTime>
#include <QHostAddress>
#include <QTimer>
#include <QDir>
#include <QSysInfo>

#if defined(Q_OS_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/ps/IOPowerSources.h>
#include <IOKit/ps/IOPSKeys.h>
#endif

#include <cstring>
#include <set>
#include <sstream>
#include <type_traits>

#include <QUrl>

namespace {

constexpr char kRelayHost[] = "48.102.22.40";
constexpr uint16_t kRelayPort = 17171;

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

QString detectDeviceKind()
{
#if defined(Q_OS_ANDROID)
    return QStringLiteral("phone");
#elif defined(Q_OS_WIN)
    return QStringLiteral("desktop");
#elif defined(Q_OS_MACOS)
    bool laptop = false;
    CFTypeRef blob = IOPSCopyPowerSourcesInfo();
    CFArrayRef sources = blob ? IOPSCopyPowerSourcesList(blob) : nullptr;
    if (sources) {
        for (CFIndex i = 0; i < CFArrayGetCount(sources); ++i) {
            CFDictionaryRef info = IOPSGetPowerSourceDescription(blob, CFArrayGetValueAtIndex(sources, i));
            if (!info)
                continue;
            CFStringRef type = static_cast<CFStringRef>(CFDictionaryGetValue(info, CFSTR(kIOPSTypeKey)));
            if (type && CFStringCompare(type, CFSTR(kIOPSInternalBatteryType), 0) == kCFCompareEqualTo)
                laptop = true;
        }
        CFRelease(sources);
    }
    if (blob)
        CFRelease(blob);
    return laptop ? QStringLiteral("laptop") : QStringLiteral("desktop");
#else
    QDir supplies(QStringLiteral("/sys/class/power_supply"));
    const QStringList names = supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : names) {
        QFile type(supplies.filePath(name) + QStringLiteral("/type"));
        if (type.open(QIODevice::ReadOnly) && type.readAll().trimmed() == "Battery")
            return QStringLiteral("laptop");
    }
    return QStringLiteral("desktop");
#endif
}

void writeTo(HDtlsChannel *channel, const auto &message)
{
    using Message = std::decay_t<decltype(message)>;
    std::variant<std::monostate, Message> packet = message;
    std::vector<char> buf(hproto_size(packet));
    hproto_write(packet, buf.data());
    channel->write(buf.data(), buf.size());
}

} // namespace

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
    QFile certFile(QStringLiteral(":/hotspot/server-cert.pem"));
    if (!certFile.open(QIODevice::ReadOnly)) {
        hLog() << "Server certificate loading failed";
    } else {
        const QByteArray pem = certFile.readAll();
        if (wolfSSL_CTX_load_verify_buffer(m_ctx,
                reinterpret_cast<const unsigned char *>(pem.constData()),
                pem.size(), WOLFSSL_FILETYPE_PEM) != WOLFSSL_SUCCESS)
            hLog() << "Server certificate loading failed";
    }
    if (!installEphemeralCert())
        hLog() << "Ephemeral certificate generation failed";
    m_selfDevice = detectDeviceKind();
    hLog() << "Device" << m_selfDevice.toStdString();

    auto *notifier = new QSocketNotifier(static_cast<qintptr>(m_server.sockfd()), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated,
        this, [this](){
            m_server.processDatagram();
        });

    connectRelay();

    auto *heartbeat = new QTimer(this);
    connect(heartbeat, &QTimer::timeout, this, [this]() {
        if (m_relay && m_relay->established()) {
            writeTo(m_relay.get(), LobbyHeartbeat{});
            writeTo(m_relay.get(), LobbyDevice{m_selfDevice.toStdString()});
        }
    });
    heartbeat->start(1000);
}

HotspotChat::~HotspotChat()
{
    m_relay.reset();
    for (auto &entry : m_conversations)
        entry.second.channel.reset();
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
            m_selfHash = sha256Hex(der, derSz);
            ok = !m_selfHash.empty();
            hLog() << "Generated client certificate" << m_selfHash;
        }
    }

    wc_ecc_free(&key);
    wc_FreeRng(&rng);
    return ok;
}

void HotspotChat::connectRelay()
{
    m_relayPeer = HSocketAddress(QHostAddress(kRelayHost).toIPv4Address(), kRelayPort);
    m_outboundAccept = false;
    m_server.channelToAddress(m_relayPeer);
    auto it = m_links.find(m_relayPeer);
    if (it == m_links.end())
        return;
    m_relay = it->second.channel;
}

QVariantList HotspotChat::peers() const
{
    QVariantList list;
    // The current device stays first and is not a chat target.
    list.append(QVariantMap{
        {"hash", QString::fromStdString(m_selfHash)},
        {"device", m_selfDevice},
        {"preview", ""},
        {"previewBold", false},
        {"incoming", false},
        {"connected", false},
        {"self", true},
    });
    for (const auto &entry : m_conversations) {
        const Conversation &conversation = entry.second;
        if (!conversation.listed && !conversation.connected)
            continue;
        list.append(QVariantMap{
            {"hash", conversation.hash},
            {"device", conversation.device.isEmpty() ? QStringLiteral("desktop") : conversation.device},
            {"preview", conversation.preview},
            {"previewBold", conversation.previewBold},
            {"incoming", conversation.incoming},
            {"connected", conversation.connected},
            {"self", false},
        });
    }
    return list;
}

QString HotspotChat::activeHash() const
{
    return m_activeHash;
}

QVariantList HotspotChat::messages() const
{
    const Conversation *conversation = active();
    return conversation ? conversation->messages : QVariantList{};
}

bool HotspotChat::dialogConnected() const
{
    const Conversation *conversation = active();
    return conversation && conversation->connected;
}

bool HotspotChat::dialogOutgoing() const
{
    const Conversation *conversation = active();
    return conversation && conversation->outgoing && !conversation->connected;
}

bool HotspotChat::dialogIncoming() const
{
    const Conversation *conversation = active();
    return conversation && conversation->incoming && !conversation->connected;
}

bool HotspotChat::dialogConnecting() const
{
    const Conversation *conversation = active();
    return conversation && conversation->connecting && !conversation->connected;
}

HotspotChat::Conversation *HotspotChat::active()
{
    auto it = m_conversations.find(m_activeHash);
    return it == m_conversations.end() ? nullptr : &it->second;
}

const HotspotChat::Conversation *HotspotChat::active() const
{
    auto it = m_conversations.find(m_activeHash);
    return it == m_conversations.end() ? nullptr : &it->second;
}

void HotspotChat::publish()
{
    emit peersChanged();
    emit messagesChanged();
    emit activeChanged();
}

void HotspotChat::openPeer(const QString &hash)
{
    if (hash == QString::fromStdString(m_selfHash) || !m_conversations.contains(hash))
        return;
    m_activeHash = hash;
    publish();
}

void HotspotChat::backToLobby()
{
    m_activeHash.clear();
    publish();
}

void HotspotChat::startDialog()
{
    Conversation *conversation = active();
    if (!conversation || !m_relay || conversation->connected || conversation->outgoing)
        return;

    conversation->outgoing = true;
    conversation->preview = QStringLiteral("Waiting for peer");
    conversation->previewBold = false;
    writeTo(m_relay.get(), LobbyConnectRequest{conversation->hash.toStdString()});
    publish();
}

void HotspotChat::acceptDialog()
{
    Conversation *conversation = active();
    if (!conversation || !m_relay || !conversation->incoming || conversation->connected)
        return;

    conversation->incoming = false;
    conversation->preview = QStringLiteral("Connecting");
    conversation->previewBold = false;
    writeTo(m_relay.get(), LobbyConnectAccept{conversation->hash.toStdString()});
    publish();
}

void HotspotChat::send(const QString &text)
{
    Conversation *conversation = active();
    if (!conversation || !conversation->channel || !conversation->connected)
        return;

    writeTo(conversation->channel.get(), text.toStdString());
    conversation->messages.append(QVariantMap{
        {"from", "local"}, {"type", "text"}, {"path", ""}, {"text", text}});
    conversation->preview = text;
    conversation->previewBold = false;
    publish();
}

void HotspotChat::sendFile(const QUrl &url)
{
    Conversation *conversation = active();
    if (!conversation || !conversation->channel || !conversation->connected)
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
    name = name.mid(name.lastIndexOf("/") + 1);
    writeTo(conversation->channel.get(), HotspotFile{name.toStdString(), contentVector});

    conversation->messages.append(QVariantMap{
        {"from", "local"}, {"type", "file"}, {"path", "file://" + file.fileName()}, {"text", name}});
    conversation->preview = name;
    conversation->previewBold = false;
    publish();
}

void HotspotChat::openPeerChannel(Conversation &conversation)
{
    m_addressToHash[conversation.peer] = conversation.hash;
    m_outboundAccept = conversation.observed < conversation.peer;
    m_server.channelToAddress(conversation.peer);
    auto it = m_links.find(conversation.peer);
    if (it == m_links.end())
        return;
    conversation.channel = it->second.channel;
}

void HotspotChat::onUdp(HUdpChannel *udp)
{
    if (!m_ctx)
        return;

    auto dtls = std::make_shared<HDtlsChannel>(udp, m_ctx);
    auto &link = m_links[udp->peer()];
    link.channel = dtls;

    const bool toRelay = udp->peer() == m_relayPeer;
    HSocketAddress peer = udp->peer();
    dtls->onReadable([this, peer, dtls, toRelay]() {
        for (;;) {
            auto it = m_links.find(peer);
            if (it == m_links.end())
                return;
            ssize_t n = dtls->read(it->second.buffer, sizeof(it->second.buffer));
            if (!toRelay) {
                if (auto hash = m_addressToHash.find(peer); hash != m_addressToHash.end())
                    markPeerReady(hash->second);
            }
            if (n == -2)
                return;
            if (toRelay) {
                if (!m_deviceAnnounced && dtls->established()) {
                    m_deviceAnnounced = true;
                    writeTo(dtls.get(), LobbyDevice{m_selfDevice.toStdString()});
                }
                handleRelay(n);
            }
            else if (auto hash = m_addressToHash.find(peer); hash != m_addressToHash.end())
                handlePeer(hash->second, n);
            if (n <= 0)
                return;
        }
    });

    if (toRelay) {
        dtls->setVerifyPeer(true);
        dtls->connect();
        return;
    }

    dtls->acceptAnyPeerCertificate();
    if (udp->readable() || m_outboundAccept)
        dtls->accept();
    else
        dtls->connect();
}

void HotspotChat::handleRelay(ssize_t n)
{
    auto it = m_links.find(m_relayPeer);
    if (it == m_links.end())
        return;

    std::shared_ptr<HDtlsChannel> channel = it->second.channel;
    if (n <= 0) {
        m_relay.reset();
        m_links.erase(it);
        channel->close();
        return;
    }

    using RelayMessage = std::variant<std::monostate, LobbyPeerList, LobbyConnectOffer, RouterRedirectAnswer>;
    RelayMessage message = hproto_read<RelayMessage>(it->second.buffer);

    if (auto *list = std::get_if<LobbyPeerList>(&message)) {
        std::set<QString> present;
        std::stringstream lines(list->hashes);
        std::string line;
        while (std::getline(lines, line)) {
            if (line.empty())
                continue;
            const auto split = line.find(' ');
            std::string hash = split == std::string::npos ? line : line.substr(0, split);
            std::string device = split == std::string::npos ? "desktop" : line.substr(split + 1);
            QString key = QString::fromStdString(hash);
            present.insert(key);
            Conversation &conversation = m_conversations[key];
            conversation.hash = key;
            conversation.device = QString::fromStdString(device);
            conversation.listed = true;
        }
        for (auto entry = m_conversations.begin(); entry != m_conversations.end();) {
            if (present.contains(entry->first)) {
                ++entry;
                continue;
            }
            entry->second.listed = false;
            if (!entry->second.connected && entry->second.messages.isEmpty())
                entry = m_conversations.erase(entry);
            else
                ++entry;
        }
        publish();
        return;
    }

    if (auto *offer = std::get_if<LobbyConnectOffer>(&message)) {
        QString hash = QString::fromStdString(offer->peerHash);
        Conversation &conversation = m_conversations[hash];
        conversation.hash = hash;
        conversation.listed = true;
        conversation.incoming = true;
        conversation.preview = QStringLiteral("Connection requested");
        conversation.previewBold = true;
        hLog() << "Connection requested by" << offer->peerHash;
        publish();
        return;
    }

    if (auto *answer = std::get_if<RouterRedirectAnswer>(&message)) {
        QString hash = QString::fromStdString(answer->peerHash);
        Conversation &conversation = m_conversations[hash];
        conversation.hash = hash;
        conversation.peer = answer->peerAddress;
        conversation.observed = answer->observedAddress;
        conversation.incoming = false;
        conversation.outgoing = false;
        conversation.connecting = true;
        conversation.preview = QStringLiteral("Connecting");
        conversation.previewBold = false;
        openPeerChannel(conversation);
        hLog() << "Redirected to" << answer->peerHash;
        publish();
    }
}

void HotspotChat::markPeerReady(const QString &hash)
{
    auto conversationIt = m_conversations.find(hash);
    if (conversationIt == m_conversations.end())
        return;

    Conversation &conversation = conversationIt->second;
    if (!conversation.channel || !conversation.channel->established())
        return;

    const QString seen = QString::fromStdString(conversation.channel->peerCertificateHash());
    if (seen != hash) {
        hLog() << "Peer certificate hash mismatch";
        conversation.connected = false;
        conversation.connecting = false;
        publish();
        return;
    }

    if (conversation.connected)
        return;

    conversation.connected = true;
    conversation.connecting = false;
    conversation.incoming = false;
    conversation.outgoing = false;
    conversation.preview = QStringLiteral("Connected");
    conversation.previewBold = false;
    publish();
}

void HotspotChat::handlePeer(const QString &hash, ssize_t n)
{
    auto conversationIt = m_conversations.find(hash);
    if (conversationIt == m_conversations.end())
        return;

    Conversation &conversation = conversationIt->second;
    std::shared_ptr<HDtlsChannel> channel = conversation.channel;
    if (n <= 0) {
        conversation.connected = false;
        conversation.channel.reset();
        auto link = m_links.find(conversation.peer);
        if (link != m_links.end()) {
            std::shared_ptr<HDtlsChannel> closed = link->second.channel;
            m_links.erase(link);
            if (closed)
                closed->close();
        }
        publish();
        return;
    }

    if (!channel)
        return;

    const QString seen = QString::fromStdString(channel->peerCertificateHash());
    if (seen != hash) {
        hLog() << "Peer certificate hash mismatch";
        conversation.connected = false;
        publish();
        return;
    }

    conversation.connected = true;
    conversation.incoming = false;
    conversation.outgoing = false;

    using PeerMessage = std::variant<std::monostate, std::string, HotspotFile>;
    auto link = m_links.find(conversation.peer);
    if (link == m_links.end())
        return;
    PeerMessage message = hproto_read<PeerMessage>(link->second.buffer);

    if (auto *text = std::get_if<std::string>(&message)) {
        QString body = QString::fromStdString(*text);
        conversation.messages.append(QVariantMap{
            {"from", "remote"}, {"type", "text"}, {"path", ""}, {"text", body}});
        conversation.preview = body;
        conversation.previewBold = false;
    } else if (auto *file = std::get_if<HotspotFile>(&message)) {
        QString name = QString::fromStdString(file->name);
        QString path = QStandardPaths::standardLocations(QStandardPaths::DownloadLocation).first()
            + "/" + name.first(name.lastIndexOf("."))
            + QDateTime::currentDateTime().toString("HH:mm:ss")
            + name.mid(name.lastIndexOf("."));
        QFile tmpFile(path);
        if (!tmpFile.open(QFile::WriteOnly))
            return;
        tmpFile.write(file->data.data(), static_cast<qint64>(file->data.size()));
        tmpFile.close();
        conversation.messages.append(QVariantMap{
            {"from", "remote"}, {"type", "file"}, {"path", "file://" + tmpFile.fileName()}, {"text", name}});
        conversation.preview = name;
        conversation.previewBold = false;
    }
    publish();
}
