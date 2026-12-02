#include "MainWindow.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QPushButton>
#include <QToolBar>
#include <QMessageBox>
#include <QInputDialog>
#include <QFileDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QCoreApplication>
#include <QApplication>
#include <QKeyEvent>
#include <QDir>

bool MainWindow::isScavId(const QString& id) {
    QString u = id.toUpper();
    return u.contains("BABA") || u.contains("SCAV") || u.startsWith("B1BODY") || u.startsWith("B2BODY") ||
           u.startsWith("B3BODY") || u.startsWith("B4BODY") || u.startsWith("BUS") || u.startsWith("FIRE") ||
           u.contains("MONSTER") || u.contains("TRIBE");
}

bool MainWindow::isUtilityIdOrSubClass(const QString& id, const QString& subClass) {
    QString u = id.toUpper(), sc = subClass.toUpper();
    return sc == "COMMAND" || sc == "REPAIR" || sc == "ELECTRONIC" || sc == "CONSTRUCT" || sc == "SENSOR" ||
           u.contains("SENSOR") || u.contains("REPAIR") || u.contains("RADAR") || u.contains("SPADE") ||
           u.contains("COMMAND") || u.contains("ECM") || u.contains("NEXUSLINK") || u.contains("CB") || u.contains("VTOL");
}

bool MainWindow::isMiscEnvStruct(const QString& id, const QString& type) {
    QString u = id.toUpper(), t = type.toUpper();
    return t == "FEATURE" || t == "GENERIC" || t == "RESOURCE" || t == "ARTIFACT" ||
           u.contains("RUIN") || u.contains("SHACK") || u.contains("TREE") || u.contains("BARREL") ||
           u.contains("CRATE") || u.contains("BOULDER") || u.contains("WRECK") || u.contains("DEBRIS") ||
           u.contains("SKYSCRAPER") || u.contains("BLDG") || u.contains("CIV") || u.contains("HUT") || u.contains("OIL");
}

QString MainWindow::formatDisplayName(const QString& id, const QString& fallbackName) const {
    QString raw = m_dm.namesMap.value(id, fallbackName).trimmed();
    if (raw.isEmpty() || raw == id) return id;
    return QString("%1  (%2)").arg(raw, id);
}

