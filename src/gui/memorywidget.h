#pragma once

#include <QWidget>
#include <QVBoxLayout>
#include <QTextEdit>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QTabWidget>
#include <QTextEdit>

class Memory;

class MemoryWidget : public QWidget {
public:
    explicit MemoryWidget(Memory& memory);

private:
    void setupUI();
    void loadMemory();
    void saveMemory();
    void addNote();
    void loadLongTerm();

    Memory& m_memory;
    QVBoxLayout* m_layout;
    QTabWidget* m_tabs = nullptr;
    QTextEdit* m_longTermView = nullptr;
    QLabel* m_longTermCount = nullptr;
    QTextEdit* m_editor;
    QLineEdit* m_noteInput;
    QPushButton* m_saveButton;
    QPushButton* m_addNoteButton;
    QLabel* m_statusLabel;
    QString m_originalText;
    bool m_dirty = false;
};
