#include "gui/settingswidget.h"
#include "gui/discordproc.h"
#include "ai/accounts.h"
#include <QGroupBox>
#include <QScrollArea>
#include <QSettings>
#include <QHeaderView>
#include <QShowEvent>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QNetworkProxy>
#include <QUrl>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <QtConcurrent>

namespace {
const QString GROUP_STYLE =
    "QGroupBox { color: #00F0FF; font-size: 12px; font-weight: bold; border: 1px solid #164A70; margin-top: 10px; padding-top: 14px; }"
    "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 6px; }";

QString defaultWorkerEndpoint() {
    return QString("");
}

QString modelBoxValue(QComboBox* box) {
    if (!box) return QString();
    const QString data = box->currentData().toString();
    return data.isEmpty() ? box->currentText().trimmed() : data;
}
}

SettingsWidget::SettingsWidget(const BrainConfig& config, const ToolPolicy& policy, AccountManager& accounts)
    : m_config(config), m_policy(policy), m_accounts(accounts)
{
    setupUI();
    loadSettings();
    refreshAccountsLive();
}

void SettingsWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    refreshAccountsLive();
}

void SettingsWidget::setupUI() {
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(14, 10, 14, 10);
    m_layout->setSpacing(8);

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* content = new QWidget;
    auto* form = new QFormLayout(content);
    form->setSpacing(10);

    auto* defGroup = new QGroupBox("КОНТУР ПО УМОЛЧАНИЮ (ПРИ ЗАПУСКЕ)");
    defGroup->setStyleSheet(GROUP_STYLE);
    auto* defForm = new QFormLayout;

    m_defaultProvider = new QComboBox;
    m_defaultProvider->addItem("WEB-МОЗГ (DeepSeek без API)", "browser");
    m_defaultProvider->addItem("GEMINI API / CLOUDFLARE WORKER", "gemini");
    m_defaultProvider->addItem("OLLAMA (Локально без интернета)", "ollama");
    m_defaultProvider->addItem("MAGNITUDE (Локально · Vulkan/RAM)", "magnitude");
    m_defaultProvider->addItem("CLAUDE CODE (Локально через Ollama)", "claude-code");
    m_defaultProvider->addItem("OPENCODE CLI (opencode run)", "opencode");
    defForm->addRow("Провайдер по умолчанию:", m_defaultProvider);

    m_defaultModel = new QComboBox;
    m_defaultModel->setEditable(true);
    m_defaultModel->addItems({"deepseek-chat", "deepseek-reasoner", "gemini-3.5-flash-lite", "gemini-3.5-flash-lite", "gemini-2.5-pro", "gemini-1.5-flash"});
    defForm->addRow("Модель по умолчанию:", m_defaultModel);

    connect(m_defaultProvider, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_defaultModel->clear();
        QString p = m_defaultProvider->currentData().toString();
        if (p == "magnitude") {
            m_defaultModel->addItem("Liquid LFM3 1.7B (Быстрая · 6 tok/s)", "hf:LiquidAI/LFM3-1.7B-GGUF/LFM3-1.7B-QAD-Q4_0.gguf");
            m_defaultModel->addItem("Nemotron 3.5 Bolt E4B (Умная · 3 tok/s)", "hf:nvidia/NVIDIA-Nemotron-3.5-Bolt-E4B-4GB/Nemotron-3.5-Bolt-E4B-Q4_K_M.gguf");
            return;
        } else if (p == "opencode") {
            m_defaultModel->addItem("DeepSeek Chat Browser", "ds-browser/deepseek-browser");
            m_defaultModel->addItem("DeepSeek V3 Web", "omniroute/deepseek-web/deepseek-chat");
            m_defaultModel->addItem("Qwen 2.5 Coder 3B Local", "ollama/qwen2.5-coder:3b");
            m_defaultModel->addItem("DeepSeek V4.1 Flash Free (OpenCode)", "opencode/deepseek-v4.1-flash-free");
            m_defaultModel->addItem("MiMo V2.6 Flash Free (OpenCode)", "opencode/mimo-v2.6-flash-free");
            m_defaultModel->addItem("Muse Ember 1.1 Free (OpenCode)", "opencode/muse-ember-1.1-free");
            return;
        } else if (p == "ollama") {
            m_defaultModel->addItem("qwen2.5:3b", "qwen2.5:3b");
            m_defaultModel->addItem("qwen2.5:7b", "qwen2.5:7b");
            m_defaultModel->addItem("qwen2.5-coder:7b", "qwen2.5-coder:7b");
            return;
        }
        if (idx == 2) m_defaultModel->addItems({"qwen2.5:3b", "qwen2.5-coder:3b"});
        else if (idx == 1) m_defaultModel->addItems({"gemini-3.5-flash-lite", "gemini-3.5-flash-lite", "gemini-2.5-pro", "gemini-1.5-flash"});
        else m_defaultModel->addItems({"deepseek-chat", "deepseek-reasoner"});
    });
    defGroup->setLayout(defForm);
    form->addRow(defGroup);

    auto* gemGroup = new QGroupBox("GEMINI API · CLOUDFLARE WORKER · SOCKS5-ТУННЕЛЬ");
    gemGroup->setStyleSheet(GROUP_STYLE);
    auto* gemForm = new QFormLayout;

    m_geminiKey = new QLineEdit;
    m_geminiKey->setEchoMode(QLineEdit::Password);
    m_geminiKey->setPlaceholderText("AQ... / AIzaSy... / sk-or-...");
    gemForm->addRow("Активный API Ключ:", m_geminiKey);

    m_workerUrl = new QLineEdit;
    m_workerUrl->setPlaceholderText(defaultWorkerEndpoint());
    gemForm->addRow("Cloudflare Worker URL:", m_workerUrl);

    m_geminiModel = new QLineEdit;
    gemForm->addRow("Резервная модель:", m_geminiModel);

    m_useProxy = new QCheckBox("Использовать локальный SOCKS5-туннель (byedpi / ciadpi)");
    gemForm->addRow("", m_useProxy);

    auto* proxyRow = new QHBoxLayout;
    m_proxyHost = new QLineEdit;
    m_proxyHost->setPlaceholderText("127.0.0.1");
    m_proxyPort = new QSpinBox;
    m_proxyPort->setRange(1, 65535);
    m_proxyPort->setValue(1080);
    m_testTunnelBtn = new QPushButton("⚡ ПРОВЕРИТЬ ТУННЕЛЬ");
    m_testTunnelBtn->setCursor(Qt::PointingHandCursor);
    proxyRow->addWidget(m_proxyHost, 2);
    proxyRow->addWidget(m_proxyPort, 1);
    proxyRow->addWidget(m_testTunnelBtn, 2);
    gemForm->addRow("SOCKS5 Хост / Порт:", proxyRow);

    gemGroup->setLayout(gemForm);
    form->addRow(gemGroup);
    auto* accGroup = new QGroupBox("ХРАНИЛИЩЕ АККАУНТОВ И КРЕДИТЫ (REAL-TIME РОТАЦИЯ)");
    accGroup->setStyleSheet(GROUP_STYLE);
    auto* accLayout = new QVBoxLayout;

    m_accountsTable = new QTableWidget(0, 4);
    m_accountsTable->setHorizontalHeaderLabels({"АККАУНТ", "МОДЕЛЬ", "СТАТУС", "КРЕДИТЫ / КВОТА (LIVE)"});
    m_accountsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_accountsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_accountsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_accountsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_accountsTable->verticalHeader()->setVisible(false);
    m_accountsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_accountsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_accountsTable->setMinimumHeight(135);
    m_accountsTable->setStyleSheet(
        "QTableWidget { background-color: #070E20; color: #D8E8F8; border: 1px solid #164A70; gridline-color: #123654; }"
        "QHeaderView::section { background-color: #0B1B36; color: #00F0FF; font-weight: bold; border: 1px solid #164A70; padding: 4px; }"
        "QTableWidget::item:selected { background-color: #13325C; color: #FF9E3B; }"
    );
    accLayout->addWidget(m_accountsTable);

    connect(m_accountsTable, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (auto* item = m_accountsTable->item(row, 0)) {
            QString accName = item->data(Qt::UserRole).toString();
            if (!accName.isEmpty()) {
                m_accountNameInput->setText(accName);
                m_accountKeyInput->setText(m_accounts.getKey(accName));
            }
        }
    });
    connect(m_accountsTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (auto* item = m_accountsTable->item(row, 0)) {
            m_accountNameInput->setText(item->data(Qt::UserRole).toString());
            onAccountActivate();
        }
    });

    auto* accRow1 = new QHBoxLayout;
    m_accountNameInput = new QLineEdit; m_accountNameInput->setPlaceholderText("имя аккаунта (например: acc_main)");
    m_accountKeyInput = new QLineEdit; m_accountKeyInput->setPlaceholderText("API ключ (AQ... / AIza... / sk-or-...)"); m_accountKeyInput->setEchoMode(QLineEdit::Password);
    accRow1->addWidget(m_accountNameInput, 1); accRow1->addWidget(m_accountKeyInput, 2);
    accLayout->addLayout(accRow1);

    auto* accRow2 = new QHBoxLayout;
    auto* eyeBtn = new QPushButton("👁");
    eyeBtn->setToolTip("Показать / скрыть ключ");
    eyeBtn->setFixedWidth(34);
    connect(eyeBtn, &QPushButton::clicked, this, [this]() {
        m_accountKeyInput->setEchoMode(
            m_accountKeyInput->echoMode() == QLineEdit::Password ? QLineEdit::Normal : QLineEdit::Password
        );
    });
    accRow1->addWidget(eyeBtn);

    m_accountAddBtn = new QPushButton("💾 Сохранить / +");
    m_accountRemoveBtn = new QPushButton("- Удалить");
    m_accountActivateBtn = new QPushButton("⇄ Активировать");
    m_accountCreditsBtn = new QPushButton("💰 Обновить кредиты");
    m_accountListBtn = new QPushButton("↻ Список");
    accRow2->addWidget(m_accountAddBtn);
    accRow2->addWidget(m_accountRemoveBtn);
    accRow2->addWidget(m_accountActivateBtn);
    accRow2->addWidget(m_accountCreditsBtn);
    accRow2->addWidget(m_accountListBtn);
    accLayout->addLayout(accRow2);
    accGroup->setLayout(accLayout);
    form->addRow(accGroup);

    auto* dcGroup = new QGroupBox("DISCORD-БОТ (ИНТЕГРАЦИЯ С СЕРВЕРОМ DISCORD)");
    dcGroup->setStyleSheet(GROUP_STYLE);
    auto* dcForm = new QFormLayout;

    auto* dcTokenRow = new QHBoxLayout;
    m_discordToken = new QLineEdit;
    m_discordToken->setEchoMode(QLineEdit::Password);
    m_discordToken->setPlaceholderText("Вставь токен из Discord Developer Portal...");
    auto* dcEyeBtn = new QPushButton("👁");
    dcEyeBtn->setFixedWidth(34);
    connect(dcEyeBtn, &QPushButton::clicked, this, [this]() {
        m_discordToken->setEchoMode(
            m_discordToken->echoMode() == QLineEdit::Password ? QLineEdit::Normal : QLineEdit::Password
        );
    });
    dcTokenRow->addWidget(m_discordToken);
    dcTokenRow->addWidget(dcEyeBtn);
    dcForm->addRow("Токен Discord-бота:", dcTokenRow);

    auto* dcBtnRow = new QHBoxLayout;
    m_discordStartBtn = new QPushButton("▶ Запустить бота");
    m_discordStopBtn = new QPushButton("■ Остановить");
    m_discordStatusLabel = new QLabel("○ ПРОВЕРКА...");
    m_discordStatusLabel->setStyleSheet("color: #7AA2C4; font-weight: bold;");
    dcBtnRow->addWidget(m_discordStartBtn);
    dcBtnRow->addWidget(m_discordStopBtn);
    dcBtnRow->addWidget(m_discordStatusLabel, 1);
    dcForm->addRow("Управление:", dcBtnRow);

    dcGroup->setLayout(dcForm);
    form->addRow(dcGroup);

    connect(m_discordStartBtn, &QPushButton::clicked, this, &SettingsWidget::onDiscordStart);
    connect(m_discordStopBtn, &QPushButton::clicked, this, &SettingsWidget::onDiscordStop);

    auto* brGroup = new QGroupBox("КОНТУР БРАУЗЕРА");
    brGroup->setStyleSheet(GROUP_STYLE);
    auto* brForm = new QFormLayout;
    m_webdriverUrl = new QLineEdit;
    m_chromePath = new QLineEdit;
    m_profileDir = new QLineEdit;
    m_headless = new QCheckBox("Скрытый режим (Headless)");
    m_debuggerAddress = new QLineEdit;
    brForm->addRow("WebDriver URL:", m_webdriverUrl);
    brForm->addRow("Chrome/Chromium:", m_chromePath);
    brForm->addRow("Профиль:", m_profileDir);
    brForm->addRow("", m_headless);
    brForm->addRow("Debug Address:", m_debuggerAddress);
    brGroup->setLayout(brForm);
    form->addRow(brGroup);

    auto* polGroup = new QGroupBox("ПОЛИТИКА И НОСИТЕЛЬ");
    polGroup->setStyleSheet(GROUP_STYLE);
    auto* polForm = new QFormLayout;
    m_userName = new QLineEdit;
    m_allowShell = new QCheckBox("Разрешить выполнение bash");
    m_allowSelfEdit = new QCheckBox("Разрешить саморедактирование досье");
    polForm->addRow("Имя Носителя:", m_userName);
    polForm->addRow("", m_allowShell);
    polForm->addRow("", m_allowSelfEdit);
    polGroup->setLayout(polForm);
    form->addRow(polGroup);

    scroll->setWidget(content);
    m_layout->addWidget(scroll, 1);

    m_saveBtn = new QPushButton("◈ СОХРАНИТЬ КОНФИГУРАЦИЮ ПО УМОЛЧАНИЮ");
    m_saveBtn->setCursor(Qt::PointingHandCursor);
    m_layout->addWidget(m_saveBtn);

    m_statusLabel = new QLabel("");
    m_statusLabel->setStyleSheet("color: #00E5CC; font-size: 11px;");
    m_layout->addWidget(m_statusLabel);

    m_liveCreditsTimer = new QTimer(this);
    m_liveCreditsTimer->setInterval(4000);
    connect(m_liveCreditsTimer, &QTimer::timeout, this, [this]() {
        if (isVisible()) refreshAccountsLive();
    });
    m_liveCreditsTimer->start();

    connect(m_saveBtn, &QPushButton::clicked, this, &SettingsWidget::saveSettings);
    connect(m_testTunnelBtn, &QPushButton::clicked, this, &SettingsWidget::onTestTunnel);
    connect(m_accountAddBtn, &QPushButton::clicked, this, &SettingsWidget::onAccountAdd);
    connect(m_accountRemoveBtn, &QPushButton::clicked, this, &SettingsWidget::onAccountRemove);
    connect(m_accountActivateBtn, &QPushButton::clicked, this, &SettingsWidget::onAccountActivate);
    connect(m_accountCreditsBtn, &QPushButton::clicked, this, &SettingsWidget::onAccountCredits);
    connect(m_accountListBtn, &QPushButton::clicked, this, &SettingsWidget::onAccountList);

    auto updateProviderVisibility = [this]() {
        QString p = m_defaultProvider->currentData().toString();
        bool isGemini = (p == "gemini" || p.isEmpty());
        for (QWidget* w : this->findChildren<QWidget*>()) {
            QString objName = w->objectName();
            if (objName.contains("gemini", Qt::CaseInsensitive) ||
                objName.contains("worker", Qt::CaseInsensitive) ||
                objName.contains("proxy", Qt::CaseInsensitive) ||
                objName.contains("account", Qt::CaseInsensitive)) {
                w->setVisible(isGemini);
            }
        }
        // Скрываем также подписи (QLabel) и группы, относящиеся к Gemini/SOCKS5/Кредитам
        for (QLabel* lbl : this->findChildren<QLabel*>()) {
            QString t = lbl->text();
            if (t.contains("GEMINI", Qt::CaseInsensitive) ||
                t.contains("Cloudflare", Qt::CaseInsensitive) ||
                t.contains("SOCKS5", Qt::CaseInsensitive) ||
                t.contains("ХРАНИЛИЩЕ АККАУНТОВ", Qt::CaseInsensitive) ||
                t.contains("Активный API Ключ", Qt::CaseInsensitive) ||
                t.contains("Резервная модель", Qt::CaseInsensitive)) {
                lbl->setVisible(isGemini);
                if (lbl->parentWidget() && lbl->parentWidget() != this &&
                    (lbl->parentWidget()->objectName().contains("Box") || lbl->parentWidget()->inherits("QGroupBox"))) {
                    lbl->parentWidget()->setVisible(isGemini);
                }
            }
        }
        for (QGroupBox* gb : this->findChildren<QGroupBox*>()) {
            QString t = gb->title();
            if (t.contains("GEMINI", Qt::CaseInsensitive) ||
                t.contains("ХРАНИЛИЩЕ АККАУНТОВ", Qt::CaseInsensitive) ||
                t.contains("КРЕДИТОВ", Qt::CaseInsensitive)) {
                gb->setVisible(isGemini);
            }
        }
    };
    connect(m_defaultProvider, &QComboBox::currentIndexChanged, this, [updateProviderVisibility](int) {
        updateProviderVisibility();
    });
    updateProviderVisibility();

}

