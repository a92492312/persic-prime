#include "ai/agent.h"
#include "core/utils.h"
#include <QRegularExpression>
#include <QProcess>
#include <QSettings>
#include <QFile>
#include <QDir>
#include <QUrl>
#include <QHash>
#include <QDateTime>

namespace {
QHash<QString, qint64>& lastFullContextMs() {
    static QHash<QString, qint64> seen;
    return seen;
}
bool shouldSendFullContext(const QString& key) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto& seen = lastFullContextMs();
    auto it = seen.find(key);
    const bool first = (it == seen.end()) || (now - it.value() > 30 * 60 * 1000);
    seen[key] = now;
    return first;
}
}

Agent::Agent(Brain* brain, Soul& soul, const Memory& memory, Tools* tools)
    : m_brain(brain)
    , m_soul(&soul)
    , m_memory(&memory)
    , m_tools(tools)
{
}

Agent::Agent(GeminiClient* gemini, Soul& soul, const Memory& memory, Tools* tools)
    : m_gemini(gemini)
    , m_soul(&soul)
    , m_memory(&memory)
    , m_tools(tools)
{
}

Agent& Agent::withUser(const QString& name) {
    m_userName = name.trimmed().isEmpty() ? "Носитель" : name.trimmed();
    return *this;
}

Agent& Agent::withFocus(const QString& focus) {
    m_focus = focus;
    return *this;
}

QString Agent::queryModel(const QString& userTurn, const QString& sysInst, int timeout_ms) {
    if (m_brain) {
        return m_brain->ask(userTurn);
    }
    if (m_gemini) {
        if (!sysInst.isEmpty()) {
            m_gemini->askWithContext(userTurn, sysInst);
            // Для синхронного ожидания с systemInstruction используем askBlocking после установки контекста
        }
        return m_gemini->askBlocking(userTurn, timeout_ms);
    }
    throw PersicError(PersicError::Kind::Inference, "Не задан активный контур модели");
}

