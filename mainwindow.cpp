#include "mainwindow.hpp"
#include "mapview.hpp"
#include "tilecatalog.hpp"

#include <QCloseEvent>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QInputDialog>
#include <QProcess>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QTabWidget>
#include <QSettings>
#include <QStandardPaths>
#include <QShortcut>
#include <QSpinBox>
#include <QStatusBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

namespace {
class TileBatchCommand final : public QUndoCommand {
public:
    TileBatchCommand(MainWindow* window, int level, QVector<int> cells,
                     QVector<int> before, QVector<int> after, bool top)
        : m_window(window), m_level(level), m_cells(std::move(cells)),
          m_before(std::move(before)), m_after(std::move(after)), m_top(top) {
        setText(QObject::tr("Paint %1 tile(s)").arg(m_cells.size()));
    }
    void undo() override { if (m_window) { m_window->setCurrentLevelIndex(m_level); m_window->applyTileChanges(m_cells, m_before, m_top); } }
    void redo() override { if (m_window) { m_window->setCurrentLevelIndex(m_level); m_window->applyTileChanges(m_cells, m_after, m_top); } }
private:
    MainWindow* m_window{};
    int m_level{};
    QVector<int> m_cells, m_before, m_after;
    bool m_top{};
};

class PackSnapshotCommand final : public QUndoCommand {
public:
    PackSnapshotCommand(MainWindow* window, QString text, QVector<chiplab::Level> before,
                        int beforeCurrent, QVector<chiplab::Level> after, int afterCurrent)
        : m_window(window), m_before(std::move(before)), m_after(std::move(after)),
          m_beforeCurrent(beforeCurrent), m_afterCurrent(afterCurrent) { setText(std::move(text)); }
    void undo() override { if (m_window) m_window->restorePack(m_before, m_beforeCurrent); }
    void redo() override { if (m_window) m_window->restorePack(m_after, m_afterCurrent); }
private:
    MainWindow* m_window{};
    QVector<chiplab::Level> m_before, m_after;
    int m_beforeCurrent{}, m_afterCurrent{};
};

void setKnownField(QVector<chiplab::OptionalField>& fields, quint8 id, const QByteArray& raw) {
    int first = -1;
    for (int i = 0; i < fields.size(); ++i) if (fields[i].id == id) {
        if (first < 0) { first = i; fields[i].raw = raw; }
        else fields.removeAt(i--);
    }
    if (first < 0) fields.push_back({id, raw});
}

QTableWidget* makeTable(const QStringList& headers, QWidget* parent) {
    auto* table = new QTableWidget(0, headers.size(), parent);
    table->setHorizontalHeaderLabels(headers); table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->setSelectionBehavior(QAbstractItemView::SelectRows); table->setSelectionMode(QAbstractItemView::SingleSelection);
    return table;
}

void addTableRow(QTableWidget* table, const QStringList& values) {
    const int row = table->rowCount(); table->insertRow(row);
    for (int column = 0; column < values.size(); ++column) table->setItem(row, column, new QTableWidgetItem(values[column]));
}

QString recoveryFilePath() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("recovery.dat"));
}
}

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent), m_undo(new QUndoStack(this)), m_testProcess(new QProcess(this)) {
    createUi();
    m_recoveryDebounce=new QTimer(this); m_recoveryDebounce->setSingleShot(true); m_recoveryDebounce->setInterval(2500);
    connect(m_recoveryDebounce,&QTimer::timeout,this,&MainWindow::saveRecovery);
    connect(m_undo, &QUndoStack::indexChanged, this, [this] { refreshDirtyFromUndo(); if(m_dirty)m_recoveryDebounce->start();else{m_recoveryDebounce->stop();clearRecovery();} });
    connect(m_testProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        statusBar()->showMessage(tr("Test play finished (exit code %1); your editor changes are intact.").arg(code), 8000);
        m_testDirectory.reset();
        if (m_relaunchPending) { m_relaunchPending = false; QTimer::singleShot(0, this, &MainWindow::launchTestPlay); }
    });
    connect(m_testProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (m_testProcess->error() != QProcess::FailedToStart)
            statusBar()->showMessage(m_testProcess->errorString(), 8000);
    });
    newPack();
    auto* recoveryTimer=new QTimer(this); recoveryTimer->setInterval(60000); connect(recoveryTimer,&QTimer::timeout,this,&MainWindow::saveRecovery); recoveryTimer->start();
    offerRecovery();
}