void SettingsWidget::loadSettings() {
    QSettings s("PersicPrime", "Terminal");
    QString defProv = s.value("default_provider", "browser").toString();
    int pIdx = m_defaultProvider->findData(defProv);
    if (pIdx < 0) pIdx = 0;
    m_defaultProvider->setCurrentIndex(pIdx);
    const QString defaultMod = s.value("default_model",
        pIdx == 1 ? QString("gemini-3.5-flash-lite")
        : (defProv == "opencode" ? QString("opencode/deepseek-v4.1-flash-free") : QString("deepseek-chat"))).toString();
    int mIdx = m_defaultModel->findData(defaultMod);
    if (mIdx < 0) mIdx = m_defaultModel->findText(defaultMod);
    if (mIdx >= 0) m_defaultModel->setCurrentIndex(mIdx);
    else m_defaultModel->setCurrentText(defaultMod);

    m_webdriverUrl->setText(s.value("webdriver_url", m_config.webdriver_url).toString());
    m_chromePath->setText(s.value("chrome_path", m_config.chrome_binary).toString());
    m_profileDir->setText(s.value("profile_dir", m_config.profile_dir).toString());
    m_headless->setChecked(s.value("headless", false).toBool());
    m_debuggerAddress->setText(s.value("debugger_address", m_config.debugger_address).toString());
    m_geminiKey->setText(s.value("gemini_key", "").toString());

    QString savedWorker = s.value("worker_url", "").toString().trimmed();
    if (savedWorker.isEmpty() || savedWorker == QString("https://") + "workers.dev") {
        savedWorker = defaultWorkerEndpoint();
    }
    m_workerUrl->setText(savedWorker);

    m_geminiModel->setText(s.value("gemini_model", "gemini-3.5-flash-lite").toString());
    m_useProxy->setChecked(s.value("use_proxy", true).toBool());
    m_proxyHost->setText(s.value("proxy_host", "127.0.0.1").toString());
    m_proxyPort->setValue(s.value("proxy_port", 1080).toInt());

    m_userName->setText(s.value("user_name", "").toString());
    m_allowShell->setChecked(s.value("allow_shell", m_policy.allow_shell).toBool());
    m_allowSelfEdit->setChecked(s.value("allow_self_edit", m_policy.allow_self_edit).toBool());
    m_discordToken->setText(s.value("discord_token", "").toString());
    updateDiscordStatus();
    m_discordToken->setText(s.value("discord_token", "").toString());
    updateDiscordStatus();
}

