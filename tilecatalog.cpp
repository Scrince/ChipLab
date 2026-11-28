#include "tilecatalog.hpp"

#include <QPainter>
#include <QPixmap>

#include <array>

namespace chiplab {
const QList<TileInfo>& tileCatalog() {
    static const QList<TileInfo> tiles = [] {
        const std::array<const char*, 112> names{
            "Floor", "Wall", "Chip", "Water", "Fire", "Invisible wall", "North panel", "West panel",
            "South panel", "East panel", "Block", "Dirt", "Ice", "Force floor south", "Block north", "Block west",
            "Block south", "Block east", "Force floor north", "Force floor east", "Force floor west", "Exit", "Blue door", "Red door",
            "Green door", "Yellow door", "Ice wall NW", "Ice wall NE", "Ice wall SE", "Ice wall SW", "Fake floor", "Fake wall",
            "Unused tile 0x20", "Thief", "Socket", "Toggle button", "Clone button", "Toggle wall", "Toggle floor", "Trap button",
            "Tank button", "Teleport", "Bomb", "Trap", "Hidden wall", "Gravel", "Popup wall", "Hint", "SE panel", "Clone machine",
            "Random force floor", "Chip splash", "Chip burned", "Chip bombed", "Unused tile 0x36", "Unused tile 0x37", "Unused tile 0x38", "Chip exit", "Exit 2",
            "Exit 3", "Swimming Chip north", "Swimming Chip west", "Swimming Chip south", "Swimming Chip east", "Bug north", "Bug west", "Bug south", "Bug east", "Fireball north",
            "Fireball west", "Fireball south", "Fireball east", "Ball north", "Ball west", "Ball south", "Ball east", "Tank north", "Tank west",
            "Tank south", "Tank east", "Glider north", "Glider west", "Glider south", "Glider east", "Teeth north", "Teeth west", "Teeth south", "Teeth east",
            "Walker north", "Walker west", "Walker south", "Walker east", "Blob north", "Blob west", "Blob south", "Blob east", "Paramecium north", "Paramecium west",
            "Paramecium south", "Paramecium east", "Blue key", "Red key", "Green key", "Yellow key", "Flippers", "Fire boots", "Ice skates", "Suction boots",
            "Chip north", "Chip west", "Chip south", "Chip east"
        };
        QList<TileInfo> result;
        result.reserve(static_cast<qsizetype>(names.size()));
        for (int id = 0; id < static_cast<int>(names.size()); ++id) {
            const QString group = id < 0x20 ? QStringLiteral("Terrain")
                : id < 0x40 ? QStringLiteral("Objects")
                : id < 0x64 ? QStringLiteral("Creatures")
                : id < 0x6C ? QStringLiteral("Keys and boots") : QStringLiteral("Chip");
            result.push_back({id, QString::fromLatin1(names[static_cast<std::size_t>(id)]), group});
        }
        return result;
    }();
    return tiles;
}

const TileInfo& tileInfo(int id) {
    static const TileInfo unknown{-1, QStringLiteral("Unknown tile"), QStringLiteral("Unknown")};
    const auto& tiles = tileCatalog();
    return id >= 0 && id < tiles.size() ? tiles.at(id) : unknown;
}

QIcon tileIcon(int id, int size) {
    static const QPixmap terrain(QStringLiteral(":/chiplab/assets/tile-atlas.png"));
    static const QPixmap creatures(QStringLiteral(":/chiplab/assets/creature-sprites-polished.png"));
    static const QPixmap items(QStringLiteral(":/chiplab/assets/key-boot-icons-polished.png"));
    static const QPixmap chip(QStringLiteral(":/chiplab/assets/player-poses-polished.png"));
    static const QPixmap swim(QStringLiteral(":/chiplab/assets/player-swim-poses-polished.png"));
    QPixmap source;
    QRect crop;
    if (id >= 0 && id <= 0x3B) {
        source = terrain; crop = QRect((id >> 4) * 64, (id & 15) * 64, 64, 64);
    } else if (id >= 0x40 && id <= 0x63) {
        source = creatures; const int frame = id - 0x40; crop = QRect((frame % 6) * 256, (frame / 6) * 256, 256, 256);
    } else if (id >= 0x64 && id <= 0x6B) {
        source = items; const int frame = id - 0x64; crop = QRect((frame % 4) * 443, (frame / 4) * 443, 443, 443);
    } else if (id >= 0x6C && id <= 0x6F) {
        source = chip; const int frame = id - 0x6C; crop = QRect(frame * 543, 0, 543, 724);
    } else if (id >= 0x3C && id <= 0x3F) {
        source = swim; const int frame = id - 0x3C; crop = QRect(frame * 543, 0, 543, 724);
    }
    if (source.isNull() || !crop.isValid() || !source.rect().contains(crop)) return {};
    QPixmap rendered(size, size); rendered.fill(Qt::transparent);
    QPainter painter(&rendered); painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(rendered.rect(), source, crop); painter.end();
    return QIcon(rendered);
}
}