void MainWindow::addNamedItem(QListWidget* list, const QString& id, const QString& prefix) {
    QString label = prefix.isEmpty() ? formatDisplayName(id, id) : QString("[%1] %2").arg(prefix, formatDisplayName(id, id));
    auto* item = new QListWidgetItem(label, list);
    item->setData(Qt::UserRole, id);
}

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("Warzone 2120: Blue Project - Sequel Asset & Unit Studio");
    resize(1500, 800);
    QString repoRoot = "C:/Games/warzone2100_source";
    if (!QDir(repoRoot).exists()) repoRoot = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../../..");
    m_dm.loadWorkspace(repoRoot);

    auto* tb = addToolBar("Main");
    connect(tb->addAction("Save All (Auto-Backup)"), &QAction::triggered, this, &MainWindow::onSaveAll);
    connect(tb->addAction("Undo Last Save"), &QAction::triggered, this, &MainWindow::onRestoreBackup);
    connect(tb->addAction("Import Textured .OBJ -> .PIE"), &QAction::triggered, this, &MainWindow::onImportTexturedModel);
    connect(tb->addAction("Test in 2p-Urban_Melee"), &QAction::triggered, this, &MainWindow::onLaunchTest);

    auto* host = new QWidget(this);
    auto* rootLay = new QHBoxLayout(host);

    auto* leftCol = new QVBoxLayout;
    auto* modeBar = new QHBoxLayout;
    auto* btnModeEdit = new QPushButton("Edit Existing");
    auto* btnModeNew  = new QPushButton("Create New");
    btnModeEdit->setCheckable(true); btnModeNew->setCheckable(true);
    btnModeEdit->setChecked(true);
    btnModeEdit->setStyleSheet("QPushButton { font-weight: bold; padding: 8px; } QPushButton:checked { background-color: #1f5c8f; color: white; }");
    btnModeNew->setStyleSheet("QPushButton { font-weight: bold; padding: 8px; } QPushButton:checked { background-color: #1f7a4c; color: white; }");
    modeBar->addWidget(btnModeEdit);
    modeBar->addWidget(btnModeNew);
    leftCol->addLayout(modeBar);

    connect(btnModeEdit, &QPushButton::clicked, this, [this, btnModeEdit, btnModeNew]() {
        btnModeEdit->setChecked(true); btnModeNew->setChecked(false); onModeEditExisting();
    });
    connect(btnModeNew, &QPushButton::clicked, this, [this, btnModeEdit, btnModeNew]() {
        btnModeNew->setChecked(true); btnModeEdit->setChecked(false); onModeCreateNew();
    });

    m_modeStack = new QStackedWidget(this);

    auto* editPage = new QWidget;
    auto* editLay = new QVBoxLayout(editPage);
    editLay->setContentsMargins(0, 4, 0, 0);
    m_editTabs = new QTabWidget(this);
    m_playerStructList = new QListWidget;
    m_playerBodyList   = new QListWidget;
    m_weaponList       = new QListWidget;
    m_utilityList      = new QListWidget;
    m_scavUnitList     = new QListWidget;
    m_scavStructList   = new QListWidget;
    m_miscEnvList      = new QListWidget;

    m_editTabs->addTab(m_playerStructList, "Player Structures");
    m_editTabs->addTab(m_playerBodyList,   "Player Bodies");
    m_editTabs->addTab(m_weaponList,       "Weapons");
    m_editTabs->addTab(m_utilityList,      "Utilities");
    m_editTabs->addTab(m_scavUnitList,     "Scav Units");
    m_editTabs->addTab(m_scavStructList,   "Scav Structures");
    m_editTabs->addTab(m_miscEnvList,      "Misc");
    editLay->addWidget(m_editTabs, 1);

    m_propTabs = new QTabWidget(this);
    auto* wFormW = new QWidget; auto* wForm = new QFormLayout(wFormW);
    m_weapId = new QLineEdit; m_weapId->setReadOnly(true); m_weapName = new QLineEdit; m_weapModel = new QLineEdit;
    m_weapPreset = new QComboBox; m_weapPreset->addItems({"-- Apply Function Preset --", "Direct Cannon", "Rapid Autocannon", "Long-Range Artillery", "EMP Disable", "Flame DOT", "Anti-Air Flak", "Repair Turret"});
    m_weapSubClass = new QComboBox; m_weapSubClass->setEditable(true); m_weapSubClass->addItems({"CANNON", "MACHINE GUN", "ROCKET", "MISSILE", "FLAME", "ENERGY", "EMP", "MORTAR", "HOWITZER", "AA GUN", "COMMAND", "REPAIR"});
    m_weapDmg = new QSpinBox; m_weapDmg->setRange(1, 50000); m_weapPause = new QSpinBox; m_weapPause->setRange(1, 1000);
    m_weapRounds = new QSpinBox; m_weapRounds->setRange(0, 100); m_weapReload = new QSpinBox; m_weapReload->setRange(0, 2000);
    m_weapRange = new QSpinBox; m_weapRange->setRange(64, 16384); m_weapDesignable = new QCheckBox("Player Designable");
    m_weapDpsLabel = new QLabel("DPS: -");
    wForm->addRow("ID:", m_weapId); wForm->addRow("Proper Name:", m_weapName); wForm->addRow("Preset:", m_weapPreset);
    wForm->addRow("SubClass:", m_weapSubClass); wForm->addRow("PIE Model:", m_weapModel); wForm->addRow("Damage:", m_weapDmg);
    wForm->addRow("Fire Pause:", m_weapPause); wForm->addRow("Rounds/Reload:", m_weapRounds); wForm->addRow("Max Range:", m_weapRange);
    wForm->addRow("", m_weapDesignable); wForm->addRow("Stats:", m_weapDpsLabel);
    m_propTabs->addTab(wFormW, "Weapon / Utility Stats");

    auto* bFormW = new QWidget; auto* bForm = new QFormLayout(bFormW);
    m_bodyId = new QLineEdit; m_bodyId->setReadOnly(true); m_bodyName = new QLineEdit; m_bodyModel = new QLineEdit;
    m_bodySize = new QComboBox; m_bodySize->addItems({"LIGHT", "MEDIUM", "HEAVY", "SUPER HEAVY"});
    m_bodyHp = new QSpinBox; m_bodyHp->setRange(10, 100000); m_bodyArmKin = new QSpinBox; m_bodyArmKin->setRange(0, 500);
    m_bodyArmHeat = new QSpinBox; m_bodyArmHeat->setRange(0, 500); m_bodyPower = new QSpinBox; m_bodyPower->setRange(100, 100000);
    m_bodyWeight = new QSpinBox; m_bodyWeight->setRange(100, 100000); m_bodyBuildPts = new QSpinBox; m_bodyBuildPts->setRange(10, 10000);
    m_bodyBuildPwr = new QSpinBox; m_bodyBuildPwr->setRange(10, 10000); m_bodyDesignable = new QCheckBox("Player Designable");
    bForm->addRow("ID:", m_bodyId); bForm->addRow("Proper Name:", m_bodyName); bForm->addRow("PIE Model:", m_bodyModel);
    bForm->addRow("Class:", m_bodySize); bForm->addRow("Hitpoints:", m_bodyHp); bForm->addRow("Kinetic/Heat:", m_bodyArmKin);
    bForm->addRow("Engine/Weight:", m_bodyPower); bForm->addRow("Build Pts/Pwr:", m_bodyBuildPts); bForm->addRow("", m_bodyDesignable);
    m_propTabs->addTab(bFormW, "Body Stats");

    auto* sFormW = new QWidget; auto* sForm = new QFormLayout(sFormW);
    m_structId = new QLineEdit; m_structId->setReadOnly(true); m_structName = new QLineEdit; m_structModel = new QLineEdit;
    m_structType = new QComboBox; m_structType->setEditable(true);
    m_structType->addItems({"DEFENSE", "WALL", "FACTORY", "CYBORG FACTORY", "VTOL FACTORY", "RESEARCH", "POWER GENERATOR", "RESOURCE EXTRACTOR", "HQ", "REPAIR FACILITY", "REARM PAD", "FEATURE"});
    m_structWeapon = new QComboBox; m_structWeapon->setEditable(true);
    m_structHp = new QSpinBox; m_structHp->setRange(50, 200000); m_structArmour = new QSpinBox; m_structArmour->setRange(0, 500);
    m_structWidth = new QSpinBox; m_structWidth->setRange(1, 8); m_structBreadth = new QSpinBox; m_structBreadth->setRange(1, 8);
    m_structBuildPts = new QSpinBox; m_structBuildPts->setRange(10, 20000); m_structBuildPwr = new QSpinBox; m_structBuildPwr->setRange(10, 20000);
    sForm->addRow("ID:", m_structId); sForm->addRow("Proper Name:", m_structName); sForm->addRow("Type:", m_structType);
    sForm->addRow("Weapon:", m_structWeapon); sForm->addRow("PIE Model:", m_structModel); sForm->addRow("HP/Armor:", m_structHp);
    sForm->addRow("Width/Breadth:", m_structWidth); sForm->addRow("Build Pts/Pwr:", m_structBuildPts);
    m_propTabs->addTab(sFormW, "Structure Stats");
    editLay->addWidget(m_propTabs, 1);
    m_modeStack->addWidget(editPage);

    auto* newPage = new QWidget;
    auto* newLay = new QVBoxLayout(newPage);
    newLay->addWidget(new QLabel("<h3>Create New Sequel Asset</h3><p>Choose what to build in the 3D Studio:</p>"));
    auto* btnNewBody = new QPushButton("Create New Body\n(Build Chassis with 3D Block Builder)");
    auto* btnNewStruct = new QPushButton("Create New Structure\n(Build HQ, Factory, Defense or Ruin with Scale Presets)");
    auto* btnNewWeapon = new QPushButton("Create New Weapon\n(Assemble Turret from Existing Components)");
    btnNewBody->setMinimumHeight(64); btnNewStruct->setMinimumHeight(64); btnNewWeapon->setMinimumHeight(64);
    newLay->addWidget(btnNewBody);
    newLay->addWidget(btnNewStruct);
    newLay->addWidget(btnNewWeapon);
    newLay->addStretch(1);
    m_modeStack->addWidget(newPage);

    leftCol->addWidget(m_modeStack, 1);
    rootLay->addLayout(leftCol, 3);

    auto* centerPane = new QVBoxLayout;
    auto* topCtrl = new QHBoxLayout;
    m_snapCheck = new QCheckBox("Snap to Grid (8u)"); m_snapCheck->setChecked(true);
    auto* btnDelBlk = new QPushButton("Delete Selected Block");
    topCtrl->addWidget(m_snapCheck); topCtrl->addWidget(btnDelBlk);
    centerPane->addLayout(topCtrl);
    m_viewer = new PieViewerWidget(this); m_viewer->setRepoRoot(repoRoot); qApp->installEventFilter(this);
    centerPane->addWidget(m_viewer, 1);

    auto* botForm = new QFormLayout;
    auto* texRow = new QHBoxLayout;
    m_pieTexCombo = new QComboBox; m_pieTexCombo->setEditable(false); auto* btnBrowseTex = new QPushButton("Browse PNG...");
    texRow->addWidget(m_pieTexCombo, 1); texRow->addWidget(btnBrowseTex);
    m_partCombo = new QComboBox;
    botForm->addRow("Selected Part:", m_partCombo);
    botForm->addRow("Base Texture Page:", texRow);
    m_swatchCombo = new QComboBox;
    m_swatchCombo->addItems({
        "Slot 1: Gunmetal Steel (Riveted / Horizontal Ribbed)",
        "Slot 2: Olive Drab Armor (Riveted / Horizontal Ribbed)",
        "Slot 3: Stealth Carbon (Riveted / Horizontal Ribbed)",
        "Slot 4: Desert Tan (Riveted / Horizontal Ribbed)",
        "Slot 5: Vanguard Blue (Riveted / Welded Seam)",
        "Slot 6: Crimson Assault (Riveted / Welded Seam)",
        "Slot 7: Hazard Yellow (Stripes / Welded Seam)",
        "Slot 8: Reactor Cyan (Grille / Welded Seam)",
        "Slot 9: Light Alloy (Riveted / Vertical Ribbed)",
        "Slot 10: Forest Camo (Riveted / Vertical Ribbed)",
        "Slot 11: Obsidian Plate (Riveted / Vertical Ribbed)",
        "Slot 12: Sandstorm Plate (Riveted / Vertical Ribbed)",
        "Slot 13: Cobalt Deck (Riveted / Diamond Tread)",
        "Slot 14: Rust-Red Deck (Riveted / Diamond Tread)",
        "Slot 15: Amber Hazard (Stripes / Diamond Tread)",
        "Slot 16: Brushed Titanium (Plate / Diamond Tread)"
    });
    botForm->addRow("Block Color / Paint:", m_swatchCombo);
    m_sheenCombo = new QComboBox;
    m_sheenCombo->addItems({"Matte Tactical Finish", "Brushed Steel Sheen (Default)", "Polished Chrome / Gloss", "Anodized Titanium Specular"});
    m_sheenCombo->setCurrentIndex(1);
    botForm->addRow("Metallic Sheen:", m_sheenCombo);
    auto* propCtrlRow = new QHBoxLayout;
    m_propMirrorCheck = new QCheckBox("Mirror Left/Right (X-Axis)");
    m_propMirrorCheck->setChecked(true);
    auto* btnClearProp = new QPushButton("Remove Propulsion");
    auto* btnRaiseHull = new QPushButton("Hull +4u");
    auto* btnLowerHull = new QPushButton("Hull -4u");
    propCtrlRow->addWidget(btnRaiseHull);
    propCtrlRow->addWidget(btnLowerHull);
    propCtrlRow->addWidget(m_propMirrorCheck);
    propCtrlRow->addWidget(btnClearProp);
    botForm->addRow("Propulsion Mirror:", propCtrlRow);    auto* btnSavePie = new QPushButton("Save 3D Mesh & Blocks to .PIE");
    botForm->addRow("", btnSavePie);
    centerPane->addLayout(botForm);
    rootLay->addLayout(centerPane, 3);

    auto* sideLay = new QVBoxLayout;
    sideLay->addWidget(new QLabel("<b>BLOCK SHAPES</b><br><small>Click shape to spawn.<br>Double-LMB: Grab<br>LMB/RMB: Drop<br>Hold R: 3D Rotate</small>"));
    m_blockPalette = new QListWidget; m_blockPalette->setMaximumWidth(175);
    m_blockPalette->addItems({"Box Hull Block", "Assault Wedge (Front)", "Rear Slope / Deck", "Corner Armor Slope", "Bunker Pyramid", "Turret + Barrel", "Side Sponson (Tapered)", "Reactor Core", "Flat Armor Plate (Thin)", "Side Armor Skirt", "Heavy Strut / Beam", "Octagonal Turret Ring", "Twin Thruster Pod", "Sensor / Radar Mast", "Sloped Edge (45 Chamfer)", "Curved Carapace Shell", "Armored Dome", "Double-Bevel Roof", "Fighter Canopy (Sloped Glass)", "Gunship Bubble Cockpit", "Armored Visor Cockpit", "Forward Command Cab", "Recon Sensor Pod Canopy"});
    sideLay->addWidget(m_blockPalette, 2);
    sideLay->addWidget(new QLabel("<b>PROPULSION</b><br><small>Click to grab &amp; mirror.<br>Auto-scales to body size.<br>Ctrl+Wheel: Resize</small>"));
    m_propPalette = new QListWidget; m_propPalette->setMaximumWidth(175);
    m_propPalette->addItems({
        "Wheels (Off-Road)",
        "Half-Tracks (Assault)",
        "Heavy Tracks (MBT)",
        "Super-Heavy Twin Tracks",
        "Hovercraft Skirt",
        "Mech / Cyborg Legs",
        "Arachnid Quad-Pods",
        "VTOL Twin Jet Pods"
    });
    sideLay->addWidget(m_propPalette, 1);
    rootLay->addLayout(sideLay, 1);
    setCentralWidget(host);

    refreshLists(); refreshTextureList();
    connect(btnNewBody, &QPushButton::clicked, this, &MainWindow::onCreateNewBody);
    connect(btnNewStruct, &QPushButton::clicked, this, &MainWindow::onCreateNewStructure);
    connect(btnNewWeapon, &QPushButton::clicked, this, &MainWindow::onCreateNewWeapon);

    connect(m_blockPalette, &QListWidget::itemClicked, this, &MainWindow::onBlockPaletteClicked);
    connect(m_snapCheck, &QCheckBox::toggled, this, &MainWindow::onSnapToggled);
    connect(btnDelBlk, &QPushButton::clicked, this, &MainWindow::onDeleteSelectedBlock);
    connect(m_pieTexCombo, &QComboBox::currentTextChanged, this, &MainWindow::onPieTextureChanged);
    connect(m_partCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) { if (!m_loadingUi && m_viewer) m_viewer->selectBlock(idx - 1); });
    connect(m_viewer, &PieViewerWidget::selectionChanged, this, &MainWindow::syncPieControlsFromViewer);
    connect(m_viewer, &PieViewerWidget::meshChanged, this, [this]() {
        if (!m_loadingUi && m_viewer && m_bodyHp && m_bodySize && m_editTabs && m_editTabs->currentIndex() == 1 && m_propTabs && m_propTabs->currentIndex() == 1) {
            m_bodyHp->setValue(m_viewer->computeRecommendedHitpoints(m_bodySize->currentText()));
        }
    });
    connect(btnBrowseTex, &QPushButton::clicked, this, &MainWindow::onBrowsePieTexture);
    connect(m_swatchCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onBodySwatchChanged);
    connect(m_sheenCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) { if (m_viewer) m_viewer->setSheenMode(idx); });
    connect(m_propPalette, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item || !m_viewer) return;
        float scale = 1.0f;
        QString sz = m_bodySize ? m_bodySize->currentText() : "MEDIUM";
        if (sz == "LIGHT") scale = 0.85f;
        else if (sz == "HEAVY") scale = 1.25f;
        else if (sz == "SUPER HEAVY") scale = 1.50f;
        m_viewer->grabPropulsion(m_propPalette->row(item), m_propMirrorCheck->isChecked(), scale);
        m_viewer->setFocus();
    });
    connect(m_propMirrorCheck, &QCheckBox::toggled, this, [this](bool chk) { if (m_viewer) m_viewer->setPropulsionMirror(chk); });
    connect(btnRaiseHull, &QPushButton::clicked, this, [this]() { if (m_viewer) m_viewer->shiftAllPartsY(4.0f); });
    connect(btnLowerHull, &QPushButton::clicked, this, [this]() { if (m_viewer) m_viewer->shiftAllPartsY(-4.0f); });
    connect(btnClearProp, &QPushButton::clicked, this, [this]() { if (m_viewer) m_viewer->clearPropulsionMount(); if (m_propPalette) m_propPalette->clearSelection(); });
    auto bindList = [&](QListWidget* lw, int tabIdx, auto slotFn) {
        connect(lw, &QListWidget::itemClicked, this, [this, tabIdx, slotFn](QListWidgetItem* it) {
            m_propTabs->setCurrentIndex(tabIdx);
            (this->*slotFn)(it);
        });
    };
    bindList(m_playerStructList, 2, &MainWindow::onStructItemClicked);
    bindList(m_playerBodyList,   1, &MainWindow::onBodyItemClicked);
    bindList(m_weaponList,       0, &MainWindow::onWeaponItemClicked);
    bindList(m_utilityList,      0, &MainWindow::onWeaponItemClicked);
    bindList(m_scavStructList,   2, &MainWindow::onStructItemClicked);
    bindList(m_miscEnvList,      2, &MainWindow::onStructItemClicked);

    connect(m_scavUnitList, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        if (!it) return;
        QString id = it->data(Qt::UserRole).toString();
        if (m_dm.bodies.contains(id)) { m_propTabs->setCurrentIndex(1); loadBodyById(id); }
        else { m_propTabs->setCurrentIndex(0); loadWeaponById(id); }
    });

    connect(m_weapPreset, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onApplyWeaponPreset);
    for (QWidget* w : std::vector<QWidget*>{m_weapName, m_weapModel, m_weapDmg, m_weapPause, m_weapRounds, m_weapReload, m_weapRange, m_weapSubClass, m_weapDesignable}) {
        if (auto* le = qobject_cast<QLineEdit*>(w)) connect(le, &QLineEdit::textEdited, this, &MainWindow::updateWeaponFromUi);
        if (auto* sb = qobject_cast<QSpinBox*>(w)) connect(sb, QOverload<int>::of(&QSpinBox::valueChanged), this, &MainWindow::updateWeaponFromUi);
        if (auto* cb = qobject_cast<QComboBox*>(w)) connect(cb, &QComboBox::currentTextChanged, this, &MainWindow::updateWeaponFromUi);
        if (auto* chk = qobject_cast<QCheckBox*>(w)) connect(chk, &QCheckBox::toggled, this, &MainWindow::updateWeaponFromUi);
    }
    for (QWidget* w : std::vector<QWidget*>{m_bodyName, m_bodyModel, m_bodyHp, m_bodyArmKin, m_bodyArmHeat, m_bodyPower, m_bodyWeight, m_bodyBuildPts, m_bodyBuildPwr, m_bodySize, m_bodyDesignable}) {
        if (auto* le = qobject_cast<QLineEdit*>(w)) connect(le, &QLineEdit::textEdited, this, &MainWindow::updateBodyFromUi);
        if (auto* sb = qobject_cast<QSpinBox*>(w)) connect(sb, QOverload<int>::of(&QSpinBox::valueChanged), this, &MainWindow::updateBodyFromUi);
        if (auto* cb = qobject_cast<QComboBox*>(w)) connect(cb, &QComboBox::currentTextChanged, this, &MainWindow::updateBodyFromUi);
        if (auto* chk = qobject_cast<QCheckBox*>(w)) connect(chk, &QCheckBox::toggled, this, &MainWindow::updateBodyFromUi);
    }
    for (QWidget* w : std::vector<QWidget*>{m_structName, m_structModel, m_structHp, m_structArmour, m_structWidth, m_structBreadth, m_structBuildPts, m_structBuildPwr, m_structType, m_structWeapon}) {
        if (auto* le = qobject_cast<QLineEdit*>(w)) connect(le, &QLineEdit::textEdited, this, &MainWindow::updateStructFromUi);
        if (auto* sb = qobject_cast<QSpinBox*>(w)) connect(sb, QOverload<int>::of(&QSpinBox::valueChanged), this, &MainWindow::updateStructFromUi);
        if (auto* cb = qobject_cast<QComboBox*>(w)) connect(cb, &QComboBox::currentTextChanged, this, &MainWindow::updateStructFromUi);
    }
}