void MainWindow::createUi() {
    setWindowTitle(QStringLiteral("ChipLab — Chips Challenge Level Editor")); resize(1390, 880); setMinimumSize(1050, 680);
    auto* file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New Pack"), QKeySequence::New, this, &MainWindow::newPack);
    file->addAction(tr("&Open Pack…"), QKeySequence::Open, this, &MainWindow::openDialog);
    file->addAction(tr("&Save Pack"), QKeySequence::Save, this, &MainWindow::save);
    file->addAction(tr("Save Pack &As…"), QKeySequence::SaveAs, this, &MainWindow::saveAs);
    file->addSeparator(); file->addAction(tr("E&xit"), QKeySequence::Quit, this, &QWidget::close);
    auto* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(m_undo->createUndoAction(this, tr("Undo")));
    edit->addAction(m_undo->createRedoAction(this, tr("Redo")));
    auto* tools = menuBar()->addMenu(tr("&Tools"));
    tools->addAction(tr("Test Play Selected Level…"), QKeySequence(Qt::CTRL | Qt::Key_T), this, &MainWindow::launchTestPlay);
    tools->addAction(tr("Relaunch Test Play"), QKeySequence(Qt::Key_F5), this, &MainWindow::launchTestPlay);
    tools->addAction(tr("Diagnose Pack…"), this, &MainWindow::showDiagnostics);
    tools->addAction(tr("Bulk Edit Pack Properties…"), this, &MainWindow::bulkEditProperties);
    tools->addAction(tr("Bulk Replace Tiles…"), this, &MainWindow::bulkReplaceTiles);
    auto* levelMenu = menuBar()->addMenu(tr("&Level"));
    levelMenu->addAction(tr("Import Level…"), this, &MainWindow::importLevel);
    levelMenu->addAction(tr("Export Level…"), this, &MainWindow::exportLevel);
    levelMenu->addAction(tr("Special Data…"), this, &MainWindow::editSpecialData);

    auto* root = new QWidget(this); auto* rootLayout = new QVBoxLayout(root);
    auto* toolbar = new QHBoxLayout;
    for (const auto& entry : {qMakePair(tr("New"), &MainWindow::newPack),
                              qMakePair(tr("Open…"), &MainWindow::openDialog),
                              qMakePair(tr("Save"), &MainWindow::save),
                              qMakePair(tr("Test Play"), &MainWindow::launchTestPlay),
                              qMakePair(tr("Diagnose"), &MainWindow::showDiagnostics)}) {
        auto* button = new QPushButton(entry.first); toolbar->addWidget(button); connect(button, &QPushButton::clicked, this, entry.second);
    }
    toolbar->addStretch(); m_pathLabel = new QLabel(tr("New unsaved pack")); toolbar->addWidget(m_pathLabel); rootLayout->addLayout(toolbar);

    auto* splitter = new QSplitter(root);
    auto* levelsPane = new QWidget(splitter); auto* levelsLayout = new QVBoxLayout(levelsPane);
    levelsLayout->addWidget(new QLabel(tr("Pack levels")));
    m_levelSearch = new QLineEdit(levelsPane); m_levelSearch->setPlaceholderText(tr("Search levels…")); levelsLayout->addWidget(m_levelSearch);
    m_levelList = new QListWidget(levelsPane); m_levelList->setDragDropMode(QAbstractItemView::InternalMove); m_levelList->setDefaultDropAction(Qt::MoveAction); m_levelList->setDragEnabled(true); m_levelList->setAcceptDrops(true); m_levelList->setDropIndicatorShown(true); levelsLayout->addWidget(m_levelList, 1);
    connect(m_levelSearch, &QLineEdit::textChanged, this, &MainWindow::filterLevels);
    connect(m_levelList->model(), &QAbstractItemModel::rowsMoved, this, [this](const QModelIndex&, int from, int, const QModelIndex&, int destination) {
        if (m_restoring) return;
        const int to = destination > from ? destination - 1 : destination;
        moveLevel(from, to);
    });
    auto* importButton = new QPushButton(tr("Import Level…"), levelsPane); levelsLayout->addWidget(importButton); connect(importButton, &QPushButton::clicked, this, &MainWindow::importLevel);
    auto* exportButton = new QPushButton(tr("Export Level…"), levelsPane); levelsLayout->addWidget(exportButton); connect(exportButton, &QPushButton::clicked, this, &MainWindow::exportLevel);
    auto* specialButton = new QPushButton(tr("Special Data…"), levelsPane); levelsLayout->addWidget(specialButton); connect(specialButton, &QPushButton::clicked, this, &MainWindow::editSpecialData);
    for (const auto& pair : {qMakePair(tr("Add Level"), &MainWindow::addLevel), qMakePair(tr("Duplicate"), &MainWindow::duplicateLevel), qMakePair(tr("Delete"), &MainWindow::deleteLevel)}) {
        auto* button = new QPushButton(pair.first, levelsPane); levelsLayout->addWidget(button); connect(button, &QPushButton::clicked, this, pair.second);
    }
    levelsPane->setMinimumWidth(185); levelsPane->setMaximumWidth(250);

    auto* palettePane = new QWidget(splitter); auto* paletteLayout = new QVBoxLayout(palettePane);
    paletteLayout->addWidget(new QLabel(tr("Tile palette")));
    auto* search = new QLineEdit(palettePane); search->setPlaceholderText(tr("Filter tiles…")); paletteLayout->addWidget(search);
    m_palette = new QListWidget(palettePane); m_palette->setIconSize(QSize(36,36)); paletteLayout->addWidget(m_palette, 1);
    palettePane->setMinimumWidth(205); palettePane->setMaximumWidth(285);
    QString lastGroup;
    for (const auto& tile : chiplab::tileCatalog()) {
        if (tile.group != lastGroup) {
            auto* group = new QListWidgetItem(tile.group, m_palette); group->setData(Qt::UserRole,-1); group->setFlags(Qt::NoItemFlags); group->setBackground(QColor(47,52,58)); group->setForeground(QColor(180,205,220)); lastGroup=tile.group;
        }
        const auto hex=QStringLiteral("0x%1").arg(tile.id,2,16,QLatin1Char('0')).toUpper();
        auto* item=new QListWidgetItem(chiplab::tileIcon(tile.id),QStringLiteral("%1  %2").arg(hex,tile.name),m_palette);
        item->setData(Qt::UserRole,tile.id); item->setToolTip(QStringLiteral("%1 · ID %2").arg(tile.group,hex));
    }
    connect(search,&QLineEdit::textChanged,this,&MainWindow::filterPalette);
    connect(m_palette,&QListWidget::itemClicked,this,[this](QListWidgetItem* item){const int id=item->data(Qt::UserRole).toInt();if(id>=0){m_tile->setValue(id);m_map->setSelectedTile(id);}});

    auto* editor = new QWidget(splitter); auto* editLayout = new QVBoxLayout(editor);
    auto* formWidget = new QWidget(editor); auto* form = new QFormLayout(formWidget);
    m_number = new QSpinBox(formWidget); m_number->setRange(1,65535); m_title = new QLineEdit(formWidget);
    m_time = new QSpinBox(formWidget); m_time->setRange(0,65535); m_chips = new QSpinBox(formWidget); m_chips->setRange(0,65535);
    m_mapType = new QComboBox(formWidget); m_mapType->addItems({tr("Detail 0"),tr("Detail 1")});
    m_password = new QLineEdit(formWidget); m_hint = new QLineEdit(formWidget);
    form->addRow(tr("Level number"),m_number);form->addRow(tr("Title"),m_title);form->addRow(tr("Time limit"),m_time);
    form->addRow(tr("Chips required"),m_chips);form->addRow(tr("Map detail"),m_mapType);form->addRow(tr("Password"),m_password);form->addRow(tr("Hint"),m_hint);
    editLayout->addWidget(formWidget);

    auto* mapTools=new QHBoxLayout;
    m_layer=new QComboBox(editor);m_layer->addItems({tr("Edit top"),tr("Edit bottom"),tr("Composite preview")});
    m_tool=new QComboBox(editor);m_tool->addItems({tr("Paint"),tr("Fill"),tr("Rectangle select")});
    m_brush=new QSpinBox(editor);m_brush->setRange(1,16);m_brush->setSuffix(tr(" cells"));
    m_tile=new QSpinBox(editor);m_tile->setRange(0,255);m_tile->setDisplayIntegerBase(16);m_tile->setPrefix(QStringLiteral("0x"));
    mapTools->addWidget(new QLabel(tr("Layer:")));mapTools->addWidget(m_layer);mapTools->addWidget(new QLabel(tr("Tool:")));mapTools->addWidget(m_tool);
    mapTools->addWidget(new QLabel(tr("Brush:")));mapTools->addWidget(m_brush);mapTools->addWidget(new QLabel(tr("Tile:")));mapTools->addWidget(m_tile);
    auto* linksOverlay=new QCheckBox(tr("Show special links"),editor);linksOverlay->setChecked(true);linksOverlay->setToolTip(tr("Draw trap and clone-machine links over the map"));mapTools->addWidget(linksOverlay);
    auto* gridToggle=new QCheckBox(tr("Show grid"),editor);gridToggle->setChecked(true);gridToggle->setToolTip(tr("Show a subtle outline between map cells"));mapTools->addWidget(gridToggle);
    auto* zoomOut=new QPushButton(tr("−"),editor);auto* zoomIn=new QPushButton(tr("+"),editor);auto* zoomReset=new QPushButton(tr("100%"),editor);auto* centerMap=new QPushButton(tr("Center Map"),editor);
    mapTools->addWidget(zoomOut);mapTools->addWidget(zoomIn);mapTools->addWidget(zoomReset);mapTools->addWidget(centerMap);mapTools->addStretch();editLayout->addLayout(mapTools);
    m_map=new MapView(editor);editLayout->addWidget(m_map,1);
    splitter->addWidget(levelsPane);splitter->addWidget(palettePane);splitter->addWidget(editor);splitter->setStretchFactor(2,1);rootLayout->addWidget(splitter,1);setCentralWidget(root);

    connect(m_levelList,&QListWidget::currentRowChanged,this,[this](int row){if(row>=0)selectionChanged();});
    connect(m_number,&QSpinBox::editingFinished,this,&MainWindow::applyProperties);
    connect(m_time,&QSpinBox::editingFinished,this,&MainWindow::applyProperties);
    connect(m_chips,&QSpinBox::editingFinished,this,&MainWindow::applyProperties);
    connect(m_mapType,qOverload<int>(&QComboBox::currentIndexChanged),this,&MainWindow::applyProperties);
    connect(m_title,&QLineEdit::editingFinished,this,&MainWindow::applyProperties);connect(m_hint,&QLineEdit::editingFinished,this,&MainWindow::applyProperties);connect(m_password,&QLineEdit::editingFinished,this,&MainWindow::applyProperties);
    connect(m_layer,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){if(i<2)m_map->setLayer(i==0);m_map->setComposite(i==2);});
    connect(m_tool,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){m_map->setTool(i==0?MapView::Tool::Paint:i==1?MapView::Tool::Fill:MapView::Tool::Select);});
    connect(m_brush,qOverload<int>(&QSpinBox::valueChanged),m_map,&MapView::setBrushSize);
    connect(m_tile,qOverload<int>(&QSpinBox::valueChanged),m_map,&MapView::setSelectedTile);
    connect(m_map,&MapView::tilesChanged,this,[this](QVector<int> cells,QVector<int> before,QVector<int> after,bool top){if(!cells.isEmpty())m_undo->push(new TileBatchCommand(this,m_current,std::move(cells),std::move(before),std::move(after),top));});
    connect(m_map,&MapView::tilePicked,this,[this](int id){m_tile->setValue(id);});
    connect(linksOverlay,&QCheckBox::toggled,m_map,&MapView::setSpecialOverlay);
    connect(gridToggle,&QCheckBox::toggled,m_map,&MapView::setGridVisible);
    connect(m_map,&MapView::cellHovered,this,[this](int x,int y,int top,int bottom){
        if(x<0) return;
        const auto& topInfo=chiplab::tileInfo(top); const auto& bottomInfo=chiplab::tileInfo(bottom);
        statusBar()->showMessage(tr("(%1, %2)  Top: %3 [0x%4]  Bottom: %5 [0x%6]")
            .arg(x).arg(y).arg(topInfo.name).arg(top,2,16,QLatin1Char('0')).arg(bottomInfo.name).arg(bottom,2,16,QLatin1Char('0')));
    });
    connect(zoomOut,&QPushButton::clicked,this,[this]{m_map->zoomBy(1.0/1.2);});connect(zoomIn,&QPushButton::clicked,this,[this]{m_map->zoomBy(1.2);});connect(zoomReset,&QPushButton::clicked,m_map,&MapView::resetZoom);
    connect(m_map,&MapView::zoomChanged,this,[zoomReset](int p){zoomReset->setText(QStringLiteral("%1%").arg(p));});
    auto* copy=new QShortcut(QKeySequence::Copy,m_map);connect(copy,&QShortcut::activated,m_map,&MapView::copySelection);
    auto* paste=new QShortcut(QKeySequence::Paste,m_map);connect(paste,&QShortcut::activated,m_map,&MapView::pasteSelection);
    auto* undo=new QShortcut(QKeySequence::Undo,this);connect(undo,&QShortcut::activated,m_undo,&QUndoStack::undo);
    auto* redo=new QShortcut(QKeySequence::Redo,this);connect(redo,&QShortcut::activated,m_undo,&QUndoStack::redo);
    connect(centerMap,&QPushButton::clicked,m_map,&MapView::centerMap);
    statusBar()->showMessage(tr("Select a named tile; wheel zooms at the pointer, middle/right-drag pans, right-click samples, Ctrl+C/V copies a rectangular selection."));
}

