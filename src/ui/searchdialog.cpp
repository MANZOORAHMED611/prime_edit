#include "searchdialog.h"
#include "ui/untrustedtext.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QFileDialog>
#include <QKeyEvent>

SearchDialog::SearchDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Search"));

    // The layout sets the minimum size: a fixed 520 px minimum overrode it and
    // cut captions on every tab, at any scale (B14).
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setSizeConstraint(QLayout::SetMinimumSize);

    m_tabWidget = new QTabWidget(this);
    mainLayout->addWidget(m_tabWidget);

    setupFindTab();
    setupReplaceTab();
    setupFindInFilesTab();
    setupMarkTab();
    setupNppOptions();

    // Status label
    m_statusLabel = UntrustedText::plainLabel(QString(), this);  // patterns and paths
    mainLayout->addWidget(m_statusLabel);

    // Transparency slider at bottom
    QHBoxLayout *bottomLayout = new QHBoxLayout();
    bottomLayout->addStretch();
    QLabel *transLabel = new QLabel(tr("Transparency:"), this);
    bottomLayout->addWidget(transLabel);
    m_transparencySlider = new QSlider(Qt::Horizontal, this);
    m_transparencySlider->setRange(20, 100);
    m_transparencySlider->setValue(100);
    m_transparencySlider->setFixedWidth(120);
    bottomLayout->addWidget(m_transparencySlider);
    mainLayout->addLayout(bottomLayout);

    connect(m_transparencySlider, &QSlider::valueChanged, this, [this](int value) {
        setWindowOpacity(value / 100.0);
    });
}

namespace {

// An editable search box that keeps the search history.
QComboBox *createHistoryCombo(QWidget *tab)
{
    auto *combo = new QComboBox(tab);
    combo->setEditable(true);
    combo->setMinimumWidth(300);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return combo;
}

} // namespace

void SearchDialog::connectHistoryButton(QPushButton *button, QComboBox *combo,
                                        void (SearchDialog::*signal)())
{
    connect(button, &QPushButton::clicked, this, [this, combo, signal]() {
        addToHistory(combo->currentText());
        emit (this->*signal)();
    });
}

void SearchDialog::setupFindTab()
{
    QWidget *findTab = new QWidget();
    QGridLayout *grid = new QGridLayout(findTab);

    // Row 0: Find what
    grid->addWidget(new QLabel(tr("Find what:"), findTab), 0, 0);
    m_findCombo = createHistoryCombo(findTab);
    grid->addWidget(m_findCombo, 0, 1, 1, 2);

    // Rows 1-2: Options group, search mode and direction groups
    grid->addWidget(createFindOptionsGroup(findTab), 1, 0, 2, 1);
    grid->addWidget(createSearchModeGroup(findTab), 1, 1);
    grid->addWidget(createDirectionGroup(findTab), 2, 1);

    // Row 3: Buttons
    grid->addLayout(createFindButtonRow(findTab), 3, 0, 1, 3);

    m_tabWidget->addTab(findTab, tr("Find"));
}

QGroupBox *SearchDialog::createFindOptionsGroup(QWidget *tab)
{
    QGroupBox *optionsGroup = new QGroupBox(tr("Options"), tab);
    QVBoxLayout *optLay = new QVBoxLayout(optionsGroup);
    m_matchCase = new QCheckBox(tr("Match &case"), optionsGroup);
    m_wholeWord = new QCheckBox(tr("Match &whole word only"), optionsGroup);
    m_wrapAround = new QCheckBox(tr("Wrap ar&ound"), optionsGroup);
    m_wrapAround->setChecked(true);
    m_dotMatchesNewline = new QCheckBox(tr("&. matches newline"), optionsGroup);
    optLay->addWidget(m_matchCase);
    optLay->addWidget(m_wholeWord);
    optLay->addWidget(m_wrapAround);
    optLay->addWidget(m_dotMatchesNewline);
    return optionsGroup;
}

QGroupBox *SearchDialog::createSearchModeGroup(QWidget *tab)
{
    QGroupBox *modeGroup = new QGroupBox(tr("Search Mode"), tab);
    QVBoxLayout *modeLay = new QVBoxLayout(modeGroup);
    m_normalMode = new QRadioButton(tr("&Normal"), modeGroup);
    m_extendedMode = new QRadioButton(tr("&Extended (\\n, \\r, \\t, \\0, \\x...)"), modeGroup);
    m_regexMode = new QRadioButton(tr("Regular &expression"), modeGroup);
    m_normalMode->setChecked(true);
    QButtonGroup *modeBtnGroup = new QButtonGroup(this);
    modeBtnGroup->addButton(m_normalMode);
    modeBtnGroup->addButton(m_extendedMode);
    modeBtnGroup->addButton(m_regexMode);
    modeLay->addWidget(m_normalMode);
    modeLay->addWidget(m_extendedMode);
    modeLay->addWidget(m_regexMode);
    return modeGroup;
}

