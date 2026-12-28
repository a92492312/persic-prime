#include "ai/tools.h"
#include "core/utils.h"
#include <QProcess>
#include <QFile>
#include <QDir>
#include <QTextStream>
#include <QRegularExpression>

Tools::Tools(const ToolPolicy& policy)
    : m_policy(policy)
{
}

ToolResult Tools::bash(const QString& command, int timeout_ms) {
    ToolResult result;
    result.tool = "bash";

    if (!isAllowed("bash")) {
        result.ok = false;
        result.error = "shell commands are not allowed";
        return result;
    }

    QProcess process;
    process.start("bash", QStringList{"-c", command});
    process.waitForFinished(timeout_ms);

    if (process.exitCode() == 0) {
        result.output = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    } else {
        result.ok = false;
        result.error = QString::fromUtf8(process.readAllStandardError()).trimmed();
        result.output = result.error;
    }

    return result;
}

ToolResult Tools::readFile(const QString& path) {
    ToolResult result;
    result.tool = "read_file";

    if (!QFile::exists(path)) {
        result.ok = false;
        result.error = "file not found: " + path;
        return result;
    }

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        result.ok = false;
        result.error = "cannot read file: " + path;
        return result;
    }

    result.output = QTextStream(&f).readAll();
    return result;
}

ToolResult Tools::writeFile(const QString& path, const QString& content) {
    ToolResult result;
    result.tool = "write_file";

    if (!m_policy.allow_self_edit) {
        result.ok = false;
        result.error = "self-edit is not allowed";
        return result;
    }

    // Safety check: only allow writing to persic_prime directory
    QString base = Utils::baseDir();
    if (!path.startsWith(base)) {
        result.ok = false;
        result.error = "can only write to " + base;
        return result;
    }

    if (!Utils::writeFile(path, content)) {
        result.ok = false;
        result.error = "cannot write file: " + path;
        return result;
    }

    result.output = "written " + QString::number(content.length()) + " bytes to " + path;
    return result;
}

ToolResult Tools::listDir(const QString& path) {
    ToolResult result;
    result.tool = "list_dir";

    QDir dir(path);
    if (!dir.exists()) {
        result.ok = false;
        result.error = "directory not found: " + path;
        return result;
    }

    QStringList entries = dir.entryList(QDir::NoDotAndDotDot | QDir::Hidden);
    result.output = entries.join("\n");
    return result;
}

ToolResult Tools::getPersona() {
    ToolResult result;
    result.tool = "get_persona";
    result.output = Utils::readFile(Utils::personaPath());
    return result;
}

ToolResult Tools::updatePersona(const QString& text) {
    ToolResult result;
    result.tool = "update_persona";

    if (!m_policy.allow_self_edit) {
        result.ok = false;
        result.error = "self-edit is not allowed";
        return result;
    }

    if (!Utils::writeFile(Utils::personaPath(), text)) {
        result.ok = false;
        result.error = "cannot write persona";
        return result;
    }

    result.output = "persona updated (" + QString::number(text.length()) + " bytes)";
    return result;
}

bool Tools::isAllowed(const QString& tool) const {
    if (tool == "bash") return m_policy.allow_shell;
    if (tool == "write_file" || tool == "update_persona") return m_policy.allow_self_edit;
    return true; // read operations are always allowed
}