chiplab::Level* MainWindow::currentLevel(){return m_current>=0&&m_current<m_levels.size()?&m_levels[m_current]:nullptr;}
void MainWindow::newPack(){if(!m_levels.isEmpty()&&!confirmDiscard())return;if(!m_levels.isEmpty())clearRecovery();m_filePath.clear();m_levels={chiplab::Level{}};m_current=0;m_undo->clear();m_undo->setClean();refreshList();updateDirtyUi();}
void MainWindow::openDialog(){const auto path=QFileDialog::getOpenFileName(this,tr("Open level pack"),{},tr("Level packs (*.dat *.DAT);;All files (*)"));if(!path.isEmpty())openPack(path);}
bool MainWindow::openPack(const QString& path){QVector<chiplab::Level> levels;try{levels=chiplab::loadPack(path);}catch(const std::exception& e){QMessageBox::critical(this,tr("Cannot open pack"),QString::fromLocal8Bit(e.what()));return false;}if(!m_levels.isEmpty()&&!confirmDiscard())return false;clearRecovery();m_levels=std::move(levels);m_filePath=path;m_current=0;m_undo->clear();m_undo->setClean();refreshList();updateDirtyUi();return true;}
void MainWindow::save(){if(m_filePath.isEmpty()){saveAs();return;}saveTo(m_filePath);}
void MainWindow::saveAs(){const auto path=QFileDialog::getSaveFileName(this,tr("Save pack as"),m_filePath,tr("Level packs (*.dat);;All files (*)"));if(!path.isEmpty())saveTo(path);}
bool MainWindow::saveTo(const QString& path){applyProperties();try{QString backup;if(QFileInfo::exists(path)&&(path!=m_filePath||m_dirty)){backup=path+QStringLiteral(".backup-")+QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));if(!QFile::copy(path,backup))throw chiplab::PackError(QStringLiteral("Could not create backup %1 before overwriting the pack.").arg(backup).toStdString());}chiplab::savePack(path,m_levels);m_filePath=path;m_undo->setClean();refreshDirtyFromUndo();updateDirtyUi();clearRecovery();statusBar()->showMessage(backup.isEmpty()?tr("Saved %1").arg(path):tr("Saved %1 (backup: %2)").arg(path,backup),8000);return true;}catch(const std::exception& e){QMessageBox::critical(this,tr("Cannot save pack"),QString::fromLocal8Bit(e.what()));return false;}}
void MainWindow::selectionChanged(){const int row=m_levelList->currentRow();if(row<0||row>=m_levels.size())return;applyProperties();m_current=row;if(m_levelList->currentRow()!=row){const QSignalBlocker blocker(m_levelList);m_levelList->setCurrentRow(row);}showLevel();}
void MainWindow::refreshList(){m_restoring=true;m_levelList->blockSignals(true);m_levelList->clear();for(const auto& l:m_levels)m_levelList->addItem(QStringLiteral("%1  %2").arg(l.number,3,10,QLatin1Char('0')).arg(l.title.isEmpty()?tr("Untitled"):l.title));if(!m_levels.isEmpty()){m_current=std::clamp(m_current,0,static_cast<int>(m_levels.size())-1);m_levelList->setCurrentRow(m_current);}m_levelList->blockSignals(false);m_restoring=false;filterLevels(m_levelSearch->text());showLevel();}
void MainWindow::showLevel(){auto* l=currentLevel();if(!l)return;const QSignalBlocker a(m_number),b(m_title),c(m_time),d(m_chips),e(m_mapType),f(m_password),g(m_hint);m_number->setValue(l->number);m_title->setText(l->title);m_time->setValue(l->timeLimit);m_chips->setValue(l->chipsRequired);m_mapType->setCurrentIndex(l->mapDetail);m_password->setText(l->password);m_hint->setText(l->hint);m_map->setLevel(l);}
void MainWindow::applyProperties(){if(m_restoring)return;auto* l=currentLevel();if(!l)return;const auto number=static_cast<quint16>(m_number->value()),time=static_cast<quint16>(m_time->value()),chips=static_cast<quint16>(m_chips->value()),detail=static_cast<quint16>(m_mapType->currentIndex());const auto title=m_title->text(),hint=m_hint->text(),password=m_password->text();if(l->number==number&&l->timeLimit==time&&l->chipsRequired==chips&&l->mapDetail==detail&&l->title==title&&l->hint==hint&&l->password==password)return;const auto before=m_levels;const int beforeCurrent=m_current;l->number=number;l->timeLimit=time;l->chipsRequired=chips;l->mapDetail=detail;l->title=title;l->hint=hint;l->password=password;pushPackEdit(tr("Edit level properties"),before,beforeCurrent);}
void MainWindow::addLevel(){auto before=m_levels;const int beforeCurrent=m_current;chiplab::Level l;l.title=tr("New Level");m_levels.insert(m_current+1,l);m_current++;for(int i=0;i<m_levels.size();++i)m_levels[i].number=static_cast<quint16>(i+1);pushPackEdit(tr("Add level"),std::move(before),beforeCurrent);}
void MainWindow::duplicateLevel(){if(!currentLevel())return;auto before=m_levels;const int beforeCurrent=m_current;auto l=*currentLevel();m_levels.insert(m_current+1,l);m_current++;for(int i=0;i<m_levels.size();++i)m_levels[i].number=static_cast<quint16>(i+1);pushPackEdit(tr("Duplicate level"),std::move(before),beforeCurrent);}
void MainWindow::deleteLevel(){if(m_levels.size()<=1){QMessageBox::information(this,tr("Delete level"),tr("A pack must contain at least one level."));return;}auto before=m_levels;const int beforeCurrent=m_current;m_levels.removeAt(m_current);m_current=std::min(m_current,static_cast<int>(m_levels.size())-1);for(int i=0;i<m_levels.size();++i)m_levels[i].number=static_cast<quint16>(i+1);pushPackEdit(tr("Delete level"),std::move(before),beforeCurrent);}
void MainWindow::applyTileChanges(const QVector<int>& cells,const QVector<int>& values,bool top){if(!currentLevel()||cells.size()!=values.size())return;auto& layer=top?currentLevel()->top:currentLevel()->bottom;for(qsizetype i=0;i<cells.size();++i)if(cells[i]>=0&&cells[i]<layer.size())layer[cells[i]]=static_cast<quint8>(values[i]);m_dirty=true;updateDirtyUi();m_map->update();}
void MainWindow::setCurrentLevelIndex(int index){if(index<0||index>=m_levels.size())return;m_current=index;const QSignalBlocker blocker(m_levelList);m_levelList->setCurrentRow(index);showLevel();}
void MainWindow::restorePack(const QVector<chiplab::Level>& levels, int current) {
    m_restoring = true; m_levels = levels; m_current = current; refreshList(); m_restoring = false;
}
void MainWindow::pushPackEdit(const QString& text, QVector<chiplab::Level> before, int beforeCurrent) {
    m_undo->push(new PackSnapshotCommand(this, text, std::move(before), beforeCurrent, m_levels, m_current));
}
void MainWindow::refreshDirtyFromUndo() { m_dirty = !m_undo->isClean(); updateDirtyUi(); }

