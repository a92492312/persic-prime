#pragma once

#include <memory>
#include <QString>
#include "ai/brain.h"
#include "ai/gemini.h"
#include "core/config.h"

class Engine {
public:
    Engine(Engine&&) noexcept = default;
    Engine& operator=(Engine&&) noexcept = default;
    enum Type { Browser, Gemini, ClaudeCode, OpenCode };

    explicit Engine(Type type);
    ~Engine();

    // Create from config
    static Engine createBrowser(const BrainConfig& config);
    static Engine createGemini(const GeminiConfig& config);
    static Engine createClaudeCode(const ClaudeCodeConfig& config = ClaudeCodeConfig());
    static Engine createOpenCode(const OpenCodeConfig& config = OpenCodeConfig());

    Type type() const { return m_type; }

    // Ask a question (blocking)
    QString ask(const QString& question, int timeout_ms = 60000);

    // Shutdown
    void shutdown();

    // Check if connected
    bool isConnected() const;

private:
    Type m_type;
    std::unique_ptr<Brain> m_brain;
    std::unique_ptr<GeminiClient> m_gemini;
    ClaudeCodeConfig m_claudeConfig;
    OpenCodeConfig m_openCodeConfig;
};