void MainWindow::onModeEditExisting() { if (m_modeStack) m_modeStack->setCurrentIndex(0); }
void MainWindow::onModeCreateNew()    { if (m_modeStack) m_modeStack->setCurrentIndex(1); }

void MainWindow::refreshLists() {
    m_playerStructList->clear(); m_playerBodyList->clear();
    m_weaponList->clear(); m_utilityList->clear();
    m_scavUnitList->clear(); m_scavStructList->clear(); m_miscEnvList->clear();
    m_structWeapon->clear(); m_structWeapon->addItem("");

    for (const QString& id : m_dm.weapons.keys()) {
        m_structWeapon->addItem(id);
        QJsonObject o = m_dm.weapons.value(id).toObject();
        QString sc = o.value("weaponSubClass").toString();
        bool des = o.value("designable").toInt(1) != 0;
        if (isScavId(id)) addNamedItem(m_scavUnitList, id, "Weapon");
        else if (isUtilityIdOrSubClass(id, sc)) addNamedItem(m_utilityList, id);
        else if (des) addNamedItem(m_weaponList, id);
        else addNamedItem(m_scavUnitList, id, "Special");
    }

    for (const QString& id : m_dm.bodies.keys()) {
        QJsonObject o = m_dm.bodies.value(id).toObject();
        bool des = o.value("designable").toInt(1) != 0;
        if (isScavId(id) || !des) addNamedItem(m_scavUnitList, id, "Body");
        else addNamedItem(m_playerBodyList, id);
    }

    for (const QString& id : m_dm.structures.keys()) {
        QJsonObject o = m_dm.structures.value(id).toObject();
        QString type = o.value("type").toString("DEFENSE");
        if (isScavId(id)) addNamedItem(m_scavStructList, id);
        else if (isMiscEnvStruct(id, type)) addNamedItem(m_miscEnvList, id);
        else addNamedItem(m_playerStructList, id);
    }

    m_playerStructList->sortItems(); m_playerBodyList->sortItems();
    m_weaponList->sortItems(); m_utilityList->sortItems();
    m_scavUnitList->sortItems(); m_scavStructList->sortItems(); m_miscEnvList->sortItems();
}

