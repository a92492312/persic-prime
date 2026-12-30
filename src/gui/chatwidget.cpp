#include <QSettings>
#include <QPushButton>
#include <QScrollBar>
#include "gui/chatwidget.h"
#include "core/utils.h"
#include "ai/soul.h"
#include "ai/memory.h"
#include "ai/accounts.h"
#include <QClipboard>
#include <QApplication>
#include <QFrame>
#include <QFileInfo>
#include <QProcess>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {
void writeRayaState(const QString& state, const QString& label) {
    QDir().mkpath(QDir::homePath() + QStringLiteral("/.persic_prime"));
    QJsonObject o;
    o[QStringLiteral("state")] = state;
    o[QStringLiteral("label")] = label;
    o[QStringLiteral("ts")] = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    QFile f(QDir::homePath() + QStringLiteral("/.persic_prime/raya_state.json"));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    }
}

const QColor TEXT_MAIN(212, 230, 248);
const QColor TEXT_DIM(94, 132, 168);
const QColor ACCENT_RAYA(0, 240, 255);
const QColor ACCENT_USER(255, 158, 59);
const QColor ACCENT_SYSTEM(90, 185, 235);
const QColor ACCENT_RED(255, 74, 74);
const QColor ACCENT_TOOL(145, 130, 255);

QColor entryColor(ChatWidget::EntryKind kind) {
    switch (kind) {
    case ChatWidget::EntryKind::User:   return ACCENT_USER;
    case ChatWidget::EntryKind::Raya:   return ACCENT_RAYA;
    case ChatWidget::EntryKind::System: return ACCENT_SYSTEM;
    case ChatWidget::EntryKind::Error:  return ACCENT_RED;
    case ChatWidget::EntryKind::Tool:   return ACCENT_TOOL;
    case ChatWidget::EntryKind::Note:   return TEXT_DIM;
    }
    return TEXT_MAIN;
}

QColor entryBg(ChatWidget::EntryKind kind) {
    switch (kind) {
    case ChatWidget::EntryKind::User:   return QColor(24, 21, 18);
    case ChatWidget::EntryKind::Raya:   return QColor(8, 26, 48);
    case ChatWidget::EntryKind::System: return QColor(9, 17, 36);
    case ChatWidget::EntryKind::Error:  return QColor(38, 12, 16);
    case ChatWidget::EntryKind::Tool:   return QColor(14, 18, 44);
    case ChatWidget::EntryKind::Note:   return QColor(10, 16, 32);
    }
    return QColor(9, 17, 36);
}

QString entryBadge(ChatWidget::EntryKind kind, const QString& rawWho) {
    switch (kind) {
    case ChatWidget::EntryKind::User:   return "▸ НОСИТЕЛЬ";
    case ChatWidget::EntryKind::Raya:   return "◈ РАЙЯ АБЕР // ПРАЙМ";
    case ChatWidget::EntryKind::System: return (rawWho.isEmpty() || rawWho == "·") ? "❖ КОНТУР «МЫСЛЬ»" : "❖ " + rawWho.toUpper();
    case ChatWidget::EntryKind::Error:  return "⚠ СБОЙ КОНТУРА";
    case ChatWidget::EntryKind::Tool:   return "⚙ МОДУЛЬ: " + rawWho.toUpper();
    case ChatWidget::EntryKind::Note:   return "✎ ЗАПИСЬ В ПАМЯТЬ";
    }
    return rawWho;
}
}

ChatWidget::ChatWidget(Soul& soul, Memory& memory, AccountManager& accounts)
    : m_soul(soul), m_memory(memory), m_accounts(accounts)
{
    setupUI();
    writeRayaState("idle", "СОСТОЯНИЕ: СИНХРОНИЗАЦИЯ");
    addMessage(EntryKind::Raya, "Райя",
        "Нейро-интерфейс синхронизирован, Носитель. Модуль П.Е.Р.С.И.К. «ПРАЙМ» в штатном режиме.\n"
        "Выбери активный контур и модель над строкой ввода или используй конфигурацию по умолчанию.");
}

