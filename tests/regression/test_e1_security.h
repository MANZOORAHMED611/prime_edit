#pragma once

// E1 suite: security fixes from the second QA pass on 1.1.6.
// 1. Untrusted text (file names, paths, branch names) reached sinks that guess
//    rich text: a file named "<img src=&#47;dev&#47;zero>notes.txt" made Qt
//    load that path as an image (hang on a FIFO, memory blow-up on /dev/zero).
//    The tests point the <img> at a small tall PNG instead and check that it
//    is never rendered.
// 2. The commit dialog's untracked-file diff had no "--": an untracked file
//    named "--output=README.md" emptied README.md when its entry was clicked.
// 3. Switch Branch ran "git checkout <name>": a local branch named "-f"
//    discarded uncommitted work.
// 4. Opening the commit dialog ran the repository's core.fsmonitor, clean
//    filters and diff drivers (test_e1_security_git.cpp).
// 5. Evaluate Selection followed a redirect to another origin, sending the
//    API key and the text there.
// 6. Plugins were loaded from a group-writable directory, a world-writable
//    .so, and a .so symlink pointing outside the plugin directory.
// Item 7 (single-instance fallback squat) is covered in test_d3_instance.cpp.

#include "support.h"

#include <QObject>
#include <QString>

class TestE1Security : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // Item 1 (this file)
    void notificationNeverRendersFileNameAsHtml();
    void tabToolTipNeverRendersPathAsHtml();
    void saveChangesPromptNeverRendersNameAsHtml();
    void branchLabelAndToolTipArePlainText();

    // Items 2-4 (test_e1_security_git.cpp)
    void commitDialogDiffCannotBeTurnedIntoAnOption();
    void branchSwitchCannotBeTurnedIntoAnOption();
    void commitDialogRunsNoRepositoryCommands();

    // Item 5
    void evaluatorDoesNotFollowCrossOriginRedirect();

    // Item 6
    void worldWritablePluginFileIsSkipped();
    void pluginSymlinkOutsideDirectoryIsSkipped();
    void sharedGroupWritablePluginDirectoryIsSkipped();
    void privateGroupWritablePluginDirectoryStillLoads();
};

namespace e1 {

// Runs `sh -c script` in dir; returns its exit code (-1 if it did not finish).
int sh(const QString &dir, const QString &script);

} // namespace e1
