#include "gui/discordwidget.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QCheckBox>
#include <QListWidget>
#include <QTextBrowser>
#include <QScrollBar>
#include <QDateTime>
#include <QFrame>
#include <QPushButton>
#include <QDialog>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>
#include <QFileInfo>
#include <QScrollArea>
#include <QTreeWidget>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>

static QString esc(const QString& s) {
    return s.toHtmlEscaped();
}

DiscordWidget::DiscordWidget(QWidget* parent) : QWidget(parent) {
    setObjectName("DiscordPage");
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 10, 14, 10);
    root->setSpacing(8);

    // Заголовок и статус
    auto* head = new QHBoxLayout;
    head->setSpacing(10);
    m_title = new QLabel("◈ DISCORD · ЖИВОЕ ЗЕРКАЛО СЕРВЕРА И ЧАТА");
    m_title->setStyleSheet("color: #00F0FF; font-size: 13px; font-weight: bold; letter-spacing: 1px; background: transparent;");
    m_status = new QLabel("○ ОЖИДАНИЕ ДАННЫХ");
    m_status->setStyleSheet("color: #7C99BC; font-size: 11px; font-weight: bold; background: transparent;");
    m_summary = new QLabel("Серверов: 0 · каналов: 0 · участников: 0 · событий: 0");
    m_summary->setStyleSheet("color: #9BB7D4; font-size: 10.5px; background: transparent;");
    m_search = new QLineEdit;
    m_search->setPlaceholderText("🔍 Фильтр по тексту / автору");
    m_search->setClearButtonEnabled(true);
    m_search->setMaximumWidth(260);
    m_search->setStyleSheet("QLineEdit { background: #081024; color: #D8E8F8; border: 1px solid #174266; border-left: 3px solid #00A8C6; padding: 4px 8px; font-size: 11px; }");
    m_autoScroll = new QCheckBox("Автопрокрутка");
    m_autoScroll->setChecked(true);
    m_autoScroll->setStyleSheet("QCheckBox { color: #C8DCF0; font-size: 11px; background: transparent; }");

    head->addWidget(m_title);
    head->addWidget(m_status);
    head->addStretch(1);
    head->addWidget(m_search);
    head->addWidget(m_autoScroll);
    root->addLayout(head);

    m_summary->setWordWrap(true);
    root->addWidget(m_summary);

    // Тело: слева дерево серверов/каналов (как файлы), справа лента чата и участники
    auto* body = new QHBoxLayout;
    body->setSpacing(10);

    auto* left = new QVBoxLayout;
    left->setSpacing(6);
    auto* chTitle = new QLabel("СЕРВЕРЫ · КАНАЛЫ");
    chTitle->setStyleSheet("color: #00E5CC; font-size: 10.5px; font-weight: bold; letter-spacing: 1px; background: transparent;");
    left->addWidget(chTitle);
    m_channelTree = new QTreeWidget;
    m_channelTree->setHeaderHidden(true);
    m_channelTree->setIndentation(14);
    m_channelTree->setMaximumWidth(310);
    m_channelTree->setMinimumWidth(220);
    m_channelTree->setStyleSheet(
        "QTreeWidget { background: #081024; color: #C8DCF0; border: 1px solid #174266; font-size: 11px; outline: 0; }"
        "QTreeWidget::item { padding: 4px 4px; border-bottom: 1px solid #0F2038; }"
        "QTreeWidget::item:selected { background: #112A4A; color: #FF9E3B; }"
        "QTreeWidget::item:hover { background: #0D1E3D; }");
    left->addWidget(m_channelTree, 1);
    body->addLayout(left);

    m_feed = new QTextBrowser;
    m_feed->setOpenExternalLinks(false);
    m_feed->setStyleSheet(
        "QTextBrowser { background: #050A16; color: #D8E8F8; border: 1px solid #174266; font-family: \"JetBrains Mono\", \"Fira Code\", monospace; font-size: 12px; }");
    body->addWidget(m_feed, 1);

    // Правая колонка — список участников, как в Discord
    auto* right = new QVBoxLayout;
    right->setSpacing(6);
    m_memberTitle = new QLabel("УЧАСТНИКИ");
    m_memberTitle->setStyleSheet("color: #00E5CC; font-size: 10.5px; font-weight: bold; letter-spacing: 1px; background: transparent;");
    right->addWidget(m_memberTitle);
    m_memberList = new QListWidget;
    m_memberList->setMaximumWidth(270);
    m_memberList->setMinimumWidth(210);
    m_memberList->setStyleSheet(
        "QListWidget { background: #081024; color: #C8DCF0; border: 1px solid #174266; font-size: 11px; outline: 0; }"
        "QListWidget::item { padding: 5px 6px; border-bottom: 1px solid #0F2038; }"
        "QListWidget::item:selected { background: #112A4A; color: #FF9E3B; }"
        "QListWidget::item:hover { background: #0D1E3D; }");
    right->addWidget(m_memberList, 1);
    body->addLayout(right);
    root->addLayout(body, 1);

    connect(m_memberList, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        if (!it) return;
        const QString raw = it->data(Qt::UserRole).toString();
        if (raw.isEmpty()) return; // заголовок группы
        const QJsonObject obj = QJsonDocument::fromJson(raw.toUtf8()).object();
        showMemberProfile(obj.value("member").toObject(), obj.value("guild").toString());
    });

    // Нижняя панель: сообщение в выбранный канал или команда управления (при правах Райи)
    auto* cmdRow = new QHBoxLayout;
    cmdRow->setSpacing(8);
    m_cmdInput = new QLineEdit;
    m_cmdInput->setPlaceholderText("Сообщение в выбранный канал или команда: /perms  /purge 10  /del ID  /new имя  /voice имя  /rename имя  /topic текст  /delete  /kick ID причина");
    m_cmdInput->setStyleSheet("QLineEdit { background: #0B1730; color: #E8F1FC; border: 1px solid #174266; border-radius: 8px; padding: 8px 12px; font-size: 12px; } QLineEdit:focus { border-color: #22D3EE; }");
    auto* sendBtn = new QPushButton("Отправить");
    sendBtn->setCursor(Qt::PointingHandCursor);
    sendBtn->setStyleSheet("QPushButton { background: #22D3EE; color: #04101F; border: none; border-radius: 8px; padding: 8px 16px; font-weight: bold; font-size: 12px; } QPushButton:hover { background: #38BDF8; }");
    cmdRow->addWidget(m_cmdInput, 1);
    cmdRow->addWidget(sendBtn);
    root->addLayout(cmdRow);

    m_cmdStatus = new QLabel("Выбери канал слева — Райя отправит сообщение или выполнит команду, если у неё есть права (проверить: /perms).");
    m_cmdStatus->setWordWrap(true);
    m_cmdStatus->setStyleSheet("color: #7C99BC; font-size: 10.5px; background: transparent;");
    root->addWidget(m_cmdStatus);

    connect(sendBtn, &QPushButton::clicked, this, [this]() { submitCommandLine(); });
    connect(m_cmdInput, &QLineEdit::returnPressed, this, [this]() { submitCommandLine(); });
    auto* resTimer = new QTimer(this);
    connect(resTimer, &QTimer::timeout, this, [this]() { pollCommandResults(); });
    resTimer->start(1200);

    connect(m_channelTree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* cur, int) {
        if (!cur) return;
        const QString id = cur->data(0, Qt::UserRole).toString();
        if (id.isEmpty() || id.startsWith("guild:")) {
            // Клик по серверу — только раскрыть/свернуть дерево
            cur->setExpanded(!cur->isExpanded());
            return;
        }
        m_filterChannel = id;
        rebuildMemberList();
        renderMessages();
    });
    connect(m_search, &QLineEdit::textChanged, this, [this]() { renderMessages(); });
    connect(m_autoScroll, &QCheckBox::toggled, this, [this](bool on) {
        if (on && m_feed) m_feed->verticalScrollBar()->setValue(m_feed->verticalScrollBar()->maximum());
    });
}

