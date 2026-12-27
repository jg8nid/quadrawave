// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "ui_language.hpp"
#include <QApplication>
#include <QSettings>
#include <QTranslator>
#include <QProcess>
#include <QMessageBox>
#include <QIcon>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("Quadrawave"));
    QApplication::setApplicationName(QStringLiteral("Quadrawave"));
    QApplication::setApplicationVersion(QStringLiteral(QUADRAWAVE_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("quadrawave"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/quadrawave.png")));
    QSettings settings;
    QTranslator translator;
    if (qw::loadUiTranslation(translator, qw::readUiLanguage(settings), qw::translationsDirectory()))
        app.installTranslator(&translator);

    constexpr int restartCode=42;
    int result;
    {
        qw::MainWindow window;
        QObject::connect(&window,&qw::MainWindow::restartRequested,&app,[&app] { app.exit(restartCode); });
        window.show();
        result=app.exec();
    }
    if(result==restartCode) {
        if(QProcess::startDetached(QCoreApplication::applicationFilePath(),QCoreApplication::arguments().mid(1))) return 0;
        QMessageBox::critical(nullptr,QCoreApplication::translate("main","Restart failed"),
            QCoreApplication::translate("main","Could not restart Quadrawave. Please start it manually."));
        return 1;
    }
    return result;
}
