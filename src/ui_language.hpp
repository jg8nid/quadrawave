// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QStringList>

class QSettings;
class QTranslator;

namespace qw {
QString translateBackendMessage(const QString& message);
QString translationsDirectory();
QString readUiLanguage(QSettings& settings);
bool writeUiLanguage(QSettings& settings, const QString& language);
QStringList catalogLanguages(const QString& directory);
QString languageDisplayName(const QString& language);
// "system" follows the OS UI language; "en" always uses the source text.
bool loadUiTranslation(QTranslator& translator, const QString& language, const QString& directory);
}
