#pragma once

#include <QString>
#include <QVector>
#include <QVariantMap>
#include "core/config.h"

class ToolResult {
public:
    QString tool;
    QString output;
    bool ok = true;
    QString error;
};

class Tools {
public:
    explicit Tools(const ToolPolicy& policy);

    // Execute bash command
    ToolResult bash(const QString& command, int timeout_ms = 30000);

    // Read file
    ToolResult readFile(const QString& path);

    // Write file
    ToolResult writeFile(const QString& path, const QString& content);

    // List directory
    ToolResult listDir(const QString& path);

    // Get persona
    ToolResult getPersona();

    // Update persona
    ToolResult updatePersona(const QString& text);

    // Update security policy (e.g. after GUI settings are saved)
    void setPolicy(const ToolPolicy& policy) { m_policy = policy; }

    // Check if tool is allowed
    bool isAllowed(const QString& tool) const;

private:
    ToolPolicy m_policy;
};
