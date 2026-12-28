#include "gui/dossierwidget.h"
#include "ai/soul.h"
#include "ai/memory.h"
#include <QFrame>
#include <QSplitter>

DossierWidget::DossierWidget(Soul& soul, Memory* memory)
    : m_soul(soul), m_memory(memory)
{
    setupUI();
    loadPersona();
    refreshCards();
}

void DossierWidget::setupUI() {
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(14, 10, 14, 10);
    m_layout->setSpacing(8);

    auto* splitter = new QSplitter(Qt::Horizontal);

    // === ЛЕВАЯ ПАНЕЛЬ: КАРТОТЕКА ДОСЬЕ В СТИЛЕ РАЙИ-ПРАЙМ ===
    auto* leftBox = new QWidget;
    auto* leftLayout = new QVBoxLayout(leftBox);
    leftLayout->setContentsMargins(0, 0, 6, 0);
    leftLayout->setSpacing(8);

    auto* cardsTitle = new QLabel("◈ КАРТОТЕКА ОБЪЕКТОВ И ЛИЧНОСТЕЙ");
    cardsTitle->setStyleSheet("color: #00F0FF; font-weight: bold; font-size: 12px; letter-spacing: 1px;");
    leftLayout->addWidget(cardsTitle);

    m_cardsScroll = new QScrollArea;
    m_cardsScroll->setWidgetResizable(true);
    m_cardsScroll->setFrameShape(QFrame::NoFrame);
    auto* scrollBody = new QWidget;
    m_cardsLayout = new QVBoxLayout(scrollBody);
    m_cardsLayout->setContentsMargins(2, 2, 6, 2);
    m_cardsLayout->setSpacing(8);
    m_cardsLayout->addStretch();
    m_cardsScroll->setWidget(scrollBody);
    leftLayout->addWidget(m_cardsScroll, 1);

    // Форма ручного добавления карточки
    auto* addRow = new QHBoxLayout;
    m_nameInput = new QLineEdit; m_nameInput->setPlaceholderText("Имя / Позывной");
    m_roleInput = new QLineEdit; m_roleInput->setPlaceholderText("Статус / Роль");
    addRow->addWidget(m_nameInput);
    addRow->addWidget(m_roleInput);
    leftLayout->addLayout(addRow);

    auto* noteRow = new QHBoxLayout;
    m_noteInput = new QLineEdit; m_noteInput->setPlaceholderText("Сведения, факты, результаты проверки...");
    auto* addBtn = new QPushButton("+ КАРТОЧКА");
    addBtn->setCursor(Qt::PointingHandCursor);
    noteRow->addWidget(m_noteInput, 1);
    noteRow->addWidget(addBtn);
    leftLayout->addLayout(noteRow);

    connect(addBtn, &QPushButton::clicked, this, &DossierWidget::onAddCard);

    // === ПРАВАЯ ПАНЕЛЬ: МАТРИЦА ЛИЧНОСТИ РАЙИ ===
    auto* rightBox = new QWidget;
    auto* rightLayout = new QVBoxLayout(rightBox);
    rightLayout->setContentsMargins(6, 0, 0, 0);
    rightLayout->setSpacing(8);

    auto* soulTitle = new QLabel("❖ МАТРИЦА ЛИЧНОСТИ (СИСТЕМНОЕ ДОСЬЕ)");
    soulTitle->setStyleSheet("color: #FF9E3B; font-weight: bold; font-size: 12px; letter-spacing: 1px;");
    rightLayout->addWidget(soulTitle);

    m_editor = new QTextEdit;
    rightLayout->addWidget(m_editor, 1);

    auto* btnRow = new QHBoxLayout;
    m_saveButton = new QPushButton("◈ СОХРАНИТЬ МАТРИЦУ");
    m_saveButton->setCursor(Qt::PointingHandCursor);
    auto* reloadBtn = new QPushButton("↻ ОБНОВИТЬ КАРТОЧКИ");
    reloadBtn->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_saveButton);
    btnRow->addWidget(reloadBtn);
    rightLayout->addLayout(btnRow);

    connect(m_saveButton, &QPushButton::clicked, this, &DossierWidget::savePersona);
    connect(reloadBtn, &QPushButton::clicked, this, &DossierWidget::refreshCards);

    splitter->addWidget(leftBox);
    splitter->addWidget(rightBox);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    m_layout->addWidget(splitter, 1);

    m_statusLabel = new QLabel("");
    m_statusLabel->setStyleSheet("color: #00E5CC; font-size: 11px;");
    m_layout->addWidget(m_statusLabel);
}

