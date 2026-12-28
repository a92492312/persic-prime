#include "gui/converterwidget.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QDateTime>
#include <QProcess>
#include <QtConcurrent>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QEventLoop>
#include <QRegularExpression>

ConverterWidget::ConverterWidget(AccountManager& accounts, QWidget* parent)
    : QWidget(parent), m_accounts(accounts)
{
    setupUI();
}

void ConverterWidget::setupUI() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto* title = new QLabel("◈ ЛАБОРАТОРИЯ МОДЕРНИЗАЦИИ ПМ-МОДУЛЯ (АРХИТЕКТУРНЫЕ ИЗМЕНЕНИЯ ЯДРА)");
    title->setStyleSheet("color: #00F0FF; font-weight: bold; font-size: 13px; letter-spacing: 1px;");
    root->addWidget(title);

    auto* modBox = new QGroupBox("1. Целевые узлы ядра для анализа и модификации:");
    modBox->setStyleSheet("QGroupBox { border: 1px solid #174266; margin-top: 8px; padding-top: 10px; color: #7AA2C4; font-weight: bold; }");
    auto* grid = new QGridLayout(modBox);

    const QList<QPair<QString, QString>> targets = {
        {"Главное окно (mainwindow.h/.cpp)", "src/gui/mainwindow.h,src/gui/mainwindow.cpp"},
        {"Чат-терминал (chatwidget.h/.cpp)", "src/gui/chatwidget.h,src/gui/chatwidget.cpp"},
        {"Досье и карточки (dossierwidget.h/.cpp)", "src/gui/dossierwidget.h,src/gui/dossierwidget.cpp"},
        {"Память (memorywidget.h/.cpp)", "src/gui/memorywidget.h,src/gui/memorywidget.cpp"},
        {"Настройки (settingswidget.h/.cpp)", "src/gui/settingswidget.h,src/gui/settingswidget.cpp"},
        {"ИИ-клиент API (gemini.h/.cpp)", "src/ai/gemini.h,src/ai/gemini.cpp"}
    };

    for (int i = 0; i < targets.size(); ++i) {
        auto* cb = new QCheckBox(targets[i].first);
        if (i == 0 || i == 1) cb->setChecked(true);
        m_fileChecks[targets[i].second] = cb;
        grid->addWidget(cb, i / 3, i % 3);
    }
    root->addWidget(modBox);

    auto* promptLbl = new QLabel("2. Опишите масштабное изменение, новый модуль или интеграцию для Райи:");
    promptLbl->setStyleSheet("color: #FF9E3B; font-weight: bold;");
    root->addWidget(promptLbl);

    m_promptEdit = new QTextEdit;
    m_promptEdit->setMaximumHeight(85);
    m_promptEdit->setPlaceholderText("Например: Добавь во вкладку 01 · ДИАЛОГ кнопку озвучивания ответов Райи через espeak-ng...");
    root->addWidget(m_promptEdit);

    auto* btnRow = new QHBoxLayout;
    m_genBtn = new QPushButton("⚡ СГЕНЕРИРОВАТЬ МОДЕРНИЗАЦИЮ");
    m_genBtn->setStyleSheet("background-color: #0E2942; border: 1px solid #00F0FF; color: #00F0FF; padding: 8px 16px;");
    m_applyBtn = new QPushButton("◈ ПРИМЕНИТЬ ПАТЧ И ПЕРЕСОБРАТЬ ЯДРО");
    m_applyBtn->setEnabled(false);
    m_applyBtn->setStyleSheet("background-color: #163329; border: 1px solid #00E5CC; color: #00E5CC; padding: 8px 16px;");
    m_rollbackBtn = new QPushButton("↻ ОТКАТИТЬ ИЗ БЭКАПА");
    m_rollbackBtn->setEnabled(false);
    m_rollbackBtn->setStyleSheet("background-color: #2E151B; border: 1px solid #FF5577; color: #FF5577; padding: 8px 14px;");

    btnRow->addWidget(m_genBtn);
    btnRow->addWidget(m_applyBtn);
    btnRow->addWidget(m_rollbackBtn);
    btnRow->addStretch();
    root->addLayout(btnRow);

    auto* splitRow = new QHBoxLayout;
    auto* leftCol = new QVBoxLayout;
    leftCol->addWidget(new QLabel("План модернизации и подготовленные файлы:"));
    m_previewOutput = new QPlainTextEdit;
    m_previewOutput->setReadOnly(true);
    leftCol->addWidget(m_previewOutput, 1);

    auto* rightCol = new QVBoxLayout;
    rightCol->addWidget(new QLabel("Телеметрия компиляции (CMake / Make):"));
    m_buildLog = new QPlainTextEdit;
    m_buildLog->setReadOnly(true);
    m_buildLog->setStyleSheet("background-color: #050914; color: #88C0D0; font-size: 11px;");
    rightCol->addWidget(m_buildLog, 1);

    splitRow->addLayout(leftCol, 3);
    splitRow->addLayout(rightCol, 2);
    root->addLayout(splitRow, 1);

    m_statusLabel = new QLabel("● ЛАБОРАТОРИЯ ГОТОВА К МОДЕРНИЗАЦИИ");
    m_statusLabel->setStyleSheet("color: #00E5CC; font-weight: bold;");
    root->addWidget(m_statusLabel);

    connect(m_genBtn, &QPushButton::clicked, this, &ConverterWidget::onGenerateUpgrade);
    connect(m_applyBtn, &QPushButton::clicked, this, &ConverterWidget::onApplyAndBuild);
    connect(m_rollbackBtn, &QPushButton::clicked, this, &ConverterWidget::onRollback);
}