void DiscordWidget::applyState(const QJsonObject& state) {
    m_server = state.value("server").toObject();
    m_messages = state.value("messages").toArray();
    rebuildChannelTree();
    rebuildMemberList();
    updateHeader();
    updateServerInfo();
    renderMessages();
}

void DiscordWidget::setServerSnapshot(const QJsonObject& server) {
    m_server = server;
    rebuildChannelTree();
    rebuildMemberList();
    updateHeader();
    updateServerInfo();
}

void DiscordWidget::addMessage(const QJsonObject& msg) {
    m_messages.append(msg);
    while (m_messages.size() > 1000) m_messages.removeFirst();

    const QString cid = msg.value("channel_id").toString();
    const QString cname = msg.value("channel_name").toString();
    if (!cid.isEmpty() && !m_extraChannels.contains(cid)) {
        // Проверяем, есть ли канал в снимке сервера
        bool known = false;
        const QJsonArray guilds = m_server.value("guilds").toArray();
        for (const QJsonValue& gv : guilds) {
            const QJsonArray chs = gv.toObject().value("channels").toArray();
            for (const QJsonValue& cv : chs) {
                if (cv.toObject().value("id").toString() == cid) { known = true; break; }
            }
            if (known) break;
        }
        if (!known) {
            const QString gname = msg.value("guild_name").toString();
            const QString label = gname.isEmpty() ? ("ЛС · " + cname) : (gname + " · #" + cname);
            m_extraChannels.insert(cid, label);
            rebuildChannelTree();
        }
    }

    updateHeader();
    if (messageMatchesFilter(msg)) {
        appendMessageHtml(msg);
    }
}

