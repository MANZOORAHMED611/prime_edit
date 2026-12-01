// LSPBridge, project trust (Batch D3): a server that can run code from the
// project it analyses (LSPManager::serverRunsProjectCode) starts only for a
// project root the user has trusted. The question is asked once per root, in
// a window-modal box that never blocks the open: the file is editable at
// once, and gets its server if the user agrees. Agreeing is remembered in
// QSettings (lsp/trustedProjectRoots; absent means not trusted, so ask);
// declining, until PrimeEdit restarts.
#include "lspbridge.h"
#include "mainwindow.h"
#include "editor.h"
#include "core/document.h"
#include "core/lspmanager.h"

#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>

namespace {

const char kTrustedRootsKey[] = "lsp/trustedProjectRoots";

// A cap past any real path depth: cdUp stops at the root first.
constexpr int kMaxTrustDepth = 128;

QStringList trustedRoots()
{
    return QSettings().value(QLatin1String(kTrustedRootsKey)).toStringList();
}

} // namespace

// The nearest directory, from the file's own up, holding one of the
// language's project markers; with none, the file's directory.
QString LSPBridge::trustRoot(const QString &filePath, const QString &language)
{
    const QStringList markers = LSPManager::instance().trustRootMarkers(language);
    const QDir fileDir = QFileInfo(filePath).absoluteDir();
    QDir dir = fileDir;
    for (int depth = 0; depth < kMaxTrustDepth && !markers.isEmpty(); ++depth) {
        for (const QString &marker : markers)
            if (QFileInfo::exists(dir.filePath(marker))) return QDir::cleanPath(dir.absolutePath());
        if (!dir.cdUp()) break;
    }
    return QDir::cleanPath(fileDir.absolutePath());
}

// True when the document's server may run: it runs no project code, or the
// user trusted the project's root.
bool LSPBridge::serverAllowed(const Document *doc) const
{
    const QString lang = doc->language();
    return !LSPManager::instance().serverRunsProjectCode(lang)
           || trustedRoots().contains(trustRoot(doc->filePath(), lang));
}

// As serverAllowed, and when the answer is not known yet, asks, unless the
// user declined this root this session or the server is not installed.
bool LSPBridge::serverAllowedOrAsk(const Document *doc)
{
    if (serverAllowed(doc)) return true;
    const QString lang = doc->language();
    const QString root = trustRoot(doc->filePath(), lang);
    const QString command = LSPManager::instance().serverCommand(lang);
    if (!m_declinedRoots.contains(root) && !QStandardPaths::findExecutable(command).isEmpty())
        askTrust(root, command);
    return false;
}

void LSPBridge::askTrust(const QString &root, const QString &command)
{
    if (m_askingTrust.contains(root)) return;
    m_askingTrust.insert(root);
    const QString text = tr("%1 can run code from the project it analyses, such as build scripts, "
                            "macros or the project's own tools.\n\nStart it for %2?")
                             .arg(QFileInfo(command).fileName(), QDir::toNativeSeparators(root));
    auto *box = new QMessageBox(QMessageBox::Question, tr("Start Language Server?"), text,
                                QMessageBox::NoButton, m_mainWindow);
    box->setInformativeText(tr("Start Server is remembered for this folder; Not Now lasts until "
                               "PrimeEdit restarts. The file can be edited either way."));
    box->setAttribute(Qt::WA_DeleteOnClose);
    QPushButton *start = box->addButton(tr("Start Server"), QMessageBox::AcceptRole);
    box->setDefaultButton(box->addButton(tr("Not Now"), QMessageBox::RejectRole));
    connect(box, &QMessageBox::finished, this, [this, box, start, root] {
        onTrustAnswered(root, box->clickedButton() == start);
    });
    box->open();
}

// Agreed: stored, and every open document under that root that waited gets
// its server. Declined (or the box closed): not asked again this session.
void LSPBridge::onTrustAnswered(const QString &root, bool trusted)
{
    m_askingTrust.remove(root);
    if (!trusted) {
        m_declinedRoots.insert(root);
        return;
    }
    QStringList roots = trustedRoots();
    if (!roots.contains(root)) {
        roots.append(root);
        QSettings().setValue(QLatin1String(kTrustedRootsKey), roots);
    }
    for (Editor *editor : m_mainWindow->allEditors()) {
        const Document *doc = editor->document();
        if (doc && !doc->filePath().isEmpty() && trustRoot(doc->filePath(), doc->language()) == root)
            onEditorOpened(editor);
    }
}
