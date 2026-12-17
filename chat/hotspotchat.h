#ifndef HOTSPOTCHAT_H
#define HOTSPOTCHAT_H

#include "dtlschannel.h"
#include "hudpchannel.h"

#include <QQmlEngine>
#include <QObject>
#include <QSocketNotifier>
#include <map>
#include <memory>

struct WOLFSSL_CTX;

class HotspotChat : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(quint16 port READ port NOTIFY portChanged FINAL)
    Q_PROPERTY(QUrl url READ url WRITE setUrl NOTIFY urlChanged FINAL)
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged FINAL)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged FINAL)
    Q_PROPERTY(ConnectionState connectionState READ connectionState NOTIFY connectionStateChanged FINAL)

public:
    enum ConnectionState {
        Disconnected,
        ConnectedToRouter,
        ConnectedToPeer
    }; Q_ENUM(ConnectionState)

public:
    explicit HotspotChat(QObject *parent = nullptr);
    ~HotspotChat();

    quint16 port();

    QUrl url() const;
    void setUrl(const QUrl &url);

    bool connected();

    QVariantList messages() const;

    Q_INVOKABLE void send(QString text);

    Q_INVOKABLE void sendFile(QUrl url);

    ConnectionState connectionState() const;

private:
    struct Link {
        std::shared_ptr<HDtlsChannel> channel;
        char buffer[65536] = {};
    };

    void setConnectionState(ConnectionState newConnectionState);
    void onUdp(HUdpChannel *udp);
    void handlePlaintext(HSocketAddress peer, ssize_t n);
    bool installEphemeralCert();

    WOLFSSL_CTX *m_ctx = nullptr;
    HUdpServer m_server;
    std::map<HSocketAddress, Link> m_links;
    std::shared_ptr<HDtlsChannel> m_currentConnection;
    HSocketAddress m_currentPeer;
    bool m_gotRedirect = false;
    bool m_outboundAccept = false;
    bool m_verifyPeer = false;
    QUrl m_url;
    QVariantList m_messages;

    ConnectionState m_connectionState = Disconnected;

signals:
    void portChanged();
    void urlChanged();
    void connectedChanged();
    void messagesChanged();

    void redirected(QUrl url);

    void connectionStateChanged();
};

#endif // HOTSPOTCHAT_H
