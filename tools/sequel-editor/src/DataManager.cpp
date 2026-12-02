#include "DataManager.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTextStream>
#include <QProcess>
#include <QDateTime>

bool DataManager::loadWorkspace(const QString& repoRoot) {
    m_repoRoot = QDir::cleanPath(repoRoot);
    if (QDir(m_repoRoot + "/data/mp/stats").exists()) {
        m_statsDir = m_repoRoot + "/data/mp/stats";
        m_namesFile = m_repoRoot + "/data/mp/messages/strings/names.txt";
    } else {
        m_statsDir = m_repoRoot + "/data/base/stats";
        m_namesFile = m_repoRoot + "/data/base/messages/strings/names.txt";
    }
    if (!QDir(m_statsDir).exists()) return false;
    weapons = loadJsonObject(m_statsDir + "/weapons.json");
    bodies = loadJsonObject(m_statsDir + "/body.json");
    structures = loadJsonObject(m_statsDir + "/structure.json");
    loadNamesTxt(m_namesFile);
    return !weapons.isEmpty() || !bodies.isEmpty();
}

void DataManager::createBackupSnapshot() {
    if (m_statsDir.isEmpty()) return;
    QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    QString bDir = m_repoRoot + "/tools/sequel-editor/backups/" + stamp;
    QDir().mkpath(bDir);
    for (const QString& fn : {"weapons.json", "body.json", "structure.json"}) {
        QString src = m_statsDir + "/" + fn;
        if (QFileInfo::exists(src)) QFile::copy(src, bDir + "/" + fn);
    }
    if (QFileInfo::exists(m_namesFile)) QFile::copy(m_namesFile, bDir + "/names.txt");
    m_lastBackupDir = bDir;
}

bool DataManager::restoreLastBackup() {
    QDir root(m_repoRoot + "/tools/sequel-editor/backups");
    QStringList dirs = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
    if (dirs.isEmpty()) return false;
    QString latest = root.filePath(dirs.first());
    for (const QString& fn : {"weapons.json", "body.json", "structure.json"}) {
        QString src = latest + "/" + fn;
        if (QFileInfo::exists(src)) { QFile::remove(m_statsDir + "/" + fn); QFile::copy(src, m_statsDir + "/" + fn); }
    }
    if (QFileInfo::exists(latest + "/names.txt")) { QFile::remove(m_namesFile); QFile::copy(latest + "/names.txt", m_namesFile); }
    QDir().rmdir(latest);
    return loadWorkspace(m_repoRoot);
}

bool DataManager::saveAll() {
    if (m_statsDir.isEmpty()) return false;
    createBackupSnapshot();
    return saveJsonObject(m_statsDir + "/weapons.json", weapons)
        && saveJsonObject(m_statsDir + "/body.json", bodies)
        && saveJsonObject(m_statsDir + "/structure.json", structures)
        && saveNamesTxt(m_namesFile);
}

bool DataManager::launchArenaTest(const QString& tourneyMapName) {
    saveAll();
    QString srcMap = "C:/Games/2p-Urban_Melee.wz";
    QString dstDir = m_repoRoot + "/data/mp/multiplay/maps";
    QString dstMap = dstDir + "/2p-Urban_Melee.wz";
    if (QFileInfo::exists(srcMap) && !QFileInfo::exists(dstMap)) { QDir().mkpath(dstDir); QFile::copy(srcMap, dstMap); }
    QString exePath = m_repoRoot + "/build/src/Release/warzone2100.exe";
    if (!QFileInfo::exists(exePath)) exePath = m_repoRoot + "/build/Release/warzone2100.exe";
    if (!QFileInfo::exists(exePath)) return false;
    return QProcess::startDetached(exePath, {"--skirmish=" + tourneyMapName, "--debug=all"}, QFileInfo(exePath).absolutePath());
}

QJsonObject DataManager::loadJsonObject(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
}

bool DataManager::saveJsonObject(const QString& path, const QJsonObject& obj) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    return true;
}

void DataManager::loadNamesTxt(const QString& path) {
    namesMap.clear();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;
    QTextStream in(&f);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith("//") || line.startsWith("#")) continue;
        int idx = line.indexOf('\t') > 0 ? line.indexOf('\t') : line.indexOf(' ');
        if (idx > 0) {
            QString val = line.mid(idx + 1).trimmed();
            if (val.startsWith('"') && val.endsWith('"') && val.size() >= 2) val = val.mid(1, val.size() - 2);
            namesMap[line.left(idx).trimmed()] = val;
        }
    }
}

bool DataManager::saveNamesTxt(const QString& path) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return false;
    QTextStream out(&f);
    for (auto it = namesMap.constBegin(); it != namesMap.constEnd(); ++it) out << it.key() << "\t\"" << it.value() << "\"\n";
    return true;
}