void ChatWidget::setCallbacks(AskCallback ask, ImproveCallback improve, ResetCallback reset, TabChangedCallback tab) {
    m_askCb = std::move(ask); m_improveCb = std::move(improve);
    m_resetCb = std::move(reset); m_tabCb = std::move(tab);
}

void ChatWidget::setDefaultEngine(const QString& provider, const QString& model) {
    int idx = m_providerBox->findData(provider);
    if (idx < 0) idx = 0;
    m_providerBox->setCurrentIndex(idx);
    updateModelsForProvider(idx);
    if (model.isEmpty()) {
        if (provider == "opencode") {
            int di = m_modelBox->findData("opencode/deepseek-v4.1-flash-free");
            if (di >= 0) m_modelBox->setCurrentIndex(di);
        }
    } else {
        int mi = m_modelBox->findData(model);
        if (mi < 0) mi = m_modelBox->findText(model);
        if (mi >= 0) m_modelBox->setCurrentIndex(mi);
        else m_modelBox->setCurrentText(model);
    }
}

void ChatWidget::updateModelsForProvider(int index) {
    m_modelBox->clear();
        QString curProv = m_providerBox->currentData().toString();
        if (curProv == "magnitude") {
            m_modelBox->addItem("Liquid LFM3 1.7B (Быстрая · 6 tok/s)", "hf:LiquidAI/LFM3-1.7B-GGUF/LFM3-1.7B-QAD-Q4_0.gguf");
            m_modelBox->addItem("Nemotron 3.5 Bolt E4B (Умная · 3 tok/s)", "hf:nvidia/NVIDIA-Nemotron-3.5-Bolt-E4B-4GB/Nemotron-3.5-Bolt-E4B-Q4_K_M.gguf");
            return;
        } else if (curProv == "opencode") {
            m_modelBox->addItem("DeepSeek Chat Browser", "ds-browser/deepseek-browser");
            m_modelBox->addItem("DeepSeek V3 Web", "omniroute/deepseek-web/deepseek-chat");
            m_modelBox->addItem("Qwen 2.5 Coder 3B Local", "ollama/qwen2.5-coder:3b");
            m_modelBox->addItem("DeepSeek V4.1 Flash Free (OpenCode)", "opencode/deepseek-v4.1-flash-free");
            m_modelBox->addItem("MiMo V2.6 Flash Free (OpenCode)", "opencode/mimo-v2.6-flash-free");
            m_modelBox->addItem("Muse Ember 1.1 Free (OpenCode)", "opencode/muse-ember-1.1-free");
            return;
        } else if (curProv == "ollama") {
            m_modelBox->addItem("qwen2.5:3b (Быстрая)", "qwen2.5:3b");
            m_modelBox->addItem("qwen2.5:7b (Умная)", "qwen2.5:7b");
            m_modelBox->addItem("qwen2.5-coder:7b (Код)", "qwen2.5-coder:7b");
            return;
        }
    if (index == 2) { m_modelBox->addItems({"qwen2.5:3b", "qwen2.5-coder:3b"}); } else if (index == 1) {
        m_modelBox->addItems({"gemini-3.5-flash-lite", "gemini-3.5-flash-lite", "gemini-2.5-pro", "gemini-1.5-flash"});
    } else {
        m_modelBox->addItems({"deepseek-chat", "deepseek-reasoner"});
    }
}
void ChatWidget::setupUI() {
    m_mainLayout = new QVBoxLayout(this);
    m_mainLayout->setContentsMargins(14, 10, 14, 10);
    m_mainLayout->setSpacing(8);

    m_scrollArea = new QScrollArea;
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);

    m_scrollContent = new QWidget;
    m_entriesLayout = new QVBoxLayout(m_scrollContent);
    m_entriesLayout->setContentsMargins(2, 4, 6, 4);
    m_entriesLayout->setSpacing(8);
    m_entriesLayout->addStretch();

    m_scrollArea->setWidget(m_scrollContent);

    auto* splitRow = new QHBoxLayout;
    splitRow->setSpacing(12);

    auto* avatarCard = new QFrame;
    avatarCard->setFixedWidth(235);
    avatarCard->setStyleSheet("QFrame { background-color: #081226; border: 1px solid #164A70; border-top: 2px solid #00F0FF; border-radius: 6px; }");
    auto* avLay = new QVBoxLayout(avatarCard);
    avLay->setContentsMargins(10, 10, 10, 10);
    avLay->setSpacing(6);

    auto* avTitle = new QLabel("◈ ГОЛОГРАММА СОЗНАНИЯ");
    avTitle->setAlignment(Qt::AlignCenter);
    avTitle->setStyleSheet("color: #00F0FF; font-size: 11px; font-weight: bold; letter-spacing: 1px; border: none; background: transparent;");
    avLay->addWidget(avTitle);

    m_orb = new FractalOrbWidget;
    avLay->addWidget(m_orb);

    m_avatarBadge = new QLabel("ЭМОЦИЯ: NEUTRAL · ПАРЕНИЕ");
    m_avatarBadge->setAlignment(Qt::AlignCenter);
    m_avatarBadge->setWordWrap(true);
    m_avatarBadge->setStyleSheet("color: #FF9E3B; font-size: 10px; font-weight: bold; border: none; background: transparent;");
    avLay->addWidget(m_avatarBadge);

    auto* avHint = new QLabel("Управляется самой Райей\nЛКМ — вращать модель");
    avHint->setAlignment(Qt::AlignCenter);
    avHint->setStyleSheet("color: #5E84A8; font-size: 9px; border: none; background: transparent;");
    avLay->addWidget(avHint);