void SettingsWidget::saveSettings() {
    QSettings s("PersicPrime", "Terminal");
    QString prov = m_defaultProvider->currentData().toString();
    QString mod = modelBoxValue(m_defaultModel);
    s.setValue("default_provider", prov);
    s.setValue("default_model", mod);
    s.setValue("webdriver_url", m_webdriverUrl->text());
    s.setValue("chrome_path", m_chromePath->text());
    s.setValue("profile_dir", m_profileDir->text());
    s.setValue("headless", m_headless->isChecked());
    s.setValue("debugger_address", m_debuggerAddress->text());
    s.setValue("gemini_key", m_geminiKey->text().trimmed());
    s.setValue("worker_url", m_workerUrl->text().trimmed());
    s.setValue("gemini_model", m_geminiModel->text().trimmed());
    s.setValue("use_proxy", m_useProxy->isChecked());
    s.setValue("proxy_host", m_proxyHost->text().trimmed());
    s.setValue("proxy_port", m_proxyPort->value());
    s.setValue("user_name", m_userName->text().trimmed());
    s.setValue("allow_shell", m_allowShell->isChecked());
    s.setValue("allow_self_edit", m_allowSelfEdit->isChecked());
    s.setValue("discord_token", m_discordToken->text().trimmed());
    s.setValue("discord_token", m_discordToken->text().trimmed());

    m_statusLabel->setText("✔ Конфигурация и параметры туннеля сохранены (" + prov.toUpper() + " / " + mod + ")");
    if (m_defaultsCb) m_defaultsCb(prov, mod, m_geminiKey->text().trimmed());
    refreshAccountsLive();
}

