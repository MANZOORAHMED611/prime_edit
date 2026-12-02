// Helpers and the test class for test_w3_style_configurator (spec 2026-12-01-dead-code-wire-or-remove
// §3.3 W3), kept apart for the 500-line file limit.
#pragma once

#include "support.h"

#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/preferencesdialog.h"
#include "ui/theme.h"
#include "ui/themeeditor.h"
#include "utils/settings.h"

#include <ScintillaEditBase.h>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QInputDialog>
#include <QJsonDocument>
#include <QMenu>
#include <QMenuBar>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTest>
#include <QTimer>

#include <functional>

#include <sys/stat.h>

namespace w3 {

inline QString themesDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/themes");
}

// A theme with every colour set, named `name`, background `bg`.
inline Theme makeTheme(const QString &name, const QColor &bg)
{
    Theme t = Theme::defaultLight();
    t.name = name;
    t.author = QStringLiteral("w3");
    t.background = bg;
    return t;
}

inline QByteArray themeJson(const Theme &t)
{
    return QJsonDocument(t.toJson()).toJson(QJsonDocument::Indented);
}

// Writes a theme file straight to disk, as a user (or 1.1.5) would have left it.
inline bool writeThemeFile(const QString &path, const Theme &t)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    return regression::writeBytes(path, themeJson(t));
}

inline Theme readThemeFile(const QString &path)
{
    return Theme::fromJson(QJsonDocument::fromJson(regression::readBytes(path)).object());
}

inline QStringList themeFiles()
{
    return QDir(themesDir()).entryList(QDir::Files | QDir::System, QDir::Name);
}

// Every file under HOME (recursive) and the entries of HOME's two parents:
// the "parent directories of an isolated HOME" of spec §5 W3 T1.
inline QSet<QString> fileSnapshot()
{
    QSet<QString> out;
    const QString home = QDir::homePath();
    QDirIterator it(home, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext())
        out.insert(it.next());
    QDir parent(home);
    for (int up = 0; up < 2 && parent.cdUp(); ++up) {
        for (const QFileInfo &fi : parent.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot))
            out.insert(fi.absoluteFilePath());
    }
    return out;
}

// Answers the modal dialogs a dialog action opens, in order: each modal that
// appears gets the next handler; any extra modal is recorded and rejected so
// a test can never hang. Stops polling when destroyed.
class ModalScript : public QObject
{
public:
    using Handler = std::function<void(QWidget *)>;

    explicit ModalScript(QList<Handler> handlers = {})
        : m_handlers(std::move(handlers))
    {
        connect(&m_timer, &QTimer::timeout, this, [this]() { poll(); });
        m_timer.start(20);
    }

    // Class name plus text of every modal seen, in order.
    QStringList seen;
    // Icons of every QMessageBox seen, in order.
    QList<QMessageBox::Icon> boxIcons;

private:
    void poll()
    {
        QWidget *w = QApplication::activeModalWidget();
        if (!w || w == m_last)
            return;
        m_last = w;
        if (auto *box = qobject_cast<QMessageBox *>(w)) {
            seen << QStringLiteral("QMessageBox: ") + box->text();
            boxIcons << box->icon();
        } else {
            seen << QString::fromLatin1(w->metaObject()->className());
        }
        if (!m_handlers.isEmpty()) {
            m_handlers.takeFirst()(w);
        } else if (auto *dialog = qobject_cast<QDialog *>(w)) {
            dialog->reject();
        } else {
            w->close();
        }
    }

    QList<Handler> m_handlers;
    QTimer m_timer;
    QPointer<QWidget> m_last;
};

// Handler: a QFileDialog picks `path` and accepts; anything else is a test
// failure recorded by rejecting it.
inline ModalScript::Handler pickFile(const QString &path)
{
    return [path](QWidget *w) {
        if (auto *fd = qobject_cast<QFileDialog *>(w)) {
            // selectFile() goes through the dialog's asynchronous directory
            // model; on CI a save dialog kept its suggested name and wrote
            // nothing. The absolute path in the name field is read as is.
            fd->setDirectory(QFileInfo(path).absolutePath());
            fd->selectFile(path);
            if (auto *name = fd->findChild<QLineEdit *>(QStringLiteral("fileNameEdit")))
                name->setText(path);
            static_cast<QDialog *>(fd)->accept();  // QFileDialog::accept is protected
        } else if (auto *d = qobject_cast<QDialog *>(w)) {
            d->reject();
        }
    };
}

