#pragma once

#include <QCommandLineParser>
#include <QCommandLineOption>

class Cli {
public:
    Cli();

    bool parse(int argc, char** argv);

    enum class Command {
        Gui,
        App,
        Ask,
        Persona,
        Doctor,
        Accounts,
        None
    };

    Command command() const { return m_command; }
    QString askQuestion() const { return m_askQuestion; }

    // Runtime options
    QString attach() const { return m_attach; }
    QString webdriverUrl() const { return m_webdriverUrl; }
    QString chromedriver() const { return m_chromedriver; }
    QString chrome() const { return m_chrome; }
    QString profile() const { return m_profile; }
    bool visible() const { return m_visible; }
    bool allowShell() const { return m_allowShell; }
    bool allowSelfEdit() const { return m_allowSelfEdit; }
    QString name() const { return m_name; }
    QString account() const { return m_account; }
    QString geminiKey() const { return m_geminiKey; }
    QString geminiModel() const { return m_geminiModel; }
    bool claudeCode() const { return m_claudeCode; }
    QString claudeModel() const { return m_claudeModel; }
    bool opencode() const { return m_opencode; }
    QString opencodeModel() const { return m_opencodeModel; }
    quint16 vncPort() const { return m_vncPort; }

    // Account subcommand
    enum class AccountCmd {
        Add,
        Remove,
        List
    };
    AccountCmd accountCmd() const { return m_accountCmd; }
    QString accountName() const { return m_accountName; }
    QString accountKey() const { return m_accountKey; }
    QString accountModel() const { return m_accountModel; }

private:
    void setupOptions();
    void handleHelp();

    Command m_command = Command::None;
    QString m_askQuestion;

    // Runtime options
    QString m_attach;
    QString m_webdriverUrl;
    QString m_chromedriver;
    QString m_chrome;
    QString m_profile;
    bool m_visible = false;
    bool m_allowShell = false;
    bool m_allowSelfEdit = false;
    QString m_name;
    QString m_account;
    QString m_geminiKey;
    QString m_geminiModel = "gemini-2.0-flash";
    bool m_claudeCode = false;
    QString m_claudeModel = "qwen2.5-coder:3b";
    bool m_opencode = false;
    QString m_opencodeModel = "omniroute/deepseek-web/deepseek-chat";
    quint16 m_vncPort = 0;

    // Account subcommand
    AccountCmd m_accountCmd = AccountCmd::List;
    QString m_accountName;
    QString m_accountKey;
    QString m_accountModel;

    QCommandLineParser m_parser;
};