void MainWindow::filterLevels(const QString& query) {
    for (int i = 0; i < m_levelList->count(); ++i) m_levelList->item(i)->setHidden(!m_levelList->item(i)->text().contains(query, Qt::CaseInsensitive));
}

void MainWindow::moveLevel(int from, int to) {
    if (from < 0 || from >= m_levels.size() || to < 0 || to >= m_levels.size() || from == to) { refreshList(); return; }
    auto before = m_levels; const int beforeCurrent = m_current;
    const auto moved = m_levels.takeAt(from); m_levels.insert(to, moved);
    for (int i=0;i<m_levels.size();++i) m_levels[i].number=static_cast<quint16>(i+1);
    if (m_current == from) m_current = to;
    else if (from < m_current && to >= m_current) --m_current;
    else if (from > m_current && to <= m_current) ++m_current;
    pushPackEdit(tr("Reorder levels"), std::move(before), beforeCurrent);
}

void MainWindow::importLevel() {
    const auto path = QFileDialog::getOpenFileName(this, tr("Import a level pack"), {}, tr("Level packs (*.dat *.DAT);;All files (*)"));
    if (path.isEmpty()) return;
    try {
        auto imported = chiplab::loadPack(path);
        if (imported.size() != 1) { QMessageBox::warning(this, tr("Import level"), tr("Choose a pack containing exactly one level.")); return; }
        auto before = m_levels; const int beforeCurrent = m_current;
        m_levels.insert(m_current + 1, imported.first()); ++m_current;
        for (int i=0;i<m_levels.size();++i) m_levels[i].number=static_cast<quint16>(i+1);
        pushPackEdit(tr("Import level"), std::move(before), beforeCurrent);
    } catch (const std::exception& error) { QMessageBox::critical(this, tr("Cannot import level"), QString::fromLocal8Bit(error.what())); }
}

