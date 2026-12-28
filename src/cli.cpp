#include "cli.h"
#include <QCoreApplication>
#include <QTextStream>

static QTextStream cout(stdout);

Cli::Cli() {
    setupOptions();
}

void Cli::setupOptions() {
    m_parser.setApplicationDescription("П.Е.Р.С.И.К. «ПРАЙМ» — фрактальная личность Райи Абер");
    m_parser.addHelpOption();
    m_parser.addVersionOption();

    // Subcommands
    QCommandLineOption guiOpt(QStringList() << "gui", "графическое окно (Xvfb + Chrome)");
    QCommandLineOption appOpt(QStringList() << "app", "терминал (TUI, Xvfb + Chrome)");
    QCommandLineOption askOpt(QStringList() << "ask", "один вопрос", "question");
    QCommandLineOption personaOpt(QStringList() << "persona", "текущее досье и путь к нему");
    QCommandLineOption doctorOpt(QStringList() << "doctor", "проверка окружения");
    QCommandLineOption accountsOpt(QStringList() << "accounts", "управление аккаунтами Gemini");

    // Runtime options
    QCommandLineOption attachOpt(QStringList() << "attach", "подключиться к Chrome (127.0.0.1:9222)", "address");
    QCommandLineOption webdriverOpt(QStringList() << "webdriver-url", "адрес chromedriver", "url");
    QCommandLineOption chromedriverOpt(QStringList() << "chromedriver", "путь к chromedriver", "path");
    QCommandLineOption chromeOpt(QStringList() << "chrome", "путь к Chrome/Chromium", "path");
    QCommandLineOption profileOpt(QStringList() << "profile", "каталог профиля браузера", "path");
    QCommandLineOption visibleOpt(QStringList() << "visible", "показать окно браузера");
    QCommandLineOption allowShellOpt(QStringList() << "allow-shell", "разрешить bash");
    QCommandLineOption allowSelfEditOpt(QStringList() << "allow-self-edit", "разрешить редактирование досье");
    QCommandLineOption nameOpt(QStringList() << "name", "имя Носителя", "name");
    QCommandLineOption accountOpt(QStringList() << "account", "имя аккаунта Gemini", "name");
    QCommandLineOption geminiKeyOpt(QStringList() << "gemini-key", "Gemini API ключ", "key");
    QCommandLineOption geminiModelOpt(QStringList() << "gemini-model", "модель Gemini", "model", "gemini-2.0-flash");
    QCommandLineOption claudeCodeOpt(QStringList() << "claude-code", "использовать локальный Claude Code");
    QCommandLineOption claudeModelOpt(QStringList() << "claude-model", "модель для Claude Code", "model", "qwen2.5-coder:3b");
    QCommandLineOption opencodeOpt(QStringList() << "opencode", "использовать OpenCode CLI");
    QCommandLineOption opencodeModelOpt(QStringList() << "opencode-model", "модель для OpenCode", "model", "omniroute/deepseek-web/deepseek-chat");
    QCommandLineOption vncOpt(QStringList() << "vnc", "порт VNC (0 = выкл)", "port", "0");

    // Account subcommands
    QCommandLineOption accountAddOpt(QStringList() << "add", "добавить аккаунт <имя> <ключ> [модель]", "add");
    QCommandLineOption accountRemoveOpt(QStringList() << "remove", "удалить аккаунт", "name");
    QCommandLineOption accountListOpt(QStringList() << "list", "список аккаунтов");

    m_parser.addOption(guiOpt);
    m_parser.addOption(appOpt);
    m_parser.addOption(askOpt);
    m_parser.addOption(personaOpt);
    m_parser.addOption(doctorOpt);
    m_parser.addOption(accountsOpt);

    m_parser.addOption(attachOpt);
    m_parser.addOption(webdriverOpt);
    m_parser.addOption(chromedriverOpt);
    m_parser.addOption(chromeOpt);
    m_parser.addOption(profileOpt);
    m_parser.addOption(visibleOpt);
    m_parser.addOption(allowShellOpt);
    m_parser.addOption(allowSelfEditOpt);
    m_parser.addOption(nameOpt);
    m_parser.addOption(accountOpt);
    m_parser.addOption(geminiKeyOpt);
    m_parser.addOption(geminiModelOpt);
    m_parser.addOption(claudeCodeOpt);
    m_parser.addOption(claudeModelOpt);
    m_parser.addOption(opencodeOpt);
    m_parser.addOption(opencodeModelOpt);
    m_parser.addOption(vncOpt);
}

bool Cli::parse(int, char**) {
    m_parser.process(QCoreApplication::arguments());

    // Determine subcommand
    if (m_parser.isSet("gui")) {
        m_command = Command::Gui;
    } else if (m_parser.isSet("app")) {
        m_command = Command::App;
    } else if (m_parser.isSet("ask")) {
        m_command = Command::Ask;
        m_askQuestion = m_parser.value("ask");
    } else if (m_parser.isSet("persona")) {
        m_command = Command::Persona;
    } else if (m_parser.isSet("doctor")) {
        m_command = Command::Doctor;
    } else if (m_parser.isSet("accounts")) {
        m_command = Command::Accounts;
    } else {
        m_parser.showHelp(1);
    }

    // Parse runtime options
    m_attach = m_parser.value("attach");
    m_webdriverUrl = m_parser.value("webdriver-url");
    m_chromedriver = m_parser.value("chromedriver");
    m_chrome = m_parser.value("chrome");
    m_profile = m_parser.value("profile");
    m_visible = m_parser.isSet("visible");
    m_allowShell = m_parser.isSet("allow-shell");
    m_allowSelfEdit = m_parser.isSet("allow-self-edit");
    m_name = m_parser.value("name");
    m_account = m_parser.value("account");
    m_geminiKey = m_parser.value("gemini-key");
    m_geminiModel = m_parser.value("gemini-model");
    m_claudeCode = m_parser.isSet("claude-code");
    m_claudeModel = m_parser.value("claude-model");
    m_opencode = m_parser.isSet("opencode");
    m_opencodeModel = m_parser.value("opencode-model");
    m_vncPort = m_parser.value("vnc").toUInt();

    // Parse account subcommand
    auto accountsArgs = m_parser.positionalArguments();
    if (!accountsArgs.isEmpty()) {
        if (accountsArgs[0] == "add") {
            m_accountCmd = AccountCmd::Add;
            if (accountsArgs.size() >= 2) m_accountName = accountsArgs[1];
            if (accountsArgs.size() >= 3) m_accountKey = accountsArgs[2];
            if (accountsArgs.size() >= 4) m_accountModel = accountsArgs[3];
        } else if (accountsArgs[0] == "remove") {
            m_accountCmd = AccountCmd::Remove;
            if (accountsArgs.size() >= 2) m_accountName = accountsArgs[1];
        } else if (accountsArgs[0] == "list") {
            m_accountCmd = AccountCmd::List;
        }
    }

    return true;
}
