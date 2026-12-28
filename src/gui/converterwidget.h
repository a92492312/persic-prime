#pragma once

#include <QWidget>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QLabel>
#include <QCheckBox>
#include <QMap>
#include "ai/accounts.h"

class ConverterWidget : public QWidget {
    Q_OBJECT

public:
    explicit ConverterWidget(AccountManager& accounts, QWidget* parent = nullptr);

private slots:
    void onGenerateUpgrade();
    void onApplyAndBuild();
    void onRollback();

private:
    void setupUI();
    QString collectSelectedSources() const;

    AccountManager& m_accounts;
    QMap<QString, QCheckBox*> m_fileChecks;
    QTextEdit* m_promptEdit;
    QPlainTextEdit* m_previewOutput;
    QPlainTextEdit* m_buildLog;
    QPushButton* m_genBtn;
    QPushButton* m_applyBtn;
    QPushButton* m_rollbackBtn;
    QLabel* m_statusLabel;

    struct PendingFile {
        QString relPath;
        QString newContent;
    };
    QList<PendingFile> m_pendingFiles;
    QStringList m_lastBackups;
};
