#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QString>
#include <QStringList>
#include <QThread>
#include <csignal>

namespace RayaDiscord {

inline QString botDirPath() {
    return QDir::homePath() + "/Проекты/raya_prime_dev/discord";
}

inline QString botScriptPath() {
    return botDirPath() + "/bot.py";
}

inline QList<qint64> findBotPids() {
    QList<qint64> pids;
    const QString script = QFileInfo(botScriptPath()).canonicalFilePath();
    const QString scriptFallback = QDir::cleanPath(botScriptPath());
    const qint64 selfPid = QCoreApplication::applicationPid();
    const QDir procDir("/proc");
    const QStringList entries = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& entry : entries) {
        bool ok = false;
        const qint64 pid = entry.toLongLong(&ok);
        if (!ok || pid <= 0 || pid == selfPid) continue;

        QFile cmdFile("/proc/" + entry + "/cmdline");
        if (!cmdFile.open(QIODevice::ReadOnly)) continue;
        const QList<QByteArray> rawArgs = cmdFile.readAll().split('\0');
        cmdFile.close();
        QStringList args;
        for (const QByteArray& a : rawArgs) {
            if (!a.isEmpty()) args.append(QString::fromLocal8Bit(a));
        }
        if (args.isEmpty()) continue;

        bool isPython = false;
        for (const QString& a : args) {
            if (a.contains("python", Qt::CaseInsensitive)) {
                isPython = true;
                break;
            }
        }
        if (!isPython) continue;

        const QString cwd = QFile::symLinkTarget("/proc/" + entry + "/cwd");
        bool matches = false;
        for (const QString& a : args) {
            if (!a.endsWith("bot.py", Qt::CaseSensitive)) continue;
            QString candidate = QFileInfo(a).isAbsolute()
                ? QDir::cleanPath(a)
                : QDir::cleanPath(QDir(cwd).absoluteFilePath(a));
            const QString canonical = QFileInfo(candidate).canonicalFilePath();
            if ((!script.isEmpty() && canonical == script)
                || candidate == scriptFallback) {
                matches = true;
                break;
            }
        }
        if (matches) pids.append(pid);
    }
    return pids;
}

inline bool isBotRunning() {
    return !findBotPids().isEmpty();
}

inline int stopBots(int graceMs = 1500) {
    const QList<qint64> pids = findBotPids();
    for (qint64 pid : pids) {
        ::kill(static_cast<pid_t>(pid), SIGTERM);
    }
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < graceMs && isBotRunning()) {
        QThread::msleep(50);
    }
    const QList<qint64> remaining = findBotPids();
    for (qint64 pid : remaining) {
        ::kill(static_cast<pid_t>(pid), SIGKILL);
    }
    return pids.size();
}

} // namespace RayaDiscord
