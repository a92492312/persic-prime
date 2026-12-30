#pragma once

#include <QString>
#include <QJsonObject>

struct BrainConfig {
    QString webdriver_url;
    QString chromedriver_path;
    QString chrome_binary;
    QString profile_dir;
    bool headless = false;
    QString debugger_address;
    quint16 vnc_port = 0;
    QString chat_url;

    static QString default_webdriver() {
        return "http://127.0.0.1:4444";
    }

    static QString default_profile() {
        QString home = qgetenv("HOME");
        return home + "/.persic_prime/profile";
    }

    BrainConfig()
        : webdriver_url(default_webdriver())
        , profile_dir(default_profile())
        , chat_url("https://google.com")
    {}
};

struct ToolPolicy {
    bool allow_shell = false;
    bool allow_self_edit = false;
};

struct GeminiConfig {
    QString api_key;
    QString worker_url = "https://workers.dev";
    QString model = "gemini-3.5-flash-lite";
    double temperature = 0.7;
    int max_tokens = 16384;

    // Локальный SOCKS5-туннель (byedpi / ciadpi)
    bool use_proxy = true;
    QString proxy_host = "127.0.0.1";
    quint16 proxy_port = 1080;

    GeminiConfig() = default;
};

struct ClaudeCodeConfig {
    QString base_url = "http://localhost:11434";
    QString auth_token = "ollama";
    QString model = "qwen2.5-coder:3b";
    int max_context_tokens = 32768;

    ClaudeCodeConfig() = default;
};

struct OpenCodeConfig {
    QString binary = "opencode";
    QString model = "opencode/deepseek-v4.1-flash-free";
    QStringList fallback_models = {
        "opencode/deepseek-v4.1-flash-free",
        "opencode/mimo-v2.6-flash-free",
        "opencode/muse-ember-1.1-free",
        "opencode/flint-v1.1-free",
        "opencode/hy4-flash-free",
        "opencode/iceman-free",
        "opencode/nemotron-3.5-lightning-free",
        "opencode/nemotron-3.5-super-vl-free",
        "opencode/subq-savant-1.4-free"
    };
    QString directory;
    int timeout_ms = 300000;

    OpenCodeConfig() = default;
};

struct RuntimeConfig {
    BrainConfig brain;
    ToolPolicy policy;
    GeminiConfig gemini;
    ClaudeCodeConfig claude_code;
    OpenCodeConfig opencode;
    QString user_name;
    quint16 vnc_port = 0;

    RuntimeConfig() = default;
};
