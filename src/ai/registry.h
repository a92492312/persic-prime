#include "ai/soul.h"
#pragma once

#include <QString>
#include <QMap>
#include <functional>
#include "ai/tools.h"
#include "core/config.h"

using ToolFunc = std::function<ToolResult(const QVariantMap&)>;

class Registry {
public:
    explicit Registry(const Soul& soul, const ToolPolicy& policy);

    // Execute a tool by name
    ToolResult execute(const QString& name, const QVariantMap& params = QVariantMap());

    // List available tools
    QVector<QString> availableTools() const;

private:
    void registerTool(const QString& name, ToolFunc func);

    const Soul& m_soul;
    Tools m_tools;
    QMap<QString, ToolFunc> m_registry;
};
