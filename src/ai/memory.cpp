#include "ai/memory.h"
#include "core/utils.h"
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>

Memory Memory::open() {
    QString dir = Utils::baseDir();
    QDir().mkpath(dir);
    Memory mem(dir + "/memory_short.json");
    mem.pruneExpiredShortTerm(10);
    return mem;
}

Memory::Memory(const QString& path) : m_path(path) {}

QString Memory::longTermFilePath() const {
    return QFileInfo(m_path).absolutePath() + "/memory_permanent.json";
}

QString Memory::cardsFilePath() const {
    return QFileInfo(m_path).absolutePath() + "/cards.json";
}

namespace {
QString normalizeForMemory(const QString& text) {
    QString t = text.toLower();
    t.remove(QRegularExpression(R"([^a-zа-яё0-9]+)"));
    return t;
}

// Убираем служебные обрывки промтов и мусор из текста памяти.
QString sanitizeMemoryText(const QString& raw) {
    QString t = raw.trimmed();
    t.remove(QRegularExpression(R"(\[СРЕДА:[^\]]*\])"));
    t.remove(QRegularExpression(R"(\[ИНСТРУКЦИЯ РОЛИ:[^\]]*\])"));
    t.remove(QRegularExpression(R"(\[РЕЖИМ ДЛЯ СТОРОННИХ[^\]]*\])"));
    t = t.simplified();
    if (t.size() > 400) t = t.left(397) + QStringLiteral("...");
    return t;
}

bool looksLikeErrorAnswer(const QString& answer) {
    static const QRegularExpression re(
        R"((\[ИНФЕР\]|^⚠|\b⚠|ошибка запроса|ошибка моста|ошибка cloudflare|ошибка\s+opencode|не удалось получить ответ|не удалось запустить|не запущен|opencode не запущен|таймаут|timeout|econn|connection refused|connection reset|network is unreachable|name or service not known|traceback|exception|api error|\b(400|401|403|404|429|500|502|503|504)\b|неверный код|доступ запрещ[её]н|связь потеряна|сбой соединения|пустой ответ|все модели opencode недоступны|лимиты исчерпаны))",
        QRegularExpression::CaseInsensitiveOption);
    return re.match(answer).hasMatch();
}

// Является ли запись диагностическим/тестовым шумом, который не должен засорять память.
bool isNoisyMemory(const QString& rawText) {
    const QString t = rawText.trimmed();
    if (t.isEmpty()) return true;
    const QString norm = normalizeForMemory(t);
    if (norm.isEmpty()) return true;

    static const QRegularExpression trivialQuestion(
        R"(^(райя|райя прайм|райя абер|привет|привет райя|тест|тест связи|проверка|проверка связи|ping|pong|ok|ок|да|нет|спасибо|ты тут|на связи)[\s!,.?…-]*$)",
        QRegularExpression::CaseInsensitiveOption);
    auto isTrivialQ = [&](const QString& q) {
        const QString cleanQ = q.trimmed();
        return cleanQ.isEmpty() || trivialQuestion.match(cleanQ).hasMatch() ||
               (cleanQ.contains("проверка связи", Qt::CaseInsensitive) && cleanQ.contains("привет", Qt::CaseInsensitive));
    };
    // Вытаскиваем вопрос из диалоговой записи.
    {
        int qi = t.indexOf("Вопрос:", 0, Qt::CaseInsensitive);
        if (qi >= 0) {
            int ae = t.indexOf("| Ответ:", qi, Qt::CaseInsensitive);
            QString qpart = (ae > qi) ? t.mid(qi + 7, ae - qi - 7) : t.mid(qi + 7);
            // отрезаем префикс канала в квадратных скобках
            qpart.remove(QRegularExpression(R"(^\s*\[[^\]]*\]\s*)"));
            if (isTrivialQ(qpart)) return true;
        } else {
            int ri = t.indexOf("-> Райя", 0, Qt::CaseInsensitive);
            if (ri > 0 && t.startsWith(QStringLiteral("Носитель:"), Qt::CaseInsensitive)) {
                QString qpart = t.mid(9, ri - 9).trimmed();
                if (isTrivialQ(qpart)) return true;
            }
        }
    }
    // Явные служебные ответы-ошибки в диалоговых записях.
    for (const QString& sep : {QStringLiteral("-> Райя:"), QStringLiteral("| Ответ:"), QStringLiteral("-> Райя :")}) {
        int idx = t.indexOf(sep, 0, Qt::CaseInsensitive);
        if (idx >= 0) {
            const QString ans = t.mid(idx + sep.size()).trimmed();
            if (looksLikeErrorAnswer(ans) || ans.isEmpty()) return true;
        }
    }
    if (t.startsWith('[') && t.contains("Ответ:", Qt::CaseInsensitive)) {
        int idx = t.indexOf("Ответ:", 0, Qt::CaseInsensitive);
        if (looksLikeErrorAnswer(t.mid(idx + 6).trimmed())) return true;
    }
    if (looksLikeErrorAnswer(t)) return true;

    // Короткие служебные проверки/приветствия, не несущие фактов.
    static const QRegularExpression trivial(
        R"(^(райя|райя прайм|райя абер|привет|привет райя|тест|тест связи|проверка|проверка связи|ping|pong|ok|ок|да|нет|спасибо|ты тут|на связи)[\s!,.?…-]*$)",
        QRegularExpression::CaseInsensitiveOption);
    if (trivial.match(t).hasMatch()) return true;

    // Служебная диагностика/логи, попавшие в память целиком.
    if (t.contains("=== ДОЛГОВРЕМЕННАЯ ПАМЯТЬ") || t.contains("=== ОПЕРАТИВНАЯ ПАМЯТЬ") ||
        t.contains("[СИСТЕМНАЯ ДИАГНОСТИКА КОМПЬЮТЕРА") || t.contains("SYSTEMD FAILED UNITS")) return true;
    return false;
}

bool isDuplicateMemoryText(const QStringList& list, const QString& text) {
    const QString norm = normalizeForMemory(text);
    if (norm.isEmpty()) return true;
    for (int i = qMax(0, list.size() - 40); i < list.size(); ++i) {
        const QString other = normalizeForMemory(list[i]);
        if (other == norm) return true;
        if (other.size() > 8 && norm.size() > 8 &&
            (other.contains(norm) || norm.contains(other)) &&
            qAbs(other.size() - norm.size()) < 24) return true;
    }
    return false;
}

bool isDuplicateMemory(const QVector<MemoryEntry>& list, const QString& text) {
    const QString norm = normalizeForMemory(text);
    if (norm.isEmpty()) return true;
    int from = qMax(0, list.size() - 40);
    for (int i = from; i < list.size(); ++i) {
        const QString other = normalizeForMemory(list[i].text);
        if (other == norm) return true;
        if (other.size() > 8 && norm.size() > 8 &&
            (other.contains(norm) || norm.contains(other)) &&
            qAbs(other.size() - norm.size()) < 24) return true;
    }
    return false;
}

QVector<MemoryEntry> loadEntriesFromFile(const QString& filePath, bool perm) {
    QVector<MemoryEntry> res;
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return res;
    auto arr = QJsonDocument::fromJson(f.readAll()).array();
    for (const auto& v : arr) {
        auto o = v.toObject();
        res.append({o["timestamp"].toString(), o["text"].toString(), perm});
    }
    return res;
}

bool saveEntriesToFile(const QString& filePath, const QVector<MemoryEntry>& list) {
    QJsonArray arr;
    for (const auto& e : list) {
        QJsonObject o;
        o["timestamp"] = e.timestamp;
        o["text"] = e.text;
        arr.append(o);
    }
    QFile f(filePath);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return true;
}
}