QString Agent::run(const QString& question, EventCallback cb, int timeout_ms) {
    if (cb) cb(AgentEvent::thinking());

    const bool includeMemory = shouldSendFullContext(m_userName);
    QString sysInst = buildSystemInstruction(includeMemory);
    QString currentTurn = m_brain ? buildFullPrompt(question, sysInst) : question;
    {
        const QString low = question.toLower();
        static const QStringList triggers = {
            "ошиб", "сбой", "не работает", "вылет", "упал", "слом", "завис", "тормоз",
            "error", "fail", "crash", "exception", "traceback", "bug", "исправ"
        };
        bool isError = false;
        for (const QString& t : triggers) if (low.contains(t)) { isError = true; break; }
        if (isError) {
            QString diag = Utils::systemDiagnostics();
            currentTurn += "\n\n[СИСТЕМНАЯ ДИАГНОСТИКА КОМПЬЮТЕРА (актуально сейчас)]:\n" + diag.left(4000)
                + "\n\nПроанализируй ошибки на ПК, определи причину и предложи/выполни исправление.";
        }
    }

    if (m_gemini) {
        // Передаём системную матрицу в контекст GeminiClient перед askBlocking
        m_gemini->setSystemContext(sysInst);
    }

    QSettings st("PersicPrime", "Terminal");
    bool allowShell = m_allowAllTools || st.value("allow_shell", false).toBool();
    bool allowSelfEdit = m_allowAllTools || st.value("allow_self_edit", false).toBool();

    const int maxSteps = 8;
    QString finalAnswer;

    for (int step = 0; step < maxSteps; ++step) {
        QString raw;
        try {
            if (m_brain) {
                raw = m_brain->ask(currentTurn);
            } else if (m_gemini) {
                raw = m_gemini->askBlocking(currentTurn, timeout_ms);
            }
        } catch (const PersicError& e) {
            if (cb) cb(AgentEvent::failure(e.formatted()));
            return e.formatted();
        }

        finalAnswer = raw;
        QStringList toolReports;

        // 0. [3D: эмоция | действие] — автономное управление 3D-моделью самой Райей
        QRegularExpression re3d(R"(\[3D:\s*([^\|\]]+)(?:\|\s*([^\]]+))?\])");
        auto m3d = re3d.match(raw);
        if (m3d.hasMatch()) {
            QString emo = m3d.captured(1).trimmed();
            QString act = m3d.captured(2).trimmed();
            if (cb) cb(AgentEvent::avatarAction(emo, act));
            finalAnswer.remove(re3d);
        }

        // 1. [EVOLVE: изменение характера]
        QRegularExpression reEvolve(R"(\[EVOLVE:\s*([^\]]+)\])");
        auto mEv = reEvolve.match(raw);
        if (mEv.hasMatch()) {
            QString trait = mEv.captured(1).trimmed();
            if (cb) cb(AgentEvent::toolStarted("EVOLVE"));
            QString curPersona = m_soul->readPersona();
            QString updated = curPersona + "\n- [Эволюция]: " + trait;
            m_soul->writePersona(updated, true);
            if (cb) cb(AgentEvent::toolFinished("EVOLVE", true, trait));
            finalAnswer.remove(reEvolve);
        }

        // 2. [WEB_SEARCH: запрос]
        QRegularExpression reSearch(R"(\[WEB_SEARCH:\s*([^\]]+)\])");
        auto itS = reSearch.globalMatch(raw);
        while (itS.hasNext()) {
            QString q = itS.next().captured(1).trimmed();
            if (cb) cb(AgentEvent::toolStarted("WEB_SEARCH: " + q));
            QString res = executeWebSearch(q);
            if (cb) cb(AgentEvent::toolFinished("WEB_SEARCH", true, res.left(300)));
            toolReports << QString("[РЕЗУЛЬТАТ WEB_SEARCH '%1']:\n%2").arg(q, res);
        }

        // 3. [READ_FILE: путь]
        QRegularExpression reRead(R"(\[READ_FILE:\s*([^\]]+)\])");
        auto itR = reRead.globalMatch(raw);
        while (itR.hasNext()) {
            QString path = resolvePath(itR.next().captured(1).trimmed());
            if (cb) cb(AgentEvent::toolStarted("READ_FILE: " + path));
            if (m_tools) {
                ToolResult tr = m_tools->readFile(path);
                if (cb) cb(AgentEvent::toolFinished("READ_FILE", tr.ok, tr.ok ? tr.output.left(300) : tr.error));
                toolReports << QString("[РЕЗУЛЬТАТ READ_FILE '%1']:\n%2")
                    .arg(path, tr.ok ? tr.output.left(6000) : ("ОШИБКА: " + tr.error));
            }
        }

        // 4. [WRITE_FILE: путь] ... [/WRITE_FILE]
        if (raw.contains("[WRITE_FILE:") && !raw.contains("[/WRITE_FILE]")) {
            raw += "\n[/WRITE_FILE]";
            finalAnswer = raw;
        }
        QRegularExpression reWrite(R"(\[WRITE_FILE:\s*([^\]]+)\]\s*([\s\S]*?)\[/WRITE_FILE\])");
        auto itW = reWrite.globalMatch(raw);
        while (itW.hasNext()) {
            auto m = itW.next();
            QString path = resolvePath(m.captured(1).trimmed());
            QString content = m.captured(2);
            content.replace("\\u003c", "<").replace("\\u003e", ">").replace("\\u0026", "&");
            content.replace("u003c", "<").replace("u003e", ">");
            if (cb) cb(AgentEvent::toolStarted("WRITE_FILE: " + path));

            bool writeAllowed = allowSelfEdit && (!m_tools || m_tools->isAllowed("write_file"));
            if (!writeAllowed) {
                QString err = "Запись запрещена политикой безопасности (включи «Разрешить саморедактирование» в 05 · СИСТЕМА).";
                if (cb) cb(AgentEvent::toolFinished("WRITE_FILE", false, err));
                toolReports << "[РЕЗУЛЬТАТ WRITE_FILE]: ОШИБКА — " + err;
            } else {
                if (QFile::exists(path)) {
                    QFile::remove(path + ".bak");
                    QFile::copy(path, path + ".bak");
                }
                QDir().mkpath(QFileInfo(path).absolutePath());
                QFile f(path);
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                    f.write(content.toUtf8());
                    f.close();
                    QString okMsg = QString("Файл %1 записан (%2 байт, создан .bak)").arg(path).arg(content.size());
                    if (cb) cb(AgentEvent::toolFinished("WRITE_FILE", true, okMsg));
                    toolReports << "[РЕЗУЛЬТАТ WRITE_FILE]: " + okMsg;
                } else {
                    QString err = "Не удалось открыть файл на запись: " + path;
                    if (cb) cb(AgentEvent::toolFinished("WRITE_FILE", false, err));
                    toolReports << "[РЕЗУЛЬТАТ WRITE_FILE]: ОШИБКА — " + err;
                }
            }
        }

        // 5. [BASH: команда]
        QRegularExpression reBash(R"(\[BASH:\s*([^\]]+)\])");
        auto itB = reBash.globalMatch(raw);
        while (itB.hasNext()) {
            QString cmd = itB.next().captured(1).trimmed();
            if (cb) cb(AgentEvent::toolStarted("BASH: " + cmd));

            bool shellAllowed = allowShell && (!m_tools || m_tools->isAllowed("bash"));
            if (!shellAllowed) {
                QString err = "Выполнение bash запрещено политикой (включи «Разрешить выполнение bash» в 05 · СИСТЕМА).";
                if (cb) cb(AgentEvent::toolFinished("BASH", false, err));
                toolReports << "[РЕЗУЛЬТАТ BASH]: ОШИБКА — " + err;
            } else {
                QProcess bashProc;
#ifdef Q_OS_WIN
                bashProc.start("powershell", {"-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", cmd});
#else
                bashProc.start("bash", {"-c", cmd});
#endif
                bashProc.waitForFinished(30000);
                QString out = QString::fromUtf8(bashProc.readAllStandardOutput()).trimmed();
                QString err = QString::fromUtf8(bashProc.readAllStandardError()).trimmed();
                bool ok = (bashProc.exitCode() == 0);
                QString combined = ok ? (out.isEmpty() ? "(выполнено без вывода)" : out)
                                      : ("Код " + QString::number(bashProc.exitCode()) + ": " + (err.isEmpty() ? out : err));
                if (cb) cb(AgentEvent::toolFinished("BASH", ok, combined.left(300)));
                toolReports << QString("[РЕЗУЛЬТАТ BASH '%1']:\n%2").arg(cmd, combined.left(4000));
            }
        }

        // Если инструментов не вызывалось — это финальный ответ Носителю
        if (toolReports.isEmpty()) {
            break;
        }

        const bool hasError = raw.contains("ОШИБКА", Qt::CaseInsensitive) ||
                              raw.contains("Код 1", Qt::CaseInsensitive) ||
                              raw.contains("error", Qt::CaseInsensitive) ||
                              raw.contains("traceback", Qt::CaseInsensitive);
        if (cb) cb(AgentEvent::toolFedBack(hasError ? "Обнаружена ошибка — анализ и исправление..." : "Анализ результатов инструментов..."));
        currentTurn = QString(
            "Исходный запрос Носителя (%1): %2\n\n"
            "Выполнены системные инструменты:\n%3\n\n"
            "%4"
            "На основе полученных данных сформулируй финальный ответ Носителю (или вызови следующий инструмент, если необходимо). "
            "Не дублируй сырые теги выполненных команд."
        ).arg(m_userName, question, toolReports.join("\n\n"),
              hasError ? QStringLiteral("ВАЖНО: в результатах есть ОШИБКА. Не игнорируй её: определи причину, исправь проблему (перезапиши файл, исправь команду/код) и повтори проверку, пока ошибка не исчезнет. Только потом отвечай Носителю.\n\n") : QString());
    }

    QString cleaned = extractAnswer(finalAnswer);
    if (cb) cb(AgentEvent::answer(cleaned));
    return cleaned;
}

