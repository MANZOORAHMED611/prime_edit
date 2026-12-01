#pragma once

// Shared helpers for the B1 Find / Replace suites (test_b1_find_replace and
// test_b1_find_gate). They drive the real MainWindow and SearchDialog the
// way a user's button press does.

#include "support.h"

#include "core/searchengine.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/incrementalsearchbar.h"
#include "ui/mainwindow.h"
#include "ui/searchdialog.h"

#include <QAbstractButton>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QStatusBar>
#include <QTimer>

#include <functional>

namespace b1 {

using Range = QPair<int, int>;

// The Find dialog, created the way Search > Find creates it.
inline SearchDialog *searchDialog(MainWindow &mw)
{
    QMetaObject::invokeMethod(&mw, "find", Qt::DirectConnection);
    return mw.findChild<SearchDialog *>();
}

// Checks or unchecks the dialog button (check box or radio) with this caption.
inline bool setOption(SearchDialog *dialog, const QString &caption, bool on)
{
    for (QAbstractButton *button : dialog->findChildren<QAbstractButton *>()) {
        if (button->text() == caption) {
            button->setChecked(on);
            return true;
        }
    }
    return false;
}

inline bool useRegex(SearchDialog *dialog)
{
    return setOption(dialog, QStringLiteral("Regular &expression"), true);
}

// Runs action; a message box it opens is read and closed. Empty when none opened.
inline QString messageBoxFrom(const std::function<void()> &action)
{
    QString text;
    QTimer timer;
    timer.setInterval(10);
    QObject::connect(&timer, &QTimer::timeout, [&text]() {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            text = box->text();
            box->accept();
        }
    });
    timer.start();
    action();
    timer.stop();
    return text;
}

// The incremental search bar, shown, with its line edit.
inline QLineEdit *incrementalEdit(MainWindow &mw)
{
    QMetaObject::invokeMethod(&mw, "showIncrementalSearch", Qt::DirectConnection);
    auto *bar = mw.findChild<IncrementalSearchBar *>();
    return bar ? bar->findChild<QLineEdit *>() : nullptr;
}

} // namespace b1

using namespace b1;
