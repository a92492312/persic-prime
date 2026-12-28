#pragma once

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QString>
#include <QDateTime>
#include <QMap>
#include <QVector>
#include "core/config.h"

struct RayaDeviceInfo {
    QString key;
    QString ip;
    QString name;
    QString os;
    QString source;
    QString lastSeen;
    qint64 lastSeenTs = 0;
    int requests = 0;
    bool owner = false;
    QString access = QStringLiteral("guest"); // owner | guest | blocked
};

class Soul;
class Memory;
class AccountManager;
class Tools;

class MobileBridge : public QObject {
    Q_OBJECT
public:
    MobileBridge(Soul& soul, Memory& memory, AccountManager& accounts, Tools* tools, QObject* parent = nullptr);
    bool start(quint16 port = 8765);
    QString localAddressInfo() const;
    QVector<RayaDeviceInfo> devices() const;
    void registerLocalDevice();
    void removeDevice(const QString& key);
    void saveDevices();
    QString deviceAccess(const QString& key) const;
    void setDeviceAccess(const QString& key, const QString& access);

signals:
    void externalIncomingMessage(const QString& source, const QString& sender, const QString& question);
    void externalChatEvent(const QString& source, const QString& sender, const QString& question, const QString& answer);
    void devicesChanged();

private slots:
    void onNewConnection();

private:
    void handleHttpRequest(QTcpSocket* socket, const QByteArray& rawReq);
    void sendHttpResponse(QTcpSocket* socket, int statusCode, const QByteArray& contentType, const QByteArray& body);
    void trackDevice(const QString& ip, const QString& userAgent, const QString& source, bool owner, const QString& sender = QString());
    void loadDevices();
    QString devicesFilePath() const;

    QTcpServer m_server;
    Soul& m_soul;
    Memory& m_memory;
    AccountManager& m_accounts;
    Tools* m_tools = nullptr;
    quint16 m_port = 8765;
    QMap<QString, RayaDeviceInfo> m_devices;
};
