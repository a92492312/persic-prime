#pragma once

#include <QString>
#include <QVector>
#include <functional>
#include "ai/brain.h"
#include "ai/gemini.h"
#include "ai/tools.h"
#include "ai/soul.h"
#include "ai/memory.h"

enum class AgentEventKind {
    User,
    Thinking,
    ToolStarted,
    ToolFinished,
    ToolFedBack,
    Answer,
    Notice,
    Failure,
    AvatarAction
};

struct AgentEvent {
    AgentEventKind kind;
    QString text;
    QString tool;
    QString output;
    bool ok = true;

    static AgentEvent thinking() { return {AgentEventKind::Thinking, QString(), QString(), QString(), true}; }
    static AgentEvent toolStarted(const QString& tool) { return {AgentEventKind::ToolStarted, QString(), tool, QString(), true}; }
    static AgentEvent toolFinished(const QString& tool, bool ok, const QString& output) {
        return {AgentEventKind::ToolFinished, QString(), tool, output, ok};
    }
    static AgentEvent toolFedBack(const QString& tool) {
        return {AgentEventKind::ToolFedBack, QString(), tool, QString(), true};
    }
    static AgentEvent answer(const QString& text) { return {AgentEventKind::Answer, text, QString(), QString(), true}; }
    static AgentEvent notice(const QString& text) { return {AgentEventKind::Notice, text, QString(), QString(), true}; }
    static AgentEvent avatarAction(const QString& emo, const QString& act) { return {AgentEventKind::AvatarAction, QString(), emo, act, true}; }
    static AgentEvent failure(const QString& text) { return {AgentEventKind::Failure, text, QString(), QString(), false}; }
};

using EventCallback = std::function<void(const AgentEvent&)>;

class Agent {
public:
    Agent(Brain* brain, Soul& soul, const Memory& memory, Tools* tools);
    Agent(GeminiClient* gemini, Soul& soul, const Memory& memory, Tools* tools);

    Agent& withUser(const QString& name);
    Agent& withFocus(const QString& focus);
    Agent& withAllowAllTools(bool allow = true) { m_allowAllTools = allow; return *this; }

    QString run(const QString& question, EventCallback cb = nullptr, int timeout_ms = 90000);
    QString improve(const QString& focus, EventCallback cb = nullptr, int timeout_ms = 120000);

private:
    QString buildSystemInstruction(bool includeMemory) const;
    QString buildFullPrompt(const QString& question, const QString& sysInst) const;
    QString queryModel(const QString& userTurn, const QString& sysInst, int timeout_ms);
    QString executeWebSearch(const QString& query) const;
    QString resolvePath(const QString& rawPath) const;
    QString extractAnswer(const QString& raw) const;

    Brain* m_brain = nullptr;
    GeminiClient* m_gemini = nullptr;
    Soul* m_soul = nullptr;
    const Memory* m_memory = nullptr;
    Tools* m_tools = nullptr;
    QString m_userName = "Носитель";
    QString m_focus;
    bool m_allowAllTools = false;
};
