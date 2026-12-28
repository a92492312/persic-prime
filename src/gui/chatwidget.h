#pragma once

#include <QWidget>
#include <QLineEdit>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QLabel>
#include "gui/fractalorb.h"
#include <QScrollArea>
#include <QComboBox>
#include <QKeyEvent>
#include <QDateTime>
#include <QVector>
#include <QStringList>
#include <QCheckBox>
class QProcess;

class ChatWidget : public QWidget {
public:
    enum class EntryKind { User, Raya, System, Error, Tool, Note };

    using AskCallback = std::function<void(const QString& question, const QString& provider, const QString& model)>;
    using ImproveCallback = std::function<void(const QString&)>;
    using ResetCallback = std::function<void()>;
    using TabChangedCallback = std::function<void(int)>;

    explicit ChatWidget(class Soul& soul, class Memory& memory, class AccountManager& accounts);

    class QFrame* addMessage(EntryKind kind, const QString& who, const QString& body);
    void updateCardMessage(class QFrame* card, const QString& body);
    void setCallbacks(AskCallback ask, ImproveCallback improve, ResetCallback reset, TabChangedCallback tab);
    void setDefaultEngine(const QString& provider, const QString& model);
    void setActiveTask(const QString& taskText, bool active = true);
    void setOpenCodeState(const QString& state, const QString& detail = QString());
    void control3DAvatar(const QString& emotion, const QString& action);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void onSend();
    void updateModelsForProvider(int index);
    void speakText(const QString& text);
    void stopSpeaking();

    struct Entry { QString who; QString body; QString time; EntryKind kind; };

    void setupUI();
    void addEntry(const QString& who, const QString& body, EntryKind kind);
    void processCommand(const QString& line);
    QString formatTime() const;
    void handleHelp();
    void handleImprove(const QString& focus);
    void handleReset();
    void handleVersions();
    void handleRollback(const QString& idx);
    void handleRestore();
    void handleFile();
    void handleNote(const QString& text);
    void handleMemory();
    void handleDossier(const QString& sub);
    void handleQuit();

    Soul& m_soul;
    Memory& m_memory;
    AccountManager& m_accounts;

    QVBoxLayout* m_mainLayout;
    QScrollArea* m_scrollArea;
    QWidget* m_scrollContent;
    QVBoxLayout* m_entriesLayout;
    QComboBox* m_providerBox;
    QComboBox* m_modelBox;
    QLineEdit* m_input;
    QPushButton* m_sendButton;
    QPushButton* m_voiceButton = nullptr;
    QCheckBox* m_autoVoice = nullptr;
    QProcess* m_ttsProc = nullptr;
    QLabel* m_statusLabel;
    QFrame* m_taskFrame = nullptr;
    QLabel* m_taskLabel = nullptr;
    FractalOrbWidget* m_orb = nullptr;
    QLabel* m_avatarBadge = nullptr;

    QVector<Entry> m_entries;
    QStringList m_history;
    int m_historyPos = 0;
    bool m_stickBottom = true;

    AskCallback m_askCb;
    ImproveCallback m_improveCb;
    ResetCallback m_resetCb;
    TabChangedCallback m_tabCb;
};
