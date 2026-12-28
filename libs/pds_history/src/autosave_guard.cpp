#include "pds_history/autosave_guard.hpp"
#include "pds_history/project_serializer.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>

namespace pds::history {

namespace {

std::string defaultRecoveryPath() {
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (base.isEmpty()) {
        base = QDir::tempPath();
    }
    return QDir(base).filePath("pds_autosave_recovery.pdsx").toStdString();
}

} // namespace

AutosaveGuard::AutosaveGuard(const std::string& recoveryFilePath)
    : recoveryPath_(recoveryFilePath.empty() ? defaultRecoveryPath() : recoveryFilePath) {}

bool AutosaveGuard::hasRecoveryFile() const {
    if (recoveryPath_.empty()) return false;
    QFileInfo fi(QString::fromStdString(recoveryPath_));
    return fi.exists() && fi.isFile() && fi.size() > 16;
}

bool AutosaveGuard::saveSnapshot(const HistoryManager& history, const std::string& nestingConfigJson) {
    if (recoveryPath_.empty()) return false;
    std::string err;
    const bool ok = ProjectSerializer::savePdsx(recoveryPath_, history, nestingConfigJson, &err);
    if (ok) {
        stepsSinceSave_ = 0;
    }
    return ok;
}

ProjectLoadResult AutosaveGuard::recover(HistoryManager& outHistory) const {
    return ProjectSerializer::loadPdsx(recoveryPath_, outHistory);
}

void AutosaveGuard::clearRecovery() {
    if (!recoveryPath_.empty()) {
        const QString p = QString::fromStdString(recoveryPath_);
        if (QFile::exists(p)) {
            QFile::remove(p);
        }
    }
    stepsSinceSave_ = 0;
}

void AutosaveGuard::notifyStep(const HistoryManager& history) {
    ++stepsSinceSave_;
    if (stepsSinceSave_ >= 10) {
        saveSnapshot(history);
    }
}

} // namespace pds::history
