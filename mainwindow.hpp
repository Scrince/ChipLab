#pragma once

#include "pack.hpp"

#include <QMainWindow>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QVector>

#include <memory>

class QListWidget;
class QLineEdit;
class QSpinBox;
class QLabel;
class QComboBox;
class QListWidgetItem;
class QLineEdit;
class QProcess;
class QTimer;
class QCloseEvent;
class QSpinBox;
class MapView;
class QUndoStack;
class QTemporaryDir;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    bool openPack(const QString& filePath);
    void applyTileChanges(const QVector<int>& cells, const QVector<int>& values, bool topLayer);
    void setCurrentLevelIndex(int index);
    void restorePack(const QVector<chiplab::Level>& levels, int current);
private slots:
    void newPack();
    void openDialog();
    void save();
    void saveAs();
    void selectionChanged();
    void addLevel();
    void duplicateLevel();
    void deleteLevel();
    void showDiagnostics();
    void bulkEditProperties();
    void bulkReplaceTiles();
    void saveRecovery();
    void offerRecovery();
    void clearRecovery();
    void applyProperties();
    void editSpecialData();
    void importLevel();
    void exportLevel();
    void filterLevels(const QString& query);
    void moveLevel(int from, int to);
    void paintTile(int index, bool topLayer, int tile);
    void updateDirtyUi();
    void filterPalette(const QString& query);
    void launchTestPlay();
    bool confirmDiscard();
protected:
    void closeEvent(QCloseEvent* event) override;
private:
    void createUi();
    void refreshList();
    void showLevel();
    bool saveTo(const QString& path);
    void pushPackEdit(const QString& text, QVector<chiplab::Level> before, int beforeCurrent);
    void refreshDirtyFromUndo();
    chiplab::Level* currentLevel();
    QVector<chiplab::Level> m_levels;
    QString m_filePath;
    int m_current{};
    QListWidget* m_levelList{};
    QLineEdit* m_levelSearch{};
    QLineEdit* m_title{};
    QLineEdit* m_hint{};
    QLineEdit* m_password{};
    QSpinBox* m_number{};
    QSpinBox* m_time{};
    QSpinBox* m_chips{};
    QSpinBox* m_tile{};
    QSpinBox* m_brush{};
    QComboBox* m_layer{};
    QComboBox* m_tool{};
    QComboBox* m_mapType{};
    QListWidget* m_palette{};
    QLabel* m_pathLabel{};
    MapView* m_map{};
    QUndoStack* m_undo{};
    QProcess* m_testProcess{};
    QTimer* m_recoveryDebounce{};
    std::unique_ptr<QTemporaryDir> m_testDirectory;
    bool m_dirty{};
    bool m_restoring{};
    bool m_relaunchPending{};
    int m_lastTestLevel{-1};
    int m_lastTestCell{-1};
};
