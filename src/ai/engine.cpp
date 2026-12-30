#include "ai/engine.h"
#include <QProcess>
#include <QProcessEnvironment>
#include <QTcpSocket>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

Engine::Engine(Type type)
    : m_type(type)
{
}

Engine::~Engine() {
    shutdown();
}

Engine Engine::createBrowser(const BrainConfig& config) {
    Engine eng(Engine::Browser);
    eng.m_brain = Brain::createBrowser(config);
    return eng;
}

Engine Engine::createGemini(const GeminiConfig& config) {
    Engine eng(Engine::Gemini);
    eng.m_gemini = std::make_unique<GeminiClient>(config);
    return eng;
}

Engine Engine::createClaudeCode(const ClaudeCodeConfig& config) {
    Engine eng(Engine::ClaudeCode);
    eng.m_claudeConfig = config;
    return eng;
}

Engine Engine::createOpenCode(const OpenCodeConfig& config) {
    Engine eng(Engine::OpenCode);
    eng.m_openCodeConfig = config;
    return eng;
}

static QStringList openCodeAttachArgs(const QString& binary = QStringLiteral("opencode")) {
    static const QStringList args = [binary]() {
        QProcess p;
        p.start(binary, {"run", "--help"});
        p.waitForFinished(3000);
        QString h = QString::fromUtf8(p.readAllStandardOutput()) + QString::fromUtf8(p.readAllStandardError());
        if (h.contains("--attach"))
            return QStringList{"--attach", "http://127.0.0.1:4096"};
        return QStringList{"--server", "http://127.0.0.1:4096"};
    }();
    return args;
}

static bool openCodeServeReachable() {
    QTcpSocket sock;
    sock.connectToHost(QStringLiteral("127.0.0.1"), 4096);
    if (!sock.waitForConnected(400)) return false;
    sock.write("GET /global/health HTTP/1.1\r\nHost: 127.0.0.1:4096\r\nConnection: close\r\n\r\n");
    sock.waitForBytesWritten(400);
    QElapsedTimer t;
    t.start();
    while (sock.bytesAvailable() == 0 && t.elapsed() < 600) {
        if (!sock.waitForReadyRead(100)) break;
    }
    QByteArray data = sock.readAll();
    sock.abort();
    return data.startsWith("HTTP/");
}

QString Engine::ask(const QString& question, int timeout_ms) {
    switch (m_type) {
    case Engine::Browser:
        if (m_brain)
            return m_brain->ask(question);
        break;
    case Engine::Gemini:
        if (m_gemini)
            return m_gemini->askBlocking(question, timeout_ms);
        break;
    case Engine::ClaudeCode: {
        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("ANTHROPIC_BASE_URL", m_claudeConfig.base_url);
        env.insert("ANTHROPIC_AUTH_TOKEN", m_claudeConfig.auth_token);
        env.remove("ANTHROPIC_API_KEY");
        env.insert("CLAUDE_CODE_MAX_CONTEXT_TOKENS", QString::number(m_claudeConfig.max_context_tokens));
        env.insert("CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC", "1");
        process.setProcessEnvironment(env);

        QStringList args;
        args << "-p" << question
             << "--model" << m_claudeConfig.model
             << "--output-format" << "text"
             << "--tools" << "" << "--permission-mode" << "acceptEdits";

        process.start("claude", args);
        // Увеличиваем таймаут для локального CPU (минимум 5 минут)
        int actual_timeout = qMax(timeout_ms, 300000);
        if (!process.waitForFinished(actual_timeout)) {
            process.kill();
            return "Ошибка: таймаут ожидания локального Claude Code.";
        }
        QString output = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
        if (output.isEmpty()) {
            QString err = QString::fromUtf8(process.readAllStandardError()).trimmed();
            return err.isEmpty() ? "Пустой ответ от Claude Code." : ("Ошибка Claude Code: " + err);
        }
        return output;
    }
    case Engine::OpenCode: {
        QStringList models;
        const QString primary = m_openCodeConfig.model.isEmpty()
            ? QString("opencode/deepseek-v4.1-flash-free")
            : m_openCodeConfig.model;
        models << primary;
        for (const QString& m : m_openCodeConfig.fallback_models) {
            if (!m.isEmpty() && !models.contains(m)) models << m;
        }

        const QString binary = m_openCodeConfig.binary.isEmpty() ? QString("opencode") : m_openCodeConfig.binary;
        const int actual_timeout = qMax(timeout_ms, m_openCodeConfig.timeout_ms);
        QString lastError;
        auto isLimitError = [](const QString& text) {
            static const QRegularExpression re(
                R"(rate[\s_-]*limit|too many requests|\b429\b|quota|usage limit|limit reached|token limit|daily limit|exceeded|insufficient|out of tokens|лимит|исчерпан)",
                QRegularExpression::CaseInsensitiveOption);
            return re.match(text).hasMatch();
        };

        for (const QString& model : models) {
            QProcess process;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            QJsonObject cfg{{"model", model}};
            env.insert("OPENCODE_CONFIG_CONTENT",
                       QString::fromUtf8(QJsonDocument(cfg).toJson(QJsonDocument::Compact)));
            if (env.value("OPENCODE_SERVER_PASSWORD").isEmpty())
                env.insert("OPENCODE_SERVER_PASSWORD", qEnvironmentVariable("OPENCODE_SERVER_PASSWORD", qEnvironmentVariable("OPENCODE_PASSWORD", QStringLiteral("raya-prime-4096"))));
            if (env.value("OPENCODE_PASSWORD").isEmpty())
                env.insert("OPENCODE_PASSWORD", qEnvironmentVariable("OPENCODE_PASSWORD", QStringLiteral("raya-prime-4096")));
            process.setProcessEnvironment(env);
            process.setStandardInputFile(QProcess::nullDevice());
            if (!m_openCodeConfig.directory.isEmpty())
                process.setWorkingDirectory(m_openCodeConfig.directory);

            QStringList args;
            const bool attachToServer = openCodeServeReachable();
            args << "run";
            if (attachToServer) {
                args << openCodeAttachArgs(binary) << "--continue";
            } else {
                args << "--standalone";
            }
            args << "--model" << model << question;

            process.start(binary, args);
            if (!process.waitForStarted(15000)) {
                return "Ошибка: не удалось запустить OpenCode. Проверьте, что opencode установлен и доступен в PATH.";
            }
            if (!process.waitForFinished(actual_timeout)) {
                process.kill();
                lastError = "таймаут ожидания OpenCode";
                continue;
            }
            QString output = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
            QString err = QString::fromUtf8(process.readAllStandardError()).trimmed();
            bool failed = output.isEmpty() || process.exitCode() != 0 || isLimitError(output) || isLimitError(err);
            if (!failed)
                return output;
            lastError = err.isEmpty() ? output : err;
        }
        return lastError.isEmpty() ? "Ошибка OpenCode: все модели недоступны." : ("Ошибка OpenCode: " + lastError);
    }
    }
    return QString();
}

void Engine::shutdown() {
    if (m_brain) {
        m_brain->shutdown();
        m_brain.reset();
    }
    if (m_gemini) {
        m_gemini.reset();
    }
}

bool Engine::isConnected() const {
    switch (m_type) {
    case Engine::Browser:
        return m_brain && m_brain->isConnected();
    case Engine::Gemini:
        return m_gemini != nullptr;
    case Engine::ClaudeCode:
        return true;
    case Engine::OpenCode:
        return true;
    }
    return false;
}