QString ConverterWidget::collectSelectedSources() const {
    QString projectDir = QDir::homePath() + "/Проекты/raya_prime_dev";
    QString bundle;
    for (auto it = m_fileChecks.begin(); it != m_fileChecks.end(); ++it) {
        if (!it.value()->isChecked()) continue;
        for (const QString& rel : it.key().split(',')) {
            QFile f(projectDir + "/" + rel.trimmed());
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                bundle += "\n=== FILE: " + rel.trimmed() + " ===\n" + QString::fromUtf8(f.readAll()) + "\n";
                f.close();
            }
        }
    }
    return bundle;
}

void ConverterWidget::onGenerateUpgrade() {
    QString task = m_promptEdit->toPlainText().trimmed();
    if (task.isEmpty()) {
        m_statusLabel->setText("⚠ Введите описание изменения для ядра Райи.");
        return;
    }

    QString sources = collectSelectedSources();
    if (sources.isEmpty()) {
        m_statusLabel->setText("⚠ Выберите хотя бы один целевой узел ядра.");
        return;
    }

    m_genBtn->setEnabled(false);
    m_applyBtn->setEnabled(false);
    m_pendingFiles.clear();
    m_previewOutput->setPlainText("⏳ Анализ архитектуры и синтез нового кода...");
    m_statusLabel->setText("● СИНТЕЗ МОДЕРНИЗАЦИИ: ОЖИДАНИЕ ОТВЕТА ИИ...");

    QSettings s("PersicPrime", "Terminal");
    QString prov = s.value("default_provider", "ollama").toString();
    QString mod = s.value("default_model", "qwen2.5-coder-16k").toString();

    QString apiKey;
    auto accList = m_accounts.list();
    if (!accList.isEmpty()) apiKey = m_accounts.getKey(accList.first().name);

    (void)QtConcurrent::run([this, task, sources, prov, mod, apiKey]() {
        QString sysPrompt =
            "Ты — главный архитектор C++20 / Qt6 терминала П.Е.Р.С.И.К. «ПРАЙМ» (Райя Абер). "
            "Тебе переданы текущие исходные файлы проекта и задача на модернизацию. "
            "Внеси запрошенные изменения чисто, без обрезки существующего функционала и без синтаксических ошибок.\n"
            "ФОРМАТ ОТВЕТА:\n"
            "1) Сначала кратко (3–5 пунктов) опиши архитектуру изменений на русском языке.\n"
            "2) Затем для КАЖДОГО изменённого файла выведи его ПОЛНЫЙ обновленный код строго внутри тегов:\n"
            "[PATCH_FILE: относительный/путь/к/файлу]\n"
            "полный рабочий код файла\n"
            "[/PATCH_FILE]\n"
            "Не используй сокращения вроде '// остальной код без изменений' — пиши файл целиком!";

        QString userMsg = "ЗАДАЧА МОДЕРНИЗАЦИИ:\n" + task + "\n\nТЕКУЩИЕ ИСХОДНИКИ ПРОЕКТА:\n" + sources.left(28000);

        QJsonObject body;
        QNetworkRequest req;

        bool useCloud = (prov == "gemini" || apiKey.startsWith("sk-or-") || mod.contains('/'));
        if (useCloud && !apiKey.isEmpty()) {
            if (apiKey.startsWith("sk-or-") || mod.contains('/')) {
                QString useM = mod.contains('/') ? mod : "qwen/qwen3-coder:free";
                QJsonArray msgs;
                msgs.append(QJsonObject{{"role", "system"}, {"content", sysPrompt}});
                msgs.append(QJsonObject{{"role", "user"}, {"content", userMsg}});
                body = QJsonObject{{"model", useM}, {"messages", msgs}, {"temperature", 0.25}};
                req = QNetworkRequest(QUrl("https://openrouter.ai"));
                req.setRawHeader("Authorization", ("Bearer " + apiKey).toUtf8());
            } else {
                QString useM = mod.startsWith("gemini") ? mod : "gemini-3.5-flash-lite";
                QString base = QSettings("PersicPrime", "Terminal").value("worker_url", "https://googleapis.com").toString().trimmed();
                while (base.endsWith("/")) base.chop(1);
                QString url = base + "/v1beta/models/" + useM + ":generateContent?key=" + apiKey;
                QJsonArray parts;
                parts.append(QJsonObject{{"text", sysPrompt + "\n\n" + userMsg}});
                QJsonArray contents;
                contents.append(QJsonObject{{"role", "user"}, {"parts", parts}});
                body = QJsonObject{{"contents", contents}};
                req = QNetworkRequest(QUrl(url));
            }
        } else {
            QString useM = (mod.isEmpty() || mod.startsWith("gemini")) ? "qwen2.5-coder-16k" : mod;
            QJsonArray msgs;
            msgs.append(QJsonObject{{"role", "system"}, {"content", sysPrompt}});
            msgs.append(QJsonObject{{"role", "user"}, {"content", userMsg}});
            QJsonObject opts{{"num_ctx", 16384}, {"num_predict", 4096}, {"num_thread", 4}, {"temperature", 0.25}};
            body = QJsonObject{{"model", useM}, {"messages", msgs}, {"stream", false}, {"options", opts}};
            req = QNetworkRequest(QUrl("http://localhost:11434/api/chat"));
        }

        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        req.setTransferTimeout(600000);

        QNetworkAccessManager net;
        auto* reply = net.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();

        QByteArray raw = reply->readAll();
        QString netErr = (reply->error() != QNetworkReply::NoError) ? reply->errorString() : QString();
        reply->deleteLater();

        QJsonObject obj = QJsonDocument::fromJson(raw).object();
        QString aiText;
        if (obj.contains("choices")) {
            aiText = obj["choices"].toArray().first().toObject()["message"].toObject()["content"].toString();
        } else if (obj.contains("candidates")) {
            aiText = obj["candidates"].toArray().first().toObject()["content"].toObject()["parts"].toArray().first().toObject()["text"].toString();
        } else if (obj.contains("message")) {
            aiText = obj["message"].toObject()["content"].toString();
        } else if (obj.contains("error")) {
            netErr = obj["error"].toObject()["message"].toString();
        }

        QMetaObject::invokeMethod(this, [this, aiText, netErr]() {
            m_genBtn->setEnabled(true);
            if (aiText.trimmed().isEmpty()) {
                m_previewOutput->setPlainText("⚠ Ошибка синтеза: " + (netErr.isEmpty() ? "пустой ответ" : netErr));
                m_statusLabel->setText("● ОШИБКА ГЕНЕРАЦИИ ПАТЧА");
                return;
            }

            m_pendingFiles.clear();
            QRegularExpression rePatch(R"(\[PATCH_FILE:\s*([^\]]+)\]\s*([\s\S]*?)\[/PATCH_FILE\])");
            auto it = rePatch.globalMatch(aiText);
            while (it.hasNext()) {
                auto m = it.next();
                QString rel = m.captured(1).trimmed();
                QString code = m.captured(2).trimmed();
                code.remove(QRegularExpression(R"(^```[a-zA-Z0-9]*\s*)"));
                code.remove(QRegularExpression(R"(\s*```$)"));
                if (!rel.isEmpty() && !code.isEmpty()) {
                    m_pendingFiles.append({rel, code});
                }
            }

            QString summary = aiText;
            summary.remove(rePatch);
            QString report = summary.trimmed() + "\n\n────────────────────────────────────────\n";
            report += QString("ПОДГОТОВЛЕНО ФАЙЛОВ К ОБНОВЛЕНИЮ: %1\n").arg(m_pendingFiles.size());
            for (const auto& pf : m_pendingFiles) {
                report += QString("  • %1 (%2 строк)\n").arg(pf.relPath).arg(pf.newContent.count('\n') + 1);
            }

            m_previewOutput->setPlainText(report);
            m_applyBtn->setEnabled(!m_pendingFiles.isEmpty());
            m_statusLabel->setText(m_pendingFiles.isEmpty()
                ? "⚠ ИИ не сформировал блоки [PATCH_FILE]. Попробуйте уточнить запрос."
                : "● ПАТЧ ГОТОВ! Нажмите «ПРИМЕНИТЬ ПАТЧ И ПЕРЕСОБРАТЬ ЯДРО».");
        });
    });
}

