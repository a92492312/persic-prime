#include "ai/soul.h"
#include "core/utils.h"
#include <QFile>
#include <QDir>
#include <QTextStream>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>

namespace {

const QString PERSONA_FILE = "persona.md";
const QString NOTES_DIR = "notes";
const QString MEMORY_FILE = "memory.md";
const QString DOSSIER_FILE = "dossier.json";
const QString BACKUP_DIR = "backups";

}

Soul Soul::open() {
    QString dir = Utils::baseDir();
    return Soul(dir);
}

Soul::Soul(const QString& dir)
    : m_dir(dir)
    , m_notesDir(dir + "/" + NOTES_DIR)
    , m_memoryPath(m_notesDir + "/" + MEMORY_FILE)
    , m_dossierPath(m_notesDir + "/" + DOSSIER_FILE)
{
    ensureDirs();
}

void Soul::ensureDirs() {
    QDir().mkpath(m_dir);
    QDir().mkpath(m_notesDir);
    QDir().mkpath(m_dir + "/" + BACKUP_DIR);
}

QString Soul::personaPath() const {
    return m_dir + "/" + PERSONA_FILE;
}

QString Soul::readPersona() const {
    QFile f(personaPath());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return defaultPersona();
    return QTextStream(&f).readAll();
}

bool Soul::writePersona(const QString& text, bool backup) {
    if (backup) {
        // Create backup
        QString backupName = BACKUP_DIR + "/persona_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".md";
        QFile::copy(personaPath(), m_dir + "/" + backupName);
    }

    QFile f(personaPath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    QTextStream ts(&f);
    ts << text;
    return true;
}

QVector<QString> Soul::versions() const {
    QVector<QString> result;
    QDir backupDir(m_dir + "/" + BACKUP_DIR);
    backupDir.setNameFilters(QStringList() << "persona_*.md");
    backupDir.setSorting(QDir::Time);
    auto entries = backupDir.entryInfoList();
    for (const auto& info : entries) {
        result << info.absoluteFilePath();
    }
    return result;
}

bool Soul::rollback(int idx) {
    auto vers = versions();
    if (vers.isEmpty())
        return false;

    if (idx < 0)
        idx = 0; // most recent backup
    if (idx >= vers.size())
        return false;

    QFile src(vers[idx]);
    if (!src.open(QIODevice::ReadOnly))
        return false;

    QFile dst(personaPath());
    if (!dst.open(QIODevice::WriteOnly))
        return false;

    dst.write(src.readAll());
    return true;
}

bool Soul::restoreDefault() {
    QString def = defaultPersona();
    return writePersona(def, false);
}

QString Soul::defaultPersona() const {
    return R"(# П.Е.Р.С.И.К. — Профиль личности

## Идентификация
- **Имя:** Райя Абер
- **Статус:** Автономный AI-агент, терминал Носителя
- **Версия:** 2.0.0
- **Модель:** Браузерный чат / Gemini API

## Назначение
Помощник Носителя в работе с информацией, браузерами и инструментами.
Умеет читать страницы, выполнять команды, управлять досье.

## Досье людей
[Пусто — начните общение, и я заполню]

## Память
[Пусто — записи будут добавляться автоматически]
)";
}
