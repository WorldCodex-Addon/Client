#pragma once

#include "core/UpdateSupport.h"

#include <QDialog>

class QLabel;
class QProgressBar;
class QPushButton;

namespace wcx {

// "WorldCodex 1.2.0 is available": release notes, then install (with progress) or the download page.
class UpdateDialog : public QDialog {
    Q_OBJECT
public:
    explicit UpdateDialog(const update::Release &release, QWidget *parent = nullptr);
    void reject() override; // also cancels a running download

signals:
    void restartRequested();

private:
    void startInstall();
    void setBusy(bool busy);

    update::Release m_release;
    QLabel *m_status;
    QProgressBar *m_progress;
    QPushButton *m_primary;
    QPushButton *m_skip;
    QPushButton *m_later;
    bool m_installed = false;
};

} // namespace wcx