void MainWindow::refreshTextureList() {
    if (!m_pieTexCombo) return;
    QString cur = m_pieTexCombo->currentText();
    m_pieTexCombo->blockSignals(true);
    m_pieTexCombo->clear();

    // Always list our dedicated custom armor atlases first, plus any custom imported page-90+ textures
    QStringList customFirst = {"page-95-metal-plates.png", "page-96-welded-ribbed.png", "page-97-heavy-mech-armor.png", "page-98-cockpit-canopies.png"};
    QStringList seen;
    for (const QString& fn : customFirst) {
        if (QFileInfo::exists("C:/Games/warzone2100_source/data/mp/texpages/" + fn)) {
            seen.append(fn);
            m_pieTexCombo->addItem(fn);
        }
    }
    QDir d("C:/Games/warzone2100_source/data/mp/texpages");
    for (const QString& fn : d.entryList({"page-9*.png", "*custom*.png", "*sequel*.png"}, QDir::Files, QDir::Name)) {
        if (!seen.contains(fn, Qt::CaseInsensitive)) {
            seen.append(fn);
            m_pieTexCombo->addItem(fn);
        }
    }
    if (!cur.isEmpty() && seen.contains(cur, Qt::CaseInsensitive)) m_pieTexCombo->setCurrentText(cur);
    else if (m_pieTexCombo->count() > 0) m_pieTexCombo->setCurrentIndex(0);
    m_pieTexCombo->blockSignals(false);
}
void MainWindow::syncPieControlsFromViewer() {
    if (!m_viewer || !m_pieTexCombo) return;
    m_loadingUi = true;
    if (m_partCombo) {
        m_partCombo->blockSignals(true);
        m_partCombo->clear();
        m_partCombo->addItem("All Parts (Whole Model)");
        int cnt = m_viewer->blockCount();
        for (int i = 0; i < cnt; ++i) {
            m_partCombo->addItem(QString("Part #%1").arg(i + 1));
        }
        int sel = m_viewer->selectedBlockIndex();
        m_partCombo->setCurrentIndex((sel >= 0 && sel < cnt) ? (sel + 1) : 0);
        m_partCombo->blockSignals(false);
    }
    m_pieTexCombo->blockSignals(true);
    m_pieTexCombo->setCurrentText(m_viewer->textureName());
    m_pieTexCombo->blockSignals(false);
    m_loadingUi = false;
}
QRectF MainWindow::currentSwatchRect() const {
    int idx = m_swatchCombo ? qBound(0, m_swatchCombo->currentIndex(), 15) : 0;
    double col = (idx % 4) * 0.25;
    double row = (idx / 4) * 0.25;
    return QRectF(col + 0.01, row + 0.01, 0.23, 0.23);
}
void MainWindow::onBlockPaletteClicked(QListWidgetItem* item) {
    if (!item || !m_viewer || m_viewer->loadedPieName().isEmpty()) return;
    if (m_viewer->textureName().isEmpty()) { m_viewer->setTextureName("page-95-metal-plates.png"); syncPieControlsFromViewer(); }
    m_viewer->addBlock(m_blockPalette->row(item), currentSwatchRect()); m_viewer->setFocus();
}
void MainWindow::onDeleteSelectedBlock() { if (m_viewer) m_viewer->deleteSelectedBlock(); }
void MainWindow::onSnapToggled(bool checked) { if (m_viewer) m_viewer->setSnapEnabled(checked); }
void MainWindow::onPieTextureChanged(const QString& texName) { if (!m_loadingUi && m_viewer) m_viewer->setTextureName(texName); }
void MainWindow::onBodySwatchChanged(int idx) { if (!m_loadingUi && m_viewer) { if (m_viewer->textureName().isEmpty()) m_viewer->setTextureName("page-95-metal-plates.png"); m_viewer->applyUvRectToSelectedOrAll(currentSwatchRect()); } }
void MainWindow::onBrowsePieTexture() {
    if (!m_viewer || m_viewer->loadedPieName().isEmpty()) return;
    QString f = QFileDialog::getOpenFileName(this, "Select PNG Texture", "C:/Games", "PNG Textures (*.png)"); if (f.isEmpty()) return;
    QString fn = QFileInfo(f).fileName(), dst = "C:/Games/warzone2100_source/data/mp/texpages/" + fn;
    QDir().mkpath("C:/Games/warzone2100_source/data/mp/texpages");
    if (QFileInfo(f).absoluteFilePath() != QFileInfo(dst).absoluteFilePath()) { QFile::remove(dst); QFile::copy(f, dst); }
    refreshTextureList(); m_pieTexCombo->setCurrentText(fn); m_viewer->setTextureName(fn);
}
void MainWindow::onSavePieMeta() {
    if (m_viewer && !m_viewer->loadedPieName().isEmpty() && m_viewer->savePieChanges()) {
        QString cur = m_viewer->loadedPieName(); m_viewer->loadPieModel(cur);
        QMessageBox::information(this, "PIE Saved", "Saved 3D mesh & texture to:\n" + cur);
    }
}

