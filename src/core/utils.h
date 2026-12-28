#pragma once

#include <QString>
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>

namespace Utils {

// Get base directory for persic_prime data
QString baseDir();

// Get persona path
QString personaPath();

// Format timestamp
QString timestamp();

// Format time only (HH:MM)
QString timeOnly();

// One-line truncation (like Rust's one_line)
QString toOneLine(const QString& text, int max_len = 120);

// Read file to string
QString readFile(const QString& path);

// Write string to file (creates parent dirs)
bool writeFile(const QString& path, const QString& content);

// Append to file
bool appendFile(const QString& path, const QString& content);

// Check if file exists
bool fileExists(const QString& path);

// Get home directory
QString homeDir();

// Run command and get output
QString runCommand(const QString& cmd, int timeout_ms = 30000);

// Check if command exists
bool commandExists(const QString& cmd);

// Collect system error diagnostics (failed units, journal, dmesg, disk, memory)
QString systemDiagnostics();

// Get version of Chrome/Chromium
QString getChromeVersion();

// Get version of chromedriver
QString getChromeDriverVersion();

}
