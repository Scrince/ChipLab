#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include <stdexcept>

namespace chiplab {
constexpr int kCells = 32 * 32;

struct OptionalField {
    quint8 id{};
    QByteArray raw;
};

struct Level {
    quint16 number{1};
    quint16 timeLimit{};
    quint16 chipsRequired{};
    quint16 mapDetail{};
    QVector<quint8> top = QVector<quint8>(kCells, 0);
    QVector<quint8> bottom = QVector<quint8>(kCells, 0);
    QVector<OptionalField> fields;
    QString title{QStringLiteral("Untitled")};
    QString hint;
    QString password;
};

struct Diagnostic {
    enum class Kind { StructuralError, GameplayAdvisory, Information } kind{Kind::Information};
    QString message;
    int levelIndex{-1};
    int cell{-1};
};

class PackError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

QVector<Level> loadPack(const QString& filePath);
void savePack(const QString& filePath, const QVector<Level>& levels);
QVector<Diagnostic> diagnose(const QVector<Level>& levels);
}
