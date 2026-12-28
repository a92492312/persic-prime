#pragma once

#include <QObject>
#include <QString>
#include <QNetworkAccessManager>
#include <QEventLoop>
#include <QPointer>
#include <QSet>
#include "core/config.h"

class QNetworkReply;

class GeminiClient : public QObject {
    Q_OBJECT

public:
    explicit GeminiClient(const GeminiConfig& config, QObject* parent = nullptr);
    ~GeminiClient() override;

    void ask(const QString& question);
    void askWithContext(const QString& question, const QString& context);
    void setSystemContext(const QString& context) { m_context = context; }
    QString askBlocking(const QString& question, int timeout_ms = 30000);

signals:
    void thinking();
    void answer(const QString& text);
    void failure(const QString& error);

private slots:
    void parseResponse(QNetworkReply* reply);

private:
    void sendRequest(const QString& question, const QString& systemContext = QString());
    void applyProxy(QNetworkAccessManager* manager) const;
    bool rotateToNextAccount();

    GeminiConfig m_config;
    QSet<QString> m_triedKeys;
    QString m_activeAccountName;
    QNetworkAccessManager m_network;
    QPointer<QEventLoop> m_loop;
    QString m_lastQuestion;
    QString m_context;
    QString m_partialAnswer;
    QString m_blockingResult;
    QString m_blockingError;
    int m_timeout_ms = 30000;
    int m_cfIpIndex = 0;
    bool m_thinking = false;
    bool m_done = false;
};
