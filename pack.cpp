#include "pack.hpp"

#include <QFile>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <array>
#include <utility>
#include <stdexcept>

namespace chiplab {
namespace {
class Reader {
public:
    explicit Reader(QByteArray bytes) : m_bytes(std::move(bytes)) {}
    qsizetype remaining() const { return m_bytes.size() - m_pos; }
    quint8 byte(const QString& what) {
        require(1, what);
        return static_cast<quint8>(m_bytes.at(m_pos++));
    }
    quint16 word(const QString& what) {
        const quint16 low = byte(what), high = byte(what);
        return static_cast<quint16>(low | (high << 8));
    }
    QByteArray bytes(qsizetype size, const QString& what) {
        require(size, what);
        auto value = m_bytes.mid(m_pos, size);
        m_pos += size;
        return value;
    }
    qsizetype position() const { return m_pos; }
private:
    void require(qsizetype count, const QString& what) const {
        if (count < 0 || count > remaining())
            throw PackError(QStringLiteral("Truncated %1 at byte %2 (need %3, have %4)")
                .arg(what).arg(m_pos).arg(count).arg(remaining()).toStdString());
    }
    QByteArray m_bytes;
    qsizetype m_pos{};
};

QVector<quint8> decodeLayer(const QByteArray& encoded, const QString& what) {
    QVector<quint8> result;
    result.reserve(kCells);
    qsizetype input = 0;
    while (input < encoded.size()) {
        quint8 tile = static_cast<quint8>(encoded.at(input++));
        int count = 1;
        if (tile == 0xFF) {
            if (input + 2 > encoded.size())
                throw PackError(QStringLiteral("Incomplete RLE run in %1").arg(what).toStdString());
            count = static_cast<quint8>(encoded.at(input++));
            if (count == 0) count = 256;
            tile = static_cast<quint8>(encoded.at(input++));
        }
        if (result.size() + count > kCells)
            throw PackError(QStringLiteral("%1 expands beyond 1024 tiles").arg(what).toStdString());
        for (int i = 0; i < count; ++i) result.push_back(tile);
    }
    if (result.size() != kCells)
        throw PackError(QStringLiteral("%1 expands to %2 tiles; expected 1024")
            .arg(what).arg(result.size()).toStdString());
    return result;
}

constexpr std::array<quint16, 32> kWindows1252High{
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};

QString decodeText(const QByteArray& raw) {
    const qsizetype length = raw.indexOf('\0') < 0 ? raw.size() : raw.indexOf('\0');
    QString text;
    text.reserve(length);
    for (qsizetype i = 0; i < length; ++i) {
        const quint8 byte = static_cast<quint8>(raw.at(i));
        const quint16 codepoint = byte >= 0x80 && byte <= 0x9f
            ? kWindows1252High[byte - 0x80] : byte;
        text.append(QChar(codepoint));
    }
    return text;
}

QByteArray encodeWindows1252(const QString& text) {
    QByteArray bytes;
    const auto codepoints = text.toUcs4();
    bytes.reserve(codepoints.size());
    for (const uint codepoint : codepoints) {
        if (codepoint == 0) throw PackError("Text metadata cannot contain NUL bytes");
        if (codepoint <= 0x7f || (codepoint >= 0xa0 && codepoint <= 0xff)) {
            bytes.append(static_cast<char>(codepoint));
            continue;
        }
        int encoded = -1;
        for (std::size_t i = 0; i < kWindows1252High.size(); ++i) {
            if (kWindows1252High[i] == codepoint) {
                encoded = static_cast<int>(i) + 0x80;
                break;
            }
        }
        if (encoded < 0)
            throw PackError("Text metadata contains a character not representable in Windows-1252");
        bytes.append(static_cast<char>(encoded));
    }
    return bytes;
}

void putWord(QByteArray& out, quint16 value) {
    out.append(static_cast<char>(value & 0xff));
    out.append(static_cast<char>((value >> 8) & 0xff));
}

QByteArray encodeLayer(const QVector<quint8>& layer) {
    if (layer.size() != kCells)
        throw PackError("Each layer must contain exactly 1024 tile IDs");
    QByteArray out;
    for (qsizetype i = 0; i < layer.size();) {
        const quint8 tile = layer.at(i);
        qsizetype end = i + 1;
        while (end < layer.size() && layer.at(end) == tile && end - i < 256) ++end;
        const qsizetype count = end - i;
        if (count >= 3 || tile == 0xff) {
            out.append(static_cast<char>(0xff));
            out.append(static_cast<char>(count == 256 ? 0 : count));
            out.append(static_cast<char>(tile));
        } else {
            for (qsizetype n = 0; n < count; ++n) out.append(static_cast<char>(tile));
        }
        i = end;
    }
    return out;
}

QByteArray encodeText(const QString& text) {
    auto bytes = encodeWindows1252(text);
    bytes.append('\0');
    return bytes;
}

QByteArray encodeFields(const Level& level) {
    auto plainPassword = encodeText(level.password);
    auto encryptedPassword = plainPassword;
    for (auto& byte : encryptedPassword) {
        if (!byte) break;
        byte = static_cast<char>(static_cast<quint8>(byte) ^ 0x99);
    }
    std::array<QByteArray, 6> values{
        QByteArray(2, '\0'), QByteArray(2, '\0'), encodeText(level.title),
        encryptedPassword, encodeText(level.hint), plainPassword};
    values[0][0] = static_cast<char>(level.timeLimit & 0xff);
    values[0][1] = static_cast<char>(level.timeLimit >> 8);
    values[1][0] = static_cast<char>(level.chipsRequired & 0xff);
    values[1][1] = static_cast<char>(level.chipsRequired >> 8);
    const std::array<quint8, 6> ids{1, 2, 3, 6, 7, 8};
    QByteArray out;
    QSet<quint8> seen;
    for (const auto& field : level.fields) {
        const auto found = std::find(ids.begin(), ids.end(), field.id);
        const int id = found == ids.end() ? -1 : static_cast<int>(found - ids.begin());
        const QByteArray raw = id >= 0 ? values[static_cast<std::size_t>(id)] : field.raw;
        if (id >= 0 && seen.contains(field.id)) continue;
        if (raw.size() > 255) throw PackError("Optional field exceeds its one-byte length limit");
        out.append(static_cast<char>(field.id));
        out.append(static_cast<char>(raw.size()));
        out.append(raw);
        if (id >= 0) seen.insert(field.id);
    }
    for (std::size_t i = 0; i < 5; ++i) {
        if (seen.contains(ids[i])) continue;
        const auto& raw = values[i];
        if (raw.size() > 255) throw PackError("Optional field exceeds its one-byte length limit");
        out.append(static_cast<char>(ids[i]));
        out.append(static_cast<char>(raw.size()));
        out.append(raw);
    }
    if (!seen.contains(6) && !seen.contains(8)) {
        const auto& raw = values[5];
        out.append(static_cast<char>(8));
        out.append(static_cast<char>(raw.size()));
        out.append(raw);
    }
    if (out.size() > 65535) throw PackError("Optional fields exceed the format size limit");
    return out;
}
}

QVector<Level> loadPack(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        throw PackError(QStringLiteral("Cannot open %1: %2").arg(filePath, file.errorString()).toStdString());
    Reader input(file.readAll());
    if (input.word("level pack signature") != 0xaaac) throw PackError("Unrecognized level-pack signature");
    const auto version = input.word("level pack version");
    if (version != 2) throw PackError(QStringLiteral("Unsupported level-pack version %1 (expected 2)").arg(version).toStdString());
    const auto count = input.word("level count");
    if (count == 0) throw PackError("Level pack contains no levels");
    QVector<Level> levels;
    levels.reserve(count);
    for (quint16 i = 0; i < count; ++i) {
        const auto size = input.word(QStringLiteral("level %1 chunk length").arg(i + 1));
        Reader chunk(input.bytes(size, QStringLiteral("level %1 chunk").arg(i + 1)));
        Level level;
        level.number = chunk.word("level number");
        level.timeLimit = chunk.word("time limit");
        level.chipsRequired = chunk.word("chip requirement");
        level.mapDetail = chunk.word("map detail");
        if (level.mapDetail > 1) throw PackError(QStringLiteral("Unsupported map detail %1 in level %2").arg(level.mapDetail).arg(level.number).toStdString());
        const auto topLength = chunk.word("top layer length");
        level.top = decodeLayer(chunk.bytes(topLength, "top layer"), QStringLiteral("level %1 top layer").arg(level.number));
        const auto bottomLength = chunk.word("bottom layer length");
        level.bottom = decodeLayer(chunk.bytes(bottomLength, "bottom layer"), QStringLiteral("level %1 bottom layer").arg(level.number));
        const auto fieldsLength = chunk.word("optional fields length");
        Reader fields(chunk.bytes(fieldsLength, "optional fields"));
        if (chunk.remaining()) throw PackError(QStringLiteral("Unexpected trailing data in level %1").arg(level.number).toStdString());
        while (fields.remaining()) {
            if (fields.remaining() < 2) throw PackError(QStringLiteral("Truncated optional-field header in level %1").arg(level.number).toStdString());
            OptionalField value;
            value.id = fields.byte("optional-field ID");
            const auto fieldSize = fields.byte("optional-field length");
            value.raw = fields.bytes(fieldSize, QStringLiteral("optional field %1").arg(value.id));
            if ((value.id == 1 || value.id == 2) && value.raw.size() < 2)
                throw PackError(QStringLiteral("Metadata field %1 is shorter than a word in level %2").arg(value.id).arg(level.number).toStdString());
            if (value.id == 1) level.timeLimit = static_cast<quint8>(value.raw[0]) | (static_cast<quint8>(value.raw[1]) << 8);
            else if (value.id == 2) level.chipsRequired = static_cast<quint8>(value.raw[0]) | (static_cast<quint8>(value.raw[1]) << 8);
            else if (value.id == 3) level.title = decodeText(value.raw);
            else if (value.id == 7) level.hint = decodeText(value.raw);
            else if (value.id == 8) level.password = decodeText(value.raw);
            else if (value.id == 6) {
                auto decoded = value.raw;
                for (auto& byte : decoded) { if (!byte) break; byte = static_cast<char>(static_cast<quint8>(byte) ^ 0x99); }
                level.password = decodeText(decoded);
            }
            level.fields.push_back(std::move(value));
        }
        levels.push_back(std::move(level));
    }
    if (input.remaining()) throw PackError("Unexpected trailing data after final level");
    return levels;
}

void savePack(const QString& filePath, const QVector<Level>& levels) {
    if (levels.isEmpty()) throw PackError("A pack must contain at least one level");
    if (levels.size() > 65535) throw PackError("Pack has too many levels");
    QByteArray out;
    putWord(out, 0xaaac); putWord(out, 2); putWord(out, static_cast<quint16>(levels.size()));
    for (const auto& level : levels) {
        if (level.mapDetail > 1) throw PackError(QStringLiteral("Unsupported map detail in level %1").arg(level.number).toStdString());
        const auto top = encodeLayer(level.top), bottom = encodeLayer(level.bottom), fields = encodeFields(level);
        QByteArray chunk;
        putWord(chunk, level.number); putWord(chunk, level.timeLimit); putWord(chunk, level.chipsRequired); putWord(chunk, level.mapDetail);
        putWord(chunk, static_cast<quint16>(top.size())); chunk.append(top);
        putWord(chunk, static_cast<quint16>(bottom.size())); chunk.append(bottom);
        putWord(chunk, static_cast<quint16>(fields.size())); chunk.append(fields);
        if (chunk.size() > 65535) throw PackError("Level chunk exceeds the format size limit");
        putWord(out, static_cast<quint16>(chunk.size())); out.append(chunk);
    }
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly) || file.write(out) != out.size() || !file.commit())
        throw PackError(QStringLiteral("Cannot save %1: %2").arg(filePath, file.errorString()).toStdString());
}