void Memory::pruneExpiredShortTerm(int days) {
    auto list = loadEntriesFromFile(m_path, false);
    QDateTime cutoff = QDateTime::currentDateTime().addDays(-days);
    QVector<MemoryEntry> kept;
    for (const auto& e : list) {
        QDateTime dt = QDateTime::fromString(e.timestamp, Qt::ISODate);
        const bool fresh = !dt.isValid() || dt >= cutoff;
        if (!fresh || isNoisyMemory(e.text)) continue;
        MemoryEntry cleaned = e;
        cleaned.text = sanitizeMemoryText(e.text);
        if (!isDuplicateMemory(kept, cleaned.text)) kept.append(cleaned);
    }
    while (kept.size() > 60) kept.removeFirst();
    if (kept.size() != list.size()) saveEntriesToFile(m_path, kept);
    else {
        // даже при том же количестве подчищаем текст от служебных обрывков
        bool changed = false;
        for (int i = 0; i < kept.size(); ++i) {
            if (kept[i].text != list[i].text) { changed = true; break; }
        }
        if (changed) saveEntriesToFile(m_path, kept);
    }
}

bool Memory::addShortTerm(const QString& text) {
    const QString clean = sanitizeMemoryText(text);
    if (clean.isEmpty() || isNoisyMemory(clean)) return false;
    pruneExpiredShortTerm(10);
    auto list = loadEntriesFromFile(m_path, false);
    if (isDuplicateMemory(list, clean)) return true;
    list.append({QDateTime::currentDateTime().toString(Qt::ISODate), clean, false});
    while (list.size() > 60) list.removeFirst();
    return saveEntriesToFile(m_path, list);
}