void MainWindow::onWeaponItemClicked(QListWidgetItem* item) { if (item) loadWeaponById(item->data(Qt::UserRole).toString()); }
void MainWindow::loadWeaponById(const QString& id) {
    m_loadingUi = true; QJsonObject o = m_dm.weapons.value(id).toObject();
    m_weapId->setText(id); m_weapName->setText(m_dm.namesMap.value(id, o.value("name").toString()));
    m_weapModel->setText(o.value("model").toString()); m_weapSubClass->setCurrentText(o.value("weaponSubClass").toString());
    m_weapDmg->setValue(o.value("damage").toInt()); m_weapPause->setValue(o.value("firePause").toInt(10));
    m_weapRounds->setValue(o.value("numRounds").toInt()); m_weapReload->setValue(o.value("reloadTime").toInt());
    m_weapRange->setValue(o.value("longRange").toInt(1024)); m_weapDesignable->setChecked(o.value("designable").toInt(1) != 0);
    m_loadingUi = false; updateWeaponFromUi();
    if (m_viewer) { m_viewer->loadPieModel(m_weapModel->text()); syncPieControlsFromViewer(); }
}
void MainWindow::onApplyWeaponPreset(int idx) {
    if (m_loadingUi || idx <= 0) return;
    if (idx == 1) { m_weapSubClass->setCurrentText("CANNON"); m_weapDmg->setValue(180); m_weapPause->setValue(25); m_weapRange->setValue(1152); }
    else if (idx == 2) { m_weapSubClass->setCurrentText("MACHINE GUN"); m_weapDmg->setValue(35); m_weapPause->setValue(4); m_weapRange->setValue(896); }
    else if (idx == 3) { m_weapSubClass->setCurrentText("HOWITZER"); m_weapDmg->setValue(320); m_weapPause->setValue(60); m_weapRange->setValue(3840); }
    else if (idx == 4) { m_weapSubClass->setCurrentText("EMP"); m_weapDmg->setValue(10); m_weapPause->setValue(45); m_weapRange->setValue(1280); }
    else if (idx == 5) { m_weapSubClass->setCurrentText("FLAME"); m_weapDmg->setValue(65); m_weapPause->setValue(6); m_weapRange->setValue(512); }
    else if (idx == 6) { m_weapSubClass->setCurrentText("AA GUN"); m_weapDmg->setValue(95); m_weapPause->setValue(8); m_weapRange->setValue(1792); }
    else if (idx == 7) { m_weapSubClass->setCurrentText("REPAIR"); m_weapDmg->setValue(40); m_weapPause->setValue(10); m_weapRange->setValue(384); }
    m_weapPreset->setCurrentIndex(0);
}
void MainWindow::updateWeaponFromUi() {
    double dps = m_weapDmg->value() / (qMax(1, m_weapPause->value()) / 10.0);
    m_weapDpsLabel->setText(QString("DPS: %1 | Range: %2t").arg(dps, 0, 'f', 1).arg(m_weapRange->value() / 128.0, 0, 'f', 1));
    if (m_loadingUi || m_weapId->text().isEmpty()) return;
    QString id = m_weapId->text(); QJsonObject o = m_dm.weapons.value(id).toObject();
    o.insert("id", id); o.insert("name", m_weapName->text()); o.insert("model", m_weapModel->text()); o.insert("weaponSubClass", m_weapSubClass->currentText());
    o.insert("damage", m_weapDmg->value()); o.insert("firePause", m_weapPause->value()); o.insert("numRounds", m_weapRounds->value());
    o.insert("reloadTime", m_weapReload->value()); o.insert("longRange", m_weapRange->value()); o.insert("shortRange", m_weapRange->value() / 2);
    o.insert("designable", m_weapDesignable->isChecked() ? 1 : 0);
    m_dm.weapons.insert(id, o); m_dm.namesMap.insert(id, m_weapName->text());
    if (m_viewer) { m_viewer->loadPieModel(m_weapModel->text()); syncPieControlsFromViewer(); }
}

