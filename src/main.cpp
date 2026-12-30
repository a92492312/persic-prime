#include <QTcpSocket>
#include <QProcess>
#include "core/logger.h"
#include <QSettings>
//! П.Е.Р.С.И.К. «ПРАЙМ» — точка входа C++ модуля
//!
//!   ./persic_prime gui                          графическое окно
//!   ./persic_prime gui --vnc 5900               с VNC-экраном
//!   ./persic_prime gui --attach 127.0.0.1:9222  attach к Chrome
//!   ./persic_prime gui --gemini-key KEY          Gemini API
//!   ./persic_prime ask "вопрос"                  один вопрос
//!   ./persic_prime persona                       текущее досье
//!   ./persic_prime doctor                        проверка окружения

#include <QApplication>
#include <QCommandLineParser>
#include <QMessageBox>
#include <QDateTime>
#include <QTextStream>
#include <QLockFile>
#include <QDir>
#include <QFileInfo>

#include "cli.h"
#include "core/config.h"
#include "core/utils.h"
#include "core/error.h"
#include "ai/soul.h"
#include "ai/memory.h"
#include "ai/accounts.h"
#include "ai/brain.h"
#include "ai/gemini.h"
#include "ai/agent.h"
#include "ai/engine.h"
#include "ai/registry.h"
#include "gui/mainwindow.h"

static QTextStream cout(stdout);

// Единственный экземпляр GUI. Дубликаты появляются из-за трёх способов запуска
// (ярлык .desktop, raya-all.service -> start_all_raya.sh, таймер raya-autostart.timer)
// и порождают второй Discord-бот, второй мост и конфликт портов 4096/8765.
static bool acquireSingleInstanceLock() {
    static QLockFile lock(QDir::tempPath() + QStringLiteral("/persic_prime_gui.lock"));
    lock.setStaleLockTime(60);   // если владелец умер — блок снимается сам
    return lock.tryLock(200);
}

// Страховка для уже запущенных (старых) экземпляров, которые блок не держат:
// если мост Райи уже слушает 8765 — второй GUI не нужен.
static bool guiAlreadyListening() {
    QTcpSocket sock;
    sock.connectToHost(QStringLiteral("127.0.0.1"), 8765);
    return sock.waitForConnected(300);
}

// Forward declarations for CLI commands
static void runAsk(const Cli& cli);
static void runPersona();
static void runDoctor();
static void runAccounts(const Cli& cli);

int main(int argc, char* argv[]) {
    PersicLogger::init();
    QApplication app(argc, argv);

    {
        QTcpSocket sock;
        sock.connectToHost("127.0.0.1", 10100);
        if (!sock.waitForConnected(100)) {
            QProcess::startDetached("nice", {"-n", "15", "ionice", "-c", "3", "magnitude", "serve"});
        }
    }

    app.setApplicationName("persic_prime");
    app.setApplicationVersion("2.0.0");
    app.setOrganizationName("persic_prime");

    // Initialize logging
    qSetMessagePattern("%{time yyyy-MM-dd hh:mm:ss.zzz} %{category} %{message}");

    try {
        Cli cli;
        if (!cli.parse(argc, argv)) {
            return 1;
        }

        switch (cli.command()) {
        case Cli::Command::Gui: {
            if (!acquireSingleInstanceLock() || guiAlreadyListening()) {
                cout << "[GUI] П.Е.Р.С.И.К. «ПРАЙМ» уже запущена — второй экземпляр не нужен.\n";
                cout.flush();
                return 0;
            }
            // Build config
            BrainConfig config;
            config.webdriver_url = cli.webdriverUrl().isEmpty()
                ? BrainConfig::default_webdriver()
                : cli.webdriverUrl();
            config.chrome_binary = cli.chrome();
            config.profile_dir = cli.profile().isEmpty()
                ? BrainConfig::default_profile()
                : cli.profile();
            config.headless = !cli.visible();
            config.debugger_address = cli.attach();
            config.vnc_port = cli.vncPort();

            ToolPolicy policy;
            policy.allow_shell = cli.allowShell();
            policy.allow_self_edit = cli.allowSelfEdit();

            if (cli.claudeCode()) {
                QSettings s("PersicPrime", "Terminal");
                s.setValue("default_provider", "claude-code");
                if (!cli.claudeModel().isEmpty()) {
                    s.setValue("default_model", cli.claudeModel());
                }
            }
            if (cli.opencode()) {
                QSettings s("PersicPrime", "Terminal");
                s.setValue("default_provider", "opencode");
                if (!cli.opencodeModel().isEmpty()) {
                    s.setValue("default_model", cli.opencodeModel());
                }
            }

            // Launch GUI
            MainWindow window(config, policy, cli.name());
            window.show();

            return app.exec();
        }

        case Cli::Command::App:
            // TUI mode - not implemented in C++ yet
            cout << "[TUI] Терминальный режим пока не реализован в C++ версии.\n";
            cout << "[TUI] Используйте GUI: ./persic_prime gui\n";
            return 0;

        case Cli::Command::Ask:
            runAsk(cli);
            return 0;

        case Cli::Command::Persona:
            runPersona();
            return 0;

        case Cli::Command::Doctor:
            runDoctor();
            return 0;

        case Cli::Command::Accounts:
            runAccounts(cli);
            return 0;

        case Cli::Command::None:
            return 1;
        }
    } catch (const PersicError& e) {
        qWarning() << e.formatted();
        return 1;
    } catch (const std::exception& e) {
        qWarning() << "EXCEPTION:" << e.what();
        return 1;
    } catch (...) {
        qWarning() << "UNKNOWN EXCEPTION";
        return 1;
    }

    return 0;
}