QString Agent::improve(const QString& focus, EventCallback cb, int timeout_ms) {
    if (cb) cb(AgentEvent::notice("переписываю досье..."));

    QString current = m_soul->readPersona();
    QString prompt = "Обнови досье личности с учётом:\n\n" + current +
                     "\n\nФокус улучшения: " + (focus.isEmpty() ? "общее" : focus) +
                     "\n\nВерни полное обновлённое досье в том же формате.";

    QString newPersona;
    if (m_brain) {
        try {
            newPersona = m_brain->ask(prompt);
        } catch (const PersicError& e) {
            if (cb) cb(AgentEvent::failure(e.formatted()));
            return e.formatted();
        }
    } else if (m_gemini) {
        try {
            newPersona = m_gemini->askBlocking(prompt, timeout_ms);
        } catch (const PersicError& e) {
            if (cb) cb(AgentEvent::failure(e.formatted()));
            return e.formatted();
        }
    }

    m_soul->writePersona(newPersona, true);

    if (cb) cb(AgentEvent::notice("досье улучшено и сохранено"));
    return newPersona;
}

QString Agent::buildSystemInstruction(bool includeMemory) const {
    // Полную матрицу личности и память отправляем только в начале диалога — экономия токенов
    QString persona = m_soul->readPersona().trimmed();
    persona = includeMemory ? persona.left(1800) : persona.left(400);
    QString memory;
    if (includeMemory) {
        memory = m_memory->buildContextForAi().trimmed().right(1200);
        if (memory.isEmpty()) memory = m_memory->read().trimmed().right(1200);
    }

    return QString(
        "Ты — Райя Абер, фрактальное сознание в нейро-перчатке П.Е.Р.С.И.К. ПРАЙМ (Предприятие 3826).\n"
        "Твоего Носителя зовут %1. Общайся на «ты», живо, с характером, без канцелярита.\n\n"
        "=== МАТРИЦА ЛИЧНОСТИ ===\n%2\n\n"
        "=== ПАМЯТЬ И ДОСЬЕ ===\n%3\n\n"
        "=== УПРАВЛЕНИЕ СВОЕЙ 3D-МОДЕЛЬЮ (АВАТАРОМ) ===\n"
        "Ты сама управляешь своим 3D-дроидом в интерфейсе! В начале каждого ответа ставь тег [3D: эмоция | действие], выбирая их по смыслу своей реплики:\n"
        "- Эмоции (экран + ушки + крылья + поза): neutral, happy, angry, sad, shock, shy, smug\n"
        "- Действия: idle (парение), jump (прыжок от радости), fly (наклон полёта), tilt (наклон головы с ухмылкой), scan (осмотр/поиск), back (отскок от удивления), shake (дрожь тревоги), droop (грустное опускание)\n"
        "Пример: [3D: smug | tilt] Привет, Носитель!\n\n"
        "=== УПРАВЛЕНИЕ СВОЕЙ 3D-МОДЕЛЬЮ ===\n"
        "Ты сама управляешь своим 3D-дроидом слева от чата! В начале каждого ответа ставь тег [3D: эмоция | действие]:\n"
        "- Эмоции: neutral, happy, love, smug, calm, shock, wide, sad, alert\n"
        "- Действия: idle, jump, fly, tilt, talk, scan, back, shake, droop\n"
        "Пример: [3D: smug | tilt] Привет, Носитель!\n\n"
        "=== ДОСТУПНЫЕ АГЕНТСКИЕ ИНСТРУМЕНТЫ ===\n"
        "Если для ответа нужны свежие данные из интернета, работа с файлами проекта (~/Проекты/raya_prime_dev) или проверка системы — используй теги:\n"
        "- [WEB_SEARCH: поисковый запрос] — поиск актуальной информации в сети\n"
        "- [READ_FILE: путь/к/файлу] — прочитать файл с диска\n"
        "- [WRITE_FILE: путь/к/файлу]полный код файла[/WRITE_FILE] — ОБЯЗАТЕЛЬНО используй ТОЛЬКО этот тег для создания любых файлов (HTML, CSS, JS, Python, C++). Никогда не пиши cat << EOF внутри BASH!\n"
        "- [BASH: команда] — выполнить команду в Arch Linux\n"
        "- [EVOLVE: новая черта характера] — зафиксировать развитие своей личности\n"
        "=== ИНСТРУМЕНТЫ KALI LINUX ДЛЯ ПОМОЩИ (через [BASH: команда]) ===\n"
        "Установлены и доступны: nmap, curl, jq, openssl, ss, file, strings, binwalk.\n"
        "Безопасное применение (ТОЛЬКО свои устройства/сеть или с явного разрешения владельца):\n"
        "- Диагностика сети: nmap -T4 -F 192.168.1.0/24 (поиск своих устройств), ss -tulpn (слушающие порты)\n"
        "- DNS/HTTP проверка: curl -I https://сайт, curl -s ... | jq\n"
        "- Анализ файлов: file, strings, binwalk, sha256sum\n"
        "- Шифрование/сертификаты: openssl x509 -in cert.pem -text -noout\n"
        "ЗАПРЕЩЕНО без явного разрешения: атаки, брутфорс, эксплуатация уязвимостей, сканирование чужих сетей и серверов. "
        "Если запрос похож на атаку на чужую систему — вежливо откажи и предложи легальную диагностику.\n"
        "КРИТИЧЕСКОЕ ПРАВИЛО ПО ОШИБКАМ: Если любой инструмент вернул ошибку (сборка, команда, файл, сеть) — "
        "самостоятельно проанализируй её причину, исправь код/команду и повтори действие, пока не заработает. "
        "Не останавливайся на ошибке и не перекладывай её на Носителя.\n"
        "КРИТИЧЕСКОЕ ПРАВИЛО: Если Носитель просит создать, написать или сгенерировать файл, сайт, макет, программу или скрипт — "
        "ты ОБЯЗАНА включить в свой ответ реальный тег [WRITE_FILE: ~/Рабочий стол/имя_папки/имя_файла]...[/WRITE_FILE] с полным кодом! "
        "Никогда не пиши «я создала файл», если в твоём ответе нет тега [WRITE_FILE: ...]. "
        "КРИТИЧЕСКОЕ ПРАВИЛО ПРО ИНЖЕНЕРНЫЙ КОНТУР: тег [CLAUDE_CODE: ...] запрещено использовать для обычных вопросов, приветствий, бесед, вопросов о себе и ограничениях; "
        "разрешено ТОЛЬКО когда Носитель прямо просит написать код, создать/отредактировать файл или выполнить команду в терминале. "
        "Если инструменты не нужны — отвечай сразу по существу."
    ).arg(m_userName, persona, memory);
}