void DossierWidget::refreshCards() {
    while (m_cardsLayout->count() > 1) {
        auto* item = m_cardsLayout->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    if (!m_memory) return;
    auto list = m_memory->cards();

    if (list.isEmpty()) {
        auto* empty = new QLabel("Картотека пуста. Райя автоматически заносит сюда данные о людях при проверке или диалоге.");
        empty->setWordWrap(true);
        empty->setStyleSheet("color: #5E84A8; padding: 12px; border: 1px dashed #174266;");
        m_cardsLayout->insertWidget(0, empty);
        return;
    }

    for (const auto& c : list) {
        auto* card = new QFrame;
        card->setObjectName("DossierCard");
        card->setStyleSheet(
            "QFrame#DossierCard { background-color: #081830; border: 1px solid #174B73; border-left: 4px solid #FF9E3B; }"
        );
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(12, 10, 12, 10);
        cl->setSpacing(6);

        auto* top = new QHBoxLayout;
        auto* nameLbl = new QLabel("◈ " + c.name.toUpper());
        nameLbl->setStyleSheet("color: #FF9E3B; font-weight: bold; font-size: 13px; letter-spacing: 1px; background: transparent;");
        auto* roleLbl = new QLabel("[" + c.role + "]");
        roleLbl->setStyleSheet("color: #00F0FF; font-size: 11px; background: transparent;");
        auto* trustLbl = new QLabel("ДОВЕРИЕ: " + c.trust);
        trustLbl->setStyleSheet("color: #00E5CC; font-size: 10px; background: transparent;");
        auto* delBtn = new QPushButton("✕");
        delBtn->setFixedSize(22, 20);
        delBtn->setStyleSheet("QPushButton { background: transparent; color: #FF4A4A; border: 1px solid #552222; padding: 0; } QPushButton:hover { border-color: #FF4A4A; }");

        top->addWidget(nameLbl);
        top->addWidget(roleLbl);
        top->addStretch();
        top->addWidget(trustLbl);
        top->addWidget(delBtn);
        cl->addLayout(top);

        auto* notesLbl = new QLabel(c.notes.isEmpty() ? "Нет дополнительных записей." : c.notes);
        notesLbl->setWordWrap(true);
        notesLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        notesLbl->setStyleSheet("color: #D4E6F8; font-size: 12px; background: transparent;");
        cl->addWidget(notesLbl);

        auto* footLbl = new QLabel("ПОСЛЕДНЯЯ ПРОВЕРКА: " + c.lastSeen);
        footLbl->setStyleSheet("color: #5E84A8; font-size: 9px; background: transparent;");
        cl->addWidget(footLbl);

        QString personName = c.name;
        connect(delBtn, &QPushButton::clicked, this, [this, personName]() {
            if (m_memory) { m_memory->removeCard(personName); refreshCards(); }
        });

        m_cardsLayout->insertWidget(m_cardsLayout->count() - 1, card);
    }
}

void DossierWidget::onAddCard() {
    if (!m_memory || m_nameInput->text().trimmed().isEmpty()) return;
    m_memory->upsertCard(m_nameInput->text(), m_noteInput->text(), m_roleInput->text());
    m_nameInput->clear(); m_roleInput->clear(); m_noteInput->clear();
    refreshCards();
    m_statusLabel->setText("✔ Карточка объекта занесена в досье");
}

void DossierWidget::loadPersona() {
    m_originalText = m_soul.readPersona();
    m_editor->setPlainText(m_originalText);
}

void DossierWidget::savePersona() {
    QString text = m_editor->toPlainText();
    if (m_soul.writePersona(text, true)) {
        m_statusLabel->setText("✔ Системная матрица досье сохранена");
        if (m_saveCb) m_saveCb(text);
    } else {
        m_statusLabel->setText("⚠ Ошибка сохранения досье");
    }
}

void DossierWidget::reloadPersonaFromDisk() {
    loadPersona();
    m_statusLabel->setText("◈ Матрица личности обновлена самой Райей");
}
