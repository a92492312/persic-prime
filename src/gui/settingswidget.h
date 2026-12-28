#pragma once

#include <QWidget>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <functional>
#include "core/config.h"

class AccountManager;

class SettingsWidget : public QWidget {
public:
    using ReconnectCallback = std::function<void()>;
    using DefaultsChangedCallback = std::function<void(const QString& provider, const QString& model, const QString& apiKey)>;
    using DiscordStateCallback = std::function<void(bool running)>;

    SettingsWidget(const BrainConfig& config, const ToolPolicy& policy, AccountManager& accounts);

    void setReconnectCallback(ReconnectCallback cb) { m_reconnectCb = std::move(cb); }
    void setDefaultsChangedCallback(DefaultsChangedCallback cb) { m_defaultsCb = std::move(cb); }
    void setDiscordStateCallback(DiscordStateCallback cb) { m_discordStateCb = std::move(cb); }

    QString defaultProvider() const;
    QString defaultModel() const;
    QString geminiApiKey() const;
    QString workerUrl() const;
    bool useProxy() const;
    QString proxyHost() const;
    quint16 proxyPort() const;

protected:
    void showEvent(QShowEvent* event) override;

private:
    void setupUI();
    void loadSettings();
    void saveSettings();
    void onTestTunnel();
    void onAccountAdd();
    void onAccountRemove();
    void onAccountList();
    void onAccountCredits();
    void onAccountActivate();
    void refreshAccountsLive();
    void onDiscordStart();
    void onDiscordStop();
    void updateDiscordStatus();

    BrainConfig m_config;
    ToolPolicy m_policy;
    AccountManager& m_accounts;

    QVBoxLayout* m_layout;
    QComboBox* m_defaultProvider;
    QComboBox* m_defaultModel;
    QLineEdit* m_webdriverUrl;
    QLineEdit* m_chromePath;
    QLineEdit* m_profileDir;
    QCheckBox* m_headless;
    QLineEdit* m_debuggerAddress;
    QLineEdit* m_geminiKey;
    QLineEdit* m_workerUrl;
    QLineEdit* m_geminiModel;
    QCheckBox* m_useProxy;
    QLineEdit* m_proxyHost;
    QSpinBox* m_proxyPort;
    QPushButton* m_testTunnelBtn;
    QCheckBox* m_allowShell;
    QCheckBox* m_allowSelfEdit;
    QLineEdit* m_userName;
    QPushButton* m_saveBtn;
    QPushButton* m_accountAddBtn;
    QPushButton* m_accountRemoveBtn;
    QPushButton* m_accountListBtn;
    QPushButton* m_accountCreditsBtn;
    QPushButton* m_accountActivateBtn;
    QLineEdit* m_accountNameInput;
    QLineEdit* m_accountKeyInput;
    QTableWidget* m_accountsTable;
    QTimer* m_liveCreditsTimer;
    bool m_isCheckingCredits = false;
    QLineEdit* m_discordToken = nullptr;
    QPushButton* m_discordStartBtn = nullptr;
    QPushButton* m_discordStopBtn = nullptr;
    QLabel* m_discordStatusLabel = nullptr;
    QLabel* m_statusLabel;

    ReconnectCallback m_reconnectCb;
    DefaultsChangedCallback m_defaultsCb;
    DiscordStateCallback m_discordStateCb;
};