bool DiscordWidget::messageMatchesFilter(const QJsonObject& msg) const {
    if (m_filterChannel != "all" && !m_filterChannel.isEmpty()
        && msg.value("channel_id").toString() != m_filterChannel) {
        return false;
    }
    const QString q = m_search ? m_search->text().trimmed() : QString();
    if (q.isEmpty()) return true;
    const QString hay = msg.value("content").toString() + " " + msg.value("author_name").toString()
                      + " " + msg.value("channel_name").toString() + " " + msg.value("guild_name").toString();
    return hay.contains(q, Qt::CaseInsensitive);
}

static QPixmap memberAvatarPixmap(const QString& id, const QString& name, int size = 36) {
    QPixmap src;
    const QString path = QDir::homePath() + "/.persic_prime/avatars/" + id + ".png";
    if (!id.isEmpty() && QFileInfo::exists(path)) src.load(path);
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    p.setClipPath(clip);
    if (!src.isNull()) {
        QPixmap sc = src.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        p.drawPixmap((size - sc.width()) / 2, (size - sc.height()) / 2, sc);
    } else {
        static const char* pal[] = {"#FF9E3B", "#22D3EE", "#A78BFA", "#34D399", "#FB7185", "#FACC15", "#38BDF8"};
        uint h = 0;
        for (const QChar& ch : name) h = h * 31 + ch.unicode();
        p.fillRect(0, 0, size, size, QColor(pal[h % 7]));
        p.setPen(QColor("#04101F"));
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(size * 0.48);
        p.setFont(f);
        p.drawText(QRect(0, 0, size, size), Qt::AlignCenter,
                   name.trimmed().isEmpty() ? QStringLiteral("?") : name.trimmed().left(1).toUpper());
    }
    p.end();
    return out;
}

void DiscordWidget::rebuildMemberList() {
    if (!m_memberList || !m_memberTitle) return;
    m_memberList->clear();
    struct Row { QJsonObject m; QString guild; };
    QVector<Row> online, offline;
    int total = 0;
    // Показываем только участников сервера, к которому относится открытый сейчас канал
    QString activeGuild;
    if (!m_filterChannel.isEmpty() && m_filterChannel != QStringLiteral("all")) {
        if (m_filterChannel.startsWith(QStringLiteral("guild:")))
            activeGuild = m_filterChannel.mid(6);
        else
            activeGuild = guildIdForChannel(m_filterChannel);
    }
    const QString botId = m_server.value("bot_id").toString();
    for (const QJsonValue& gv : m_server.value("guilds").toArray()) {
        const QJsonObject g = gv.toObject();
        const QString gid = g.value("id").toString();
        if (!activeGuild.isEmpty() && gid != activeGuild) continue;
        const QString gname = g.value("name").toString();
        for (const QJsonValue& mv : g.value("members").toArray()) {
            const QJsonObject m = mv.toObject();
            // Не дублируем саму Райю в списке участников
            if (!botId.isEmpty() && m.value("id").toString() == botId) continue;
            const QString st = m.value("status").toString();
            const bool on = (st == "online" || st == "idle" || st == "dnd");
            (on ? online : offline).append({m, gname});
            ++total;
        }
    }
    auto makeItem = [](const Row& r) {
        const QJsonObject& m = r.m;
        const QString st = m.value("status").toString();
        const QString dot = st == "online" ? "●" : (st == "idle" ? "◐" : (st == "dnd" ? "⛔" : "○"));
        const QString name = m.value("display").toString().isEmpty() ? m.value("name").toString() : m.value("display").toString();
        const QString top = m.value("top_role").toString();
        const bool bot = m.value("bot").toBool();
        QString label = dot + "  " + name;
        if (bot) label += "  [БОТ]";
        if (!top.isEmpty() && top != "@everyone") label += "\n      " + top;
        auto* it = new QListWidgetItem(label);
        const QString stColor = st == "online" ? "#34D399" : (st == "idle" ? "#FACC15" : (st == "dnd" ? "#FB7185" : "#7C99BC"));
        it->setForeground(QColor(st == "offline" ? "#7C99BC" : "#D8E8F8"));
        it->setData(Qt::UserRole, QString::fromUtf8(QJsonDocument(QJsonObject{{"member", m}, {"guild", r.guild}}).toJson(QJsonDocument::Compact)));
        it->setToolTip("Статус: " + (st.isEmpty() ? "неизвестно" : st) + " · " + stColor);
        return it;
    };
    auto addHeader = [this](const QString& text, const QString& color) {
        auto* h = new QListWidgetItem(text);
        h->setFlags(Qt::NoItemFlags);
        h->setForeground(QColor(color));
        QFont f = h->font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() - 1.0);
        h->setFont(f);
        h->setData(Qt::UserRole, QString());
        m_memberList->addItem(h);
    };
    if (!online.isEmpty()) {
        addHeader(QString("● В СЕТИ — %1").arg(online.size()), "#34D399");
        for (const Row& r : online) m_memberList->addItem(makeItem(r));
    }
    if (!offline.isEmpty()) {
        addHeader(QString("○ НЕ В СЕТИ — %1").arg(offline.size()), "#7C99BC");
        for (const Row& r : offline) m_memberList->addItem(makeItem(r));
    }
    m_memberTitle->setText(QString("УЧАСТНИКИ · %1").arg(total));
}

