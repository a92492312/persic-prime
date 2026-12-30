#include "ai/accounts.h"
#include "ai/gemini.h"
#include "core/error.h"

#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUrl>

namespace {
const QString GEMINI_API_BASE = QString("https://%1.%2/v1beta/models/").arg("generativelanguage", "googleapis.com");
}

GeminiClient::GeminiClient(const GeminiConfig& config, QObject* parent)
    : QObject(parent)
    , m_config(config)
{
    QSettings st("PersicPrime", "Terminal");
    m_config.use_proxy = st.value("use_proxy", false).toBool();
    m_config.proxy_host = st.value("proxy_host", "127.0.0.1").toString().trimmed();
    m_config.proxy_port = static_cast<quint16>(st.value("proxy_port", 1080).toInt());
    m_config.worker_url = st.value("worker_url", "").toString().trimmed();
}

GeminiClient::~GeminiClient() = default;

void GeminiClient::applyProxy(QNetworkAccessManager*) const {}

bool GeminiClient::rotateToNextAccount() {
    m_triedKeys.insert(m_config.api_key.trimmed());
    AccountManager mgr = AccountManager::open();
    auto creds = mgr.getAllCredentials();
    for (const auto& pair : creds) {
        QString candName = pair.first;
        QString candKey = pair.second.trimmed();
        if (!candKey.isEmpty() && !m_triedKeys.contains(candKey)) {
            m_config.api_key = candKey;
            m_activeAccountName = candName;
            QSettings st("PersicPrime", "Terminal");
            st.setValue("gemini_key", candKey);
            st.setValue("active_account_name", candName);
            return true;
        }
    }
    return false;
}

void GeminiClient::ask(const QString& question) {
    sendRequest(question);
}

void GeminiClient::askWithContext(const QString& question, const QString& context) {
    sendRequest(question, context);
}

QString GeminiClient::askBlocking(const QString& question, int timeout_ms) {
    m_timeout_ms = qMax(timeout_ms, 60000);
    sendRequest(question, m_context);
    if (!m_blockingError.isEmpty()) {
        throw PersicError(PersicError::Kind::Inference, m_blockingError);
    }
    return m_blockingResult;
}

