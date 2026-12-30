#pragma once

#include <QWidget>
#include <QJsonObject>
#include <QJsonArray>
#include <QHash>
#include <QSet>

class QListWidget;
class QListWidgetItem;
class QTreeWidget;
class QTreeWidgetItem;
class QTextBrowser;
class QLabel;
class QLineEdit;
class QCheckBox;

class DiscordWidget : public QWidget {
    Q_OBJECT
public:
    explicit DiscordWidget(QWidget* parent = nullptr);

    void applyState(const QJsonObject& state);
    void setServerSnapshot(const QJsonObject& server);
    void addMessage(const QJsonObject& msg);

private:
    void rebuildChannelTree();
    void rebuildMemberList();
    void showMemberProfile(const QJsonObject& member, const QString& guildName);
    void renderMessages();
    void appendMessageHtml(const QJsonObject& msg);
    void updateHeader();
    void updateServerInfo();
    bool messageMatchesFilter(const QJsonObject& msg) const;
    QString formatMessageHtml(const QJsonObject& msg) const;
    void submitCommandLine();
    void enqueueCommand(const QString& action, const QString& text, int count = 0, const QString& messageId = QString());
    void pollCommandResults();
    QString selectedChannelId() const;
    QString guildIdForChannel(const QString& channelId) const;

    QJsonObject m_server;
    QJsonArray m_messages;
    QString m_filterChannel;      // "all" | channel id
    QHash<QString, QString> m_extraChannels; // channel_id -> "guild · #name"

    QLabel* m_title = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_serverInfo = nullptr;
    QLineEdit* m_search = nullptr;
    QCheckBox* m_autoScroll = nullptr;
    QTreeWidget* m_channelTree = nullptr;
    QListWidget* m_memberList = nullptr;
    QLabel* m_memberTitle = nullptr;
    QTextBrowser* m_feed = nullptr;
    QLineEdit* m_cmdInput = nullptr;
    QLabel* m_cmdStatus = nullptr;
    QSet<QString> m_seenResults;
};