void MainWindow::exportLevel() {
    if (!currentLevel()) return;
    const auto path = QFileDialog::getSaveFileName(this, tr("Export selected level"), {}, tr("Level packs (*.dat);;All files (*)"));
    if (path.isEmpty()) return;
    auto level = *currentLevel(); level.number = 1;
    try { chiplab::savePack(path, {level}); statusBar()->showMessage(tr("Exported level to %1").arg(path), 5000); }
    catch (const std::exception& error) { QMessageBox::critical(this, tr("Cannot export level"), QString::fromLocal8Bit(error.what())); }
}

void MainWindow::editSpecialData() {
    auto* level = currentLevel(); if (!level) return;
    for (const auto& field : level->fields) {
        const int recordSize = field.id == 4 ? 10 : field.id == 5 ? 8 : field.id == 10 ? 2 : 1;
        if ((field.id == 4 || field.id == 5 || field.id == 10) && field.raw.size() % recordSize != 0) {
            QMessageBox::warning(this, tr("Cannot edit special data"), tr("Optional field %1 has an incomplete record. ChipLab has left it unchanged; correct the malformed data before editing these records.").arg(field.id));
            return;
        }
    }
    QDialog dialog(this); dialog.setWindowTitle(tr("Special level data — %1").arg(level->title)); dialog.resize(760, 420);
    auto* layout = new QVBoxLayout(&dialog); auto* tabs = new QTabWidget(&dialog); layout->addWidget(tabs);
    auto* traps = makeTable({tr("Button X"),tr("Button Y"),tr("Trap X"),tr("Trap Y"),tr("Closed (0/1)")}, &dialog);
    auto* clones = makeTable({tr("Button X"),tr("Button Y"),tr("Machine X"),tr("Machine Y")}, &dialog);
    auto* creatures = makeTable({tr("X"),tr("Y"),tr("Creature tile ID (64–99)")}, &dialog);
    tabs->addTab(traps, tr("Trap links (field 4)")); tabs->addTab(clones, tr("Clone links (field 5)")); tabs->addTab(creatures, tr("Moving creatures (field 10)"));
    for (const auto& field : level->fields) {
        if (field.id == 4 && field.raw.size() % 10 == 0) for (int p=0;p<field.raw.size();p+=10) {
            auto word=[&](int o){return QString::number(static_cast<quint8>(field.raw[o]) | (static_cast<quint8>(field.raw[o+1])<<8));};
            addTableRow(traps,{word(p),word(p+2),word(p+4),word(p+6),word(p+8)});
        }
        if (field.id == 5 && field.raw.size() % 8 == 0) for (int p=0;p<field.raw.size();p+=8) {
            auto word=[&](int o){return QString::number(static_cast<quint8>(field.raw[o]) | (static_cast<quint8>(field.raw[o+1])<<8));};
            addTableRow(clones,{word(p),word(p+2),word(p+4),word(p+6)});
        }
        if (field.id == 10 && field.raw.size() % 2 == 0) for (int p=0;p<field.raw.size();p+=2) {
            const int x=static_cast<quint8>(field.raw[p]),y=static_cast<quint8>(field.raw[p+1]);
            addTableRow(creatures,{QString::number(x),QString::number(y),QString::number(level->top[y*32+x])});
        }
    }
    auto addControls=[&](QTableWidget* table, const QStringList& defaults) {
        auto* bar=new QHBoxLayout; auto* add=new QPushButton(tr("Add"),&dialog); auto* remove=new QPushButton(tr("Remove selected"),&dialog);
        bar->addWidget(add); bar->addWidget(remove); bar->addStretch();
        QObject::connect(add,&QPushButton::clicked,&dialog,[table,defaults]{addTableRow(table,defaults);});
        QObject::connect(remove,&QPushButton::clicked,&dialog,[table]{if(table->currentRow()>=0)table->removeRow(table->currentRow());});
        auto* wrapper=new QWidget(&dialog); auto* column=new QVBoxLayout(wrapper); column->setContentsMargins(0,0,0,0); column->addWidget(table); column->addLayout(bar); return wrapper;
    };
    // Move each table into its tab page with row controls.
    auto* trapPage=addControls(traps,{"0","0","0","0","1"});
    auto* clonePage=addControls(clones,{"0","0","0","0"});
    auto* creaturePage=addControls(creatures,{"0","0","64"});
    tabs->removeTab(2); tabs->removeTab(1); tabs->removeTab(0);
    tabs->addTab(trapPage,tr("Trap links (field 4)")); tabs->addTab(clonePage,tr("Clone links (field 5)")); tabs->addTab(creaturePage,tr("Moving creatures (field 10)"));
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog); layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept); QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()!=QDialog::Accepted)return;
    try {
        QByteArray trapRaw,cloneRaw,creatureRaw; QVector<QPair<int,int>> creaturePlacements;
        // For trap/clone records, each coordinate is a little-endian word; the trap state is also a word.
        for(int row=0;row<traps->rowCount();++row){for(int c=0;c<5;++c){bool ok=false;int v=traps->item(row,c)?traps->item(row,c)->text().toInt(&ok):0;if(!ok||v<0||v>(c==4?1:31))throw std::runtime_error("Trap-link coordinates must be 0–31 and state must be 0 or 1.");trapRaw.append(static_cast<char>(v&255));trapRaw.append(static_cast<char>((v>>8)&255));}}
        for(int row=0;row<clones->rowCount();++row)for(int c=0;c<4;++c){bool ok=false;int v=clones->item(row,c)?clones->item(row,c)->text().toInt(&ok):0;if(!ok||v<0||v>31)throw std::runtime_error("Clone-link coordinates must be 0–31.");cloneRaw.append(static_cast<char>(v&255));cloneRaw.append(static_cast<char>((v>>8)&255));}
        for(int row=0;row<creatures->rowCount();++row){int values[3]{};for(int c=0;c<3;++c){bool ok=false;values[c]=creatures->item(row,c)?creatures->item(row,c)->text().toInt(&ok):0;if(!ok)throw std::runtime_error("Creature entries must be numeric.");}if(values[0]<0||values[0]>31||values[1]<0||values[1]>31||values[2]<0x40||values[2]>0x63)throw std::runtime_error("Creature coordinates must be 0–31 and tile ID must be 64–99 (hex 0x40–0x63).");creatureRaw.append(static_cast<char>(values[0]));creatureRaw.append(static_cast<char>(values[1]));creaturePlacements.push_back({values[1]*32+values[0],values[2]});}
        auto before=m_levels; const int beforeCurrent=m_current;
        for(const auto& placement:creaturePlacements) level->top[placement.first]=static_cast<quint8>(placement.second);
        setKnownField(level->fields,4,trapRaw); setKnownField(level->fields,5,cloneRaw); setKnownField(level->fields,10,creatureRaw);
        pushPackEdit(tr("Edit special level data"),std::move(before),beforeCurrent);
    } catch(const std::exception& error) { QMessageBox::warning(this,tr("Invalid special data"),QString::fromLocal8Bit(error.what())); }
}
void MainWindow::paintTile(int index,bool top,int tile){if(!currentLevel())return;const auto& layer=top?currentLevel()->top:currentLevel()->bottom;applyTileChanges({index},{tile},top);}
void MainWindow::filterPalette(const QString& query){for(int i=0;i<m_palette->count();++i){auto* item=m_palette->item(i);const int id=item->data(Qt::UserRole).toInt();item->setHidden(id<0||!item->text().contains(query,Qt::CaseInsensitive));}}
void MainWindow::showDiagnostics(){
    applyProperties(); const auto result=chiplab::diagnose(m_levels);
    QDialog dialog(this);dialog.setWindowTitle(tr("Pack diagnostics"));dialog.resize(760,500);
    auto* layout=new QVBoxLayout(&dialog);auto* filter=new QComboBox(&dialog);filter->addItems({tr("All findings"),tr("Structural errors"),tr("Gameplay warnings"),tr("Information")});layout->addWidget(filter);auto* list=new QListWidget(&dialog);layout->addWidget(list);
    for(const auto& finding:result){const QString kind=finding.kind==chiplab::Diagnostic::Kind::StructuralError?tr("STRUCTURAL ERROR"):finding.kind==chiplab::Diagnostic::Kind::GameplayAdvisory?tr("GAMEPLAY WARNING"):tr("INFO");auto* item=new QListWidgetItem(QStringLiteral("%1  %2").arg(kind,finding.message),list);item->setData(Qt::UserRole,finding.levelIndex);item->setData(Qt::UserRole+1,finding.cell);item->setData(Qt::UserRole+2,static_cast<int>(finding.kind));if(finding.levelIndex>=0)item->setToolTip(tr("Double-click to open level %1%2").arg(finding.levelIndex+1).arg(finding.cell>=0?tr(" at (%1,%2)").arg(finding.cell%32).arg(finding.cell/32):QString()));}
    connect(filter,qOverload<int>(&QComboBox::currentIndexChanged),&dialog,[list](int selected){for(int i=0;i<list->count();++i){auto* item=list->item(i);item->setHidden(selected>0&&item->data(Qt::UserRole+2).toInt()!=selected-1);}});
    QObject::connect(list,&QListWidget::itemDoubleClicked,&dialog,[this](QListWidgetItem* item){const int index=item->data(Qt::UserRole).toInt(),cell=item->data(Qt::UserRole+1).toInt();if(index>=0&&index<m_levels.size()){m_levelSearch->clear();m_levelList->setCurrentRow(index);if(m_current!=index){m_current=index;showLevel();}m_map->setDiagnosticCell(cell);m_map->setFocus();}});
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Close,&dialog);layout->addWidget(buttons);QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);dialog.exec();
}