bool Memory::addLongTerm(const QString& text) {
    const QString clean = sanitizeMemoryText(text);
    if (clean.isEmpty() || isNoisyMemory(clean)) return false;
    auto list = loadEntriesFromFile(longTermFilePath(), true);
    for (const auto& e : list) {
        if (normalizeForMemory(e.text) == normalizeForMemory(clean)) return true;
    }
    list.append({QDateTime::currentDateTime().toString(Qt::ISODate), clean, true});
    return saveEntriesToFile(longTermFilePath(), list);
}

bool Memory::addNote(const QString& text) {
    // По умолчанию заметки через /note пишем в долговременную память
    return addLongTerm(text);
}

QVector<MemoryEntry> Memory::shortTermEntries() const {
    return loadEntriesFromFile(m_path, false);
}

QVector<MemoryEntry> Memory::longTermEntries() const {
    return loadEntriesFromFile(longTermFilePath(), true);
}

QVector<MemoryEntry> Memory::entries() const {
    QVector<MemoryEntry> all = longTermEntries();
    all += shortTermEntries();
    return all;
}

QString Memory::read() const {
    QStringList out;
    auto perm = longTermEntries();
    if (!perm.isEmpty()) {
        out << "=== ДОЛГОВРЕМЕННАЯ ПАМЯТЬ (ХРАНИТСЯ ВСЕГДА) ===";
        for (const auto& e : perm) out << "• " + e.text;
    }
    auto sh = shortTermEntries();
    if (!sh.isEmpty()) {
        out << "\n=== ОПЕРАТИВНАЯ ПАМЯТЬ (ХРАНИТСЯ 10 ДНЕЙ) ===";
        for (const auto& e : sh) out << QString("[%1] %2").arg(e.timestamp.left(10), e.text);
    }
    return out.join("\n");
}

bool Memory::write(const QString& text) {
    QVector<MemoryEntry> list;
    for (const QString& line : text.split('\n', Qt::SkipEmptyParts)) {
        QString clean = line.trimmed();
        if (clean.startsWith("===") || clean.isEmpty()) continue;
        if (clean.startsWith("• ")) clean = clean.mid(2);
        list.append({QDateTime::currentDateTime().toString(Qt::ISODate), clean, true});
    }
    return saveEntriesToFile(longTermFilePath(), list);
}

