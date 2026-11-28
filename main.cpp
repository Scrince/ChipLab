#include "mainwindow.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include "pack.hpp"

namespace {
void configureParser(QCommandLineParser& parser) {
    parser.setApplicationDescription(QStringLiteral("Standalone Chip's Challenge level-pack editor"));
    parser.addHelpOption(); parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("pack"), QStringLiteral("Pack to open in ChipLab."));
}
}

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("ChipLab"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QCommandLineParser parser; configureParser(parser); parser.process(app);
    MainWindow window;
    const auto args = parser.positionalArguments();
    if (!args.isEmpty()) window.openPack(args.first());
    window.show();
    return app.exec();
}
