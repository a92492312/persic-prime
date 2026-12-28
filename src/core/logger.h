#pragma once
#include <QDir>
#include <QDateTime>
#include <QString>
#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <execinfo.h>
#include <unistd.h>

namespace PersicLogger {
inline FILE* logFile = nullptr;
inline QString logDir;

inline void writeLine(const char* level, const QString& msg) {
    QString ts = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QByteArray line = QString("[%1] [%2] %3\n").arg(ts, level, msg).toUtf8();
    if (logFile) { fwrite(line.constData(), 1, line.size(), logFile); fflush(logFile); }
    fwrite(line.constData(), 1, line.size(), stderr);
}

inline void qtHandler(QtMsgType type, const QMessageLogContext&, const QString& msg) {
    const char* lvl = "INFO";
    if (type == QtWarningMsg) lvl = "WARN";
    else if (type == QtCriticalMsg) lvl = "CRIT";
    else if (type == QtFatalMsg) lvl = "FATAL";
    writeLine(lvl, msg);
}

inline void crashHandler(int sig) {
    void* array[40];
    int size = backtrace(array, 40);
    QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    QString path = logDir + "/crash_" + ts + ".log";
    FILE* cf = fopen(path.toLocal8Bit().constData(), "w");
    if (cf) {
        fprintf(cf, "=== PERSIC PRIME CRASH REPORT ===\nSignal: %d\nTime: %s\n\nBacktrace:\n",
                sig, qPrintable(ts));
        fflush(cf);
        backtrace_symbols_fd(array, size, fileno(cf));
        fclose(cf);
    }
    writeLine("CRASH", QString("Signal %1 caught! Report saved: %2").arg(sig).arg(path));
    if (logFile) fclose(logFile);
    _exit(128 + sig);
}

inline void init() {
    logDir = QDir::homePath() + "/Проекты/raya_prime_dev/logs";
    QDir().mkpath(logDir);
    logFile = fopen((logDir + "/persic_prime.log").toLocal8Bit().constData(), "a");
    qInstallMessageHandler(qtHandler);
    signal(SIGSEGV, crashHandler);
    signal(SIGABRT, crashHandler);
    signal(SIGFPE,  crashHandler);
    signal(SIGILL,  crashHandler);
    writeLine("BOOT", "Logger & CrashReporter initialized.");
}
}