// Handler: a QInputDialog gets `text` and is accepted (or rejected when
// `accept` is false); anything else is rejected.
inline ModalScript::Handler answerInput(const QString &text, bool accept = true)
{
    return [text, accept](QWidget *w) {
        auto *input = qobject_cast<QInputDialog *>(w);
        if (input && accept) {
            input->setTextValue(text);
            input->accept();
        } else if (auto *d = qobject_cast<QDialog *>(w)) {
            d->reject();
        }
    };
}

// Handler: closes whatever opened (a message box is acknowledged).
inline ModalScript::Handler dismiss()
{
    return [](QWidget *w) {
        if (auto *d = qobject_cast<QDialog *>(w))
            d->done(QMessageBox::Ok);
    };
}

// The dialog button whose text (without '&') is `text`, or nullptr.
inline QPushButton *button(QWidget *dialog, const QString &text)
{
    for (QPushButton *b : dialog->findChildren<QPushButton *>()) {
        if (b->text().remove(QLatin1Char('&')) == text)
            return b;
    }
    return nullptr;
}


inline int modeOf(const QString &path)
{
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0)
        return -1;
    return static_cast<int>(st.st_mode & 07777);
}

inline sptr_t editorBack(Editor *e)
{
    auto *s = qobject_cast<ScintillaEditBase *>(static_cast<QObject *>(e));
    return s ? s->send(SCI_STYLEGETBACK, STYLE_DEFAULT) : -1;
}

inline sptr_t bgr(const QColor &c) { return sptr_t(c.red() | (c.green() << 8) | (c.blue() << 16)); }

inline QAction *styleConfiguratorAction(MainWindow &mw)
{
    for (QAction *top : mw.menuBar()->actions()) {
        if (!top->menu() || top->text().remove(QLatin1Char('&')) != QLatin1String("Settings"))
            continue;
        for (QAction *a : top->menu()->actions()) {
            if (a->text().remove(QLatin1Char('&')) == QLatin1String("Style Configurator..."))
                return a;
        }
    }
    return nullptr;
}

// A MainWindow whose applied theme and Settings::theme are "Default Light",
// with one editor open.
struct Window
{
    Window()
    {
        Settings::instance().setTheme(QStringLiteral("Default Light"));
        ThemeManager::instance().applyTheme(QStringLiteral("Default Light"));
        if (!mw.currentEditor())
            QMetaObject::invokeMethod(&mw, "newFile", Qt::DirectConnection);
    }
    ThemeEditorDialog *openDialog()
    {
        QAction *a = styleConfiguratorAction(mw);
        if (!a || !a->isVisible())
            return nullptr;
        a->trigger();
        auto *d = mw.findChild<ThemeEditorDialog *>();
        return d && d->isVisible() ? d : nullptr;
    }
    MainWindow mw;
};


} // namespace w3

class TestW3StyleConfigurator : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    // T1
    void importedNamesNeverEscapeTheThemesFolder();
    void loadedThemeIsWrittenBackToItsOwnFile();
    void loadedFileNamedUnlikeItsThemeKeepsItsName();
    void slugCollisionKeepsBothThemes();
    void deleteRemovesTheLoadedFile();
    void symlinkOutOfTheFolderIsNeverWritten();
    // T2
    void saveOntoReadOnlyFolderFailsReportsAndKeepsOldFile();
    void newThemeFileIsPrivate();
    // T3
    void savingUnderBuiltInNamePromptsAndDoesNotOverwrite();
    void importingExistingNamesRenamesAndSaysSo();
    // T4
    void exportWritesTheWorkingCopy();
    // T5
    void actionIsVisibleAndOpensTheDialog();
    void applyIsLiveAndWritesNothing();
    void closeOrEscapeAfterApplyRestores();
    void saveThenCloseKeepsTheThemeAndSetsSettings();
    // Missing colours (spec §3.3, last paragraph)
    void marginAndFeatureColoursAreEditable();
    // Output-gate remediation (Umar, W3 round 1)
    void importedEmptyNameGetsAFallbackAndStaysDeletable();      // m4
    void preferencesKeepsAThemeSavedInTheStyleConfigurator();   // M1
    void savingAnotherThemeAfterApplyDoesNotActivateIt();       // m2
};