QVector<Diagnostic> diagnose(const QVector<Level>& levels) {
    QVector<Diagnostic> report;
    if (levels.isEmpty()) return {{Diagnostic::Kind::StructuralError, "Pack contains no levels.", -1, -1}};
    QSet<quint16> seen;
    QSet<int> optionalIds;
    for (qsizetype i = 0; i < levels.size(); ++i) {
        const auto& level = levels.at(i);
        if (seen.contains(level.number)) report.push_back({Diagnostic::Kind::StructuralError, QStringLiteral("Level %1: duplicate level number %2.").arg(i + 1).arg(level.number), static_cast<int>(i)});
        seen.insert(level.number);
        if (level.number != i + 1) report.push_back({Diagnostic::Kind::StructuralError, QStringLiteral("Position %1 contains level number %2; expected %3.").arg(i + 1).arg(level.number).arg(i + 1), static_cast<int>(i)});
        if (level.mapDetail > 1) report.push_back({Diagnostic::Kind::StructuralError, QStringLiteral("Level %1 uses unsupported map detail value %2.").arg(level.number).arg(level.mapDetail)});
        if (level.title.trimmed().isEmpty()) report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 has an empty title.").arg(i + 1)});
        const auto validateText = [&](const QString& value, const QString& name) {
            try {
                if (encodeText(value).size() > 255)
                    report.push_back({Diagnostic::Kind::StructuralError, QStringLiteral("Level %1 %2 exceeds the format's one-byte optional-field length when encoded in Windows-1252.").arg(level.number).arg(name), static_cast<int>(i)});
            } catch (const PackError&) {
                report.push_back({Diagnostic::Kind::StructuralError, QStringLiteral("Level %1 %2 contains NUL or a character that cannot be encoded in Windows-1252.").arg(level.number).arg(name), static_cast<int>(i)});
            }
        };
        validateText(level.title, QStringLiteral("title"));
        validateText(level.hint, QStringLiteral("hint"));
        validateText(level.password, QStringLiteral("password"));
        int chips = 0, exits = 0, players = 0, invalidTiles = 0;
        int firstPlayer = -1;
        for (int cell = 0; cell < kCells; ++cell) {
            const int top = level.top.value(cell, 0xFF), bottom = level.bottom.value(cell, 0xFF);
            chips += top == 0x02; exits += top == 0x15 || top == 0x39 || top == 0x3A || top == 0x3B;
            if (top >= 0x6C && top <= 0x6F) { ++players; if (firstPlayer < 0) firstPlayer = cell; }
            invalidTiles += top > 0x6F; invalidTiles += bottom > 0x6F;
        }
        if (players == 0) report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 has no Chip start tile in its top layer.").arg(level.number), static_cast<int>(i)});
        if (players > 1) report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 has %2 Chip start tiles; the game requires exactly one.").arg(level.number).arg(players), static_cast<int>(i), firstPlayer});
        if (exits == 0) report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 has no exit tile in its top layer.").arg(level.number), static_cast<int>(i)});
        if (chips < level.chipsRequired) report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 requires %2 chips but contains only %3 CHIP tiles.").arg(level.number).arg(level.chipsRequired).arg(chips), static_cast<int>(i)});
        if (invalidTiles) report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 contains %2 tile IDs above the classic MS tile range 0x00–0x6F.").arg(level.number).arg(invalidTiles)});
        for (const auto& field : level.fields) {
            if ((field.id == 1 || field.id == 2) && field.raw.size() != 2)
                report.push_back({Diagnostic::Kind::StructuralError, QStringLiteral("Level %1 optional field %2 should be exactly 2 bytes; found %3.").arg(level.number).arg(field.id).arg(field.raw.size()), static_cast<int>(i)});
            if (field.id == 4 || field.id == 5 || field.id == 10) {
                const int recordSize = field.id == 4 ? 10 : field.id == 5 ? 8 : 2;
                if (field.raw.size() % recordSize != 0) {
                    report.push_back({Diagnostic::Kind::StructuralError, QStringLiteral("Level %1 optional field %2 has %3 bytes; records must be %4 bytes.").arg(level.number).arg(field.id).arg(field.raw.size()).arg(recordSize), static_cast<int>(i)});
                    continue;
                }
                auto wordAt = [&field](int offset) { return static_cast<int>(static_cast<quint8>(field.raw[offset]) | (static_cast<quint8>(field.raw[offset + 1]) << 8)); };
                for (int offset = 0; offset < field.raw.size(); offset += recordSize) {
                    int x = 0, y = 0, expected = -1;
                    if (field.id == 4) { x = wordAt(offset); y = wordAt(offset + 2); expected = 0x27; }
                    else if (field.id == 5) { x = wordAt(offset); y = wordAt(offset + 2); expected = 0x24; }
                    else { x = static_cast<quint8>(field.raw[offset]); y = static_cast<quint8>(field.raw[offset + 1]); }
                    int secondX = -1, secondY = -1;
                    if (field.id == 4) { secondX = wordAt(offset + 4); secondY = wordAt(offset + 6); }
                    if (x >= 32 || y >= 32 || (field.id == 4 && (secondX >= 32 || secondY >= 32)) ||
                        (field.id == 5 && (wordAt(offset + 4) >= 32 || wordAt(offset + 6) >= 32))) {
                        report.push_back({Diagnostic::Kind::StructuralError, QStringLiteral("Level %1 field %2 record has a coordinate outside the 32×32 board.").arg(level.number).arg(field.id), static_cast<int>(i)});
                        continue;
                    }
                    const int cell = y * 32 + x;
                    const auto hasTile = [&level](int at, int tile) { return level.top.value(at) == tile || level.bottom.value(at) == tile; };
                    if (expected >= 0 && !hasTile(cell, expected))
                        report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 field %2 link starts at (%3,%4), which has no matching button in either layer.").arg(level.number).arg(field.id).arg(x).arg(y), static_cast<int>(i), cell});
                    if (field.id == 4 && !hasTile(secondY * 32 + secondX, 0x2B))
                        report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 trap link targets (%2,%3), which has no Trap tile in either layer.").arg(level.number).arg(secondX).arg(secondY), static_cast<int>(i), secondY * 32 + secondX});
                    if (field.id == 5 && !hasTile(wordAt(offset + 6) * 32 + wordAt(offset + 4), 0x31))
                        report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 clone link targets (%2,%3), which has no Clone Machine tile in either layer.").arg(level.number).arg(wordAt(offset + 4)).arg(wordAt(offset + 6)), static_cast<int>(i), wordAt(offset + 6) * 32 + wordAt(offset + 4)});
                    if (field.id == 10 && (level.top.value(cell) < 0x40 || level.top.value(cell) > 0x63))
                        report.push_back({Diagnostic::Kind::GameplayAdvisory, QStringLiteral("Level %1 registers a creature at (%2,%3), but the top layer has no creature there.").arg(level.number).arg(x).arg(y), static_cast<int>(i), cell});
                    if (field.id == 4 && wordAt(offset + 8) > 1)
                        report.push_back({Diagnostic::Kind::StructuralError, QStringLiteral("Level %1 trap link flag must be 0 or 1 (found %2).").arg(level.number).arg(wordAt(offset + 8)), static_cast<int>(i), cell});
                }
            }
            if (field.id != 1 && field.id != 2 && field.id != 3 && field.id != 4 && field.id != 5 && field.id != 6 && field.id != 7 && field.id != 8 && field.id != 10) optionalIds.insert(field.id);
        }
    }
    QStringList ids;
    for (auto id : optionalIds) ids << QString::number(id);
    std::sort(ids.begin(), ids.end());
    report.push_back({Diagnostic::Kind::Information, QStringLiteral("Parsed %1 levels. %2 distinct optional-field IDs are not interpreted by ChipLab but will be preserved: %3")
        .arg(levels.size()).arg(ids.size()).arg(ids.isEmpty() ? QStringLiteral("none") : ids.join(QStringLiteral(", ")))});
    report.push_back({Diagnostic::Kind::Information, "Gameplay checks are advisory and do not prove a level can be completed."});
    return report;
}
}
