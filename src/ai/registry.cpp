#include "core/utils.h"
#include "ai/memory.h"
#include "ai/registry.h"
#include <QVariantMap>

Registry::Registry(const Soul& soul, const ToolPolicy& policy)
    : m_soul(soul)
    , m_tools(policy)
{
    registerTool("bash", [this](const QVariantMap& params) {
        return m_tools.bash(params.value("command", "").toString());
    });

    registerTool("read_file", [this](const QVariantMap& params) {
        return m_tools.readFile(params.value("path", "").toString());
    });

    registerTool("write_file", [this](const QVariantMap& params) {
        return m_tools.writeFile(
            params.value("path", "").toString(),
            params.value("content", "").toString()
        );
    });

    registerTool("list_dir", [this](const QVariantMap& params) {
        return m_tools.listDir(params.value("path", "").toString());
    });

    registerTool("get_persona", [](const QVariantMap&) {
        ToolResult r;
        r.tool = "get_persona";
        r.output = Utils::readFile(Utils::personaPath());
        return r;
    });

    registerTool("update_persona", [this](const QVariantMap& params) {
        return m_tools.updatePersona(params.value("text", "").toString());
    });

    registerTool("add_note", [this](const QVariantMap& params) {
        auto memory = Memory::open();
        bool ok = memory.addNote(params.value("text", "").toString());
        ToolResult r;
        r.tool = "add_note";
        r.ok = ok;
        r.output = ok ? "note added" : "failed to add note";
        return r;
    });
}

void Registry::registerTool(const QString& name, ToolFunc func) {
    m_registry[name] = func;
}

ToolResult Registry::execute(const QString& name, const QVariantMap& params) {
    auto it = m_registry.find(name);
    if (it == m_registry.end()) {
        ToolResult r;
        r.ok = false;
        r.error = "unknown tool: " + name;
        r.tool = name;
        return r;
    }
    return it.value()(params);
}

QVector<QString> Registry::availableTools() const {
    return m_registry.keys().toVector();
}
