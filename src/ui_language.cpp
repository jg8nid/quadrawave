// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui_language.hpp"
#include "backend_error_messages.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSettings>
#include <QTranslator>

namespace qw {
namespace {
const auto settingKey = QStringLiteral("ui/language");
const auto systemLanguage = QStringLiteral("system");
const auto english = QStringLiteral("en");
bool validCatalogLanguage(const QString& code) {
    static const QRegularExpression pattern(QStringLiteral("^[a-z]{2,3}(?:_[A-Za-z0-9]+)*$"));
    return pattern.match(code).hasMatch();
}
bool validLanguage(const QString& language) {
    return language == systemLanguage || validCatalogLanguage(language);
}
}

QString translateBackendMessage(const QString& message) {
    // Only translate application-owned text. Driver and OS details remain intact.
    if (message.contains(QLatin1Char('\n'))) {
        auto lines = message.split(QLatin1Char('\n'));
        for (auto& line : lines) line = translateBackendMessage(line);
        return lines.join(QLatin1Char('\n'));
    }
    for (const auto* source : backendErrorSources) {
        const auto original = QString::fromUtf8(source);
        if (message == original)
            return QCoreApplication::translate("BackendErrors", source);
    }
    const auto separator = message.indexOf(QStringLiteral(": "));
    if (separator >= 0) {
        const auto prefix = message.left(separator);
        for (const auto* source : backendErrorSources) {
            if (prefix == QString::fromUtf8(source))
                return QCoreApplication::translate("BackendErrors", source)
                    + QStringLiteral(": ") + translateBackendMessage(message.mid(separator + 2));
        }
    }
    return message;
}

QString translationsDirectory() {
    const QDir executable(QCoreApplication::applicationDirPath());
#ifdef Q_OS_LINUX
    const auto installed=executable.filePath(QStringLiteral("../share/quadrawave/translations"));
    if(QDir(installed).exists()) return installed;
#endif
    return executable.filePath(QStringLiteral("translations"));
}

QString readUiLanguage(QSettings& settings) {
    const auto stored = settings.value(settingKey, systemLanguage).toString();
    return validLanguage(stored) ? stored : systemLanguage;
}

bool writeUiLanguage(QSettings& settings, const QString& language) {
    if (!validLanguage(language)) return false;
    settings.setValue(settingKey, language);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QStringList catalogLanguages(const QString& directory) {
    const auto files = QDir(directory).entryList({QStringLiteral("quadrawave_*.qm")}, QDir::Files | QDir::Readable, QDir::Name);
    QStringList languages;
    const auto prefix = QStringLiteral("quadrawave_");
    const auto suffix = QStringLiteral(".qm");
    for (const auto& file : files) {
        const auto language = file.mid(prefix.size(), file.size() - prefix.size() - suffix.size());
        if (language != english && validCatalogLanguage(language)) languages.append(language);
    }
    languages.removeDuplicates();
    return languages;
}

QString languageDisplayName(const QString& language) {
    const QLocale locale(language);
    if (locale.language() == QLocale::C || locale.nativeLanguageName().isEmpty()) return language;
    const auto name = locale.nativeLanguageName();
    // Keep region/script variants distinguishable in the menu.
    return language.contains(QLatin1Char('_')) ? name + QStringLiteral(" (") + language + QLatin1Char(')') : name;
}

bool loadUiTranslation(QTranslator& translator, const QString& language, const QString& directory) {
    if (language == english) return false;
    if (language == systemLanguage)
        return translator.load(QLocale::system(), QStringLiteral("quadrawave"), QStringLiteral("_"), directory);
    if (!validCatalogLanguage(language)) return false;
    const auto path = QDir(directory).filePath(QStringLiteral("quadrawave_") + language + QStringLiteral(".qm"));
    // An explicit choice means this catalog, not an unrelated fallback.
    if (!QFileInfo(path).isFile()) return false;
    return translator.load(path);
}
}
