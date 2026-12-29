// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "ui_language.hpp"
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>

namespace qw {
void MainWindow::setupLanguageMenu() {
    QSettings startupSettings;
    const auto initial = readUiLanguage(startupSettings);
    auto* menu = menuBar()->addMenu(tr("&Language"));
    menu->setObjectName(QStringLiteral("languageMenu"));
    auto* group = new QActionGroup(menu);
    group->setExclusive(true);
    const auto addLanguage = [&](const QString& code, const QString& name) {
        auto* action = menu->addAction(name);
        action->setObjectName(QStringLiteral("language:") + code);
        action->setData(code);
        action->setCheckable(true);
        group->addAction(action);
        action->setChecked(initial == code);
        return action;
    };
    addLanguage(QStringLiteral("system"), tr("System default"));
    addLanguage(QStringLiteral("en"), QStringLiteral("English"));
    const auto catalogs = catalogLanguages(translationsDirectory());
    if (!catalogs.isEmpty()) menu->addSeparator();
    for (const auto& code : catalogs) addLanguage(code, languageDisplayName(code));
    if (initial != QStringLiteral("system") && initial != QStringLiteral("en") && !catalogs.contains(initial)) {
        auto* missing = addLanguage(initial, tr("%1 (catalog unavailable; English fallback)").arg(initial));
        missing->setEnabled(false);
    }
    connect(group, &QActionGroup::triggered, this, [this, group, initial, selected = initial](QAction* action) mutable {
        const auto next = action->data().toString();
        if (next == selected) return;
        QSettings settings;
        if (!writeUiLanguage(settings, next)) {
            for (auto* option : group->actions())
                if (option->data().toString() == selected) option->setChecked(true);
            QMessageBox::warning(this, tr("Language"), tr("Could not save the display language preference."));
            return;
        }
        selected = next;
        const bool restored = next == initial;
        auto* notice = new QMessageBox(restored?QMessageBox::Information:QMessageBox::Question,
            restored ? tr("Language") : tr("Restart required"),
            restored ? tr("The original language preference has been restored. No restart is needed.")
                     : tr("Restart Quadrawave now to change the display language? Active demodulation and recording will stop."),
            restored?QMessageBox::Ok:QMessageBox::StandardButtons(QMessageBox::Yes | QMessageBox::No), this);
        if(!restored) {
            notice->setDefaultButton(QMessageBox::Yes);
            notice->button(QMessageBox::Yes)->setText(tr("Restart now"));
            notice->button(QMessageBox::No)->setText(tr("Later"));
            connect(notice,&QMessageBox::finished,this,[this](int result) {
                if(result==QMessageBox::Yes) emit restartRequested();
            });
        }
        notice->setObjectName(QStringLiteral("languageNotice"));
        notice->setAttribute(Qt::WA_DeleteOnClose);
        notice->open();
    });
}

} // namespace qw