QGroupBox *SearchDialog::createDirectionGroup(QWidget *tab)
{
    QGroupBox *dirGroup = new QGroupBox(tr("Direction"), tab);
    QHBoxLayout *dirLay = new QHBoxLayout(dirGroup);
    m_directionUp = new QRadioButton(tr("&Up"), dirGroup);
    m_directionDown = new QRadioButton(tr("&Down"), dirGroup);
    m_directionDown->setChecked(true);
    QButtonGroup *dirBtnGroup = new QButtonGroup(this);
    dirBtnGroup->addButton(m_directionUp);
    dirBtnGroup->addButton(m_directionDown);
    dirLay->addWidget(m_directionUp);
    dirLay->addWidget(m_directionDown);
    return dirGroup;
}

QHBoxLayout *SearchDialog::createFindButtonRow(QWidget *tab)
{
    QHBoxLayout *btnLayout = new QHBoxLayout();
    QPushButton *findNextBtn = new QPushButton(tr("Find &Next"), tab);
    findNextBtn->setDefault(true);
    QPushButton *findPrevBtn = new QPushButton(tr("Find &Previous"), tab);
    QPushButton *countBtn = new QPushButton(tr("Coun&t"), tab);
    QPushButton *findAllCurrentBtn = new QPushButton(tr("Find All in Current"), tab);
    QPushButton *findAllOpenBtn = new QPushButton(tr("Find All in All Open"), tab);
    QPushButton *closeBtn = new QPushButton(tr("Close"), tab);

    btnLayout->addWidget(findNextBtn);
    btnLayout->addWidget(findPrevBtn);
    btnLayout->addWidget(countBtn);
    btnLayout->addWidget(findAllCurrentBtn);
    btnLayout->addWidget(findAllOpenBtn);
    btnLayout->addStretch();
    btnLayout->addWidget(closeBtn);

    connectHistoryButton(findNextBtn, m_findCombo, &SearchDialog::findNext);
    connectHistoryButton(findPrevBtn, m_findCombo, &SearchDialog::findPrevious);
    connectHistoryButton(countBtn, m_findCombo, &SearchDialog::countRequested);
    connectHistoryButton(findAllCurrentBtn, m_findCombo, &SearchDialog::findAllInCurrent);
    connectHistoryButton(findAllOpenBtn, m_findCombo, &SearchDialog::findAllInAllOpen);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    return btnLayout;
}

void SearchDialog::setupReplaceTab()
{
    QWidget *replaceTab = new QWidget();
    QGridLayout *grid = new QGridLayout(replaceTab);

    // Row 0: Find what
    grid->addWidget(new QLabel(tr("Find what:"), replaceTab), 0, 0);
    m_replaceFindCombo = createHistoryCombo(replaceTab);
    grid->addWidget(m_replaceFindCombo, 0, 1, 1, 2);

    // Row 1: Replace with
    grid->addWidget(new QLabel(tr("Replace with:"), replaceTab), 1, 0);
    m_replaceCombo = new QComboBox(replaceTab);
    m_replaceCombo->setEditable(true);
    m_replaceCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    grid->addWidget(m_replaceCombo, 1, 1, 1, 2);

    // Row 2: Buttons
    QHBoxLayout *btnLayout = new QHBoxLayout();
    QPushButton *findNextBtn = new QPushButton(tr("Find &Next"), replaceTab);
    QPushButton *replaceBtn = new QPushButton(tr("&Replace"), replaceTab);
    QPushButton *replaceAllBtn = new QPushButton(tr("Replace &All"), replaceTab);
    QPushButton *closeBtn = new QPushButton(tr("Close"), replaceTab);

    btnLayout->addWidget(findNextBtn);
    btnLayout->addWidget(replaceBtn);
    btnLayout->addWidget(replaceAllBtn);
    btnLayout->addStretch();
    btnLayout->addWidget(closeBtn);
    grid->addLayout(btnLayout, 2, 0, 1, 3);

    connectHistoryButton(findNextBtn, m_replaceFindCombo, &SearchDialog::findNext);
    connectHistoryButton(replaceBtn, m_replaceFindCombo, &SearchDialog::replaceOne);
    connectHistoryButton(replaceAllBtn, m_replaceFindCombo, &SearchDialog::replaceAll);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);

    m_tabWidget->addTab(replaceTab, tr("Replace"));
}