avLay->addStretch();

    splitRow->addWidget(avatarCard);
    splitRow->addWidget(m_scrollArea, 1);
    m_mainLayout->addLayout(splitRow, 1);

    auto* sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet("background-color: #133A5E; max-height: 1px; border: none;");
    m_mainLayout->addWidget(sep);

    // Монитор активных задач (чтение/запись файлов, веб-поиск, bash, мысль)
    m_taskFrame = new QFrame;
    m_taskFrame->setStyleSheet("QFrame { background-color: #08152C; border: 1px solid #164A70; border-left: 3px solid #5E84A8; border-radius: 3px; }");
    auto* taskLay = new QHBoxLayout(m_taskFrame);
    taskLay->setContentsMargins(10, 4, 10, 4);
    m_taskLabel = new QLabel("● ПРОЦЕССЫ: ОЖИДАНИЕ КОМАНДЫ НОСИТЕЛЯ");
    m_taskLabel->setStyleSheet("color: #5E84A8; font-size: 11px; font-weight: bold; background: transparent; border: none;");
    taskLay->addWidget(m_taskLabel);
    m_mainLayout->addWidget(m_taskFrame);

    // Панель быстрого выбора провайдера и модели
    auto* engineBar = new QHBoxLayout;
    engineBar->setSpacing(8);
    auto* pLbl = new QLabel("КОНТУР:");
    pLbl->setStyleSheet("color: #00F0FF; font-size: 10px; font-weight: bold; background: transparent;");
    engineBar->addWidget(pLbl);

    m_providerBox = new QComboBox;
    m_providerBox->addItem("WEB-МОЗГ (DeepSeek)", "browser");
    m_providerBox->addItem("GEMINI API", "gemini");
    m_providerBox->addItem("OLLAMA (Локально)", "ollama");
    m_providerBox->addItem("MAGNITUDE (Локально)", "magnitude");
    m_providerBox->addItem("CLAUDE CODE (Локально)", "claude-code");
    m_providerBox->addItem("OPENCODE CLI", "opencode");
    engineBar->addWidget(m_providerBox);

    auto* mLbl = new QLabel("МОДЕЛЬ:");
    mLbl->setStyleSheet("color: #FF9E3B; font-size: 10px; font-weight: bold; background: transparent;");
    engineBar->addWidget(mLbl);

    m_modelBox = new QComboBox;
    m_modelBox->setEditable(true);
    m_modelBox->setMinimumWidth(190);
    updateModelsForProvider(0);
    engineBar->addWidget(m_modelBox);
    engineBar->addStretch();
    m_mainLayout->addLayout(engineBar);

    connect(m_providerBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ChatWidget::updateModelsForProvider);

    auto* inputLayout = new QHBoxLayout;
    inputLayout->setSpacing(8);
    auto* promptPrefix = new QLabel("▸");
    promptPrefix->setStyleSheet("color: #FF9E3B; font-size: 16px; font-weight: bold; background: transparent;");
    inputLayout->addWidget(promptPrefix);

    m_input = new QLineEdit;
    m_input->setPlaceholderText("Передать запрос Райе или ввести /команду…");
    inputLayout->addWidget(m_input, 1);

    m_voiceButton = new QPushButton("🔇 ГОЛОС");
    m_voiceButton->setCursor(Qt::PointingHandCursor);
    m_voiceButton->setToolTip("Остановить озвучку / вкл-выкл автоозвучку ответов");
    m_voiceButton->setCheckable(true);
    m_voiceButton->setStyleSheet("QPushButton { background-color: #0D1E3D; color: #00F0FF; border: 1px solid #00A8C6; padding: 6px 10px; font-weight: bold; } QPushButton:checked { background-color: #FF9E3B; color: #060B19; border-color: #FF9E3B; }");
    inputLayout->addWidget(m_voiceButton);

    m_autoVoice = new QCheckBox("АВТО");
    m_autoVoice->setToolTip("Автоматически озвучивать ответы Райи");
    m_autoVoice->setStyleSheet("QCheckBox { color: #C8DCF0; font-size: 10px; }");
    m_autoVoice->setChecked(false);
    inputLayout->addWidget(m_autoVoice);

    m_sendButton = new QPushButton("ПЕРЕДАТЬ ➤");
    m_sendButton->setCursor(Qt::PointingHandCursor);
    inputLayout->addWidget(m_sendButton);
    m_mainLayout->addLayout(inputLayout);

    m_statusLabel = new QLabel("СТАТУС КОНТУРА: ОЖИДАНИЕ ВВОДА НОСИТЕЛЯ");
    m_statusLabel->setStyleSheet("color: #5E84A8; font-size: 10px; letter-spacing: 1px; background: transparent;");
    m_mainLayout->addWidget(m_statusLabel);

    connect(m_sendButton, &QPushButton::clicked, this, [this]() { onSend(); });
    connect(m_input, &QLineEdit::returnPressed, this, [this]() { onSend(); });
    connect(m_voiceButton, &QPushButton::toggled, this, [this](bool on) {
        m_voiceButton->setText(on ? "🔊 ГОЛОС" : "🔇 ГОЛОС");
        if (m_autoVoice) m_autoVoice->setChecked(on);
        if (!on) stopSpeaking();
    });
}