void SettingsWidget::refreshAccountsLive() {
    if (m_isCheckingCredits) return;

    QSettings s("PersicPrime", "Terminal");
    QString activeKey = m_geminiKey->text().trimmed();
    if (activeKey.isEmpty()) activeKey = s.value("gemini_key", "").toString().trimmed();

    auto list = m_accounts.list();
    struct Entry {
        QString name;
        QString model;
        QString key;
        bool isActive;
        bool isMobile = false;
        QString mobileInfo;
    };
    QVector<Entry> entries;

    bool activeInList = false;
    for (const auto& a : list) {
        QString k = m_accounts.getKey(a.name).trimmed();
        bool isAct = (!activeKey.isEmpty() && k == activeKey);
        if (isAct) activeInList = true;
        entries.append({a.name, a.model, k, isAct, false, QString()});
    }

    if (!activeKey.isEmpty() && !activeInList) {
        QString autoName = s.value("active_account_name", "acc_primary").toString().trimmed();
        if (autoName.isEmpty() || autoName.startsWith('[')) autoName = "acc_primary";
        QString defMod = modelBoxValue(m_defaultModel);
        m_accounts.add(autoName, activeKey, defMod);
        entries.prepend({autoName, defMod, activeKey, true, false, QString()});
    }

    // Аккаунты из мобильного приложения (mobile_accounts.json) — показываем в GUI сразу
    QFile mf(QDir::homePath() + "/.persic_prime/mobile_accounts.json");
    if (mf.open(QIODevice::ReadOnly)) {
        const auto doc = QJsonDocument::fromJson(mf.readAll());
        const QJsonArray accs = doc.object().value("accounts").toArray();
        for (const auto& v : accs) {
            const auto o = v.toObject();
            const QString em = o.value("email").toString().trimmed();
            const QString nm = o.value("name").toString().trimmed();
            if (em.isEmpty() && nm.isEmpty()) continue;
            qint64 last = static_cast<qint64>(o.value("lastLogin").toDouble(0));
            QString dt = last > 0 ? QDateTime::fromMSecsSinceEpoch(last).toString("dd.MM.yyyy HH:mm") : QString("-");
            QString info = QString("📱 мобильный · %1 · вход: %2").arg(em, dt);
            entries.append({(nm.isEmpty() ? em : nm) + " [" + em + "]", "мобильный аккаунт", QString(), false, true, info});
        }
    }

    m_accountsTable->clearSpans();
    m_accountsTable->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        auto* nameItem = new QTableWidgetItem((e.isActive ? "★ " : (e.isMobile ? "📱 " : "  ")) + e.name);
        nameItem->setData(Qt::UserRole, e.isMobile ? QString() : e.name);
        if (e.isActive) nameItem->setForeground(QColor("#FF9E3B"));
        else if (e.isMobile) nameItem->setForeground(QColor("#00E5CC"));

        auto* modItem = new QTableWidgetItem(e.model);
        auto* statusItem = new QTableWidgetItem(e.isActive ? "АКТИВЕН" : (e.isMobile ? "МОБИЛЬНЫЙ" : "РЕЗЕРВ"));
        statusItem->setForeground(e.isActive ? QColor("#FF9E3B") : (e.isMobile ? QColor("#00E5CC") : QColor("#7AA2C4")));

        auto* credItem = new QTableWidgetItem(e.isMobile ? e.mobileInfo : "⏳ опрос баланса/квоты...");
        credItem->setForeground(e.isMobile ? QColor("#7AA2C4") : QColor("#5E84A8"));

        m_accountsTable->setItem(i, 0, nameItem);
        m_accountsTable->setItem(i, 1, modItem);
        m_accountsTable->setItem(i, 2, statusItem);
        m_accountsTable->setItem(i, 3, credItem);
    }

    if (entries.isEmpty()) {
        m_accountsTable->setRowCount(1);
        auto* emptyItem = new QTableWidgetItem("Нет сохранённых аккаунтов. Введите имя и API-ключ ниже и нажмите «+ Добавить».");
        emptyItem->setForeground(QColor("#5E84A8"));
        m_accountsTable->setItem(0, 0, emptyItem);
        m_accountsTable->setSpan(0, 0, 1, 4);
        return;
    }

    m_isCheckingCredits = true;
    QString worker = m_workerUrl->text().trimmed();
    bool useP = m_useProxy->isChecked();
    QString pHost = m_proxyHost->text().trimmed();
    quint16 pPort = static_cast<quint16>(m_proxyPort->value());

    QVector<int> apiRows;
    QVector<Entry> apiEntries;
    for (int i = 0; i < entries.size(); ++i) {
        if (!entries[i].isMobile) { apiRows.append(i); apiEntries.append(entries[i]); }
    }
    if (apiEntries.isEmpty()) return;

    (void)QtConcurrent::run([this, apiRows, apiEntries, worker, useP, pHost, pPort]() {
        QVector<QuotaInfo> results;
        results.reserve(apiEntries.size());
        for (const auto& e : apiEntries) {
            results.append(AccountManager::fetchKeyCredits(e.key, worker, useP, pHost, pPort));
        }

        QMetaObject::invokeMethod(this, [this, apiRows, results]() {
            m_isCheckingCredits = false;
            int n = qMin(apiRows.size(), results.size());
            for (int j = 0; j < n; ++j) {
                const int row = apiRows[j];
                if (row < 0 || row >= m_accountsTable->rowCount()) continue;
                const QuotaInfo& q = results[j];
                auto* item = m_accountsTable->item(row, 3);
                if (!item) continue;
                item->setText((q.ok ? "✔ " : "✖ ") + q.statusText);
                item->setForeground(q.ok ? QColor("#00E5CC") : QColor("#FF5C5C"));
            }
        });
    });
}

