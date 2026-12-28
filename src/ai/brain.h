#pragma once

#include <memory>
#include <QObject>
#include <QString>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QEventLoop>
#include "core/config.h"
#include "ai/gemini.h"

class Brain : public QObject {
    Q_OBJECT

public:
    static std::unique_ptr<Brain> createBrowser(const BrainConfig& config, QObject* parent = nullptr);

    Brain(const Brain&) = delete;
    Brain& operator=(const Brain&) = delete;
    ~Brain() override = default;

    // Browser operations
    bool newDialog();
    bool sendMessage(const QString& message);
    QString getLastResponse();
    void shutdown();

    // Status
    bool isConnected() const { return m_connected; }
    QString status() const { return m_status; }

    // Blocking ask
    QString ask(const QString& question, const QString& persona = QString());

    // Diagnose environment
    struct Diagnosis {
        QString chrome;
        QString chromedriver;
        bool driver_running = false;
        bool version_match = false;
        bool saved_session = false;
    };
    static Diagnosis diagnose(const BrainConfig& config);

signals:
    void thinking();
    void answer(const QString& text);
    void notice(const QString& text);
    void failure(const QString& text);

private:
    explicit Brain(const BrainConfig& config, QObject* parent = nullptr);

    bool connectToBrowser();
    QString executeCdp(const QString& command, const QVariantMap& params = QVariantMap());
    QString waitForDialog(int timeout_ms = 30000);
    bool checkSession();
    QString waitForResponse();

    BrainConfig m_config;
    QNetworkAccessManager m_network;
    QString m_webdriverUrl;
    bool m_connected = false;
    QString m_status;
    QString m_lastResponse;
    QString m_pageId;
    QString m_sessionId;
    int m_timeout_ms = 30000;

    // For blocking calls
    QEventLoop* m_loop = nullptr;
    QString m_blockingResult;
    QString m_blockingError;
};