void ChatWidget::speakText(const QString& text) {
    QString clean = text;
    clean.remove(QRegularExpression(R"(\[[^\]]*\])"));
    clean.remove(QRegularExpression(R"([*_`#>~])"));
    clean = clean.simplified();
    if (clean.isEmpty()) return;

    if (!m_ttsProc || m_ttsProc->state() == QProcess::NotRunning) {
        m_ttsProc = new QProcess(this);
        QString script = QDir::homePath() + "/Проекты/raya_prime_dev/scripts/tts_worker.py";
        m_ttsProc->setWorkingDirectory(QDir::homePath() + "/Проекты/raya_prime_dev");
        m_ttsProc->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        QProcessEnvironment ttsEnv = QProcessEnvironment::systemEnvironment();
        ttsEnv.insert("OMP_NUM_THREADS", "3");
        ttsEnv.insert("OPENBLAS_NUM_THREADS", "3");
        m_ttsProc->setProcessEnvironment(ttsEnv);
        QString venvPy = QDir::homePath() + "/Проекты/raya_prime_dev/venv_tts/bin/python";
        QString pyBin = QFileInfo::exists(venvPy) ? venvPy : QStringLiteral("python3");
        m_ttsProc->start(pyBin, {"-u", script});
        if (!m_ttsProc->waitForStarted(4000)) return;
    }
    m_ttsProc->write((clean + "\n").toUtf8());
}

