#include "gui/dossierwidget.h"
#include "ai/soul.h"
#include "ai/memory.h"
#include <QFrame>
#include <QSplitter>
#include <QDir>
#include <QFileInfo>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QMouseEvent>
#include <QDialog>
#include <QTextBrowser>
#include <QTimer>
#include <functional>

namespace {
class ClickableFrame : public QFrame {
public:
    explicit ClickableFrame(QWidget* parent = nullptr) : QFrame(parent) {}
    std::function<void()> onClick;
protected:
    void mousePressEvent(QMouseEvent* e) override {
        // Открываем окно отложенно: иначе вложенный event loop диалога может
        // перестроить карточки и удалить этот виджет прямо во время обработки клика.
        e->accept();
        auto cb = onClick;
        if (cb) QTimer::singleShot(0, this, [cb]() { cb(); });
    }
};

QPixmap makeAvatarPixmap(const QString& path, const QString& name, int size = 44) {
    QPixmap src;
    if (!path.isEmpty() && QFileInfo::exists(path)) src.load(path);
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    p.setClipPath(clip);
    if (!src.isNull()) {
        QPixmap scaled = src.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        p.drawPixmap((size - scaled.width()) / 2, (size - scaled.height()) / 2, scaled);
    } else {
        static const char* palette[] = { "#FF9E3B", "#22D3EE", "#A78BFA", "#34D399", "#FB7185", "#FACC15", "#38BDF8" };
        uint h = 0;
        for (const QChar& ch : name) h = h * 31 + ch.unicode();
        p.fillRect(0, 0, size, size, QColor(palette[h % 7]));
        p.setPen(QColor("#04101F"));
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(size * 0.48);
        p.setFont(f);
        const QString initial = name.trimmed().isEmpty() ? QStringLiteral("?") : name.trimmed().left(1).toUpper();
        p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, initial);
    }
    p.end();
    return out;
}
}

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

    static const QRegularExpression idRe(QStringLiteral(R"(ID\s+(\d{5,}))"));
    const QString avatarDir = QDir::homePath() + QStringLiteral("/.persic_prime/avatars");

    for (const auto& c : list) {
        // Аватар/фото: ищем Discord-ID в приметах и локально закешированный файл
        QString avatarPath;
        const auto match = idRe.match(c.notes);
        if (match.hasMatch()) {
            const QString cand = avatarDir + "/" + match.captured(1) + ".png";
            if (QFileInfo::exists(cand)) avatarPath = cand;
        }

        auto* card = new QFrame;
        card->setObjectName("DossierCard");
        card->setStyleSheet(
            "QFrame#DossierCard { background-color: #081830; border: 1px solid #174B73; border-left: 4px solid #FF9E3B; border-radius: 8px; }"
        );
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(10, 8, 10, 8);
        cl->setSpacing(6);

        // Кликабельная шапка: аватар + только имя (свёрнутый вид)
        auto* header = new ClickableFrame;
        header->setCursor(Qt::PointingHandCursor);
        header->setStyleSheet("background: transparent; border: none;");
        auto* top = new QHBoxLayout(header);
        top->setContentsMargins(2, 2, 2, 2);
        top->setSpacing(10);

        auto* avatarLbl = new QLabel;
        avatarLbl->setFixedSize(44, 44);
        avatarLbl->setPixmap(makeAvatarPixmap(avatarPath, c.name));
        avatarLbl->setStyleSheet("background: transparent; border: none;");

        auto* nameLbl = new QLabel(c.name);
        nameLbl->setStyleSheet("color: #FF9E3B; font-weight: bold; font-size: 13px; letter-spacing: 0.5px; background: transparent; border: none;");
        auto* arrowLbl = new QLabel("▸");
        arrowLbl->setStyleSheet("color: #5E84A8; font-size: 12px; background: transparent; border: none;");

        top->addWidget(avatarLbl);
        top->addWidget(nameLbl);
        top->addStretch();
        top->addWidget(arrowLbl);
        cl->addWidget(header);

        // По нажатию открывается отдельное окно «Личное дело / Заявление»
        const QString personName = c.name;
        const QString personRole = c.role;
        const QString personTrust = c.trust;
        const QString personNotes = c.notes;
        const QString personLastSeen = c.lastSeen;
        const QString personAvatar = avatarPath;
        header->onClick = [this, personName, personRole, personTrust, personNotes, personLastSeen, personAvatar]() {
            QDialog dlg(this);
            dlg.setWindowTitle("Личное дело · " + personName);
            dlg.resize(640, 680);
            dlg.setStyleSheet(
                "QDialog { background-color: #050A16; color: #DCEBFA; }"
                "QLabel { color: #DCEBFA; background: transparent; border: none; }"
                "QTextBrowser { background-color: #081830; color: #DCEBFA; border: 1px solid #174B73; border-radius: 8px; padding: 8px; font-size: 12px; }"
                "QPushButton { border-radius: 8px; padding: 8px 16px; font-weight: bold; font-size: 12px; }"
            );
            auto* root = new QVBoxLayout(&dlg);
            root->setContentsMargins(18, 14, 18, 14);
            root->setSpacing(10);

            auto* title = new QLabel(QStringLiteral("ЗАЯВЛЕНИЕ"));
            title->setStyleSheet("color: #00F0FF; font-size: 15px; font-weight: bold; letter-spacing: 1.5px;");
            title->setAlignment(Qt::AlignCenter);
            root->addWidget(title);

            auto* head = new QHBoxLayout;
            head->setSpacing(16);
            auto* photo = new QLabel;
            photo->setFixedSize(96, 96);
            photo->setPixmap(makeAvatarPixmap(personAvatar, personName, 96));
            head->addWidget(photo, 0, Qt::AlignTop);

            auto* form = new QVBoxLayout;
            form->setSpacing(4);
            auto* nameBig = new QLabel(personName);
            nameBig->setWordWrap(true);
            nameBig->setStyleSheet("color: #FF9E3B; font-size: 17px; font-weight: bold;");
            auto* roleSm = new QLabel(personRole.isEmpty() ? QStringLiteral("—") : personRole);
            roleSm->setWordWrap(true);
            roleSm->setStyleSheet("color: #00F0FF; font-size: 12px;");
            auto* trustSm = new QLabel("Доверие: " + (personTrust.isEmpty() ? QStringLiteral("—") : personTrust));
            trustSm->setStyleSheet("color: #00E5CC; font-size: 11px;");
            form->addWidget(nameBig);
            form->addWidget(roleSm);
            form->addWidget(trustSm);
            form->addStretch();
            head->addLayout(form, 1);
            root->addLayout(head);

            // Разделяем: служебные данные (Discord, роли, даты) — наверх мелким шрифтом,
            // в основном поле остаются только факты (анализ и ручные заметки).
            QStringList metaParts;
            QString cleanNotes;
            {
                QStringList seen;
                const QStringList raw = personNotes.split(QRegularExpression(QStringLiteral("[\\n•]+")), Qt::SkipEmptyParts);
                for (QString line : raw) {
                    line = line.trimmed();
                    if (line.isEmpty()) continue;
                    if (line.startsWith(QStringLiteral("Discord:"))) {
                        const QString v = line.mid(8).trimmed();
                        if (!v.isEmpty() && !metaParts.contains(v)) metaParts << v;
                        continue;
                    }
                    if (line.startsWith(QStringLiteral("ОСОБЫЕ ПРИМЕТЫ:"))) {
                        QString body = line.mid(QStringLiteral("ОСОБЫЕ ПРИМЕТЫ:").size()).trimmed();
                        for (QString part : body.split(';', Qt::SkipEmptyParts)) {
                            part = part.trimmed();
                            // оставляем только постоянные факты, статус/активность/голос — шум
                            if (part.startsWith(QStringLiteral("роли:")) || part.startsWith(QStringLiteral("аккаунт создан:"))
                                || part == QStringLiteral("бустер сервера")) {
                                if (!part.isEmpty() && !metaParts.contains(part)) metaParts << part;
                            }
                        }
                        continue;
                    }
                    if (line.startsWith(QStringLiteral("АНАЛИЗ:"))) continue; // анализ убран
                    if (seen.contains(line, Qt::CaseInsensitive)) continue;
                    seen << line;
                    cleanNotes += "• " + line + "\n";
                }
                if (cleanNotes.size() > 1200) cleanNotes = cleanNotes.left(1200) + "…";
                cleanNotes = cleanNotes.trimmed();
            }
            if (!metaParts.isEmpty()) {
                auto* metaLbl = new QLabel(metaParts.join(QStringLiteral(" · ")));
                metaLbl->setWordWrap(true);
                metaLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
                metaLbl->setStyleSheet("color: #7C99BC; font-size: 10px; background: transparent;");
                root->addWidget(metaLbl);
            }

            auto* notesBox = new QTextBrowser;
            notesBox->setOpenExternalLinks(false);
            notesBox->setPlainText(cleanNotes.isEmpty() ? QStringLiteral("Нет дополнительных записей.") : cleanNotes);
            root->addWidget(notesBox, 1);

            auto* btnRow = new QHBoxLayout;
            auto* delBtn = new QPushButton("✕ УДАЛИТЬ КАРТОЧКУ");
            delBtn->setCursor(Qt::PointingHandCursor);
            delBtn->setStyleSheet("QPushButton { background: #2A0E12; color: #FF6B6B; border: 1px solid #8A2E2E; } QPushButton:hover { border-color: #FF4A4A; }");
            auto* closeBtn = new QPushButton("ЗАКРЫТЬ");
            closeBtn->setCursor(Qt::PointingHandCursor);
            closeBtn->setStyleSheet("QPushButton { background: #22D3EE; color: #04101F; border: none; } QPushButton:hover { background: #38BDF8; }");
            btnRow->addWidget(delBtn);
            btnRow->addStretch();
            btnRow->addWidget(closeBtn);
            root->addLayout(btnRow);

            connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
            connect(delBtn, &QPushButton::clicked, &dlg, [this, &dlg, personName]() {
                if (m_memory) { m_memory->removeCard(personName); refreshCards(); }
                dlg.accept();
            });
            dlg.exec();
        };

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