void ConverterWidget::onApplyAndBuild() {
    if (m_pendingFiles.isEmpty()) return;

    QString projectDir = QDir::homePath() + "/Проекты/raya_prime_dev";
    QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss");
    m_lastBackups.clear();

    for (const auto& pf : m_pendingFiles) {
        QString fullPath = projectDir + "/" + pf.relPath;
        if (QFile::exists(fullPath)) {
            QString bak = fullPath + "." + stamp + ".bak";
            if (QFile::copy(fullPath, bak)) {
                m_lastBackups << (fullPath + "|" + bak);
            }
        }
        QDir().mkpath(QFileInfo(fullPath).absolutePath());
        QFile f(fullPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            f.write(pf.newContent.toUtf8());
            f.close();
        }
    }

    m_rollbackBtn->setEnabled(!m_lastBackups.isEmpty());
    m_applyBtn->setEnabled(false);
    m_buildLog->setPlainText("▶ Запуск пересборки ядра П.Е.Р.С.И.К. (make -j4)...\n");
    m_statusLabel->setText("● КОМПИЛЯЦИЯ НОВОЙ ВЕРСИИ ЯДРА...");

    (void)QtConcurrent::run([this, projectDir]() {
        QProcess proc;
        proc.setWorkingDirectory(projectDir + "/build");
        proc.start("make", QStringList() << "-j4");
        proc.waitForFinished(180000);

        int code = proc.exitCode();
        QString out = QString::fromUtf8(proc.readAllStandardOutput()) + "\n" + QString::fromUtf8(proc.readAllStandardError());

        QMetaObject::invokeMethod(this, [this, code, out]() {
            m_buildLog->setPlainText(out.trimmed());
            if (code == 0) {
                m_statusLabel->setText("✔ МОДЕРНИЗАЦИЯ УСПЕШНО ВНЕДРЕНА! Перезапустите терминал для активации.");
            } else {
                m_statusLabel->setText("✖ ОШИБКА КОМПИЛЯЦИИ! Нажмите «ОТКАТИТЬ ИЗ БЭКАПА» для возврата.");
            }
        });
    });
}

void ConverterWidget::onRollback() {
    if (m_lastBackups.isEmpty()) return;
    for (const QString& pair : m_lastBackups) {
        QStringList parts = pair.split('|');
        if (parts.size() == 2 && QFile::exists(parts[1])) {
            QFile::remove(parts[0]);
            QFile::copy(parts[1], parts[0]);
        }
    }
    m_rollbackBtn->setEnabled(false);
    m_buildLog->appendPlainText("\n↻ Откат к резервным копиям выполнен. Запускаю восстановительную сборку...");

    QString projectDir = QDir::homePath() + "/Проекты/raya_prime_dev";
    (void)QtConcurrent::run([this, projectDir]() {
        QProcess proc;
        proc.setWorkingDirectory(projectDir + "/build");
        proc.start("make", QStringList() << "-j4");
        proc.waitForFinished(180000);
        QMetaObject::invokeMethod(this, [this]() {
            m_statusLabel->setText("● ИСХОДНОЕ СОСТОЯНИЕ ЯДРА ВОССТАНОВЛЕНО.");
        });
    });
}
