#ifndef MAINWINDOW_REMOTE_H
#define MAINWINDOW_REMOTE_H

#include "../core/remoteconnection.h"

#include <QPointer>
#include <QString>
#include <QWidget>

// One remote file opened through a local copy (mainwindow_remote.cpp):
// MainWindow maps the copy's local path to this.
struct RemoteFileEntry {
    RemoteConnection::ConnectionInfo connInfo;
    QString remotePath;
    bool reuploadAfter = false;   // saved again while uploading: upload once more
    bool uploadPending = false;
    bool uploadFailed = false;    // the local copy holds data not on the host
    bool tabClosed = false;       // copy kept only for a pending or failed upload
    QPointer<QWidget> uploadErrorBox;
};

#endif // MAINWINDOW_REMOTE_H