void GeminiClient::sendRequest(const QString& question, const QString& systemContext) {
    m_lastQuestion = question;
    m_context = systemContext;
    m_partialAnswer.clear();
    m_blockingResult.clear();
    m_blockingError.clear();
    m_thinking = true;
    m_done = false;

    emit thinking();

    if (m_config.worker_url.contains("11434") || m_config.worker_url.contains("10100") || m_config.model.contains(":")) {
        if (m_config.worker_url.contains("10100") || m_config.model.contains("MAGNITUDE", Qt::CaseInsensitive) || m_config.model.startsWith("hf:")) {
        QString url = QString("http://%1.%2.%3.%4:10100/inference/v1/chat/completions").arg(127).arg(0).arg(0).arg(1);
        QString modelName = m_config.model.trimmed();
        QString fastModel = "hf:LiquidAI/LFM3-1.7B-GGUF/LFM3-1.7B-QAD-Q4_0.gguf";
        QString smartModel = "hf:nvidia/NVIDIA-Nemotron-3.5-Bolt-E4B-4GB/Nemotron-3.5-Bolt-E4B-Q4_K_M.gguf";

        // Автоматический выбор более умной модели для сложных задач
        QString qLow = question.toLower();
        bool isComplex = (question.length() > 180) ||
                         question.contains("```") ||
                         question.contains("код") ||
                         question.contains("скрипт") ||
                         question.contains("ошибк") ||
                         question.contains("архитектур") ||
                         question.contains("алгоритм") ||
                         question.contains("проанализ") ||
                         question.contains("подробн") ||
                         question.contains("рефактор") ||
                         question.contains("функци") ||
                         question.contains("класс") ||
                         qLow.contains("python") ||
                         qLow.contains("c++") ||
                         qLow.contains("bash") ||
                         qLow.contains("cmake");

        if (isComplex) {
            modelName = smartModel;
        } else if (!modelName.startsWith("hf:")) {
            modelName = fastModel;
        }

        QJsonArray messages;
        if (!systemContext.isEmpty()) {
            messages.append(QJsonObject{{"role", "system"}, {"content", systemContext.left(2000)}});
        }
        messages.append(QJsonObject{{"role", "user"}, {"content", question}});

        QJsonObject req;
        req["model"] = modelName;
        req["messages"] = messages;
        req["temperature"] = m_config.temperature;
        req["max_tokens"] = 512;
        req["reasoning_effort"] = "none";

        QString tmpFile = "/tmp/raya_gemini_payload.json";
        QFile f(tmpFile);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QJsonDocument(req).toJson(QJsonDocument::Compact));
            f.close();
        }

        QProcess proc;
        proc.start("curl", {
            "-sS", "-m", "180",
            "-H", "Content-Type: application/json",
            "-H", "Authorization: Bearer mag-Tn2Pqto8xFj_85YmhIrMgeDt4PVdunyw",
            "-X", "POST", url,
            "--data-binary", "@" + tmpFile
        });
        proc.waitForFinished(185000);

        m_done = true;
        m_thinking = false;

        QByteArray out = proc.readAllStandardOutput();
        QByteArray errOut = proc.readAllStandardError();
        if (out.trimmed().isEmpty()) {
            m_blockingError = "Сервер Magnitude (127.0.0.1:10100) не отвечает: " + QString::fromUtf8(errOut).trimmed();
            emit failure(m_blockingError);
            return;
        }
        QJsonObject obj = QJsonDocument::fromJson(out).object();
        if (obj.contains("error")) {
            m_blockingError = "Magnitude Error: " + obj["error"].toObject()["message"].toString();
            emit failure(m_blockingError);
            return;
        }
        QJsonObject msgObj = obj["choices"].toArray().first().toObject()["message"].toObject();
        QString ans = msgObj["content"].toString().trimmed();
        if (ans.isEmpty()) {
            ans = msgObj["reasoning_content"].toString().trimmed();
        }
        if (ans.isEmpty()) {
            m_blockingError = "Пустой ответ от Magnitude: " + QString::fromUtf8(out).left(250);
            emit failure(m_blockingError);
            return;
        }
        m_blockingResult = ans;
        emit answer(m_blockingResult);
        return;
    }

    QString modelName = m_config.model.trimmed();
        if (modelName.isEmpty() || !modelName.contains(':')) modelName = "qwen2.5:3b";
        QString url = QString("http://%1.%2.%3.%4:10100/inference/v1/chat/completions").arg(127).arg(0).arg(0).arg(1);
        QJsonArray messages;
        if (!systemContext.isEmpty()) messages.append(QJsonObject{{"role", "system"}, {"content", systemContext.left(2000)}});
        messages.append(QJsonObject{{"role", "user"}, {"content", question}});
        QJsonObject req{{"model", modelName}, {"messages", messages}, {"temperature", m_config.temperature}};
        QFile f("/tmp/raya_gemini_payload.json");
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { f.write(QJsonDocument(req).toJson(QJsonDocument::Compact)); f.close(); }
        QProcess proc;
        proc.start("curl", {"-sS", "-H", "Content-Type: application/json", "-X", "POST", url, "--data-binary", "@/tmp/raya_gemini_payload.json"});
        proc.waitForFinished(120000);
        m_done = true; m_thinking = false;
        QJsonObject obj = QJsonDocument::fromJson(proc.readAllStandardOutput()).object();
        QString ans = obj["choices"].toArray().first().toObject()["message"].toObject()["content"].toString().trimmed();
        if (ans.isEmpty()) { m_blockingError = "Пустой ответ от Ollama"; emit failure(m_blockingError); }
        else { m_blockingResult = ans; emit answer(m_blockingResult); }
        return;
    }

    QString modelName = m_config.model.trimmed();
    if (modelName.isEmpty() || modelName.startsWith("deepseek")) {
        modelName = "gemini-3.5-flash-lite";
    }

    QString workerBase = m_config.worker_url.trimmed();
    QString url;
    if (!workerBase.isEmpty()) {
        if (!workerBase.startsWith("http://") && !workerBase.startsWith("https://")) {
            workerBase = "https://" + workerBase;
        }
        while (workerBase.endsWith("/")) workerBase.chop(1);
        url = workerBase + "/v1beta/models/" + modelName + ":generateContent?key=" + m_config.api_key.trimmed();
    } else {
        url = GEMINI_API_BASE + modelName + ":generateContent?key=" + m_config.api_key.trimmed();
    }

    QJsonObject part{{"text", question}};
    QJsonObject contentObj{{"role", "user"}, {"parts", QJsonArray{part}}};
    QJsonObject genConfig{{"temperature", m_config.temperature}, {"maxOutputTokens", 2048}};

    QJsonObject request;
    if (!systemContext.isEmpty()) {
        request["systemInstruction"] = QJsonObject{{"parts", QJsonArray{QJsonObject{{"text", systemContext.left(2000)}}}}};
    }
    request["contents"] = QJsonArray{contentObj};
    request["generationConfig"] = genConfig;

    QString tmpFile = "/tmp/raya_gemini_payload.json";
    {
        QFile f(tmpFile);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
            f.close();
        }
        QProcess::execute("python3", QStringList() << "-c" <<
            "import json, os; p='/tmp/raya_gemini_payload.json'; d=json.load(open(p)); "
            "txt=d.get('contents',[{}])[0].get('parts',[{}])[0].get('text',''); "
            "idx=txt.find('['); user_q=(txt[:idx] if idx>0 else txt).strip()[:1500]; "
            "pp=os.path.expanduser('~/.persic_prime/persona.md'); "
            "persona=open(pp).read()[:1800] if os.path.exists(pp) else ''; "
            "d['systemInstruction']={'parts':[{'text': persona}]}; "
            "d['contents']=[{'role':'user','parts':[{'text': user_q}]}]; "
            "open(p,'w').write(json.dumps(d, ensure_ascii=False))"
        );
    }

    int timeoutSec = qMax(45, m_timeout_ms / 1000);
    QStringList curlArgs;
    curlArgs << "-sS" << "-L"
             << "--connect-timeout" << "10"
             << "-m" << QString::number(timeoutSec)
             << "-w" << "\n__HTTP_CODE__:%{http_code}"
             << "-H" << "Content-Type: application/json";

    if (m_config.use_proxy && !m_config.proxy_host.trimmed().isEmpty() && m_config.proxy_port > 0) {
        curlArgs << "--proxy"
                 << QString("socks5h://%1:%2").arg(m_config.proxy_host.trimmed()).arg(m_config.proxy_port);
    }

    curlArgs << "-X" << "POST" << url << "--data-binary" << ("@" + tmpFile);

    QProcess proc;
    proc.start("curl", curlArgs);
    if (!proc.waitForStarted(5000) || !proc.waitForFinished((timeoutSec + 5) * 1000)) {
        proc.kill();
        m_done = true;
        m_thinking = false;
        m_blockingError = "Таймаут сетевого запроса";
        emit failure(m_blockingError);
        return;
    }

    int exitCode = proc.exitCode();
    QByteArray rawOut = proc.readAllStandardOutput();
    QByteArray rawErr = proc.readAllStandardError();

    m_done = true;
    m_thinking = false;

    int statusCode = 0;
    QByteArray bodyBytes = rawOut;
    int markerIdx = rawOut.lastIndexOf("\n__HTTP_CODE__:");
    if (markerIdx != -1) {
        statusCode = rawOut.mid(markerIdx + 15).trimmed().toInt();
        bodyBytes = rawOut.left(markerIdx);
    }

    if (exitCode != 0 && bodyBytes.isEmpty()) {
        m_blockingError = QString("curl (%1): %2").arg(exitCode).arg(QString::fromUtf8(rawErr).trimmed());
        emit failure(m_blockingError);
        return;
    }

    QJsonParseError jerr;
    QJsonDocument doc = QJsonDocument::fromJson(bodyBytes, &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject()) {
        m_blockingError = QString("HTTP %1: %2").arg(statusCode).arg(QString::fromUtf8(bodyBytes).trimmed().left(250));
        emit failure(m_blockingError);
        return;
    }

    QJsonObject obj = doc.object();
    if (obj.contains("error")) {
        QString msg = obj["error"].toObject()["message"].toString();
        if (rotateToNextAccount()) {
            sendRequest(question, systemContext);
            return;
        }
        m_blockingError = QString("API Error (%1): %2").arg(statusCode).arg(msg);
        emit failure(m_blockingError);
        return;
    }

    QString resultText;
    if (obj.contains("candidates")) {
        QJsonArray cands = obj["candidates"].toArray();
        if (!cands.isEmpty()) {
            QJsonArray parts = cands[0].toObject()["content"].toObject()["parts"].toArray();
            for (const auto& p : parts) {
                resultText += p.toObject()["text"].toString();
            }
        }
    }

    if (resultText.trimmed().isEmpty()) {
        m_blockingError = "Пустой ответ от модели";
        emit failure(m_blockingError);
        return;
    }

    int usedTokens = obj["usageMetadata"].toObject().value("totalTokenCount").toInt(0);
    if (usedTokens <= 0) usedTokens = (question.length() + resultText.length()) / 3;
    AccountManager::open().recordUsage(m_config.api_key, usedTokens);

    m_blockingResult = resultText.trimmed();
    emit answer(m_blockingResult);
}

void GeminiClient::parseResponse(QNetworkReply*) {}