void MainWindow::onBodyItemClicked(QListWidgetItem* item) { if (item) loadBodyById(item->data(Qt::UserRole).toString()); }
void MainWindow::loadBodyById(const QString& id) {
    m_loadingUi = true; QJsonObject o = m_dm.bodies.value(id).toObject();
    m_bodyId->setText(id); m_bodyName->setText(m_dm.namesMap.value(id, o.value("name").toString()));
    m_bodyModel->setText(o.value("model").toString()); m_bodySize->setCurrentText(o.value("size").toString("MEDIUM"));
    m_bodyHp->setValue(o.value("hitpoints").toInt(200)); m_bodyArmKin->setValue(o.value("armourKinetic").toInt(10));
    m_bodyArmHeat->setValue(o.value("armourHeat").toInt(10)); m_bodyPower->setValue(o.value("powerOutput").toInt(5000));
    m_bodyWeight->setValue(o.value("weight").toInt(1500)); m_bodyBuildPts->setValue(o.value("buildPoints").toInt(150));
    m_bodyBuildPwr->setValue(o.value("buildPower").toInt(100)); m_bodyDesignable->setChecked(o.value("designable").toInt(1) != 0);
    m_loadingUi = false;
    if (m_viewer) { m_viewer->loadPieModel(m_bodyModel->text()); syncPieControlsFromViewer(); }
}
void MainWindow::updateBodyFromUi() {
    if (m_loadingUi || m_bodyId->text().isEmpty()) return;
    QString id = m_bodyId->text(); QJsonObject o = m_dm.bodies.value(id).toObject();
    o.insert("id", id); o.insert("name", m_bodyName->text()); o.insert("model", m_bodyModel->text()); o.insert("size", m_bodySize->currentText());
    o.insert("hitpoints", m_bodyHp->value()); o.insert("armourKinetic", m_bodyArmKin->value()); o.insert("armourHeat", m_bodyArmHeat->value());
    o.insert("powerOutput", m_bodyPower->value()); o.insert("weight", m_bodyWeight->value()); o.insert("buildPoints", m_bodyBuildPts->value());
    o.insert("buildPower", m_bodyBuildPwr->value()); o.insert("designable", m_bodyDesignable->isChecked() ? 1 : 0);
    m_dm.bodies.insert(id, o); m_dm.namesMap.insert(id, m_bodyName->text());
    if (m_viewer && m_viewer->hasPropulsionMount()) {
        float sc = (m_bodySize->currentText() == "LIGHT") ? 0.85f : (m_bodySize->currentText() == "HEAVY" ? 1.25f : (m_bodySize->currentText() == "SUPER HEAVY" ? 1.50f : 1.0f));
        m_viewer->setPropulsionScale(sc);
    }
    if (m_viewer) { m_viewer->loadPieModel(m_bodyModel->text()); syncPieControlsFromViewer(); }
}

void MainWindow::onStructItemClicked(QListWidgetItem* item) { if (item) loadStructById(item->data(Qt::UserRole).toString()); }
void MainWindow::loadStructById(const QString& id) {
    m_loadingUi = true; QJsonObject o = m_dm.structures.value(id).toObject();
    m_structId->setText(id); m_structName->setText(m_dm.namesMap.value(id, o.value("name").toString()));
    QJsonArray models = o.value("structureModel").toArray(); m_structModel->setText(models.isEmpty() ? "" : models.first().toString());
    m_structType->setCurrentText(o.value("type").toString("DEFENSE"));
    QJsonArray weaps = o.value("weapons").toArray(); m_structWeapon->setCurrentText(weaps.isEmpty() ? "" : weaps.first().toString());
    m_structHp->setValue(o.value("hitpoints").toInt(500)); m_structArmour->setValue(o.value("armour").toInt(15));
    m_structWidth->setValue(o.value("width").toInt(1)); m_structBreadth->setValue(o.value("breadth").toInt(1));
    m_structBuildPts->setValue(o.value("buildPoints").toInt(200)); m_structBuildPwr->setValue(o.value("buildPower").toInt(100));
    m_loadingUi = false;
    if (m_viewer) { m_viewer->loadPieModel(m_structModel->text()); syncPieControlsFromViewer(); }
}
void MainWindow::updateStructFromUi() {
    if (m_loadingUi || m_structId->text().isEmpty()) return;
    QString id = m_structId->text(); QJsonObject o = m_dm.structures.value(id).toObject();
    o.insert("id", id); o.insert("name", m_structName->text()); o.insert("type", m_structType->currentText());
    if (!m_structModel->text().isEmpty()) o.insert("structureModel", QJsonArray{m_structModel->text()});
    QString wpn = m_structWeapon->currentText().trimmed();
    if (!wpn.isEmpty()) o.insert("weapons", QJsonArray{wpn}); else o.remove("weapons");
    o.insert("hitpoints", m_structHp->value()); o.insert("armour", m_structArmour->value());
    o.insert("width", m_structWidth->value()); o.insert("breadth", m_structBreadth->value());
    o.insert("buildPoints", m_structBuildPts->value()); o.insert("buildPower", m_structBuildPwr->value());
    m_dm.structures.insert(id, o); m_dm.namesMap.insert(id, m_structName->text());
    if (m_viewer) { m_viewer->loadPieModel(m_structModel->text()); syncPieControlsFromViewer(); }
}