void MainWindow::bulkEditProperties(){
    applyProperties();
    QDialog dialog(this); dialog.setWindowTitle(tr("Bulk Edit Pack Properties"));
    auto* layout=new QVBoxLayout(&dialog); auto* form=new QFormLayout;
    auto* titleCheck=new QCheckBox(tr("Add prefix to every title"),&dialog); auto* prefix=new QLineEdit(&dialog);
    auto* timeCheck=new QCheckBox(tr("Set time limit for every level"),&dialog); auto* time=new QSpinBox(&dialog); time->setRange(0,65535);
    auto* chipsCheck=new QCheckBox(tr("Set chips required for every level"),&dialog); auto* chips=new QSpinBox(&dialog); chips->setRange(0,65535);
    form->addRow(titleCheck,prefix); form->addRow(timeCheck,time); form->addRow(chipsCheck,chips); layout->addLayout(form);
    layout->addWidget(new QLabel(tr("Changes apply to every level and can be undone as one action."),&dialog));
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog); layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept); connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()!=QDialog::Accepted) return;
    if(!titleCheck->isChecked()&&!timeCheck->isChecked()&&!chipsCheck->isChecked()) return;
    const auto before=m_levels; const int beforeCurrent=m_current;
    for(auto& level:m_levels){
        if(titleCheck->isChecked()) level.title=prefix->text()+level.title;
        if(timeCheck->isChecked()) level.timeLimit=static_cast<quint16>(time->value());
        if(chipsCheck->isChecked()) level.chipsRequired=static_cast<quint16>(chips->value());
    }
    pushPackEdit(tr("Bulk edit pack properties"),before,beforeCurrent);
}