void ChatWidget::stopSpeaking() {
    QProcess::execute("pkill", {"-f", "scripts/tts_worker.py"});
    QProcess::execute("pkill", {"-x", "mpv"});
    if (m_ttsProc) {
        m_ttsProc->terminate();
        if (!m_ttsProc->waitForFinished(800)) m_ttsProc->kill();
        m_ttsProc->deleteLater();
        m_ttsProc = nullptr;
    }
}

void ChatWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) onSend();
    else if (event->key() == Qt::Key_Up && m_historyPos > 0) m_input->setText(m_history[--m_historyPos]);
    else if (event->key() == Qt::Key_Down) {
        if (m_historyPos + 1 < m_history.size()) m_input->setText(m_history[++m_historyPos]);
        else { m_historyPos = m_history.size(); m_input->clear(); }
    } else QWidget::keyPressEvent(event);
}

void ChatWidget::onSend() {
    QString text = m_input->text().trimmed();
    if (text.isEmpty()) return;
    m_input->clear(); m_history << text; m_historyPos = m_history.size();
    if (text.startsWith('/')) { processCommand(text.mid(1)); return; }
    addMessage(EntryKind::User, "Носитель", text);
    if (m_askCb) {
        QString model = m_modelBox->currentData().toString();
        if (model.isEmpty()) model = m_modelBox->currentText().trimmed();
        m_askCb(text, m_providerBox->currentData().toString(), model);
    }
}

