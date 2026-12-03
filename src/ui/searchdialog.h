#ifndef SEARCHDIALOG_H
#define SEARCHDIALOG_H

#include <QDialog>
#include <QTabWidget>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QRadioButton>
#include <QPushButton>
#include <QButtonGroup>
#include <QLabel>
#include <QSlider>
#include "core/searchengine.h"

class QGroupBox;
class QHBoxLayout;

class SearchDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SearchDialog(QWidget *parent = nullptr);

    void setSearchText(const QString &text);
    void setReplaceText(const QString &text);
    void showTab(int index);

    QString searchText() const;
    QString replaceText() const;
    SearchEngine::Options searchOptions() const;
    // The line under the tabs (Notepad++'s dialog status bar); empty clears it.
    void setStatus(const QString &message);

    // "In selection": Replace All, Count and Mark work inside the selection.
    // One option, shown on the Find, Replace and Mark tabs.
    bool inSelection() const;
    void setInSelection(bool on);

    // Mark tab: "Bookmark line" also bookmarks each line Mark All marks.
    bool bookmarkLine() const;

    // Find in Files accessors
    QString directory() const;
    // The Find in Files tab's folder (the folder pane's Find in Files...).
    void setDirectory(const QString &directory);
    QString fileFilter() const;
    bool recursive() const;
    bool includeHidden() const;

signals:
    void findNext();
    void findPrevious();
    void replaceOne();
    void replaceAll();
    void replaceAllInAllOpen();
    void countRequested();
    void findAllInCurrent();
    void findAllInAllOpen();
    void findInFiles();
    void replaceInFiles();
    void markAll();
    void clearMarks();

private:
    void setupFindTab();
    QGroupBox *createFindOptionsGroup(QWidget *tab);
    QGroupBox *createSearchModeGroup(QWidget *tab);
    QGroupBox *createDirectionGroup(QWidget *tab);
    QHBoxLayout *createFindButtonRow(QWidget *tab);
    void setupReplaceTab();
    void setupFindInFilesTab();
    QHBoxLayout *createFilesButtonRow(QWidget *tab);
    // button adds combo's text to the history, then emits signal.
    void connectHistoryButton(QPushButton *button, QComboBox *combo, void (SearchDialog::*signal)());
    void setupMarkTab();
    void setupNppOptions();
    void addToHistory(const QString &text);

    QList<QCheckBox *> m_inSelectionChecks;

    QTabWidget *m_tabWidget;

    // Find tab
    QComboBox *m_findCombo;
    QCheckBox *m_matchCase;
    QCheckBox *m_wholeWord;
    QCheckBox *m_wrapAround;
    QCheckBox *m_dotMatchesNewline;
    QRadioButton *m_normalMode;
    QRadioButton *m_extendedMode;
    QRadioButton *m_regexMode;
    QRadioButton *m_directionUp;
    QRadioButton *m_directionDown;

    // Replace tab
    QComboBox *m_replaceCombo;
    QComboBox *m_replaceFindCombo;

    // Find in Files tab
    QComboBox *m_filesFindCombo;
    QLineEdit *m_directoryEdit;
    QLineEdit *m_filterEdit;
    QCheckBox *m_recursiveCheck;
    QCheckBox *m_hiddenCheck;

    // Mark tab
    QComboBox *m_markFindCombo;
    QCheckBox *m_bookmarkLine;

    // Shared
    QLabel *m_statusLabel;
    QSlider *m_transparencySlider;

    QStringList m_searchHistory;
};

#endif