QVector<DossierCard> Memory::cards() const {
    QVector<DossierCard> res;
    QFile f(cardsFilePath());
    if (!f.open(QIODevice::ReadOnly)) return res;
    auto obj = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        auto c = it.value().toObject();
        res.append({
            it.key(),
            c["role"].toString("Контакт"),
            c["notes"].toString(),
            c["trust"].toString("100%"),
            c["last_seen"].toString()
        });
    }
    return res;
}

void Memory::saveCards(const QVector<DossierCard>& list) const {
    QJsonObject root;
    for (const auto& c : list) {
        QJsonObject o;
        o["role"] = c.role;
        o["notes"] = c.notes;
        o["trust"] = c.trust;
        o["last_seen"] = c.lastSeen;
        root[c.name] = o;
    }
    QFile f(cardsFilePath());
    if (f.open(QIODevice::WriteOnly))
        f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

bool Memory::upsertCard(const QString& name, const QString& note, const QString& role, const QString& trust) {
    QString cleanName = name.trimmed();
    if (cleanName.isEmpty()) return false;
    auto list = cards();
    QString now = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm");
    for (auto& c : list) {
        if (c.name.compare(cleanName, Qt::CaseInsensitive) == 0) {
            if (!role.isEmpty()) c.role = role;
            if (!trust.isEmpty()) c.trust = trust;
            if (!note.isEmpty() && !c.notes.contains(note, Qt::CaseInsensitive)) {
                c.notes = c.notes.isEmpty() ? note : (c.notes + "\n• " + note);
            }
            c.lastSeen = now;
            saveCards(list);
            return true;
        }
    }
    list.append({cleanName, role.isEmpty() ? "Объект наблюдения" : role, note.isEmpty() ? "" : "• " + note, trust.isEmpty() ? "100%" : trust, now});
    saveCards(list);
    return true;
}

bool Memory::removeCard(const QString& name) {
    auto list = cards();
    QVector<DossierCard> kept;
    for (const auto& c : list) {
        if (c.name.compare(name.trimmed(), Qt::CaseInsensitive) != 0) kept.append(c);
    }
    saveCards(kept);
    return kept.size() != list.size();
}

QString Memory::buildContextForAi() const {
    QStringList parts;
    auto perm = longTermEntries();
    QStringList permClean;
    for (const auto& e : perm) {
        const QString t = sanitizeMemoryText(e.text);
        if (!isNoisyMemory(t) && !isDuplicateMemoryText(permClean, t)) permClean << t;
    }
    if (!permClean.isEmpty()) {
        parts << "[ДОЛГОВРЕМЕННАЯ ПАМЯТЬ (ВЕЧНАЯ)]:";
        for (const QString& t : permClean) parts << "- " + t.left(300);
    }
    auto sh = shortTermEntries();
    QStringList shClean;
    for (const auto& e : sh) {
        const QString t = sanitizeMemoryText(e.text);
        if (!isNoisyMemory(t) && !isDuplicateMemoryText(shClean, t)) shClean << t;
    }
    if (!shClean.isEmpty()) {
        parts << "[ОПЕРАТИВНАЯ ПАМЯТЬ (ПОСЛЕДНИЕ 10 ДНЕЙ)]:";
        int start = qMax(0, shClean.size() - 12);
        for (int i = start; i < shClean.size(); ++i) parts << "- " + shClean[i].left(300);
    }
    auto cs = cards();
    if (!cs.isEmpty()) {
        parts << "[КАРТОТЕКА ДОСЬЕ НА ЛЮДЕЙ]:";
        for (const auto& c : cs) {
            parts << QString("- %1 (%2, доверие: %3): %4").arg(c.name, c.role, c.trust, QString(c.notes).replace("\n", "; "));
        }
    }
    QString out = parts.join("\n");
    if (out.size() > 16000) out = out.left(16000);
    return out;
}
