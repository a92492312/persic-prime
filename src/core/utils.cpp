#include "utils.h"
#include <QProcess>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>

namespace {

const QString BASE_DIR_NAME = ".persic_prime";

} // anonymous namespace

QString Utils::baseDir() {
    QString home = qgetenv("HOME");
    return home + "/" + BASE_DIR_NAME;
}

QString Utils::personaPath() {
    return baseDir() + "/persona.md";
}

QString Utils::timestamp() {
    return QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss");
}

QString Utils::timeOnly() {
    return QDateTime::currentDateTime().toString("HH:mm");
}

QString Utils::toOneLine(const QString& text, int max_len) {
    QString flat = text;
    flat.replace('\n', ' ');
    if (flat.length() > max_len) {
        return flat.left(max_len) + QString("\u2026");
    }
    return flat;
}

QString Utils::readFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    return QTextStream(&file).readAll();
}

bool Utils::writeFile(const QString& path, const QString& content) {
    QFileInfo fi(path);
    if (!fi.absoluteDir().exists()) {
        QDir().mkpath(fi.absolutePath());
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    QTextStream ts(&file);
    ts << content;
    return true;
}

bool Utils::appendFile(const QString& path, const QString& content) {
    QFileInfo fi(path);
    if (!fi.absoluteDir().exists()) {
        QDir().mkpath(fi.absolutePath());
    }
    QFile file(path);
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return false;
    QTextStream ts(&file);
    ts << content;
    return true;
}

bool Utils::fileExists(const QString& path) {
    return QFileInfo::exists(path);
}

QString Utils::homeDir() {
    return qgetenv("HOME");
}

QString Utils::runCommand(const QString& cmd, int timeout_ms) {
    QProcess process;
#ifdef Q_OS_WIN
    process.start("powershell", QStringList{"-NoProfile", "-Command", cmd});
#else
    process.start("bash", QStringList{"-c", cmd});
#endif
    process.waitForFinished(timeout_ms);
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

bool Utils::commandExists(const QString& cmd) {
    QProcess process;
    process.start("which", QStringList{cmd});
    process.waitForFinished(1000);
    return process.exitCode() == 0;
}

QString Utils::systemDiagnostics() {
    QStringList out;
    auto add = [&](const QString& title, const QString& cmd, int limit = 900) {
        QString r = runCommand(cmd, 4000).trimmed();
        if (r.isEmpty()) r = "(нет данных или нет доступа)";
        if (r.size() > limit) r = r.right(limit);
        out << "--- " + title + " ---\n" + r;
    };
    add("SYSTEMD FAILED UNITS", "systemctl --failed --no-pager --plain", 500);
    add("JOURNAL USER ERRORS", "journalctl --user -p err -n 20 --no-pager 2>/dev/null", 900);
    add("JOURNAL SYSTEM ERRORS", "journalctl -p err -n 20 --no-pager 2>/dev/null", 900);
    add("KERNEL DMESG (err/warn)", "dmesg --level=err,warn 2>/dev/null | tail -n 15", 700);
    add("DISK", "df -h / /tmp 2>/dev/null", 300);
    add("MEMORY", "free -h 2>/dev/null", 200);
    add("KEY PROCESSES", "pgrep -a -f 'persic_prime|discord/bot.py|opencode|magnitude' 2>/dev/null | head -n 12", 500);
    add("RAYA LOGS (последние строки/ошибки)",
        "for f in /tmp/raya_gui.log /tmp/raya_discord.log /tmp/raya_web.log /tmp/opencode_serve.log /tmp/raya_pinggy.log /tmp/raya_core.log; do "
        "[ -s \"$f\" ] || continue; echo \"== $f ==\"; "
        "tail -n 40 \"$f\" 2>/dev/null | grep -iE 'error|ошиб|fail|exception|traceback|denied|refused|timeout|таймаут|сбой|критич|segfault|killed' | tail -n 8; "
        "done", 1800);
    add("LAST CRASH REPORTS",
        "find ~/.persic_prime ~/Проекты/raya_prime_dev/logs /tmp -maxdepth 3 -type f \\( -iname '*crash*' -o -iname '*error*' -o -iname '*.log' \\) -mtime -2 2>/dev/null | head -n 20", 600);
    return out.join("\n\n");
}

QString Utils::getChromeVersion() {
    QString chrome = qgetenv("PERSIC_CHROME");
    if (chrome.isEmpty()) {
        chrome = "google-chrome";
    }
    if (!commandExists(chrome)) {
        chrome = "chromium";
    }
    if (!commandExists(chrome)) {
        chrome = "microsoft-edge";
    }
    if (!commandExists(chrome)) {
        return QString();
    }
    return runCommand(chrome + " --version");
}

QString Utils::getChromeDriverVersion() {
    if (!commandExists("chromedriver")) {
        return QString();
    }
    return runCommand("chromedriver --version");
}