static void runAsk(const Cli& cli) {
    // Build config
    BrainConfig config;
    config.webdriver_url = cli.webdriverUrl().isEmpty()
        ? BrainConfig::default_webdriver()
        : cli.webdriverUrl();
    config.chrome_binary = cli.chrome();
    config.profile_dir = cli.profile().isEmpty()
        ? BrainConfig::default_profile()
        : cli.profile();
    config.headless = !cli.visible();
    config.debugger_address = cli.attach();

    ToolPolicy policy;
    policy.allow_shell = cli.allowShell();
    policy.allow_self_edit = cli.allowSelfEdit();

    Soul soul = Soul::open();
    Memory memory = Memory::open();
    Registry registry(soul, policy);

    Q_UNUSED(registry);

    // Try OpenCode CLI if requested
    if (cli.opencode()) {
        OpenCodeConfig ocCfg;
        if (!cli.opencodeModel().isEmpty()) ocCfg.model = cli.opencodeModel();
        cout << "[OpenCode] Запуск, модель: " << qPrintable(ocCfg.model) << "\n";
        Engine eng = Engine::createOpenCode(ocCfg);
        QString prompt = "Ты — Райя Абер, автономный AI-агент.\n\n"
                         "ВОПРОС: " + cli.askQuestion() + "\n\n"
                         "ОТВЕТ:";
        QString answer = eng.ask(prompt, 300000);
        cout << "\n─────── ОТВЕТ · РАЯ АБЕР ───────\n" << qPrintable(answer) << "\n\n";
        return;
    }

    // Try local Claude Code if requested
    if (cli.claudeCode()) {
        ClaudeCodeConfig ccCfg;
        if (!cli.claudeModel().isEmpty()) ccCfg.model = cli.claudeModel();
        cout << "[Claude Code] Локальный запуск, модель: " << qPrintable(ccCfg.model) << "\n";
        Engine eng = Engine::createClaudeCode(ccCfg);
        QString prompt = "Ты — Райя Абер, автономный AI-агент.\n\n"
                         "ВОПРОС: " + cli.askQuestion() + "\n\n"
                         "ОТВЕТ:";
        QString answer = eng.ask(prompt, 300000);
        cout << "\n─────── ОТВЕТ · РАЯ АБЕР ───────\n" << qPrintable(answer) << "\n\n";
        return;
    }

    // Try Gemini API first if key provided
    if (!cli.geminiKey().isEmpty()) {
        GeminiConfig geminiConfig;
        geminiConfig.api_key = cli.geminiKey();
        geminiConfig.model = cli.geminiModel();

        cout << "[Gemini] Используем прямой API-ключ, модель: "
             << qPrintable(geminiConfig.model) << "\n";

        try {
            GeminiClient gemini(geminiConfig);
            QString prompt = "Ты — Райя Абер, автономный AI-агент.\n\n"
                             "ВОПРОС: " + cli.askQuestion() + "\n\n"
                             "ОТВЕТ:";
            QString answer = gemini.askBlocking(prompt);
            cout << "\n─────── ОТВЕТ · РАЯ АБЕР ───────\n" << qPrintable(answer) << "\n\n";
        } catch (const PersicError& e) {
            cout << "[Ошибка] " << qPrintable(e.formatted()) << "\n";
        }
        return;
    }

    // Try browser
    cout << "[HTI] Поднимаю браузер: " << qPrintable(config.chat_url) << "\n";

    try {
        auto brain = Brain::createBrowser(config);
        QString answer = brain->ask(cli.askQuestion());
        cout << "\n─────── ОТВЕТ · РАЯ АБЕР ───────\n" << qPrintable(answer) << "\n\n";
    } catch (const PersicError& e) {
        cout << "[Ошибка] " << qPrintable(e.formatted()) << "\n";
        cout << "[VNC] Соединение активно. Перезапусти: ./persic_prime ask \"вопрос\" --vnc 5900\n";
        cout << "[Ctrl+C] чтобы выйти\n";
    }
}

static void runPersona() {
    Soul soul = Soul::open();
    QString text = soul.readPersona();
    QString path = soul.personaPath();

    cout << qPrintable(path) << "\n";
    cout << QString(60, '-') << "\n";
    cout << qPrintable(text) << "\n";
    cout << QString(60, '-') << "\n";
    cout << "символов: " << text.length() << "\n";
    cout << "версий в истории: " << soul.versions().size() << "\n";
}

