#pragma once
#include <QProcess>
#include <QPushButton>

#include <memory>
#include <QWidget>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QMenuBar>
#include <QStatusBar>
#include <QLabel>
#include <QNetworkAccessManager>
#include "core/config.h"
#include "ai/soul.h"
#include "ai/memory.h"
#include "ai/accounts.h"
#include "ai/gemini.h"
#include "ai/brain.h"
#include "ai/tools.h"
#include "ai/agent.h"
#include "net/mobile_bridge.h"

class ChatWidget;
class DossierWidget;
class ConverterWidget;
class MemoryWidget;
class SettingsWidget;
class DiscordWidget;
class QTableWidget;

class MainWindow : public QWidget {
public:
    void closeEvent(QCloseEvent* event) override;
    explicit MainWindow(const BrainConfig& config, const ToolPolicy& policy,
                        const QString& userName = QString());
    ~MainWindow() override;

    QWidget* nativeWindow() { return this; }

private:

    void setupUI();
    void setupTheme();
    void setupActions();
    void createTabs();
    void handleUserAsk(const QString& question, const QString& provider, const QString& model);
    void handleImprove(const QString& focus);
    void startOpenCodeEvents();
    void handleOpenCodeSse(const QByteArray& payload);
    void setOpenCodeHologram(const QString& state, const QString& detail = QString());

    BrainConfig m_config;
    ToolPolicy m_policy;
    QString m_userName;
    QList<QPair<QString, QString>> m_chatHistory;

    Soul m_soul;
    Memory m_memory;
    AccountManager m_accounts;

    std::unique_ptr<GeminiClient> m_gemini;
    std::unique_ptr<Brain> m_brain;
    std::unique_ptr<Tools> m_tools;
    std::unique_ptr<Agent> m_agent;
    std::unique_ptr<MobileBridge> m_mobileBridge;
    QProcess* m_discordProc = nullptr;
    bool m_discordAutoRestart = true;

    QStackedWidget* m_tabs;
    ChatWidget* m_chatWidget;
    DossierWidget* m_dossierWidget;
    ConverterWidget* m_converterWidget;
    MemoryWidget* m_memoryWidget;
    SettingsWidget* m_settingsWidget;
    DiscordWidget* m_discordWidget = nullptr;
    QTableWidget* m_devicesWidget = nullptr;

    QMenuBar* m_menuBar;
    QStatusBar* m_statusBar;
    QLabel* m_statusLabel;
    QNetworkAccessManager m_network;
    QNetworkAccessManager m_ocNet;
    QNetworkReply* m_ocEventsReply = nullptr;
    QByteArray m_ocEventBuffer;
    bool m_ocReconnectScheduled = false;
};
