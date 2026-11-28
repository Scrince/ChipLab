#include "pack.hpp"

#include <QCoreApplication>
#include <QTextStream>

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("chiplab-diagnose"));
    QTextStream out(stdout);
    QTextStream err(stderr);
    const auto arguments = app.arguments();
    if (arguments.size() != 2 || arguments[1] == QStringLiteral("--help") || arguments[1] == QStringLiteral("-h")) {
        err << "Usage: chiplab-diagnose <level-pack.dat>\n";
        return arguments.size() == 2 ? 0 : 2;
    }
    try {
        const auto levels = chiplab::loadPack(arguments[1]);
        out << "Parsed " << levels.size() << " levels.\n";
        for (const auto& item : chiplab::diagnose(levels)) {
            const char* label = item.kind == chiplab::Diagnostic::Kind::StructuralError ? "STRUCTURAL ERROR"
                : item.kind == chiplab::Diagnostic::Kind::GameplayAdvisory ? "GAMEPLAY ADVISORY" : "INFO";
            out << label << ": " << item.message << '\n';
        }
        return 0;
    } catch (const std::exception& error) {
        err << "ERROR: " << error.what() << '\n';
        return 1;
    }
}
