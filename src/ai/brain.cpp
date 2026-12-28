#include "ai/brain.h"
#include "core/utils.h"
#include "core/error.h"

#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUrl>
#include <QProcess>
#include <QThread>
#include <QTcpSocket>

namespace {
QString targetChatUrl(const BrainConfig& cfg) {
    if (!cfg.chat_url.trimmed().isEmpty() && !cfg.chat_url.contains("deepseek")) {
        return cfg.chat_url.trimmed();
    }
    return "https://google.com";
}

bool isPortOpen(const QString& host, quint16 port) {
    QTcpSocket sock;
    sock.connectToHost(host, port);
    return sock.waitForConnected(400);
}
}

std::unique_ptr<Brain> Brain::createBrowser(const BrainConfig& config, QObject* parent) {
    auto brain = std::unique_ptr<Brain>(new Brain(config, parent));
    if (!brain->connectToBrowser()) {
        throw PersicError(PersicError::Kind::Browser, "не удалось подключиться к браузеру");
    }
    return brain;
}

Brain::Brain(const BrainConfig& config, QObject* parent)
    : QObject(parent)
    , m_config(config)
    , m_webdriverUrl(config.webdriver_url)
{
}

void Brain::shutdown() {
    if (!m_connected || m_sessionId.isEmpty())
        return;

    QNetworkRequest req{QUrl(m_webdriverUrl + "/session/" + m_sessionId)};
    req.setTransferTimeout(5000);
    QNetworkAccessManager net;
    auto* reply = net.deleteResource(req);
    QEventLoop loop;
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    reply->deleteLater();

    m_connected = false;
    m_sessionId.clear();
}

bool Brain::connectToBrowser() {
    m_status = "подключение к браузеру...";
    emit notice(m_status);

    QNetworkRequest req{QUrl(m_webdriverUrl + "/status")};
    req.setTransferTimeout(4000);
    QNetworkAccessManager net;
    auto* reply = net.get(req);
    QEventLoop loop;
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    if (reply->error() != QNetworkReply::NoError) {
        reply->deleteLater();
        if (!Utils::commandExists("chromedriver")) {
            emit failure("chromedriver не найден");
            return false;
        }
        if (!QProcess::startDetached("chromedriver", {"--port=4444", "--allowed-origins=*"})) {
            emit failure("не удалось запустить chromedriver");
            return false;
        }
        QThread::msleep(1000);
    } else {
        reply->deleteLater();
    }

    QJsonObject chromeOpts;
    QString dbgAddr = m_config.debugger_address.trimmed();
    if (dbgAddr.isEmpty()) dbgAddr = "127.0.0.1:9222";

    QString host = dbgAddr.section(':', 0, 0);
    quint16 port = dbgAddr.section(':', 1, 1).toUShort();
    if (port == 0) port = 9222;

    if (!isPortOpen(host, port)) {
        QString bin = m_config.chrome_binary.trimmed();
        if (bin.isEmpty()) {
            for (const char* cand : {"/usr/bin/google-chrome-stable", "/usr/bin/google-chrome", "/usr/bin/chromium"}) {
                if (Utils::fileExists(cand)) { bin = cand; break; }
            }
        }
        if (bin.isEmpty()) {
            throw PersicError(PersicError::Kind::Browser, "браузер Chrome/Chromium не найден в /usr/bin");
        }

        QString prof = m_config.profile_dir.trimmed();
        if (prof.isEmpty()) prof = Utils::baseDir() + "/profile";
        else if (prof.startsWith("~/")) prof = QDir::homePath() + prof.mid(1);
        QDir().mkpath(prof);
        QFile::remove(prof + "/SingletonLock");

        QStringList args;
        args << QString("--remote-debugging-port=%1").arg(port)
             << "--user-data-dir=" + prof
             << "--no-first-run"
             << "--no-default-browser-check"
             << targetChatUrl(m_config);
        if (m_config.headless) {
            args << "--headless=new" << "--disable-gpu";
        }

        QProcess::startDetached(bin, args);
        for (int i = 0; i < 20; ++i) {
            QThread::msleep(500);
            if (isPortOpen(host, port)) break;
        }
    }

    chromeOpts["debuggerAddress"] = dbgAddr;
    QJsonObject firstMatchEntry;
    firstMatchEntry["goog:chromeOptions"] = chromeOpts;

    QJsonObject alwaysMatch;
    alwaysMatch["browserName"] = "chrome";
    alwaysMatch["unhandledPromptBehavior"] = "ignore";

    QJsonObject capabilities;
    capabilities["alwaysMatch"] = alwaysMatch;
    capabilities["firstMatch"] = QJsonArray{firstMatchEntry};

    QJsonObject session;
    session["capabilities"] = capabilities;

    QNetworkRequest req2{QUrl(m_webdriverUrl + "/session")};
    req2.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req2.setTransferTimeout(15000);

    QNetworkAccessManager net2;
    auto* reply2 = net2.post(req2, QJsonDocument(session).toJson(QJsonDocument::Compact));
    QEventLoop loop2;
    connect(reply2, &QNetworkReply::finished, &loop2, &QEventLoop::quit);
    loop2.exec();

    if (reply2->error() != QNetworkReply::NoError) {
        QString errDetail = QString::fromUtf8(reply2->readAll());
        reply2->deleteLater();
        throw PersicError(PersicError::Kind::Browser, "WebDriver ошибка: " + (errDetail.isEmpty() ? reply2->errorString() : errDetail));
    }

    QByteArray data = reply2->readAll();
    reply2->deleteLater();

    auto respObj = QJsonDocument::fromJson(data).object();
    QString foundSessionId = respObj["sessionId"].toString();
    if (foundSessionId.isEmpty() && respObj["value"].isObject())
        foundSessionId = respObj["value"].toObject()["sessionId"].toString();

    if (!foundSessionId.isEmpty()) {
        m_sessionId = foundSessionId;
        m_connected = true;

        // Переключаемся на открытую вкладку Gemini / Google, если она уже открыта в браузере
        QString handlesRaw = executeCdp("/session/" + m_sessionId + "/window/handles", {});
        QJsonArray handles = QJsonDocument::fromJson(handlesRaw.toUtf8()).object()["value"].toArray();
        for (const auto& hVal : handles) {
            QString h = hVal.toString();
            executeCdp("/session/" + m_sessionId + "/window", {{"handle", h}});
            QString u = executeCdp("/session/" + m_sessionId + "/url", {});
            if (u.contains("https://google.com") || u.contains("google.com") || u.contains("deepseek.com")) {
                break;
            }
        }

        m_status = "подключено к веб-чату Gemini";
        emit notice(m_status);
        return true;
    }

    emit failure("ошибка сессии WebDriver: " + QString::fromUtf8(data));
    return false;
}