void SettingsWidget::onTestTunnel() {
    QString target = m_workerUrl->text().trimmed();
    if (target.isEmpty()) target = defaultWorkerEndpoint();
    if (!target.startsWith("http://") && !target.startsWith("https://")) target = "https://" + target;

    m_statusLabel->setText("⏳ Проверка связи с туннелем " + target + "...");
    m_testTunnelBtn->setEnabled(false);

    auto* net = new QNetworkAccessManager(this);
    if (m_useProxy->isChecked() && !m_proxyHost->text().trimmed().isEmpty()) {
        QNetworkProxy proxy;
        proxy.setType(QNetworkProxy::Socks5Proxy);
        proxy.setHostName(m_proxyHost->text().trimmed());
        proxy.setPort(static_cast<quint16>(m_proxyPort->value()));
        proxy.setCapabilities(QNetworkProxy::TunnelingCapability | QNetworkProxy::HostNameLookupCapability);
        net->setProxy(proxy);
    }
    net->setTransferTimeout(10000);

    QNetworkRequest req{QUrl(target)};
    QNetworkReply* reply = net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, net]() {
        m_testTunnelBtn->setEnabled(true);
        if (reply->error() == QNetworkReply::NoError) {
            QString body = QString::fromUtf8(reply->readAll()).trimmed();
            m_statusLabel->setText("✔ ТУННЕЛЬ АКТИВЕН: " + (body.isEmpty() ? "HTTP 200 OK" : body));
        } else {
            m_statusLabel->setText("⚠ Ошибка туннеля: " + reply->errorString() + " (проверь systemctl status byedpi)");
        }
        reply->deleteLater();
        net->deleteLater();
    });
}

