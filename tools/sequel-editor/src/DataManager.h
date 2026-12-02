#pragma once
#include <QString>
#include <QJsonObject>
#include <QMap>

class DataManager {
public:
    bool loadWorkspace(const QString& repoRoot);
    bool saveAll();
    bool restoreLastBackup();
    bool launchArenaTest(const QString& tourneyMapName = "2p-Urban_Melee");
    QString statsDir() const { return m_statsDir; }
    QString lastBackupDir() const { return m_lastBackupDir; }

    QJsonObject weapons, bodies, structures;
    QMap<QString, QString> namesMap;

private:
    QString m_repoRoot, m_statsDir, m_namesFile, m_lastBackupDir;
    void createBackupSnapshot();
    QJsonObject loadJsonObject(const QString& path);
    bool saveJsonObject(const QString& path, const QJsonObject& obj);
    void loadNamesTxt(const QString& path);
    bool saveNamesTxt(const QString& path);
};