void DiscordWidget::showMemberProfile(const QJsonObject& member, const QString& guildName) {
    QDialog dlg(this);
    const QString name = member.value("display").toString().isEmpty() ? member.value("name").toString() : member.value("display").toString();
    dlg.setWindowTitle("Профиль · " + name);
    dlg.resize(460, 560);
    dlg.setStyleSheet(
        "QDialog { background-color: #23272A; color: #DCDDDE; }"
        "QLabel { color: #DCDDDE; background: transparent; border: none; }"
        "QTextBrowser { background-color: #2C2F33; color: #DCDDDE; border: 1px solid #202225; border-radius: 8px; padding: 8px; font-size: 12px; }"
        "QPushButton { border-radius: 6px; padding: 8px 16px; font-weight: bold; font-size: 12px; background: #5865F2; color: #FFFFFF; border: none; }"
        "QPushButton:hover { background: #4752C4; }");
    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(18, 16, 18, 14);
    lay->setSpacing(8);

    // Шапка как в Discord: баннер + аватар + имя
    auto* banner = new QFrame;
    banner->setFixedHeight(72);
    const QString st = member.value("status").toString();
    const QString bannerColor = st == "online" ? "#3BA55D" : (st == "idle" ? "#FAA61A" : (st == "dnd" ? "#ED4245" : "#4F545C"));
    banner->setStyleSheet(QString("background: %1; border-radius: 8px;").arg(bannerColor));
    lay->addWidget(banner);

    auto* top = new QHBoxLayout;
    top->setSpacing(12);
    auto* avatar = new QLabel;
    avatar->setFixedSize(72, 72);
    avatar->setPixmap(memberAvatarPixmap(member.value("id").toString(), name, 72));
    avatar->setStyleSheet("margin-top: -28px; background: transparent; border: none;");
    top->addWidget(avatar, 0, Qt::AlignTop);

    auto* names = new QVBoxLayout;
    names->setSpacing(1);
    auto* nameLbl = new QLabel(name);
    nameLbl->setStyleSheet("color: #FFFFFF; font-size: 18px; font-weight: bold;");
    auto* tagLbl = new QLabel("@" + member.value("name").toString() + "  ·  ID " + member.value("id").toString());
    tagLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    tagLbl->setStyleSheet("color: #B9BBBE; font-size: 11px;");
    names->addWidget(nameLbl);
    names->addWidget(tagLbl);
    if (member.value("bot").toBool()) {
        auto* b = new QLabel("БОТ");
        b->setStyleSheet("background: #5865F2; color: white; font-size: 9px; font-weight: bold; padding: 2px 5px; border-radius: 3px;");
        b->setMaximumWidth(40);
        names->addWidget(b);
    }
    top->addLayout(names, 1);
    lay->addLayout(top);

    QStringList meta;
    const QString statusText = st == "online" ? "в сети" : (st == "idle" ? "неактивен" : (st == "dnd" ? "не беспокоить" : "не в сети"));
    meta << "Статус: " + statusText;
    if (!guildName.isEmpty()) meta << "Сервер: " + guildName;
    if (!member.value("activity").toString().isEmpty()) meta << "Активность: " + member.value("activity").toString();
    if (!member.value("voice").toString().isEmpty()) meta << "Голосовой канал: " + member.value("voice").toString();
    if (!member.value("joined").toString().isEmpty()) meta << "На сервере с: " + member.value("joined").toString();
    if (!member.value("created").toString().isEmpty()) meta << "Аккаунт создан: " + member.value("created").toString();
    if (member.value("boosting").toBool()) meta << "Бустер сервера";
    auto* metaLbl = new QLabel(meta.join("\n"));
    metaLbl->setWordWrap(true);
    metaLbl->setStyleSheet("color: #B9BBBE; font-size: 12px;");
    lay->addWidget(metaLbl);

    QStringList roles;
    for (const QJsonValue& rv : member.value("roles").toArray()) roles << rv.toString();
    if (!roles.isEmpty()) {
        auto* rl = new QLabel("Роли: " + roles.join(", "));
        rl->setWordWrap(true);
        rl->setStyleSheet("color: #DCDDDE; font-size: 12px;");
        lay->addWidget(rl);
    }

    // Факты из досье Райи, если человек уже в картотеке
    const QString uid = member.value("id").toString();
    QString facts;
    QFile cf(QDir::homePath() + "/.persic_prime/cards.json");
    if (cf.open(QIODevice::ReadOnly)) {
        const QJsonObject cards = QJsonDocument::fromJson(cf.readAll()).object();
        cf.close();
        for (auto it = cards.begin(); it != cards.end(); ++it) {
            const QJsonObject c = it.value().toObject();
            const QString notes = c.value("notes").toString();
            if (!notes.contains("ID " + uid)) continue;
            for (QString line : notes.split(QRegularExpression(QStringLiteral("[\\n•]+")), Qt::SkipEmptyParts)) {
                line = line.trimmed();
                if (line.isEmpty() || line.startsWith("Discord:") || line.startsWith("ОСОБЫЕ ПРИМЕТЫ:") || line.startsWith("АНАЛИЗ:")) continue;
                facts += "• " + line + "\n";
            }
            break;
        }
    }
    auto* factTitle = new QLabel("ФАКТЫ ИЗ ДОСЬЕ РАЙИ");
    factTitle->setStyleSheet("color: #00E5CC; font-size: 10.5px; font-weight: bold; letter-spacing: 1px; padding-top: 4px;");
    lay->addWidget(factTitle);
    auto* factBox = new QTextBrowser;
    factBox->setPlainText(facts.trimmed().isEmpty() ? QStringLiteral("Пока нет фактов — Райя добавит их после общения.") : facts.trimmed());
    lay->addWidget(factBox, 1);

    auto* closeBtn = new QPushButton("Закрыть");
    closeBtn->setCursor(Qt::PointingHandCursor);
    auto* btnRow = new QHBoxLayout;
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    lay->addLayout(btnRow);
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    dlg.exec();
}