QString SettingsWidget::defaultProvider() const { return m_defaultProvider->currentData().toString(); }
QString SettingsWidget::defaultModel() const { return modelBoxValue(m_defaultModel); }
QString SettingsWidget::geminiApiKey() const { return m_geminiKey->text().trimmed(); }
QString SettingsWidget::workerUrl() const { return m_workerUrl->text().trimmed(); }
bool SettingsWidget::useProxy() const { return m_useProxy->isChecked(); }
QString SettingsWidget::proxyHost() const { return m_proxyHost->text().trimmed(); }
quint16 SettingsWidget::proxyPort() const { return static_cast<quint16>(m_proxyPort->value()); }

void SettingsWidget::onAccountAdd() {
    QString name = m_accountNameInput->text().trimmed();
    QString key = m_accountKeyInput->text().trimmed();
    if (m_accounts.add(name, key, modelBoxValue(m_defaultModel))) {
        QSettings s("PersicPrime", "Terminal");
        if (s.value("active_account_name", "").toString() == name || m_geminiKey->text().trimmed().isEmpty()) {
            m_geminiKey->setText(key);
            s.setValue("gemini_key", key);
            s.setValue("active_account_name", name);
        }
        m_statusLabel->setText("✔ Аккаунт «" + name + "» сохранён и доступен для редактирования");
        refreshAccountsLive();
    } else {
        m_statusLabel->setText("⚠ Укажите имя аккаунта и API-ключ");
    }
}

