#pragma once
#include <QMainWindow>
#include <QListWidget>
#include <QLineEdit>
#include <QSpinBox>
#include <QComboBox>
#include <QCheckBox>
#include <QLabel>
#include <QStackedWidget>
#include <QTabWidget>
#include "DataManager.h"
#include "PieViewerWidget.h"

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override;

private slots:
    void onSaveAll();
    void onRestoreBackup();
    void onLaunchTest();
    void onImportTexturedModel();

    void onModeEditExisting();
    void onModeCreateNew();
    void onCreateNewBody();
    void onCreateNewStructure();
    void onCreateNewWeapon();

    void onWeaponItemClicked(QListWidgetItem* item);
    void onApplyWeaponPreset(int idx);
    void updateWeaponFromUi();

    void onBodyItemClicked(QListWidgetItem* item);
    void updateBodyFromUi();

    void onStructItemClicked(QListWidgetItem* item);
    void updateStructFromUi();

    void onBlockPaletteClicked(QListWidgetItem* item);
    void onDeleteSelectedBlock();
    void onSnapToggled(bool checked);
    void onPieTextureChanged(const QString& texName);
    void onBrowsePieTexture();
    void onBodySwatchChanged(int idx);
    void onSavePieMeta();

private:
    DataManager m_dm;
    PieViewerWidget* m_viewer = nullptr;
    bool m_loadingUi = false;

    QStackedWidget* m_modeStack = nullptr;
    QTabWidget* m_editTabs = nullptr;
    QTabWidget* m_propTabs = nullptr;

    QListWidget *m_playerStructList = nullptr;
    QListWidget *m_playerBodyList = nullptr;
    QListWidget *m_weaponList = nullptr;
    QListWidget *m_utilityList = nullptr;
    QListWidget *m_scavUnitList = nullptr;
    QListWidget *m_scavStructList = nullptr;
    QListWidget *m_miscEnvList = nullptr;
    QListWidget *m_blockPalette = nullptr;
    QListWidget *m_propPalette = nullptr;

    QLineEdit *m_weapId, *m_weapName, *m_weapModel, *m_bodyId, *m_bodyName, *m_bodyModel, *m_structId, *m_structName, *m_structModel;
    QSpinBox *m_weapDmg, *m_weapPause, *m_weapReload, *m_weapRounds, *m_weapRange;
    QSpinBox *m_bodyHp, *m_bodyArmKin, *m_bodyArmHeat, *m_bodyPower, *m_bodyWeight, *m_bodyBuildPts, *m_bodyBuildPwr;
    QSpinBox *m_structHp, *m_structArmour, *m_structWidth, *m_structBreadth, *m_structBuildPts, *m_structBuildPwr;
    QComboBox *m_weapSubClass, *m_weapPreset, *m_bodySize, *m_structType, *m_structWeapon;
    QCheckBox *m_weapDesignable, *m_bodyDesignable, *m_snapCheck, *m_propMirrorCheck;
    QLabel *m_weapDpsLabel;
    QComboBox *m_pieTexCombo, *m_swatchCombo, *m_sheenCombo, *m_partCombo;

    void refreshLists();
    void refreshTextureList();
    void syncPieControlsFromViewer();
    void loadWeaponById(const QString& id);
    void loadBodyById(const QString& id);
    void loadStructById(const QString& id);
    QString formatDisplayName(const QString& id, const QString& fallbackName) const;
    void addNamedItem(QListWidget* list, const QString& id, const QString& prefix = QString());
    QRectF currentSwatchRect() const;

    static bool isScavId(const QString& id);
    static bool isUtilityIdOrSubClass(const QString& id, const QString& subClass);
    static bool isMiscEnvStruct(const QString& id, const QString& type);
};