void MainWindow::bulkReplaceTiles(){
    bool ok=false;
    const int from=QInputDialog::getInt(this,tr("Bulk Replace Tiles"),tr("Replace tile ID (decimal 0–255):"),0,0,255,1,&ok);
    if(!ok) return;
    const int to=QInputDialog::getInt(this,tr("Bulk Replace Tiles"),tr("With tile ID (decimal 0–255):"),0,0,255,1,&ok);
    if(!ok||from==to) return;
    const auto before=m_levels; const int beforeCurrent=m_current; int changed=0;
    for(auto& level:m_levels) for(auto* layer:{&level.top,&level.bottom}) for(auto& tile:*layer) if(tile==from){tile=static_cast<quint8>(to);++changed;}
    if(!changed){statusBar()->showMessage(tr("No tiles with ID 0x%1 were found.").arg(from,2,16,QLatin1Char('0')).toUpper(),5000);return;}
    pushPackEdit(tr("Replace tile 0x%1 with 0x%2 in all levels").arg(from,2,16,QLatin1Char('0')).arg(to,2,16,QLatin1Char('0')).toUpper(),before,beforeCurrent);
    statusBar()->showMessage(tr("Replaced %1 tile(s) across the pack. Undo is available.").arg(changed),6000);
}

void MainWindow::saveRecovery(){
    if(!m_dirty||m_levels.isEmpty())return;
    applyProperties();
    const auto path=recoveryFilePath();
    if(!QDir().mkpath(QFileInfo(path).absolutePath()))return;
    try{
        chiplab::savePack(path,m_levels);
        QSettings settings; settings.setValue(QStringLiteral("recovery/originalPath"),m_filePath);
        settings.setValue(QStringLiteral("recovery/currentLevel"),m_current);
    }catch(const std::exception& error){statusBar()->showMessage(tr("Autosave failed: %1").arg(QString::fromLocal8Bit(error.what())),8000);}
}