void SettingsWidget::onAccountRemove() {
    QString name = m_accountNameInput->text().trimmed();
    if (m_accounts.remove(name)) {
        m_statusLabel->setText("✔ Аккаунт «" + name + "» удалён");
        m_accountNameInput->clear();
        refreshAccountsLive();
    } else {
        m_statusLabel->setText("⚠ Аккаунт не найден");
    }
}

void SettingsWidget::onAccountList() {
    refreshAccountsLive();
    m_statusLabel->setText("↻ Список аккаунтов обновлён");
}

void SettingsWidget::onAccountActivate() {
    QString name = m_accountNameInput->text().trimmed();
    if (name.isEmpty()) {
        m_statusLabel->setText("⚠ Выбери строку в таблице или введи имя аккаунта");
        return;
    }
    QString key = m_accounts.getKey(name);
    if (key.isEmpty()) {
        m_statusLabel->setText("⚠ Ключ для аккаунта не найден: " + name);
        return;
    }
    m_geminiKey->setText(key);
    QSettings s("PersicPrime", "Terminal");
    s.setValue("gemini_key", key);
    s.setValue("active_account_name", name);
    m_statusLabel->setText("✔ Активный аккаунт переключён на: " + name);
    refreshAccountsLive();
}

void SettingsWidget::onAccountCredits() {
    m_statusLabel->setText("⏳ Опрос кредитов и квот по всем аккаунтам...");
    refreshAccountsLive();
}


