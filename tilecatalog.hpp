#pragma once

#include <QIcon>
#include <QString>

namespace chiplab {
struct TileInfo {
    int id;
    QString name;
    QString group;
};

const QList<TileInfo>& tileCatalog();
const TileInfo& tileInfo(int id);
QIcon tileIcon(int id, int size = 36);
}
