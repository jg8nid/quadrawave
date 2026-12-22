#include "main_window.hpp"
#include <QApplication>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Quadrawave"));
    QApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    qw::MainWindow window;
    window.show();
    return app.exec();
}