QString DiscordWidget::formatMessageHtml(const QJsonObject& msg) const {
    const qint64 ms = static_cast<qint64>(msg.value("ts").toDouble(0));
    const QString ts = ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toString("HH:mm:ss") : "--:--:--";
    const QString author = msg.value("author_name").toString();
    const bool isBot = msg.value("author_bot").toBool();
    const bool deleted = msg.value("deleted").toBool();
    const bool edited = msg.value("edited").toBool();
    const QString guild = msg.value("guild_name").toString();
    const QString channel = msg.value("channel_name").toString();
    const QString loc = guild.isEmpty() ? ("ЛС / " + channel) : (guild + " / #" + channel);
    QString content = msg.value("content").toString();
    if (content.isEmpty()) content = "(без текста)";
    const QString atts = msg.value("attachments").toString();
    if (!atts.isEmpty()) content += "  📎 " + atts;

    QString contentHtml;
    if (deleted) {
        contentHtml = "<span style=\"color:#FB7185;text-decoration:line-through;\">" + esc(content) + " [удалено]</span>";
    } else {
        contentHtml = "<span style=\"color:#D8E8F8;white-space:pre-wrap;\">" + esc(content)
                    + (edited ? " <span style=\"color:#7AA2C4;\">[изменено]</span>" : "") + "</span>";
    }
    const bool isOwner = msg.value("owner").toBool();
    const QString authorColor = isOwner ? "#FACC15" : (isBot ? "#22D3EE" : "#FF9E3B");
    const QString palette[] = {"#FF9E3B", "#22D3EE", "#A78BFA", "#34D399", "#FB7185", "#FACC15", "#38BDF8"};
    uint hsh = 0;
    for (const QChar& ch : author) hsh = hsh * 31 + ch.unicode();
    const QString avatarColor = isOwner ? palette[5] : (isBot ? palette[1] : palette[hsh % 7]);
    const QString badge = isOwner
        ? QStringLiteral("<span style=\"background:#4A3A0E;color:#FACC15;font-size:9px;padding:1px 4px;border-radius:4px;\">НОСИТЕЛЬ</span>")
        : (isBot ? QStringLiteral("<span style=\"background:#0E3A4A;color:#22D3EE;font-size:9px;padding:1px 4px;border-radius:4px;\">БОТ</span>") : QString());
    const QString initial = author.trimmed().isEmpty() ? QStringLiteral("?") : author.trimmed().left(1).toUpper();
    return QString(
        "<table cellspacing=\"0\" cellpadding=\"0\" style=\"margin:6px 0;\"><tr>"
        "<td width=\"40\" valign=\"top\"><div style=\"width:32px;height:32px;border-radius:16px;background:%6;color:#04101F;font-weight:bold;font-size:14px;text-align:center;line-height:32px;\">%7</div></td>"
        "<td valign=\"top\">"
        "<span style=\"color:%3;font-weight:bold;font-size:13px;\">%4</span>"
        "%8 <span style=\"color:#5E84A8;font-size:10px;\">%1</span>"
        "<span style=\"color:#5E84A8;font-size:10px;\"> · %2</span><br>"
        "<span style=\"font-size:13px;\">%5</span>"
        "</td></tr></table>"
    ).arg(esc(ts), esc(loc), authorColor, esc(author), contentHtml, avatarColor, esc(initial), badge);
}

