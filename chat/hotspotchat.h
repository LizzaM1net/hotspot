#ifndef HOTSPOTCHAT_H
#define HOTSPOTCHAT_H

#include "dtlschannel.h"
#include "hudpchannel.h"

#include <QQmlEngine>
#include <QObject>
#include <QSocketNotifier>
#include <QVariantList>

#include <map>
#include <memory>
#include <string>

struct WOLFSSL_CTX;

class HotspotChat : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QVariantList peers READ peers NOTIFY peersChanged FINAL)
    Q_PROPERTY(QString activeHash READ activeHash NOTIFY activeChanged FINAL)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged FINAL)
    Q_PROPERTY(bool dialogConnected READ dialogConnected NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool dialogOutgoing READ dialogOutgoing NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool dialogIncoming READ dialogIncoming NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool dialogConnecting READ dialogConnecting NOTIFY activeChanged FINAL)

public:
    explicit HotspotChat(QObject *parent = nullptr);
    ~HotspotChat();

    QVariantList peers() const;
    QString activeHash() const;
    QVariantList messages() const;
    bool dialogConnected() const;
    bool dialogOutgoing() const;
    bool dialogIncoming() const;
    bool dialogConnecting() const;

    Q_INVOKABLE void openPeer(const QString &hash);
    Q_INVOKABLE void backToLobby();
    Q_INVOKABLE void startDialog();
    Q_INVOKABLE void acceptDialog();
    Q_INVOKABLE void send(const QString &text);
    Q_INVOKABLE void sendFile(const QUrl &url);

private:
    struct Link {
        std::shared_ptr<HDtlsChannel> channel;
        char buffer[65536] = {};
    };

    struct Conversation {
        QString hash;
        QString device;
        QString preview;
        bool previewBold = false;
        bool incoming = false;
        bool outgoing = false;
        bool connecting = false;
        bool connected = false;
        bool listed = false;
        HSocketAddress peer;
        HSocketAddress observed;
        std::shared_ptr<HDtlsChannel> channel;
        QVariantList messages;
    };

    void connectRelay();
    void onUdp(HUdpChannel *udp);
    void handleRelay(ssize_t n);
    void handlePeer(const QString &hash, ssize_t n);
    void markPeerReady(const QString &hash);
    bool installEphemeralCert();
    void openPeerChannel(Conversation &conversation);
    void publish();
    Conversation *active();
    const Conversation *active() const;

    WOLFSSL_CTX *m_ctx = nullptr;
    HUdpServer m_server;
    std::map<HSocketAddress, Link> m_links;
    std::shared_ptr<HDtlsChannel> m_relay;
    HSocketAddress m_relayPeer;
    std::string m_selfHash;
    QString m_selfDevice;
    std::map<QString, Conversation> m_conversations;
    std::map<HSocketAddress, QString> m_addressToHash;
    QString m_activeHash;
    bool m_outboundAccept = false;
    bool m_deviceAnnounced = false;

signals:
    void peersChanged();
    void messagesChanged();
    void activeChanged();
};

#endif // HOTSPOTCHAT_H
