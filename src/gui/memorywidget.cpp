#include "gui/memorywidget.h"
#include "ai/memory.h"
#include <QHBoxLayout>
#include <QDateTime>
#include <QStringList>

MemoryWidget::MemoryWidget(Memory& memory)
    : m_memory(memory)
{
    setupUI();
    loadMemory();
    loadLongTerm();
}

void MemoryWidget::setupUI() {
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(8, 4, 8, 4);
    m_layout->setSpacing(4);

    m_tabs = new QTabWidget;
    m_tabs->setStyleSheet(R"(
        QTabWidget::pane { border: 1px solid rgb(0, 130, 170); background: rgb(6, 14, 32); }
        QTabBar::tab { background: rgb(10, 22, 46); color: rgb(120, 165, 205); border: 1px solid rgb(0, 110, 150); padding: 7px 14px; font-family: monospace; font-size: 11px; font-weight: bold; }
        QTabBar::tab:selected { background: rgb(16, 42, 78); color: rgb(0, 235, 255); border-bottom: 2px solid rgb(255, 158, 59); }
    )");
    m_layout->addWidget(m_tabs, 1);

    // ===== Вкладка 1: заметки =====
    auto* notesPage = new QWidget;
    auto* notesLayout = new QVBoxLayout(notesPage);
    notesLayout->setContentsMargins(8, 8, 8, 8);
    notesLayout->setSpacing(4);

    auto* titleLabel = new QLabel("ПАМЯТЬ · ЗАМЕТКИ");
    titleLabel->setStyleSheet(R"(
        QLabel {
            color: rgb(0, 230, 255);
            font-size: 13px;
            font-weight: bold;
            font-family: monospace;
            padding: 4px 0;
        }
    )");
    notesLayout->addWidget(titleLabel);

    // Editor
    m_editor = new QTextEdit;
    m_editor->setStyleSheet(R"(
        QTextEdit {
            background-color: rgb(8, 18, 40);
            color: rgb(195, 215, 240);
            border: 1px solid rgb(0, 160, 200);
            border-radius: 2px;
            font-family: monospace;
            font-size: 12px;
            padding: 8px;
        }
        QTextEdit:focus {
            border: 1px solid rgb(0, 230, 255);
        }
    )");
    notesLayout->addWidget(m_editor, 1);

    // Note input
    auto* noteLayout = new QHBoxLayout;
    m_noteInput = new QLineEdit;
    m_noteInput->setPlaceholderText("быстрая заметка...");
    m_noteInput->setStyleSheet(R"(
        QLineEdit {
            background-color: rgb(5, 12, 30);
            color: rgb(195, 215, 240);
            border: 1px solid rgb(0, 160, 200);
            border-radius: 2px;
            padding: 6px 8px;
            font-family: monospace;
            font-size: 12px;
        }
        QLineEdit:focus {
            border: 1px solid rgb(0, 230, 255);
        }
    )");
    noteLayout->addWidget(m_noteInput, 1);

    m_addNoteButton = new QPushButton("+");
    m_addNoteButton->setStyleSheet(R"(
        QPushButton {
            background-color: rgb(12, 24, 50);
            color: rgb(0, 230, 255);
            border: 1px solid rgb(0, 160, 200);
            border-radius: 2px;
            padding: 6px 12px;
            font-family: monospace;
            font-size: 14px;
            font-weight: bold;
        }
        QPushButton:hover {
            background-color: rgb(0, 160, 200);
            color: rgb(5, 10, 25);
        }
    )");
    noteLayout->addWidget(m_addNoteButton);

    notesLayout->addLayout(noteLayout);

    // Save button
    auto* btnLayout = new QHBoxLayout;
    m_saveButton = new QPushButton("💾 Сохранить");
    m_saveButton->setStyleSheet(R"(
        QPushButton {
            background-color: rgb(12, 24, 50);
            color: rgb(0, 230, 255);
            border: 1px solid rgb(0, 160, 200);
            border-radius: 2px;
            padding: 6px 16px;
            font-family: monospace;
            font-size: 12px;
        }
        QPushButton:hover {
            background-color: rgb(0, 160, 200);
            color: rgb(5, 10, 25);
        }
    )");
    btnLayout->addWidget(m_saveButton);

    m_statusLabel = new QLabel("");
    m_statusLabel->setStyleSheet(R"(
        QLabel {
            color: rgb(100, 130, 170);
            font-size: 11px;
            font-family: monospace;
            padding: 4px 0;
        }
    )");
    btnLayout->addWidget(m_statusLabel, 1);

    notesLayout->addLayout(btnLayout);
    m_tabs->addTab(notesPage, "📝 ЗАМЕТКИ");

    // ===== Вкладка 2: долговременная память =====
    auto* longPage = new QWidget;
    auto* longLayout = new QVBoxLayout(longPage);
    longLayout->setContentsMargins(8, 8, 8, 8);
    longLayout->setSpacing(6);

    auto* longTitle = new QLabel("♾ ДОЛГОВРЕМЕННАЯ ПАМЯТЬ — ЧТО РАЙЯ СОХРАНИЛА");
    longTitle->setStyleSheet("color: #FF9E3B; font-size: 12px; font-weight: bold; font-family: monospace; padding: 2px 0; background: transparent;");
    longLayout->addWidget(longTitle);

    auto* longTools = new QHBoxLayout;
    m_longTermCount = new QLabel("Записей: 0");
    m_longTermCount->setStyleSheet("color: #7AA2C4; font-size: 11px; font-family: monospace; background: transparent;");
    longTools->addWidget(m_longTermCount, 1);
    auto* refreshBtn = new QPushButton("🔄 Обновить");
    refreshBtn->setCursor(Qt::PointingHandCursor);
    refreshBtn->setStyleSheet("QPushButton { background: rgb(12, 24, 50); color: #00E5FF; border: 1px solid rgb(0, 160, 200); border-radius: 3px; padding: 5px 12px; font-family: monospace; font-size: 11px; font-weight: bold; } QPushButton:hover { background: #103A66; }");
    longTools->addWidget(refreshBtn);
    longLayout->addLayout(longTools);

    m_longTermView = new QTextEdit;
    m_longTermView->setReadOnly(true);
    m_longTermView->setStyleSheet(R"(
        QTextEdit {
            background-color: rgb(8, 18, 40);
            color: rgb(195, 215, 240);
            border: 1px solid rgb(0, 160, 200);
            border-radius: 2px;
            font-family: monospace;
            font-size: 12px;
            padding: 8px;
        }
    )");
    longLayout->addWidget(m_longTermView, 1);

    auto* longHint = new QLabel("Файл: ~/.persic_prime/memory_permanent.json · сюда попадают записи через /note, [MEM_LONG: ...] и команды «запомни».");
    longHint->setWordWrap(true);
    longHint->setStyleSheet("color: #5E84A8; font-size: 10px; font-family: monospace; background: transparent;");
    longLayout->addWidget(longHint);

    m_tabs->addTab(longPage, "♾ ДОЛГОВРЕМЕННАЯ ПАМЯТЬ");

    // Connect signals
    connect(m_saveButton, &QPushButton::clicked, this, &MemoryWidget::saveMemory);
    connect(m_addNoteButton, &QPushButton::clicked, this, &MemoryWidget::addNote);
    connect(m_noteInput, &QLineEdit::returnPressed, this, &MemoryWidget::addNote);
    connect(refreshBtn, &QPushButton::clicked, this, &MemoryWidget::loadLongTerm);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int idx) {
        if (idx == 1) loadLongTerm();
    });
    connect(m_editor, &QTextEdit::textChanged, this, [this]() {
        m_dirty = true;
    });
}