QString DiscordWidget::selectedChannelId() const {
    if (!m_channelTree) return QString();
    const QString id = m_filterChannel.isEmpty() ? QStringLiteral("all") : m_filterChannel;
    if (id == "all" || id.startsWith("guild:")) return QString();
    return id;
}

QString DiscordWidget::guildIdForChannel(const QString& channelId) const {
    const QJsonArray guilds = m_server.value("guilds").toArray();
    for (const QJsonValue& gv : guilds) {
        const QJsonObject g = gv.toObject();
        for (const QJsonValue& cv : g.value("channels").toArray()) {
            if (cv.toObject().value("id").toString() == channelId)
                return g.value("id").toString();
        }
    }
    return QString();
}

void DiscordWidget::enqueueCommand(const QString& action, const QString& text, int count, const QString& messageId) {
    const QString ch = selectedChannelId();
    const QString gid = guildIdForChannel(ch);
    if (action != "create_channel" && action != "kick_member" && ch.isEmpty()) {
        if (m_cmdStatus) m_cmdStatus->setText("⚠ Сначала выбери конкретный канал в списке слева.");
        return;
    }
    if (action == "kick_member" && gid.isEmpty()) {
        if (m_cmdStatus) m_cmdStatus->setText("⚠ Не удалось определить сервер по выбранному каналу.");
        return;
    }
    const QString path = QDir::homePath() + "/.persic_prime/discord_cmd_queue.json";
    QJsonObject root;
    {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) root = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        if (root.isEmpty()) root = QJsonObject{{"commands", QJsonArray()}};
    }
    QJsonArray arr = root.value("commands").toArray();
    QJsonObject cmd{
        {"id", QString("c_%1").arg(QDateTime::currentMSecsSinceEpoch())},
        {"action", action},
        {"channel_id", ch},
        {"guild_id", gid},
        {"text", text},
        {"count", count},
        {"message_id", messageId},
        {"as_owner", action == "send_message"},
        {"ts", static_cast<double>(QDateTime::currentMSecsSinceEpoch())}
    };
    arr.append(cmd);
    root["commands"] = arr;
    QDir().mkpath(QDir::homePath() + "/.persic_prime");
    QSaveFile sf(path);
    if (sf.open(QIODevice::WriteOnly)) {
        sf.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        sf.commit();
    }
    if (m_cmdStatus) m_cmdStatus->setText("⏳ Отправлено Райе...");
}

void DiscordWidget::submitCommandLine() {
    if (!m_cmdInput) return;
    const QString text = m_cmdInput->text().trimmed();
    if (text.isEmpty()) return;
    const QString ch = selectedChannelId();
    if (text.startsWith('/')) {
        const QStringList parts = text.split(' ', Qt::SkipEmptyParts);
        const QString name = parts.value(0).mid(1).toLower();
        const QString rest = parts.size() > 1 ? text.mid(text.indexOf(' ') + 1).trimmed() : QString();
        if (name == "perms") { enqueueCommand("my_perms", ""); }
        else if (name == "purge") { enqueueCommand("purge", "", parts.value(1, "10").toInt()); }
        else if (name == "del" || name == "delete_msg") { enqueueCommand("delete_message", parts.value(1)); }
        else if (name == "new" || name == "newchannel") { enqueueCommand("create_channel", rest, 0); }
        else if (name == "voice") { enqueueCommand("create_channel", rest, 0); }
        else if (name == "rename") { enqueueCommand("rename_channel", rest); }
        else if (name == "topic") { enqueueCommand("edit_topic", rest); }
        else if (name == "delete" || name == "delchannel") { enqueueCommand("delete_channel", ""); }
        else if (name == "kick") {
            const QStringList kp = rest.split(' ', Qt::SkipEmptyParts);
            enqueueCommand("kick_member", rest, 0);
        } else {
            if (m_cmdStatus) m_cmdStatus->setText("⚠ Неизвестная команда. Доступно: /perms /purge N /del ID /new имя /voice имя /rename имя /topic текст /delete /kick ID причина");
            return;
        }
        m_cmdInput->clear();
        return;
    }
    if (ch.isEmpty()) {
        if (m_cmdStatus) m_cmdStatus->setText("⚠ Выбери конкретный канал слева, чтобы написать в него.");
        return;
    }
    enqueueCommand("send_message", text);
    m_cmdInput->clear();
}

