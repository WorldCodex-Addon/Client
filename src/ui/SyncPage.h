#pragma once

#include "sync/SyncManager.h"

#include <QWidget>

class QCheckBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTreeWidget;

namespace wcx {

// Upload page: where the SavedVariables are, their upload state, manual share strings and a log.
class SyncPage : public QWidget {
    Q_OBJECT
public:
    explicit SyncPage(QWidget *parent = nullptr);

signals:
    void tokenSettingsRequested();

private:
    void sourcesChanged(); // folders or extra files changed: show them and rescan
    void reloadFolders();
    void reloadFiles();
    void updateFile(const QString &path);
    void updateTokenLabel();
    void appendLog(SyncManager::LogLevel level, const QString &message);
    QString selectedFile() const;

    QCheckBox *m_auto;
    QLabel *m_token;
    QListWidget *m_folders;
    QTreeWidget *m_files;
    QPushButton *m_uploadSelected;
    QPushButton *m_copy;
    QPlainTextEdit *m_share;
    QPlainTextEdit *m_log;
};

} // namespace wcx