bool Brain::newDialog() {
    if (!m_connected && !connectToBrowser())
        return false;

    QString urlRes = executeCdp("/session/" + m_sessionId + "/execute/sync", {
        {"script", "return window.location.href;"}, {"args", QVariantList{}}
    });
    if (!urlRes.contains("https://google.com") && !urlRes.contains("google.com")) {
        executeCdp("/session/" + m_sessionId + "/url", {{"url", targetChatUrl(m_config)}});
    }

    for (int i = 0; i < 15; ++i) {
        QThread::msleep(1000);
        if (checkSession()) return true;
    }
    return false;
}

bool Brain::sendMessage(const QString& message) {
    if (!m_connected) return false;

    QString readJs = R"(
        const selectors = [
            'message-content .markdown',
            '.model-response-text .markdown',
            'div.ds-markdown',
            'div.markdown',
            'div[class*="markdown"]'
        ];
        let items = [];
        for (const sel of selectors) {
            const found = Array.from(document.querySelectorAll(sel))
                .filter(el => el.innerText && el.innerText.trim().length > 0);
            if (found.length > 0) { items = found; break; }
        }
        return { count: items.length, text: items.length ? items[items.length - 1].innerText.trim() : '' };
    )";

    QString snapRaw = executeCdp("/session/" + m_sessionId + "/execute/sync", {
        {"script", readJs}, {"args", QVariantList{}}
    });
    auto snapObj = QJsonDocument::fromJson(snapRaw.toUtf8()).object()["value"].toObject();
    int oldCount = snapObj["count"].toInt(0);
    QString oldLastText = snapObj["text"].toString();

    // Вставляем текст в rich-textarea / contenteditable (Gemini) или textarea
    QString fillScript = R"(
        const text = arguments[0];
        const ce = Array.from(document.querySelectorAll('div[contenteditable="true"], rich-textarea div[contenteditable="true"]'))
            .filter(el => el.offsetParent !== null);
        if (ce.length > 0) {
            const el = ce[ce.length - 1];
            el.focus();
            document.execCommand('selectAll', false, null);
            document.execCommand('insertText', false, text);
            el.dispatchEvent(new Event('input', { bubbles: true }));
            return 'filled_ce';
        }
        const tas = Array.from(document.querySelectorAll('textarea')).filter(t => t.offsetParent !== null && !t.disabled);
        if (tas.length > 0) {
            const ta = tas[0];
            ta.focus();
            ta.select();
            document.execCommand('insertText', false, text);
            if (!ta.value) {
                const setter = Object.getOwnPropertyDescriptor(window.HTMLTextAreaElement.prototype, 'value').set;
                setter.call(ta, text);
                ta.dispatchEvent(new Event('input', { bubbles: true }));
            }
            return 'filled_ta';
        }
        return 'no_input';
    )";

    QString fillRes = executeCdp("/session/" + m_sessionId + "/execute/sync", {
        {"script", fillScript},
        {"args", QVariantList{message}}
    });

    if (!fillRes.contains("filled"))
        throw PersicError(PersicError::Kind::Dom, "поле ввода веб-чата не найдено (" + fillRes + ")");

    QThread::msleep(400);

    // Нажимаем кнопку отправки в Gemini / веб-чате или жмём Enter
    executeCdp("/session/" + m_sessionId + "/execute/sync", {
        {"script", R"(
            const sendSelectors = [
                'button[aria-label*="Send"]',
                'button[aria-label*="Отправить"]',
                'button.send-button',
                'div[role="button"][aria-label*="Send"]',
                'div[role="button"][aria-label*="Отправить"]'
            ];
            let clicked = false;
            for (const sel of sendSelectors) {
                const btn = document.querySelector(sel);
                if (btn && btn.offsetParent !== null && !btn.disabled && btn.getAttribute('aria-disabled') !== 'true') {
                    btn.click();
                    clicked = true;
                    break;
                }
            }
            if (!clicked) {
                const el = document.activeElement;
                if (el) {
                    el.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', code: 'Enter', keyCode: 13, which: 13, bubbles: true }));
                }
            }
        )"},
        {"args", QVariantList{}}
    });

    // Ждём стабилизации нового ответа
    QString lastText;
    int stable = 0;
    for (int sec = 0; sec < 150; ++sec) {
        QThread::msleep(1000);
        QString raw = executeCdp("/session/" + m_sessionId + "/execute/sync", {
            {"script", readJs}, {"args", QVariantList{}}
        });
        auto val = QJsonDocument::fromJson(raw.toUtf8()).object()["value"].toObject();
        int curCount = val["count"].toInt(0);
        QString curText = val["text"].toString();

        if ((curCount > oldCount || (curCount > 0 && curText != oldLastText)) && !curText.isEmpty()) {
            if (curText == lastText) {
                stable++;
                if (stable >= 3) {
                    m_lastResponse = curText;
                    return true;
                }
            } else {
                stable = 0;
                lastText = curText;
            }
        }
    }

    if (!lastText.isEmpty()) {
        m_lastResponse = lastText;
        return true;
    }
    throw PersicError(PersicError::Kind::Inference, "сообщение отправлено, но ответ в веб-чате не появился.");
}

