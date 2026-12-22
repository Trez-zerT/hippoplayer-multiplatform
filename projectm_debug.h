#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QStandardPaths>

inline bool projectMDebug() {
    static const bool enabled = qEnvironmentVariableIntValue("HIPPO_PROJECTM_DEBUG") == 1;
    return enabled;
}

// GUI thread only. Close each message so a native driver crash doesn't
// discard the last completed initialization stage.
inline void projectMLog(const QString &message) {
    if (!projectMDebug())
        return;
    auto dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
#ifdef HIPPO_PROJECTM_SMOKE
    if (QCoreApplication::arguments().value(1) == "--projectm-smoke")
        dir = QDir::currentPath();
#endif
    if (dir.isEmpty() || !QDir().mkpath(dir))
        return;
    QFile log(dir + "/projectm.log");
    if (log.size() > 2 * 1024 * 1024) {
        QFile::remove(log.fileName() + ".old");
        QFile::rename(log.fileName(), log.fileName() + ".old");
    }
    if (log.open(QIODevice::WriteOnly | QIODevice::Append))
        log.write((QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) + " " + message + "\n").toUtf8());
}