void DiscordWidget::pollCommandResults() {
    const QString path = QDir::homePath() + "/.persic_prime/discord_cmd_results.json";
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    const QJsonArray arr = root.value("results").toArray();
    for (const QJsonValue& v : arr) {
        const QJsonObject r = v.toObject();
        const QString id = r.value("id").toString();
        if (id.isEmpty() || m_seenResults.contains(id)) continue;
        m_seenResults.insert(id);
        if (m_cmdStatus) {
            const QString res = r.value("result").toString();
            m_cmdStatus->setText(res);
            m_cmdStatus->setStyleSheet(QString("color: %1; font-size: 10.5px; background: transparent;")
                .arg(res.startsWith("✔") || res.startsWith("🗑") || res.startsWith("🧹") || res.startsWith("👢") || res.startsWith("Права") ? "#34D399" : "#FB7185"));
        }
    }
    if (m_seenResults.size() > 200) m_seenResults.clear();
}

void DiscordWidget::appendMessageHtml(const QJsonObject& msg) {
    if (!m_feed) return;
    m_feed->append(formatMessageHtml(msg));
    if (m_autoScroll && m_autoScroll->isChecked()) {
        m_feed->verticalScrollBar()->setValue(m_feed->verticalScrollBar()->maximum());
    }
}

void DiscordWidget::renderMessages() {
    if (!m_feed) return;
    const int total = m_messages.size();
    const int from = qMax(0, total - 500);
    // Собираем HTML целиком и отдаём одним setHtml: append() на каждое сообщение
    // перепарсивает документ и вешает GUI-поток на десятки секунд, из-за чего
    // HTTP-мост перестаёт отвечать Discord-боту (TimeoutError batch).
    QString html;
    html.reserve(384 * qMin(total - from, 500));
    for (int i = from; i < total; ++i) {
        const QJsonObject msg = m_messages.at(i).toObject();
        if (!messageMatchesFilter(msg)) continue;
        html += formatMessageHtml(msg);
    }
    if (html.isEmpty()) m_feed->clear();
    else m_feed->setHtml(html);
    if (m_autoScroll && m_autoScroll->isChecked()) {
        m_feed->verticalScrollBar()->setValue(m_feed->verticalScrollBar()->maximum());
    }
}

void DiscordWidget::rebuildChannelTree() {
    if (!m_channelTree) return;
    const QString prev = m_filterChannel.isEmpty() ? QStringLiteral("all") : m_filterChannel;
    QSignalBlocker block(m_channelTree);
    m_channelTree->clear();

    auto makeItem = [](const QString& text, const QString& id, const QString& color) {
        auto* it = new QTreeWidgetItem(QStringList{text});
        it->setData(0, Qt::UserRole, id);
        if (!color.isEmpty()) it->setForeground(0, QColor(color));
        return it;
    };

    auto* allItem = makeItem("🌐 Все каналы", "all", "#00F0FF");
    m_channelTree->addTopLevelItem(allItem);

    const QJsonArray guilds = m_server.value("guilds").toArray();
    for (const QJsonValue& gv : guilds) {
        const QJsonObject g = gv.toObject();
        const QString gid = g.value("id").toString();
        auto* gh = makeItem(QString("◈ %1 (%2)")
                                .arg(g.value("name").toString())
                                .arg(g.value("member_count").toInt()), "guild:" + gid, "#FF9E3B");
        QFont f = gh->font(0);
        f.setBold(true);
        gh->setFont(0, f);
        m_channelTree->addTopLevelItem(gh);
        const QJsonArray channels = g.value("channels").toArray();
        for (const QJsonValue& cv : channels) {
            const QJsonObject c = cv.toObject();
            const QString ctype = c.value("type").toString();
            if (ctype == "category") continue;
            const QString prefix = ctype == "voice" ? "🔊 " : (ctype == "forum" ? "💬 " : "#");
            gh->addChild(makeItem(prefix + c.value("name").toString(),
                                  c.value("id").toString(), "#C8DCF0"));
        }
        gh->setExpanded(true);
    }

    // Каналы, встреченные в потоке сообщений, но ещё не попавшие в снимок сервера
    QTreeWidgetItem* extraRoot = nullptr;
    for (auto it = m_extraChannels.constBegin(); it != m_extraChannels.constEnd(); ++it) {
        if (!extraRoot) {
            extraRoot = makeItem("🗂 Прочие каналы", "guild:extra", "#9BB7D4");
            m_channelTree->addTopLevelItem(extraRoot);
        }
        extraRoot->addChild(makeItem("#" + it.value(), it.key(), "#C8DCF0"));
    }
    if (extraRoot) extraRoot->setExpanded(true);

    // Восстанавливаем выбранный канал (рекурсивно)
    QTreeWidgetItem* restore = nullptr;
    std::function<void(QTreeWidgetItem*)> findItem = [&](QTreeWidgetItem* it) {
        if (!it || restore) return;
        if (it->data(0, Qt::UserRole).toString() == prev) { restore = it; return; }
        for (int i = 0; i < it->childCount(); ++i) findItem(it->child(i));
    };
    for (int i = 0; i < m_channelTree->topLevelItemCount(); ++i) findItem(m_channelTree->topLevelItem(i));
    if (!restore) restore = allItem;
    m_channelTree->setCurrentItem(restore);
    m_filterChannel = restore->data(0, Qt::UserRole).toString();
}

