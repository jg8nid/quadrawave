#include "main_window.hpp"
#include "ui_language.hpp"
#include <QApplication>
#include <QSettings>
#include <QTranslator>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("Quadrawave"));
    QApplication::setApplicationName(QStringLiteral("Quadrawave"));
    QApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QSettings settings;
    QTranslator translator;
    if (qw::loadUiTranslation(translator, qw::readUiLanguage(settings), qw::translationsDirectory()))
        app.installTranslator(&translator);

    qw::MainWindow window;
    window.show();
    return app.exec();
}
