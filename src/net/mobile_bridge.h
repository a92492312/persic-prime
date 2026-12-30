#pragma once

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QString>
#include <QDateTime>
#include <QMap>
#include <QVector>
#include <QMutex>
#include <QJsonObject>
#include <QJsonArray>
#include <QSet>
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

    // Живое зеркало Discord: сервер (каналы, роли, участники) и весь чат в реальном времени
    QJsonObject discordState() const;
    QString discordContextForPrompt(int maxMessages = 80, bool includeDm = true) const;

signals:
    void externalIncomingMessage(const QString& source, const QString& sender, const QString& question);
    void externalChatEvent(const QString& source, const QString& sender, const QString& question, const QString& answer);
    void devicesChanged();
    void discordMirrorEvent(const QJsonObject& message);
    void discordServerUpdated(const QJsonObject& server);
    void dossierUpdated();

private slots:
    void onNewConnection();

private:
    void handleHttpRequest(QTcpSocket* socket, const QByteArray& rawReq);
    void sendHttpResponse(QTcpSocket* socket, int statusCode, const QByteArray& contentType, const QByteArray& body);
    void trackDevice(const QString& ip, const QString& userAgent, const QString& source, bool owner, const QString& sender = QString());
    void loadDevices();
    QString devicesFilePath() const;
    void handleDiscordMirror(const QByteArray& body);
    void loadDiscordState();
    void loadDiscordServerFile();
    void analyzeNextDossierPerson(const QString& preferId = QString());
    void ingestDiscordMembersToDossier(const QJsonObject& server);
    QSet<QString> discordAllowedDossierIds(const QJsonObject& server) const;
    void scheduleDiscordSave();
    void saveDiscordState();
    QString discordStateFilePath() const;

    mutable QMutex m_discordMutex;
    QJsonObject m_discordServer;
    QJsonArray m_discordMessages;
    qint64 m_discordLastEventTs = 0;
    qint64 m_discordServerFileMtime = 0;
    bool m_discordSavePending = false;
    bool m_aiAnalyzeBusy = false;

    QTcpServer m_server;
    Soul& m_soul;
    Memory& m_memory;
    AccountManager& m_accounts;
    Tools* m_tools = nullptr;
    quint16 m_port = 8765;
    QMap<QString, RayaDeviceInfo> m_devices;
};