void SettingsWidget::updateDiscordStatus() {
    const QList<qint64> pids = RayaDiscord::findBotPids();
    if (!pids.isEmpty()) {
        QStringList parts;
        for (qint64 pid : pids) parts.append(QString::number(pid));
        m_discordStatusLabel->setText("● В СЕТИ (PID " + parts.join(", ") + ")");
        m_discordStatusLabel->setStyleSheet("color: #00E5CC; font-weight: bold;");
    } else {
        m_discordStatusLabel->setText("○ ОСТАНОВЛЕН");
        m_discordStatusLabel->setStyleSheet("color: #7AA2C4; font-weight: bold;");
    }
}

void SettingsWidget::onDiscordStart() {
    QString token = m_discordToken->text().trimmed();
    if (token.isEmpty()) {
        m_statusLabel->setText("⚠ Вставь токен Discord-бота перед запуском");
        return;
    }

    QSettings s("PersicPrime", "Terminal");
    s.setValue("discord_token", token);
    s.setValue("discord_autostart", true);
    if (m_discordStateCb) m_discordStateCb(true);

    QString botDir = QDir::homePath() + "/Проекты/raya_prime_dev/discord";
    QDir().mkpath(botDir);
    QString envContent = QString(
        "DISCORD_TOKEN=%1\n"
        "RAYA_PC_URL=http://127.0.0.1:8765\n"
        "RAYA_PIN=%2\n"
        "SOCKS_PROXY=%3\n"
        "MODEL_NAME=%4\n"
    ).arg(
        token,
        s.value("mobile_pin", "3826").toString(),
        m_useProxy->isChecked() ? QString("socks5://%1:%2").arg(m_proxyHost->text().trimmed()).arg(m_proxyPort->value()) : "",
        modelBoxValue(m_defaultModel)
    );

    QFile f(botDir + "/.env");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        f.write(envContent.toUtf8());
        f.close();
    }

    RayaDiscord::stopBots();
    QString pyBin = botDir + "/venv/bin/python";
    QString botScript = botDir + "/bot.py";

    if (!QFile::exists(pyBin)) {
        m_statusLabel->setText("⚠ Не найдено окружение " + pyBin);
        return;
    }

    QProcess::startDetached("bash", {"-c", QString("\"%1\" -u \"%2\" >/tmp/raya_discord.log 2>&1").arg(pyBin, botScript)});
    m_statusLabel->setText("✔ Discord-бот запущен с новым токеном");
    QTimer::singleShot(1500, this, &SettingsWidget::updateDiscordStatus);
}

void SettingsWidget::onDiscordStop() {
    QSettings s("PersicPrime", "Terminal");
    s.setValue("discord_autostart", false);
    if (m_discordStateCb) m_discordStateCb(false);
    const int killed = RayaDiscord::stopBots();
    if (killed > 0) {
        m_statusLabel->setText("■ Discord-бот остановлен");
    } else {
        m_statusLabel->setText("■ Discord-бот уже был остановлен");
    }
    QTimer::singleShot(300, this, &SettingsWidget::updateDiscordStatus);
}