void MainWindow::clearRecovery(){
    QFile::remove(recoveryFilePath()); QSettings settings;
    settings.remove(QStringLiteral("recovery/originalPath")); settings.remove(QStringLiteral("recovery/currentLevel"));
}

void MainWindow::offerRecovery(){
    const auto path=recoveryFilePath(); if(!QFileInfo::exists(path))return;
    const auto answer=QMessageBox::question(this,tr("Recover autosaved work?"),tr("ChipLab found a recovery copy from an earlier session. Restore it?"),QMessageBox::Yes|QMessageBox::No,QMessageBox::Yes);
    if(answer!=QMessageBox::Yes){clearRecovery();return;}
    QVector<chiplab::Level> restored;
    try{restored=chiplab::loadPack(path);}catch(const std::exception& error){QMessageBox::warning(this,tr("Cannot recover work"),QString::fromLocal8Bit(error.what()));clearRecovery();return;}
    QSettings settings; const QString original=settings.value(QStringLiteral("recovery/originalPath")).toString();
    const int selected=settings.value(QStringLiteral("recovery/currentLevel"),0).toInt();
    const auto before=m_levels; const int beforeCurrent=m_current;
    m_levels=std::move(restored); m_current=std::clamp(selected,0,static_cast<int>(m_levels.size())-1); m_filePath=original;
    m_undo->clear(); m_undo->setClean(); refreshList(); pushPackEdit(tr("Restore autosaved work"),before,beforeCurrent);
    statusBar()->showMessage(tr("Recovered unsaved work. Save the pack to replace the recovery copy."),8000);
}

bool MainWindow::confirmDiscard(){if(!m_dirty)return true;QMessageBox box(QMessageBox::Warning,tr("Unsaved changes"),tr("Save your changes before continuing?"),QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,this);box.setDefaultButton(QMessageBox::Save);const auto result=static_cast<QMessageBox::StandardButton>(box.exec());if(result==QMessageBox::Save){save();return !m_dirty;}return result==QMessageBox::Discard;}
void MainWindow::closeEvent(QCloseEvent* event){if(confirmDiscard()){clearRecovery();event->accept();}else event->ignore();}
void MainWindow::updateDirtyUi(){const auto path=m_filePath.isEmpty()?tr("New unsaved pack"):m_filePath;m_pathLabel->setText(path);setWindowTitle(QStringLiteral("%1ChipLab — Chips Challenge Level Editor").arg(m_dirty?QStringLiteral("* "):QString()));}

void MainWindow::launchTestPlay(){
    if(!currentLevel())return;
    if(m_testProcess->state()!=QProcess::NotRunning){m_relaunchPending=true;m_testProcess->terminate();QTimer::singleShot(1200,this,[this]{if(m_relaunchPending&&m_testProcess->state()!=QProcess::NotRunning)m_testProcess->kill();});statusBar()->showMessage(tr("Closing the running game and relaunching the edited level…"));return;}
    applyProperties();QVector<int> players;for(int i=0;i<currentLevel()->top.size();++i)if(currentLevel()->top[i]>=0x6c&&currentLevel()->top[i]<=0x6f)players.push_back(i);
    if(players.isEmpty()){QMessageBox::warning(this,tr("Cannot test level"),tr("This level has no Chip start tile in its top layer."));return;}
    int player=(m_lastTestLevel==m_current&&players.contains(m_lastTestCell))?m_lastTestCell:-1;
    if(player<0){QStringList choices;for(int cell:players){const int tile=currentLevel()->top[cell];const QString facing=tile==0x6c?tr("north"):tile==0x6d?tr("west"):tile==0x6e?tr("south"):tr("east");choices<<tr("(%1, %2), facing %3").arg(cell%32).arg(cell/32).arg(facing);}bool ok=false;const QString choice=QInputDialog::getItem(this,tr("Choose Chip start"),tr("Test Play start tile:"),choices,0,false,&ok);if(!ok)return;player=players[choices.indexOf(choice)];}
    m_lastTestLevel=m_current;m_lastTestCell=player;
    QString executable=QSettings().value(QStringLiteral("gameExecutable")).toString();
    if(!QFileInfo::exists(executable))executable=QFileDialog::getOpenFileName(this,tr("Select the Chips Challenge game executable"),{},tr("Chips Challenge executable (chips-native.exe chips-native);;All files (*)"));
    if(executable.isEmpty())return;QSettings().setValue(QStringLiteral("gameExecutable"),executable);
    m_testDirectory=std::make_unique<QTemporaryDir>();if(!m_testDirectory->isValid()){QMessageBox::critical(this,tr("Test play"),tr("Could not create a temporary pack."));return;}
    const auto temporaryPack=m_testDirectory->filePath(QStringLiteral("ChipLab-TestPlay.dat"));
    try{chiplab::savePack(temporaryPack,m_levels);}catch(const std::exception& e){QMessageBox::critical(this,tr("Test play"),QString::fromLocal8Bit(e.what()));return;}
    const int x=player%32,y=player/32;
    m_testProcess->setWorkingDirectory(QFileInfo(executable).absolutePath());
    m_testProcess->start(executable,{temporaryPack,QStringLiteral("--debug-start"),QString::number(currentLevel()->number),QString::number(x),QString::number(y)});
    statusBar()->showMessage(tr("Launching test play; close the game to return here. ChipLab edits remain in memory."));
}