void SearchDialog::setupFindInFilesTab()
{
    QWidget *filesTab = new QWidget();
    QGridLayout *grid = new QGridLayout(filesTab);

    // Row 0: Find what
    grid->addWidget(new QLabel(tr("Find what:"), filesTab), 0, 0);
    m_filesFindCombo = createHistoryCombo(filesTab);
    grid->addWidget(m_filesFindCombo, 0, 1, 1, 2);

    // Row 1: Directory
    grid->addWidget(new QLabel(tr("Directory:"), filesTab), 1, 0);
    m_directoryEdit = new QLineEdit(filesTab);
    grid->addWidget(m_directoryEdit, 1, 1);
    QPushButton *browseBtn = new QPushButton(tr("..."), filesTab);
    browseBtn->setFixedWidth(30);
    grid->addWidget(browseBtn, 1, 2);

    // Row 2: Filters
    grid->addWidget(new QLabel(tr("Filters:"), filesTab), 2, 0);
    m_filterEdit = new QLineEdit(filesTab);
    m_filterEdit->setText("*.*");
    grid->addWidget(m_filterEdit, 2, 1, 1, 2);

    // Row 3: Options
    QHBoxLayout *optLayout = new QHBoxLayout();
    m_recursiveCheck = new QCheckBox(tr("In all sub-folders"), filesTab);
    m_recursiveCheck->setChecked(true);
    m_hiddenCheck = new QCheckBox(tr("In hidden folders"), filesTab);
    optLayout->addWidget(m_recursiveCheck);
    optLayout->addWidget(m_hiddenCheck);
    optLayout->addStretch();
    grid->addLayout(optLayout, 3, 0, 1, 3);

    // Row 4: Buttons
    grid->addLayout(createFilesButtonRow(filesTab), 4, 0, 1, 3);

    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        QString dir = QFileDialog::getExistingDirectory(this, tr("Select Directory"),
                                                         m_directoryEdit->text());
        if (!dir.isEmpty()) {
            m_directoryEdit->setText(dir);
        }
    });

    m_tabWidget->addTab(filesTab, tr("Find in Files"));
}

QHBoxLayout *SearchDialog::createFilesButtonRow(QWidget *tab)
{
    QHBoxLayout *btnLayout = new QHBoxLayout();
    QPushButton *findAllBtn = new QPushButton(tr("Find All"), tab);
    QPushButton *replaceInFilesBtn = new QPushButton(tr("Replace in Files"), tab);
    QPushButton *closeBtn = new QPushButton(tr("Close"), tab);
    btnLayout->addWidget(findAllBtn);
    btnLayout->addWidget(replaceInFilesBtn);
    btnLayout->addStretch();
    btnLayout->addWidget(closeBtn);

    connectHistoryButton(findAllBtn, m_filesFindCombo, &SearchDialog::findInFiles);
    connectHistoryButton(replaceInFilesBtn, m_filesFindCombo, &SearchDialog::replaceInFiles);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    return btnLayout;
}

void SearchDialog::setupMarkTab()
{
    QWidget *markTab = new QWidget();
    QGridLayout *grid = new QGridLayout(markTab);

    // Row 0: Find what
    grid->addWidget(new QLabel(tr("Find what:"), markTab), 0, 0);
    m_markFindCombo = createHistoryCombo(markTab);
    grid->addWidget(m_markFindCombo, 0, 1, 1, 2);

    // Row 1: Options
    m_bookmarkLine = new QCheckBox(tr("Bookmark line"), markTab);
    grid->addWidget(m_bookmarkLine, 1, 0, 1, 2);

    // Row 2: Buttons
    QHBoxLayout *btnLayout = new QHBoxLayout();
    QPushButton *markAllBtn = new QPushButton(tr("Mark All"), markTab);
    QPushButton *clearMarksBtn = new QPushButton(tr("Clear All Marks"), markTab);
    QPushButton *closeBtn = new QPushButton(tr("Close"), markTab);
    btnLayout->addWidget(markAllBtn);
    btnLayout->addWidget(clearMarksBtn);
    btnLayout->addStretch();
    btnLayout->addWidget(closeBtn);
    grid->addLayout(btnLayout, 2, 0, 1, 3);

    connectHistoryButton(markAllBtn, m_markFindCombo, &SearchDialog::markAll);
    connect(clearMarksBtn, &QPushButton::clicked, this, &SearchDialog::clearMarks);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);

    m_tabWidget->addTab(markTab, tr("Mark"));
}