void MainWindow::onCreateNewBody() {
    QDialog dlg(this);
    dlg.setWindowTitle("Create New Body — Select 3D Tank Base Shape & Armor Texture");
    dlg.resize(920, 560);

    auto* mainLay = new QHBoxLayout(&dlg);
    auto* leftLay = new QVBoxLayout;
    leftLay->addWidget(new QLabel("<b>1. Choose Tank / Vehicle Base Hull:</b>"));

    QListWidget shapeList;
    shapeList.addItems({
        "01. Light Recon Buggy Hull",
        "02. Fast Assault Wedge Tank",
        "03. Medium Main Battle Tank (MBT)",
        "04. Twin-Sponson Heavy Cruiser",
        "05. Super-Heavy Mammoth Hull",
        "06. Arachnid / Walker Core Pod",
        "07. Hovercraft / Skimmer Chassis",
        "08. Artillery Carrier / Flatbed",
        "09. Stealth Angular Interceptor",
        "10. Bunker-Buster Siege Ram",
        "11. Command & Radar Carrier",
        "12. VTOL Gunship Fuselage"
    });
    shapeList.setCurrentRow(2);
    leftLay->addWidget(&shapeList, 1);

    QFormLayout form;
    QLineEdit idEd("Body_SequelMk1"), nameEd("Vanguard MBT Chassis");
    QComboBox sizeCb; sizeCb.addItems({"LIGHT (0.85x)", "MEDIUM (1.0x)", "HEAVY (1.2x)", "SUPER HEAVY (1.4x)"});
    sizeCb.setCurrentIndex(1);

    QComboBox texPageCb;
    for (int i = 0; i < m_pieTexCombo->count(); ++i) texPageCb.addItem(m_pieTexCombo->itemText(i));
    if (texPageCb.count() == 0) texPageCb.addItem("page-95-metal-plates.png");

    QComboBox paintCb;
    for (int i = 0; i < m_swatchCombo->count(); ++i) paintCb.addItem(m_swatchCombo->itemText(i));
    paintCb.setCurrentIndex(m_swatchCombo->currentIndex());

    form.addRow("Unique Body ID:", &idEd);
    form.addRow("Proper Display Name:", &nameEd);
    form.addRow("Weight Class / Scale:", &sizeCb);
    form.addRow("Armor Texture Atlas:", &texPageCb);
    form.addRow("Armor Paint / Finish:", &paintCb);
    leftLay->addLayout(&form);

    QDialogButtonBox btns(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    btns.button(QDialogButtonBox::Ok)->setText("Open Hull in 3D Block Builder");
    leftLay->addWidget(&btns);
    mainLay->addLayout(leftLay, 2);

    // Right side: Interactive 3D OpenGL Preview Viewport
    auto* rightLay = new QVBoxLayout;
    rightLay->addWidget(new QLabel("<b>Live 3D Hull Preview (Right-Click Drag to Orbit, Wheel to Zoom):</b>"));
    PieViewerWidget preview3D(&dlg);
    preview3D.setRepoRoot("C:/Games/warzone2100_source");
    preview3D.setMinimumSize(460, 440);
    rightLay->addWidget(&preview3D, 1);
    mainLay->addLayout(rightLay, 3);

    auto refreshPreview = [&]() {
        float mult = 1.0f;
        if (sizeCb.currentIndex() == 0) mult = 0.85f;
        else if (sizeCb.currentIndex() == 2) mult = 1.20f;
        else if (sizeCb.currentIndex() == 3) mult = 1.40f;

        int sw = qBound(0, paintCb.currentIndex(), 15);
        QRectF uv((sw % 4) * 0.25 + 0.01, (sw / 4) * 0.25 + 0.01, 0.23, 0.23);
        preview3D.loadTankBasePreset(qMax(0, shapeList.currentRow()), mult, texPageCb.currentText(), uv);
    };

    QObject::connect(&shapeList, &QListWidget::currentRowChanged, &dlg, [&](int) { refreshPreview(); });
    QObject::connect(&sizeCb, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, [&](int) { refreshPreview(); });
    QObject::connect(&texPageCb, &QComboBox::currentTextChanged, &dlg, [&](const QString&) { refreshPreview(); });
    QObject::connect(&paintCb, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, [&](int) { refreshPreview(); });
    QObject::connect(&btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(&btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    refreshPreview();
    if (dlg.exec() != QDialog::Accepted) return;

    QString newId = idEd.text().trimmed(); if (newId.isEmpty()) return;
    QString pieFile = newId.toLower() + ".pie";
    QStringList sizeNames = {"LIGHT", "MEDIUM", "HEAVY", "SUPER HEAVY"};

    QString baseId = m_dm.bodies.contains("Body5REC") ? "Body5REC" : m_dm.bodies.keys().value(0);
    QJsonObject obj = m_dm.bodies.value(baseId).toObject();
    obj.insert("id", newId); obj.insert("name", nameEd.text().trimmed());
    obj.insert("model", pieFile); obj.insert("size", sizeNames[qBound(0, sizeCb.currentIndex(), 3)]);
    obj.insert("designable", 1);
    if (m_viewer) obj.insert("hitpoints", m_viewer->computeRecommendedHitpoints(sizeNames[qBound(0, sizeCb.currentIndex(), 3)]));
    m_dm.bodies.insert(newId, obj);
    m_dm.namesMap.insert(newId, nameEd.text().trimmed());

    // Save the selected 3D tank base preset as the starting .pie file and load it into the main 3D Block Builder
    QString outPie = "C:/Games/warzone2100_source/data/mp/components/bodies/" + pieFile;
    QDir().mkpath("C:/Games/warzone2100_source/data/mp/components/bodies");
    PieViewerWidget::generatePrimitivePie(0, 10, 10, 10, "", outPie, "C:/Games/warzone2100_source/data/mp/texpages", texPageCb.currentText(), QRectF(0,0,1,1));

    if (m_viewer) {
        m_swatchCombo->setCurrentIndex(paintCb.currentIndex());
        m_viewer->loadPieModel(pieFile);
        float mult = (sizeCb.currentIndex() == 0) ? 0.85f : (sizeCb.currentIndex() == 2 ? 1.20f : (sizeCb.currentIndex() == 3 ? 1.40f : 1.0f));
        int sw = qBound(0, paintCb.currentIndex(), 15);
        QRectF uv((sw % 4) * 0.25 + 0.01, (sw / 4) * 0.25 + 0.01, 0.23, 0.23);
        m_viewer->loadTankBasePreset(qMax(0, shapeList.currentRow()), mult, texPageCb.currentText(), uv);
        m_viewer->savePieChanges();
        m_viewer->loadPieModel(pieFile);
        syncPieControlsFromViewer();
    }

    refreshLists();
    onModeEditExisting();
    m_editTabs->setCurrentIndex(1);
    m_propTabs->setCurrentIndex(1);
    loadBodyById(newId);
}
void MainWindow::onCreateNewStructure() {
    QDialog dlg(this); dlg.setWindowTitle("Create New Structure (Scale Presets -> 3D Block Builder)");
    QFormLayout form(&dlg);
    QLineEdit idEd("A0SequelFactory"), nameEd("Advanced Mech Factory");
    QComboBox scaleCb;
    scaleCb.addItems({
        "1x1 Guard Tower / Bunker (128w x 72h x 128d)",
        "1x1 Hardpoint / Emplacement (128w x 48h x 128d)",
        "2x2 Power Generator / Research Lab (256w x 96h x 256d)",
        "2x3 Heavy Vehicle Factory (256w x 120h x 384d)",
        "3x3 Command HQ / Fortress Core (384w x 144h x 384d)",
        "2x2 Ruined Skyscraper Tower (256w x 360h x 256d)",
        "1x2 Urban Ruin / Industrial Warehouse (128w x 160h x 256d)"
    });
    QComboBox typeCb;
    typeCb.addItems({"FACTORY", "DEFENSE", "RESEARCH", "POWER GENERATOR", "HQ", "REPAIR FACILITY", "WALL", "FEATURE"});
    form.addRow("Unique Structure ID:", &idEd);
    form.addRow("Proper Display Name:", &nameEd);
    form.addRow("Structure Scale Preset:", &scaleCb);
    form.addRow("Structure Function:", &typeCb);
    QDialogButtonBox btns(QDialogButtonBox::Ok | QDialogButtonBox::Cancel); form.addRow(&btns);
    QObject::connect(&btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(&btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;

    QString newId = idEd.text().trimmed(); if (newId.isEmpty()) return;
    QString pieFile = newId.toLower() + ".pie";
    int idx = scaleCb.currentIndex();
    int tilesW = 1, tilesB = 1; float w = 112, h = 72, d = 112;
    if (idx == 1)      { tilesW = 1; tilesB = 1; w = 112; h = 48;  d = 112; }
    else if (idx == 2) { tilesW = 2; tilesB = 2; w = 224; h = 96;  d = 224; }
    else if (idx == 3) { tilesW = 2; tilesB = 3; w = 224; h = 120; d = 336; }
    else if (idx == 4) { tilesW = 3; tilesB = 3; w = 336; h = 144; d = 336; }
    else if (idx == 5) { tilesW = 2; tilesB = 2; w = 224; h = 360; d = 224; }
    else if (idx == 6) { tilesW = 1; tilesB = 2; w = 112; h = 160; d = 224; }

    QString baseId = m_dm.structures.contains("A0LightFactory") ? "A0LightFactory" : m_dm.structures.keys().value(0);
    QJsonObject obj = m_dm.structures.value(baseId).toObject();
    obj.insert("id", newId); obj.insert("name", nameEd.text().trimmed());
    obj.insert("type", typeCb.currentText());
    obj.insert("width", tilesW); obj.insert("breadth", tilesB);
    obj.insert("structureModel", QJsonArray{pieFile});
    m_dm.structures.insert(newId, obj);
    m_dm.namesMap.insert(newId, nameEd.text().trimmed());

    bool needsMount = (typeCb.currentText() == "DEFENSE");
    if (m_viewer && m_viewer->createNewWorkPie(pieFile, "data/mp/structs", w, h, d, "page-95-metal-plates.png", currentSwatchRect(), needsMount)) {
        syncPieControlsFromViewer();
    }
    refreshLists();
    onModeEditExisting();
    m_editTabs->setCurrentIndex(typeCb.currentText() == "FEATURE" ? 6 : 0);
    m_propTabs->setCurrentIndex(2);
    loadStructById(newId);
}

void MainWindow::onCreateNewWeapon() {
    QDialog dlg(this); dlg.setWindowTitle("Create New Weapon (Assemble Existing Turret Components)");
    QFormLayout form(&dlg);
    QLineEdit idEd("Cannon_SequelTwin"), nameEd("Twin Assault Cannon");
    QComboBox baseTurretCb, barrelCompCb, subClassCb;
    subClassCb.addItems({"CANNON", "MACHINE GUN", "ROCKET", "MISSILE", "FLAME", "ENERGY", "EMP", "HOWITZER", "AA GUN", "REPAIR"});

    QStringList weapPies;
    for (const QString& sub : {"data/mp/components/weapons", "data/base/components/weapons"}) {
        QDir d("C:/Games/warzone2100_source/" + sub);
        for (const QString& fn : d.entryList({"*.pie"}, QDir::Files, QDir::Name))
            if (!weapPies.contains(fn, Qt::CaseInsensitive)) weapPies.append(fn);
    }
    baseTurretCb.addItems(weapPies);
    barrelCompCb.addItem("(None - Single Component)");
    barrelCompCb.addItems(weapPies);

    QSpinBox offsetYSp, offsetZSp;
    offsetYSp.setRange(-64, 128); offsetYSp.setValue(4);
    offsetZSp.setRange(-64, 128); offsetZSp.setValue(12);

    form.addRow("Unique Weapon ID:", &idEd);
    form.addRow("Proper Display Name:", &nameEd);
    form.addRow("Weapon SubClass:", &subClassCb);
    form.addRow("Base Turret Component (.PIE):", &baseTurretCb);
    form.addRow("Secondary Barrel / Pod (.PIE):", &barrelCompCb);
    form.addRow("Secondary Offset Y (Height):", &offsetYSp);
    form.addRow("Secondary Offset Z (Forward):", &offsetZSp);

    QDialogButtonBox btns(QDialogButtonBox::Ok | QDialogButtonBox::Cancel); form.addRow(&btns);
    QObject::connect(&btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(&btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;

    QString newId = idEd.text().trimmed(); if (newId.isEmpty()) return;
    QString outPieName = newId.toLower() + ".pie";

    QString baseId = m_dm.weapons.contains("Cannon1Mk1") ? "Cannon1Mk1" : m_dm.weapons.keys().value(0);
    QJsonObject obj = m_dm.weapons.value(baseId).toObject();
    obj.insert("id", newId); obj.insert("name", nameEd.text().trimmed());
    obj.insert("weaponSubClass", subClassCb.currentText());
    obj.insert("model", outPieName);
    obj.insert("designable", 1);
    m_dm.weapons.insert(newId, obj);
    m_dm.namesMap.insert(newId, nameEd.text().trimmed());

    if (m_viewer) {
        QString targetPath = "C:/Games/warzone2100_source/data/mp/components/weapons/" + outPieName;
        QDir().mkpath("C:/Games/warzone2100_source/data/mp/components/weapons");
        QFile::remove(targetPath);
        QString srcBase = "C:/Games/warzone2100_source/data/mp/components/weapons/" + baseTurretCb.currentText();
        if (!QFileInfo::exists(srcBase)) srcBase = "C:/Games/warzone2100_source/data/base/components/weapons/" + baseTurretCb.currentText();
        QFile::copy(srcBase, targetPath);

        m_viewer->loadPieModel(outPieName);
        if (barrelCompCb.currentIndex() > 0) {
            m_viewer->appendPieComponent(barrelCompCb.currentText(), QVector3D(0.0f, float(offsetYSp.value()), float(offsetZSp.value())));
        }
        m_viewer->savePieChanges();
        syncPieControlsFromViewer();
    }

    refreshLists();
    onModeEditExisting();
    m_editTabs->setCurrentIndex(2);
    m_propTabs->setCurrentIndex(0);
    loadWeaponById(newId);
}

void MainWindow::onImportTexturedModel() {
    QString objPath = QFileDialog::getOpenFileName(this, "Select 3D Mesh (.obj)", "C:/Games", "OBJ Meshes (*.obj)"); if (objPath.isEmpty()) return;
    QString texPath = QFileDialog::getOpenFileName(this, "Select Texture (.png)", QFileInfo(objPath).absolutePath(), "PNG Textures (*.png)"); if (texPath.isEmpty()) return;
    QString baseName = QFileInfo(objPath).completeBaseName().toLower(), pieName = baseName + ".pie", texPageName = "page-90-" + baseName + ".png", repoRoot = "C:/Games/warzone2100_source";
    QString outPie = repoRoot + "/data/mp/structs/" + pieName;
    if (!PieViewerWidget::convertObjToPie(objPath, texPath, outPie, repoRoot + "/data/mp/texpages", texPageName, 64.0f)) return;
    QDir().mkpath(repoRoot + "/data/mp/components/weapons"); QDir().mkpath(repoRoot + "/data/mp/components/bodies");
    QFile::remove(repoRoot + "/data/mp/components/weapons/" + pieName); QFile::copy(outPie, repoRoot + "/data/mp/components/weapons/" + pieName);
    QFile::remove(repoRoot + "/data/mp/components/bodies/" + pieName); QFile::copy(outPie, repoRoot + "/data/mp/components/bodies/" + pieName);
    if (m_viewer) { m_viewer->loadPieModel(pieName); syncPieControlsFromViewer(); }
}

bool MainWindow::eventFilter(QObject* obj, QEvent* ev) {
    static bool s_forwarding = false;
    if (!s_forwarding && m_viewer && obj != m_viewer && (ev->type() == QEvent::KeyPress || ev->type() == QEvent::KeyRelease)) {
        auto* ke = static_cast<QKeyEvent*>(ev);
        if (ke->key() == Qt::Key_R && !qobject_cast<QLineEdit*>(obj)) {
            s_forwarding = true; QCoreApplication::sendEvent(m_viewer, ev); s_forwarding = false; return true;
        }
    }
    return QMainWindow::eventFilter(obj, ev);
}

void MainWindow::onSaveAll() { if (m_dm.saveAll()) QMessageBox::information(this, "Saved", "Saved all JSONs & names.txt (auto-backed up)!"); }
void MainWindow::onRestoreBackup() { if (m_dm.restoreLastBackup()) { refreshLists(); QMessageBox::information(this, "Restored", "Restored previous backup!"); } }
void MainWindow::onLaunchTest() { if (!m_dm.launchArenaTest("2p-Urban_Melee")) QMessageBox::warning(this, "Launch Failed", "Could not find warzone2100.exe."); }

