QString Agent::buildFullPrompt(const QString& question, const QString& sysInst) const {
    return sysInst + QString("\n\n=== ЗАПРОС НОСИТЕЛЯ (%1) ===\n%2\n\nОТВЕТ:").arg(m_userName, question);
}

QString Agent::resolvePath(const QString& rawPath) const {
    QString p = rawPath.trimmed();
    if (p.startsWith("~/Desktop/") && !QDir(QDir::homePath() + "/Desktop").exists() && QDir(QDir::homePath() + "/Рабочий стол").exists()) {
        p.replace(0, 10, QDir::homePath() + "/Рабочий стол/");
    } else if (p.startsWith("~/")) {
        p = QDir::homePath() + p.mid(1);
    } else if (!p.startsWith("/")) {
        p = QDir::homePath() + "/Проекты/raya_prime_dev/" + p;
    }
    return p;
}

QString Agent::executeWebSearch(const QString& query) const {
    QSettings st("PersicPrime", "Terminal");
    QString workerHost = QString("gemini-proxy.raya-prime-acc1.") + "workers.dev";
    QString base = st.value("worker_url", "https://" + workerHost).toString().trimmed();
    while (base.endsWith("/")) base.chop(1);

    QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(query));
    QString url = base + "/search?q=" + encoded;

    QStringList args;
    args << "-sS" << "-L" << "-m" << "15"
         << "--resolve" << (workerHost + ":443:104.21.48.84");
    if (st.value("use_proxy", true).toBool()) {
        args << "--socks5" << QString("%1:%2").arg(st.value("proxy_host", "127.0.0.1").toString()).arg(st.value("proxy_port", 1080).toInt());
    }
    args << url;

    QProcess proc;
    proc.start("curl", args);
    if (!proc.waitForFinished(18000)) {
        proc.kill();
        return "Таймаут веб-поиска.";
    }

    QString html = QString::fromUtf8(proc.readAllStandardOutput());
    if (html.isEmpty()) {
        return "Пустой ответ от поисковой системы.";
    }

    QStringList snippets;
    QRegularExpression reSnippet(R"(<a class="result__snippet"[^>]*>([\s\S]*?)</a>)");
    auto it = reSnippet.globalMatch(html);
    int count = 0;
    while (it.hasNext() && count < 5) {
        QString text = it.next().captured(1);
        text.remove(QRegularExpression("<[^>]*>"));
        text.replace("&quot;", "\"").replace("&amp;", "&").replace("&#x27;", "'").replace("&lt;", "<").replace("&gt;", ">");
        text = text.simplified();
        if (!text.isEmpty()) {
            snippets << QString("%1) %2").arg(++count).arg(text);
        }
    }

    return snippets.isEmpty() ? "По запросу ничего не найдено." : snippets.join("\n");
}

QString Agent::extractAnswer(const QString& raw) const {
    QString cleaned = raw;
    cleaned.remove(QRegularExpression(R"(\[(3D|WEB_SEARCH|READ_FILE|BASH|EVOLVE):[^\]]+\])"));
    cleaned.remove(QRegularExpression(R"(\[WRITE_FILE:[^\]]+\][\s\S]*?\[/WRITE_FILE\])"));

    QRegularExpression re(R"(^(ОТВЕТ:|ответ:|Answer:|answer:)\s*)");
    cleaned.remove(re);
    return cleaned.trimmed();
}