// Notepad++ additions, placed into the tabs built above: an "In selection"
// box on Find, Replace and Mark (one option, kept in step), and a Replace All
// in All Opened Documents button after Replace All.
void SearchDialog::setupNppOptions()
{
    auto *findOptions = qobject_cast<QVBoxLayout *>(m_matchCase->parentWidget()->layout());
    auto *replaceGrid = qobject_cast<QGridLayout *>(m_replaceCombo->parentWidget()->layout());
    auto *markGrid = qobject_cast<QGridLayout *>(m_markFindCombo->parentWidget()->layout());
    Q_ASSERT(findOptions && replaceGrid && markGrid);  // built by the setup*Tab functions

    for (QWidget *owner : {m_matchCase->parentWidget(), m_replaceCombo->parentWidget(),
                           m_markFindCombo->parentWidget()}) {
        QCheckBox *box = new QCheckBox(tr("In select&ion"), owner);
        m_inSelectionChecks.append(box);
        connect(box, &QCheckBox::toggled, this, &SearchDialog::setInSelection);
    }
    findOptions->addWidget(m_inSelectionChecks.at(0));
    replaceGrid->addWidget(m_inSelectionChecks.at(1), 3, 0, 1, 3);
    markGrid->addWidget(m_inSelectionChecks.at(2), 1, 2);

    // Row 2 of the Replace tab is its button row: Find Next, Replace, Replace All, ...
    auto *buttons = qobject_cast<QHBoxLayout *>(replaceGrid->itemAtPosition(2, 0)->layout());
    Q_ASSERT(buttons);
    QPushButton *allOpen = new QPushButton(tr("Replace All in All &Opened Documents"),
                                           m_replaceCombo->parentWidget());
    buttons->insertWidget(3, allOpen);
    connectHistoryButton(allOpen, m_replaceFindCombo, &SearchDialog::replaceAllInAllOpen);
}

bool SearchDialog::bookmarkLine() const
{
    return m_bookmarkLine->isChecked();
}

bool SearchDialog::inSelection() const
{
    return !m_inSelectionChecks.isEmpty() && m_inSelectionChecks.first()->isChecked();
}

void SearchDialog::setInSelection(bool on)
{
    for (QCheckBox *box : m_inSelectionChecks)
        box->setChecked(on);  // no toggled signal when already in that state
}

void SearchDialog::setReplaceText(const QString &text)
{
    m_replaceCombo->setCurrentText(text);
}

void SearchDialog::setSearchText(const QString &text)
{
    m_findCombo->setCurrentText(text);
    m_replaceFindCombo->setCurrentText(text);
    m_filesFindCombo->setCurrentText(text);
    m_markFindCombo->setCurrentText(text);
}

void SearchDialog::showTab(int index)
{
    if (index >= 0 && index < m_tabWidget->count()) {
        m_tabWidget->setCurrentIndex(index);
    }
}

QString SearchDialog::searchText() const
{
    int tab = m_tabWidget->currentIndex();
    switch (tab) {
    case 1:  return m_replaceFindCombo->currentText();
    case 2:  return m_filesFindCombo->currentText();
    case 3:  return m_markFindCombo->currentText();
    default: return m_findCombo->currentText();
    }
}

void SearchDialog::setStatus(const QString &message)
{
    m_statusLabel->setText(message);
}

QString SearchDialog::replaceText() const
{
    return m_replaceCombo->currentText();
}

SearchEngine::Options SearchDialog::searchOptions() const
{
    SearchEngine::Options opts;
    opts.caseSensitive = m_matchCase->isChecked();
    opts.wholeWord = m_wholeWord->isChecked();
    opts.wrapAround = m_wrapAround->isChecked();
    opts.dotMatchesNewline = m_dotMatchesNewline->isChecked();
    opts.searchBackward = m_directionUp->isChecked();

    if (m_regexMode->isChecked()) {
        opts.mode = SearchEngine::Regex;
    } else if (m_extendedMode->isChecked()) {
        opts.mode = SearchEngine::Extended;
    } else {
        opts.mode = SearchEngine::Normal;
    }

    return opts;
}

QString SearchDialog::directory() const
{
    return m_directoryEdit->text();
}

void SearchDialog::setDirectory(const QString &directory)
{
    m_directoryEdit->setText(directory);
}

QString SearchDialog::fileFilter() const
{
    return m_filterEdit->text();
}

bool SearchDialog::recursive() const
{
    return m_recursiveCheck->isChecked();
}

bool SearchDialog::includeHidden() const
{
    return m_hiddenCheck->isChecked();
}

void SearchDialog::addToHistory(const QString &text)
{
    if (text.isEmpty()) return;

    // Add to all combo boxes if not already present
    QList<QComboBox*> combos = {m_findCombo, m_replaceFindCombo, m_filesFindCombo, m_markFindCombo};
    for (QComboBox *combo : combos) {
        int idx = combo->findText(text);
        if (idx >= 0) {
            combo->removeItem(idx);
        }
        combo->insertItem(0, text);
        if (combo->count() > 20) {
            combo->removeItem(combo->count() - 1);
        }
        combo->setCurrentText(text);
    }

    if (!m_searchHistory.contains(text)) {
        m_searchHistory.prepend(text);
        if (m_searchHistory.size() > 20) {
            m_searchHistory.removeLast();
        }
    }
}