static void runDoctor() {
    BrainConfig config;
    auto report = Brain::diagnose(config);

    cout << "Проверка окружения модуля П.Е.Р.С.И.К.\n\n";

    if (!report.chrome.isEmpty()) {
        cout << "  [OK]   Браузер:       " << qPrintable(report.chrome) << "\n";
    } else {
        cout << "  [НЕТ]  Браузер не найден.\n"
             << "         Установите Chrome, Chromium или Edge.\n";
    }

    if (!report.chromedriver.isEmpty()) {
        cout << "  [OK]   Драйвер:       " << qPrintable(report.chromedriver) << "\n";
    } else {
        cout << "  [НЕТ]  chromedriver не найден.\n"
             << "         Скачайте chromedriver той же версии, что и Chrome:\n"
             << "         https://googlechromelabs.github.io/chrome-for-testing/\n";
    }

    cout << "  [" << (report.driver_running ? "OK" : "--")
         << "]   Порт драйвера:  " << qPrintable(config.webdriver_url) << "\n";

    cout << "  [" << (report.saved_session ? "OK" : "!!")
         << "]   Вход в чат:    "
         << (report.saved_session ? "сохранён в профиле" : "НЕ найден") << "\n";

    // Check Xvfb
    if (Utils::commandExists("Xvfb")) {
        cout << "  [OK]   Xvfb:          доступен\n";
    } else {
        cout << "  [НЕТ]  Xvfb:          не установлен.\n";
    }

    // Check XFCE
    if (Utils::commandExists("startxfce4")) {
        cout << "  [OK]   XFCE:          доступен\n";
    } else {
        cout << "  [!!]   XFCE:          не установлен\n";
    }

    // Check x11vnc
    if (Utils::commandExists("x11vnc")) {
        cout << "  [OK]   x11vnc:        доступен\n";
    } else {
        cout << "  [НЕТ]  x11vnc:        не установлен.\n";
    }

    Soul soul = Soul::open();
    cout << "  [OK]   Профиль:       " << qPrintable(config.profile_dir) << "\n";
    cout << "  [OK]   Досье:         " << qPrintable(soul.personaPath()) << "\n";

    // Check Gemini accounts
    try {
        auto accounts = AccountManager::open();
        auto list = accounts.list();
        if (!list.isEmpty()) {
            cout << "  [OK]   Аккаунты:      " << list.size() << " (";
            for (int i = 0; i < list.size(); ++i) {
                if (i > 0) cout << ", ";
                cout << qPrintable(list[i].name);
            }
            cout << ")\n";
        } else {
            cout << "  [--]   Аккаунты:      нет\n";
        }
    } catch (...) {
        cout << "  [--]   Аккаунты:      не удалось проверить\n";
    }

    cout << "\n";

    if (report.chrome.isEmpty() || report.chromedriver.isEmpty()) {
        cout << "  Браузер не установлен — используй Gemini API:\n";
        cout << "      ./persic_prime ask \"вопрос\" --gemini-key YOUR_KEY\n";
    } else {
        cout << "  Запуск графического окна:\n";
        cout << "      ./persic_prime gui\n";
        cout << "  Один вопрос (без GUI):\n";
        cout << "      ./persic_prime ask \"вопрос\"\n";
    }
}

static void runAccounts(const Cli& cli) {
    try {
        auto accounts = AccountManager::open();
        bool keyringOk = AccountManager::keyringAvailable();

        if (!keyringOk) {
            cout << "[ВНИМАНИЕ] системный keyring недоступен\n";
        }

        switch (cli.accountCmd()) {
        case Cli::AccountCmd::Add: {
            if (cli.accountName().isEmpty()) {
                cout << "укажите --name для нового аккаунта\n";
                return;
            }
            if (cli.accountKey().isEmpty()) {
                cout << "укажите --key для нового аккаунта\n";
                return;
            }
            accounts.add(cli.accountName(), cli.accountKey(), cli.accountModel());
            cout << "[OK] аккаунт «" << qPrintable(cli.accountName())
                 << "» добавлен (модель: " << qPrintable(cli.accountModel()) << ")\n";
            break;
        }
        case Cli::AccountCmd::Remove: {
            if (cli.accountName().isEmpty()) {
                cout << "укажите имя аккаунта\n";
                return;
            }
            accounts.remove(cli.accountName());
            cout << "[OK] аккаунт «" << qPrintable(cli.accountName()) << "» удалён\n";
            break;
        }
        case Cli::AccountCmd::List: {
            auto list = accounts.list();
            if (list.isEmpty()) {
                cout << "аккаунтов нет. Добавьте: accounts add <имя> <ключ>\n";
            } else {
                cout << "аккаунты Gemini (" << list.size() << "):\n";
                for (const auto& acc : list) {
                    cout << "  " << qPrintable(acc.name)
                         << "  модель: " << qPrintable(acc.model) << "\n";
                }
            }
            break;
        }
        }
    } catch (const PersicError& e) {
        cout << "[Ошибка] " << qPrintable(e.formatted()) << "\n";
    }
}
