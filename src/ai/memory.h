#pragma once

#include <QString>
#include <QVector>
#include <QMap>
#include <QDateTime>
#include "core/error.h"

struct MemoryEntry {
    QString timestamp;
    QString text;
    bool permanent = false;
};

struct DossierCard {
    QString name;
    QString role;
    QString notes;
    QString trust = "100%";
    QString lastSeen;
};

class Memory {
public:
    static Memory open();

    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;
    Memory(Memory&&) noexcept = default;
    Memory& operator=(Memory&&) noexcept = default;

    // Совместимость со старым кодом
    QString read() const;
    bool write(const QString& text);
    bool addNote(const QString& text);
    QVector<MemoryEntry> entries() const;

    // Новая двухуровневая память (обычная 10 дней + вечная долговременная)
    bool addShortTerm(const QString& text);
    bool addLongTerm(const QString& text);
    QVector<MemoryEntry> shortTermEntries() const;
    QVector<MemoryEntry> longTermEntries() const;
    void pruneExpiredShortTerm(int days = 10);

    // Картотека досье на людей (cards.json)
    QVector<DossierCard> cards() const;
    bool upsertCard(const QString& name, const QString& note, const QString& role = QString(), const QString& trust = QString());
    bool removeCard(const QString& name);

    // Сборка контекста для ИИ
    QString buildContextForAi() const;

private:
    explicit Memory(const QString& path);
    QString cardsFilePath() const;
    QString longTermFilePath() const;
    void saveCards(const QVector<DossierCard>& list) const;

    QString m_path;
};