QString Brain::getLastResponse() { return m_lastResponse; }

QString Brain::ask(const QString& question, const QString&) {
    if (!m_connected && !connectToBrowser()) {
        throw PersicError(PersicError::Kind::Browser, "не удалось подключиться к браузеру");
    }

    if (!checkSession()) {
        if (!newDialog()) {
            throw PersicError(PersicError::Kind::Browser,
                "Веб-чат не открылся или требуется вход. Открой браузер с --remote-debugging-port=9222 и авторизуйся.");
        }
    }

    if (!sendMessage(question)) {
        throw PersicError(PersicError::Kind::Inference,
            "не удалось отправить сообщение или истекло время ожидания ответа");
    }

    return m_lastResponse;
}

Brain::Diagnosis Brain::diagnose(const BrainConfig& config) {
    Brain::Diagnosis diag;
    diag.chrome = Utils::getChromeVersion();
    diag.chromedriver = Utils::getChromeDriverVersion();
    diag.saved_session = Utils::fileExists(config.profile_dir + "/Login Data");
    return diag;
}

QString Brain::executeCdp(const QString& command, const QVariantMap& params) {
    QJsonDocument doc(QJsonObject::fromVariantMap(params));
    QNetworkRequest req{QUrl(m_webdriverUrl + command)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setTransferTimeout(m_timeout_ms);

    QNetworkAccessManager net;
    auto* reply = net.post(req, doc.toJson(QJsonDocument::Compact));
    QEventLoop loop;
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    if (reply->error() != QNetworkReply::NoError) {
        reply->deleteLater();
        return QString();
    }

    QByteArray data = reply->readAll();
    reply->deleteLater();
    return QString::fromUtf8(data);
}

QString Brain::waitForDialog(int timeout_ms) {
    Q_UNUSED(timeout_ms);
    QThread::msleep(3000);
    return targetChatUrl(m_config);
}

bool Brain::checkSession() {
    QString script = R"(
        const ce = Array.from(document.querySelectorAll('div[contenteditable="true"]')).filter(el => el.offsetParent !== null);
        const tas = Array.from(document.querySelectorAll('textarea')).filter(t => t.offsetParent !== null && !t.disabled);
        return (ce.length > 0 || tas.length > 0) ? 'has_input' : 'no_input';
    )";
    QString res = executeCdp("/session/" + m_sessionId + "/execute/sync", {
        {"script", script}, {"args", QVariantList{}}
    });
    return res.contains("has_input");
}

QString Brain::waitForResponse() { return m_lastResponse; }
