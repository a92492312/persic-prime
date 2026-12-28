#pragma once

#include <QString>
#include <QDir>
#include <QDateTime>
#include <QVector>
#include "core/error.h"

class Soul {
public:
    static Soul open();

    Soul(const Soul&) = delete;
    Soul& operator=(const Soul&) = delete;

    QString dir() const { return m_dir; }
    QString personaPath() const;
    QString readPersona() const;
    bool writePersona(const QString& text, bool backup = true);

    QVector<QString> versions() const;
    bool rollback(int idx = -1);
    bool restoreDefault();

private:
    explicit Soul(const QString& dir);
    QString m_dir;
    QString m_notesDir;
    QString m_memoryPath;
    QString m_dossierPath;

    void ensureDirs();
    QString defaultPersona() const;
};