void ChatWidget::processCommand(const QString& line) {
    QStringList parts = line.split(' ', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return;
    QString head = parts[0].toLower(), rest = parts.mid(1).join(' ');
    if (head == "help" || head == "?") handleHelp();
    else if (head == "improve") handleImprove(rest);
    else if (head == "reset") handleReset();
    else if (head == "versions") handleVersions();
    else if (head == "rollback") handleRollback(rest);
    else if (head == "restore") handleRestore();
    else if (head == "file") handleFile();
    else if (head == "note") handleNote(rest);
    else if (head == "memory") handleMemory();
    else if (head == "dossier" || head == "d") handleDossier(rest);
    else if (head == "quit" || head == "exit") handleQuit();
    else addMessage(EntryKind::Error, "·", "неизвестный протокол: /" + head);
}

QString ChatWidget::formatTime() const { return QDateTime::currentDateTime().toString("HH:mm:ss"); }

void ChatWidget::addEntry(const QString& who, const QString& body, EntryKind kind) {
    Entry entry{who, body, formatTime(), kind};
    m_entries << entry;
    const QColor accent = entryColor(kind), bg = entryBg(kind);
    auto* card = new QFrame;
    card->setObjectName("MsgCard");
    card->setStyleSheet(QString("QFrame#MsgCard { background-color: rgb(%1,%2,%3); border: 1px solid rgba(%4,%5,%6,70); border-left: 3px solid rgb(%4,%5,%6); }")
        .arg(bg.red()).arg(bg.green()).arg(bg.blue()).arg(accent.red()).arg(accent.green()).arg(accent.blue()));
    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(12, 8, 12, 10);
    cardLayout->setSpacing(6);
    auto* headerLayout = new QHBoxLayout;
    auto* whoLabel = new QLabel(entryBadge(kind, entry.who));
    whoLabel->setStyleSheet(QString("color: rgb(%1,%2,%3); font-weight: bold; font-size: 11px; letter-spacing: 1px; background: transparent;")
        .arg(accent.red()).arg(accent.green()).arg(accent.blue()));
    headerLayout->addWidget(whoLabel);
    headerLayout->addStretch();
    if (kind == EntryKind::Raya || kind == EntryKind::System) {
        if (kind == EntryKind::Raya) {
            auto* speakBtn = new QPushButton("🔊 ОЗВУЧИТЬ");
            speakBtn->setCursor(Qt::PointingHandCursor);
            speakBtn->setStyleSheet("QPushButton { background: transparent; color: #5E84A8; border: 1px solid #1A4266; padding: 1px 6px; font-size: 9px; } QPushButton:hover { color: #00F0FF; border-color: #00F0FF; }");
            connect(speakBtn, &QPushButton::clicked, this, [this, body]() { speakText(body); });
            headerLayout->addWidget(speakBtn);
        }
        auto* copyBtn = new QPushButton("КОПИРОВАТЬ");
        copyBtn->setCursor(Qt::PointingHandCursor);
        copyBtn->setStyleSheet("QPushButton { background: transparent; color: #5E84A8; border: 1px solid #1A4266; padding: 1px 6px; font-size: 9px; } QPushButton:hover { color: #00F0FF; border-color: #00F0FF; }");
        connect(copyBtn, &QPushButton::clicked, this, [body, copyBtn]() { QApplication::clipboard()->setText(body); copyBtn->setText("СКОПИРОВАНО"); });
        headerLayout->addWidget(copyBtn);
    }
    auto* timeLabel = new QLabel("[" + entry.time + "]");
    timeLabel->setStyleSheet("color: #5E84A8; font-size: 10px; background: transparent;");
    headerLayout->addWidget(timeLabel);
    cardLayout->addLayout(headerLayout);
    auto* bodyLabel = new QLabel(entry.body);
    bodyLabel->setObjectName("MsgBody");
    bodyLabel->setWordWrap(true);
    bodyLabel->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
    bodyLabel->setStyleSheet(QString("color: rgb(%1,%2,%3); font-size: 12px; background: transparent;").arg(TEXT_MAIN.red()).arg(TEXT_MAIN.green()).arg(TEXT_MAIN.blue()));
    cardLayout->addWidget(bodyLabel);
    m_entriesLayout->insertWidget(m_entriesLayout->count() - 1, card);
    if (kind == EntryKind::Raya && m_autoVoice && m_autoVoice->isChecked() && !body.startsWith("⏳")) {
        speakText(body);
    }
    if (m_stickBottom) m_scrollArea->verticalScrollBar()->setValue(m_scrollArea->verticalScrollBar()->maximum());
}

void ChatWidget::updateCardMessage(QFrame* card, const QString& body) {
    if (!card) return;
    auto* lbl = card->findChild<QLabel*>("MsgBody");
    if (lbl) lbl->setText(body);
    if (m_stickBottom) m_scrollArea->verticalScrollBar()->setValue(m_scrollArea->verticalScrollBar()->maximum());
    if (m_autoVoice && m_autoVoice->isChecked() && !body.startsWith("⏳") && !body.startsWith("⚠")) {
        speakText(body);
    }
}

QFrame* ChatWidget::addMessage(EntryKind kind, const QString& who, const QString& body) { addEntry(who, body, kind); return qobject_cast<QFrame*>(m_entriesLayout->itemAt(m_entriesLayout->count() - 2)->widget()); }
void ChatWidget::handleHelp() { addMessage(EntryKind::System, "ПРОТОКОЛЫ", "/improve /versions /rollback /restore /file /note /memory /dossier /reset /quit"); }
void ChatWidget::handleImprove(const QString& focus) { addMessage(EntryKind::System, "·", "запущена перекалибровка досье"); if (m_improveCb) m_improveCb(focus); }
void ChatWidget::handleReset() { addMessage(EntryKind::System, "·", "контур диалога сброшен"); if (m_resetCb) m_resetCb(); }
void ChatWidget::handleVersions() { addMessage(EntryKind::System, "АРХИВ ВЕРСИЙ", QString::number(m_soul.versions().size()) + " ревизий"); }
void ChatWidget::handleRollback(const QString& idx) { Q_UNUSED(idx); addMessage(EntryKind::System, "·", "откат во вкладке [02 · ДОСЬЕ]"); }
void ChatWidget::handleRestore() { addMessage(EntryKind::System, "·", "эталонное досье восстановлено"); }
void ChatWidget::handleFile() { addMessage(EntryKind::System, "ДОСЬЕ", m_soul.personaPath()); }
void ChatWidget::handleNote(const QString& text) { if (!text.isEmpty()) { m_memory.addNote(text); addMessage(EntryKind::Note, "·", "записано: " + text); } }
void ChatWidget::handleMemory() { addMessage(EntryKind::System, "ПАМЯТЬ", m_memory.read()); }
void ChatWidget::handleDossier(const QString& sub) { Q_UNUSED(sub); addMessage(EntryKind::System, "ДОСЬЕ", "используй вкладку [02 · ДОСЬЕ]"); }
void ChatWidget::handleQuit() { if (m_tabCb) m_tabCb(-1); }


void ChatWidget::setActiveTask(const QString& taskText, bool active) {
    if (m_orb && m_avatarBadge) {
        if (!active) {
            m_orb->setState(FractalOrbWidget::State::Idle, "СИНХРОНИЗАЦИЯ");
            m_avatarBadge->setStyleSheet("color: #00F5D4; font-size: 10px; font-weight: bold; border: none; background: transparent;");
            m_avatarBadge->setText("СОСТОЯНИЕ: СИНХРОНИЗАЦИЯ");
            writeRayaState("idle", "СОСТОЯНИЕ: СИНХРОНИЗАЦИЯ");
            if (m_statusLabel) m_statusLabel->setText("СТАТУС КОНТУРА: ОЖИДАНИЕ ВВОДА НОСИТЕЛЯ");
        } else if (taskText.contains("BASH", Qt::CaseInsensitive)) {
            m_orb->setState(FractalOrbWidget::State::Alert, "КОНТУР BASH");
            m_avatarBadge->setStyleSheet("color: #F15BB5; font-size: 10px; font-weight: bold; border: none; background: transparent;");
            m_avatarBadge->setText("СОСТОЯНИЕ: КОНТУР BASH");
            writeRayaState("tool", "СОСТОЯНИЕ: КОНТУР BASH");
            if (m_statusLabel) m_statusLabel->setText("СТАТУС КОНТУРА: ВЫПОЛНЕНИЕ BASH");
        } else if (taskText.contains("ЗАПИСЬ", Qt::CaseInsensitive) || taskText.contains("ЧТЕНИЕ", Qt::CaseInsensitive)) {
            m_orb->setState(FractalOrbWidget::State::Working, "ОПЕРАЦИЯ С ФАЙЛАМИ");
            m_avatarBadge->setStyleSheet("color: #FF9E3B; font-size: 10px; font-weight: bold; border: none; background: transparent;");
            m_avatarBadge->setText("СОСТОЯНИЕ: РАБОТА С ФАЙЛАМИ");
            writeRayaState("tool", "СОСТОЯНИЕ: РАБОТА С ФАЙЛАМИ");
            if (m_statusLabel) m_statusLabel->setText("СТАТУС КОНТУРА: " + taskText);
        } else {
                QString activeProv = m_providerBox->currentData().toString();
    if (activeProv == "magnitude") {
        QSettings st("PersicPrime", "Terminal");
        st.setValue("worker_url", QString("http://%1.%2.%3.%4:10100/inference/v1").arg(127).arg(0).arg(0).arg(1));
        st.setValue("use_proxy", false);
    }
    m_orb->setState(FractalOrbWidget::State::Thinking, "МЫСЛЬ // ПОИСК");
            m_avatarBadge->setStyleSheet("color: #9B5DE5; font-size: 10px; font-weight: bold; border: none; background: transparent;");
            m_avatarBadge->setText("СОСТОЯНИЕ: МЫСЛЬ // ПОИСК");
            writeRayaState("thinking", "СОСТОЯНИЕ: МЫСЛЬ // ПОИСК");
            if (m_statusLabel) m_statusLabel->setText("СТАТУС КОНТУРА: " + taskText);
        }
    }
    if (!m_taskFrame || !m_taskLabel) return;
    if (active) {
        m_taskFrame->setStyleSheet("QFrame { background-color: #0D2242; border: 1px solid #00A8C6; border-left: 3px solid #FF9E3B; border-radius: 3px; }");
        m_taskLabel->setStyleSheet("color: #FF9E3B; font-size: 11px; font-weight: bold; background: transparent; border: none;");
        m_taskLabel->setText("⚡ " + taskText);
    } else {
        m_taskFrame->setStyleSheet("QFrame { background-color: #08152C; border: 1px solid #164A70; border-left: 3px solid #00E5CC; border-radius: 3px; }");
        m_taskLabel->setStyleSheet("color: #00E5CC; font-size: 11px; font-weight: bold; background: transparent; border: none;");
        m_taskLabel->setText("● " + (taskText.isEmpty() ? "ПРОЦЕССЫ: ВСЕ ЗАДАЧИ ЗАВЕРШЕНЫ" : taskText));
    }
}


void ChatWidget::setOpenCodeState(const QString& state, const QString& detail) {
    if (!m_orb || !m_avatarBadge) return;
    const QString d = detail.trimmed();
    QString badge;
    if (state == "thinking" || state == "reasoning") {
        m_orb->setState(FractalOrbWidget::State::Thinking, "МЫСЛЬ // OPENCODE");
        m_avatarBadge->setStyleSheet("color: #9B5DE5; font-size: 10px; font-weight: bold; border: none; background: transparent;");
        badge = "СОСТОЯНИЕ: OPENCODE // " + (d.isEmpty() ? QStringLiteral("РАССУЖДЕНИЕ") : d.toUpper());
    } else if (state == "tool") {
        m_orb->setState(FractalOrbWidget::State::Working, "ИНСТРУМЕНТ // OPENCODE");
        m_avatarBadge->setStyleSheet("color: #FF9E3B; font-size: 10px; font-weight: bold; border: none; background: transparent;");
        badge = "СОСТОЯНИЕ: OPENCODE // " + (d.isEmpty() ? QStringLiteral("ИНСТРУМЕНТ") : d.toUpper());
    } else if (state == "error") {
        m_orb->setState(FractalOrbWidget::State::Alert, "СБОЙ OPENCODE");
        m_avatarBadge->setStyleSheet("color: #F15BB5; font-size: 10px; font-weight: bold; border: none; background: transparent;");
        badge = "СОСТОЯНИЕ: OPENCODE // ОШИБКА";
    } else if (state == "idle") {
        m_orb->setState(FractalOrbWidget::State::Idle, "СИНХРОНИЗАЦИЯ");
        m_avatarBadge->setStyleSheet("color: #00F5D4; font-size: 10px; font-weight: bold; border: none; background: transparent;");
        badge = "СОСТОЯНИЕ: OPENCODE // ОЖИДАНИЕ";
    } else {
        return;
    }
    m_avatarBadge->setText(badge);
    writeRayaState(state == "reasoning" ? "thinking" : state, badge);
    if (m_statusLabel) m_statusLabel->setText("СТАТУС КОНТУРА: " + badge);
}

void ChatWidget::control3DAvatar(const QString& emotion, const QString&) {
    if (!m_orb) return;
    if (emotion == "angry" || emotion == "alert") m_orb->setState(FractalOrbWidget::State::Alert);
    else if (emotion == "happy" || emotion == "smug") m_orb->setState(FractalOrbWidget::State::Working);
    else m_orb->setState(FractalOrbWidget::State::Idle);
}
