#pragma once

// D4c characterization suite: the dialogs and widgets the D4c refactor
// splits (CommandPalette, EndpointConfigDialog, GitCommitDialog,
// PreferencesDialog, RemoteConnectionDialog, SearchDialog, StatusBarWidget,
// TerminalWidget, ToolbarManager, ThemeEditorDialog). Each case compares a
// dump against data in tests/regression/data/d4/ committed from master
// before any refactor commit; the data is never regenerated afterwards.
// Split over three files sharing this header (500-line limit).

#include "support.h"
#include "test_d4c_dump.h"

#include <QObject>

#define D4C_SNAPSHOT(name, text)                                          \
    do {                                                                  \
        QString why_;                                                     \
        QVERIFY2(d4c::matchesSnapshot(QStringLiteral(name), (text), &why_), \
                 qPrintable(why_));                                       \
    } while (0)

class TestD4cDialogs : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();

    // test_d4c_dialogs.cpp
    void commandPaletteTree();
    void endpointConfigTree();
    void gitCommitTree();
    void preferencesTree();
    void remoteConnectionTree();
    void searchDialogTree();
    void searchDialogButtons();
    void themeEditorTree();

    // test_d4c_window.cpp
    void toolbarActions();
    void statusBarTree();

    // test_d4c_terminal.cpp
    void terminalTree();
    void terminalExecuteInShell();
};