void MemoryWidget::loadLongTerm() {
    if (!m_longTermView || !m_longTermCount) return;
    const auto entries = m_memory.longTermEntries();
    m_longTermCount->setText(QString("Записей: %1").arg(entries.size()));
    if (entries.isEmpty()) {
        m_longTermView->setPlainText("Долговременная память пока пуста — Райя ещё ничего не сохранила.");
        return;
    }
    QStringList lines;
    for (int i = entries.size() - 1; i >= 0; --i) {
        const auto& e = entries.at(i);
        QString ts = e.timestamp;
        const QDateTime dt = QDateTime::fromString(e.timestamp, Qt::ISODate);
        if (dt.isValid()) ts = dt.toString("dd.MM.yyyy HH:mm");
        lines << QString("#%1  [%2]\n%3").arg(i + 1).arg(ts, e.text.trimmed());
    }
    m_longTermView->setPlainText(lines.join("\n\n────────────\n\n"));
}

void MemoryWidget::loadMemory() {
    m_originalText = m_memory.read();
    m_editor->setPlainText(m_originalText);
    m_statusLabel->setText("память загружена");
}

void MemoryWidget::saveMemory() {
    QString text = m_editor->toPlainText();
    if (m_memory.write(text)) {
        m_originalText = text;
        m_dirty = false;
        m_statusLabel->setText("память сохранена");
    } else {
        m_statusLabel->setText("ошибка сохранения");
    }
}

void MemoryWidget::addNote() {
    QString text = m_noteInput->text().trimmed();
    if (text.isEmpty())
        return;

    if (m_memory.addNote(text)) {
        m_noteInput->clear();
        loadMemory();
        m_statusLabel->setText("заметка добавлена");
    } else {
        m_statusLabel->setText("ошибка добавления заметки");
    }
}