void DiscordWidget::updateHeader() {
    if (!m_status || !m_summary) return;
    const qint64 ts = static_cast<qint64>(m_server.value("updatedTs").toDouble(0));
    QString lastTsStr;
    qint64 latest = ts;
    if (m_messages.size() > 0) {
        const qint64 mts = static_cast<qint64>(m_messages.last().toObject().value("ts").toDouble(0));
        if (mts > latest) latest = mts;
    }
    if (latest > 0) {
        lastTsStr = QDateTime::fromMSecsSinceEpoch(latest).toString("HH:mm:ss");
    }
    const bool live = latest > 0 && (QDateTime::currentMSecsSinceEpoch() - latest) < 10 * 60 * 1000;
    m_status->setText(live ? QString("● В ЭФИРЕ · обновлено %1").arg(lastTsStr) : QString("○ ОЖИДАНИЕ · обновлено %1").arg(lastTsStr.isEmpty() ? "—" : lastTsStr));
    m_status->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: bold; background: transparent;")
                                .arg(live ? "#34D399" : "#7C99BC"));

    const QJsonArray guilds = m_server.value("guilds").toArray();
    int channels = 0, members = 0;
    for (const QJsonValue& gv : guilds) {
        const QJsonObject g = gv.toObject();
        channels += g.value("channels").toArray().size();
        members += g.value("member_count").toInt();
    }
    const QString bot = m_server.value("bot").toString();
    m_summary->setText(QString("Бот: %1 · серверов: %2 · каналов: %3 · участников: %4 · событий в ленте: %5%6")
                           .arg(bot.isEmpty() ? "не подключён" : bot)
                           .arg(guilds.size())
                           .arg(channels)
                           .arg(members)
                           .arg(m_messages.size())
                           .arg(m_extraChannels.isEmpty() ? QString() : QString(" · каналов из потока: %1").arg(m_extraChannels.size())));
}

void DiscordWidget::updateServerInfo() {
    if (!m_serverInfo) return;
    const QJsonArray guilds = m_server.value("guilds").toArray();
    if (guilds.isEmpty()) {
        m_serverInfo->setText("Нет данных о сервере.\nЗапусти Discord-бота Райи (вкладка «СИСТЕМА») — он пришлёт состав сервера и весь чат в реальном времени.");
        return;
    }
    QString html;
    for (const QJsonValue& gv : guilds) {
        const QJsonObject g = gv.toObject();
        html += QString("<div style=\"color:#FF9E3B;font-weight:bold;\">◈ %1</div>").arg(esc(g.value("name").toString()));
        html += QString("<div>Участников: %1 · каналов: %2 · ролей: %3</div>")
                    .arg(g.value("member_count").toInt())
                    .arg(g.value("channels").toArray().size())
                    .arg(g.value("roles").toArray().size());
        if (!g.value("owner").toString().isEmpty())
            html += QString("<div>Владелец: %1</div>").arg(esc(g.value("owner").toString()));
        if (!g.value("created").toString().isEmpty())
            html += QString("<div>Создан: %1</div>").arg(esc(g.value("created").toString()));
        const QJsonArray roles = g.value("roles").toArray();
        if (!roles.isEmpty()) {
            QStringList rs;
            for (const QJsonValue& rv : roles) {
                const QJsonObject r = rv.toObject();
                rs << QString("%1 (%2)").arg(r.value("name").toString()).arg(r.value("members").toInt());
            }
            html += QString("<div>Роли: %1</div>").arg(esc(rs.join(", ").left(600)));
        }
        const QJsonArray members = g.value("members").toArray();
        if (!members.isEmpty()) {
            QStringList ms;
            for (const QJsonValue& mv : members) {
                const QJsonObject m = mv.toObject();
                QString s = m.value("display").toString();
                if (m.value("bot").toBool()) s += "[бот]";
                ms << s;
            }
            html += QString("<div>Участники: %1</div>").arg(esc(ms.join(", ").left(1200)));
        }
        html += "<br>";
    }
    m_serverInfo->setText(html);
}
