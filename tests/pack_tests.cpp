#include "pack.hpp"
#include "tilecatalog.hpp"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class PackTests final : public QObject {
    Q_OBJECT
private slots:
    void catalogHasEveryClassicTileId() {
        QCOMPARE(chiplab::tileCatalog().size(), 0x70);
        QCOMPARE(chiplab::tileInfo(0).name, QStringLiteral("Floor"));
        QCOMPARE(chiplab::tileInfo(0x40).name, QStringLiteral("Bug north"));
        QCOMPARE(chiplab::tileInfo(0x6F).name, QStringLiteral("Chip east"));
        QCOMPARE(chiplab::tileInfo(0x70).group, QStringLiteral("Unknown"));
    }

    void roundTripPreservesMapAndUnknownFields() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        chiplab::Level level;
        level.number = 1; level.title = QStringLiteral("Round trip"); level.timeLimit = 42;
        level.chipsRequired = 3; level.top.fill(0x1f); level.bottom.fill(1);
        level.fields.push_back({42, QByteArray("keep")});
        const auto path = directory.filePath(QStringLiteral("test.dat"));
        chiplab::savePack(path, {level});
        const auto loaded = chiplab::loadPack(path);
        QCOMPARE(loaded.size(), 1);
        QCOMPARE(loaded[0].title, level.title);
        QCOMPARE(loaded[0].timeLimit, level.timeLimit);
        QCOMPARE(loaded[0].chipsRequired, level.chipsRequired);
        QCOMPARE(loaded[0].top, level.top);
        QCOMPARE(loaded[0].bottom, level.bottom);
        QVERIFY(std::any_of(loaded[0].fields.begin(), loaded[0].fields.end(), [](const auto& f) {
            return f.id == 42 && f.raw == QByteArray("keep");
        }));
    }

    void textMetadataUsesWindows1252OnEveryPlatform() {
        QTemporaryDir directory;
        chiplab::Level level;
        level.title = QStringLiteral("Caf\u00e9 \u20ac \u201c\u2014");
        level.hint = QStringLiteral("\u0152uvre \u2013 test");
        level.password = QStringLiteral("P\u00e4ss");
        level.fields.push_back({6, {}});
        const auto path = directory.filePath(QStringLiteral("cp1252.dat"));
        chiplab::savePack(path, {level});
        const auto loaded = chiplab::loadPack(path);
        QCOMPARE(loaded[0].title, level.title);
        QCOMPARE(loaded[0].hint, level.hint);
        QCOMPARE(loaded[0].password, level.password);
        const auto titleField = std::find_if(loaded[0].fields.cbegin(), loaded[0].fields.cend(), [](const auto& field) { return field.id == 3; });
        QVERIFY(titleField != loaded[0].fields.cend());
        QCOMPARE(titleField->raw, QByteArray::fromHex("436166e9208020939700"));
        QVERIFY(std::any_of(loaded[0].fields.cbegin(), loaded[0].fields.cend(), [](const auto& field) { return field.id == 6; }));
        QVERIFY(std::none_of(loaded[0].fields.cbegin(), loaded[0].fields.cend(), [](const auto& field) { return field.id == 8; }));
    }

    void rejectsMetadataOutsideWindows1252() {
        QTemporaryDir directory;
        chiplab::Level level;
        level.title = QStringLiteral("Snowman \u2603");
        const auto report = chiplab::diagnose({level});
        QVERIFY(std::any_of(report.begin(), report.end(), [](const auto& diagnostic) {
            return diagnostic.kind == chiplab::Diagnostic::Kind::StructuralError && diagnostic.message.contains("Windows-1252");
        }));
        QVERIFY_THROWS_EXCEPTION(chiplab::PackError, chiplab::savePack(directory.filePath(QStringLiteral("invalid.dat")), {level}));
    }

    void reportsInvalidSignature() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("bad.dat"));
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("xx"); file.close();
        QVERIFY_THROWS_EXCEPTION(chiplab::PackError, chiplab::loadPack(path));
    }

    void diagnosesNumberGapsAndUnknownFields() {
        chiplab::Level level; level.number = 4; level.fields.push_back({99, QByteArray("unknown")});
        const auto diagnostics = chiplab::diagnose({level});
        QVERIFY(std::any_of(diagnostics.begin(), diagnostics.end(), [](const auto& d) { return d.message.contains("expected 1"); }));
        QVERIFY(std::any_of(diagnostics.begin(), diagnostics.end(), [](const auto& d) { return d.message.contains("will be preserved"); }));
    }

    void diagnosesSpecialFieldsAndProvidesMapLocations() {
        chiplab::Level level;
        level.number = 1;
        level.top[2 * 32 + 3] = 0x00;
        QByteArray trapLink;
        auto word = [&trapLink](quint16 value) { trapLink.append(static_cast<char>(value & 0xff)); trapLink.append(static_cast<char>(value >> 8)); };
        word(3); word(2); word(7); word(9); word(1);
        level.fields.push_back({4, trapLink});
        QByteArray creatureStart; creatureStart.append(char(4)); creatureStart.append(char(5));
        level.fields.push_back({10, creatureStart});
        const auto report = chiplab::diagnose({level});
        QVERIFY(std::any_of(report.begin(), report.end(), [](const auto& d) {
            return d.kind == chiplab::Diagnostic::Kind::GameplayAdvisory && d.cell == 2 * 32 + 3 && d.message.contains("matching button", Qt::CaseInsensitive);
        }));
        QVERIFY(std::any_of(report.begin(), report.end(), [](const auto& d) {
            return d.kind == chiplab::Diagnostic::Kind::GameplayAdvisory && d.cell == 5 * 32 + 4 && d.message.contains("registers a creature", Qt::CaseInsensitive);
        }));
    }

    void roundTripsDocumentedSpecialFields() {
        QTemporaryDir directory;
        chiplab::Level level;
        level.fields = {{4, QByteArray::fromHex("03000200070009000100")},
                        {5, QByteArray::fromHex("0400050006000700")},
                        {10, QByteArray::fromHex("08000900")}};
        const auto path = directory.filePath(QStringLiteral("special.dat"));
        chiplab::savePack(path, {level});
        const auto loaded = chiplab::loadPack(path);
        for (const auto& expected : level.fields) {
            QVERIFY(std::any_of(loaded[0].fields.begin(), loaded[0].fields.end(), [&expected](const auto& actual) {
                return actual.id == expected.id && actual.raw == expected.raw;
            }));
        }
    }

    void mapDetailDoesNotChangeClassicRulesDiagnostics() {
        chiplab::Level level; level.mapDetail = 1;
        const auto report = chiplab::diagnose({level});
        QVERIFY(std::any_of(report.begin(), report.end(), [](const auto& d) {
            return d.kind == chiplab::Diagnostic::Kind::GameplayAdvisory && d.message.contains("Chip start");
        }));
    }

    void opensAndRoundTripsRepositoryCclp2() {
        const auto fixture = QDir(QCoreApplication::applicationDirPath()).filePath(
            QStringLiteral("../../../reference/CCLP2/CCLP2.dat"));
        const auto levels = chiplab::loadPack(QDir::cleanPath(fixture));
        QCOMPARE(levels.size(), 149);
        QTemporaryDir directory;
        const auto saved = directory.filePath(QStringLiteral("copy.dat"));
        chiplab::savePack(saved, levels);
        const auto reparsed = chiplab::loadPack(saved);
        QCOMPARE(reparsed.size(), levels.size());
        QCOMPARE(reparsed.first().title, levels.first().title);
        QCOMPARE(reparsed.last().top, levels.last().top);
        QCOMPARE(reparsed.last().bottom, levels.last().bottom);
    }

    void editsLegacyXorPasswordFieldInPlace() {
        QTemporaryDir directory;
        chiplab::Level level; level.password = QStringLiteral("CHIP");
        QByteArray encoded("CHIP\0", 5);
        for (int i = 0; i < 4; ++i) encoded[i] = static_cast<char>(static_cast<quint8>(encoded[i]) ^ 0x99);
        level.fields.push_back({6, encoded});
        const auto path = directory.filePath(QStringLiteral("password.dat"));
        chiplab::savePack(path, {level});
        auto loaded = chiplab::loadPack(path);
        loaded[0].password = QStringLiteral("EDIT");
        chiplab::savePack(path, loaded);
        loaded = chiplab::loadPack(path);
        QCOMPARE(loaded[0].password, QStringLiteral("EDIT"));
        QVERIFY(std::any_of(loaded[0].fields.begin(), loaded[0].fields.end(), [](const auto& f) { return f.id == 6; }));
        QVERIFY(std::none_of(loaded[0].fields.begin(), loaded[0].fields.end(), [](const auto& f) { return f.id == 8; }));
    }
};

QTEST_GUILESS_MAIN(PackTests)
#include "pack_tests.moc"
