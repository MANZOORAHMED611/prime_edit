#include "preferencesdialog.h"
#include "theme.h"
#include "utils/settings.h"
#include "core/encoding.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QDialogButtonBox>
#include <QShowEvent>

namespace {

// A check box owned by layout's group box, appended to the layout.
QCheckBox *addCheckBox(QVBoxLayout *layout, const QString &text)
{
    auto *box = new QCheckBox(text, layout->parentWidget());
    layout->addWidget(box);
    return box;
}

} // namespace

PreferencesDialog::PreferencesDialog(QWidget *parent)
    : QDialog(parent)
{
    setupUi();
    loadSettings();
    // Both this dialog and the Style Configurator are modeless: the theme
    // list follows themes saved, deleted or applied while this one is open.
    auto refresh = [this]() { refreshThemes(true); };
    connect(&ThemeManager::instance(), &ThemeManager::themesChanged, this, refresh);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, refresh);
    connect(&Settings::instance(), &Settings::themeChanged, this, refresh);
}

void PreferencesDialog::setupUi()
{
    setWindowTitle(tr("Preferences"));
    resize(500, 400);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    m_tabWidget = new QTabWidget(this);
    m_tabWidget->addTab(createEditorPage(), tr("Editor"));
    m_tabWidget->addTab(createAppearancePage(), tr("Appearance"));
    m_tabWidget->addTab(createFilesPage(), tr("Files"));

    mainLayout->addWidget(m_tabWidget);

    // Buttons
    QHBoxLayout *buttonLayout = new QHBoxLayout();

    m_resetButton = new QPushButton(tr("Reset to Defaults"), this);
    m_applyButton = new QPushButton(tr("Apply"), this);
    QPushButton *okButton = new QPushButton(tr("OK"), this);
    QPushButton *cancelButton = new QPushButton(tr("Cancel"), this);

    okButton->setDefault(true);

    buttonLayout->addWidget(m_resetButton);
    buttonLayout->addStretch();
    buttonLayout->addWidget(m_applyButton);
    buttonLayout->addWidget(okButton);
    buttonLayout->addWidget(cancelButton);

    mainLayout->addLayout(buttonLayout);

    connect(m_resetButton, &QPushButton::clicked, this, &PreferencesDialog::reset);
    connect(m_applyButton, &QPushButton::clicked, this, &PreferencesDialog::apply);
    connect(okButton, &QPushButton::clicked, this, &PreferencesDialog::accept);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
}

QWidget *PreferencesDialog::createEditorPage()
{
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);

    // Font group
    QGroupBox *fontGroup = new QGroupBox(tr("Font"), page);
    QFormLayout *fontLayout = new QFormLayout(fontGroup);

    m_fontCombo = new QFontComboBox(fontGroup);
    m_fontCombo->setFontFilters(QFontComboBox::AllFonts);

    m_fontSizeSpin = new QSpinBox(fontGroup);
    m_fontSizeSpin->setRange(6, 72);
    m_fontSizeSpin->setSuffix(" pt");

    fontLayout->addRow(tr("Font family:"), m_fontCombo);
    fontLayout->addRow(tr("Font size:"), m_fontSizeSpin);

    layout->addWidget(fontGroup);

    // Indentation group
    QGroupBox *indentGroup = new QGroupBox(tr("Indentation"), page);
    QFormLayout *indentLayout = new QFormLayout(indentGroup);

    m_tabWidthSpin = new QSpinBox(indentGroup);
    m_tabWidthSpin->setRange(1, 16);

    m_insertSpacesCheck = new QCheckBox(tr("Insert spaces instead of tabs"), indentGroup);

    indentLayout->addRow(tr("Tab width:"), m_tabWidthSpin);
    indentLayout->addRow("", m_insertSpacesCheck);

    layout->addWidget(indentGroup);

    // Display group
    QGroupBox *displayGroup = new QGroupBox(tr("Display"), page);
    QVBoxLayout *displayLayout = new QVBoxLayout(displayGroup);
    m_wordWrapCheck = addCheckBox(displayLayout, tr("Word wrap"));
    m_lineNumbersCheck = addCheckBox(displayLayout, tr("Show line numbers"));
    m_highlightLineCheck = addCheckBox(displayLayout, tr("Highlight current line"));

    layout->addWidget(displayGroup);
    layout->addStretch();

    return page;
}

QWidget *PreferencesDialog::createAppearancePage()
{
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);

    // Theme group
    QGroupBox *themeGroup = new QGroupBox(tr("Theme"), page);
    QFormLayout *themeLayout = new QFormLayout(themeGroup);

    m_themeCombo = new QComboBox(themeGroup);  // filled by loadSettings()

    themeLayout->addRow(tr("Color theme:"), m_themeCombo);

    layout->addWidget(themeGroup);
    layout->addStretch();

    return page;
}

QWidget *PreferencesDialog::createFilesPage()
{
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);

    // Encoding group
    QGroupBox *encodingGroup = new QGroupBox(tr("Encoding"), page);
    QFormLayout *encodingLayout = new QFormLayout(encodingGroup);

    m_encodingCombo = new QComboBox(encodingGroup);
    m_encodingCombo->addItems(Encoding::availableEncodings());

    m_lineEndingCombo = new QComboBox(encodingGroup);
    m_lineEndingCombo->addItem("Unix (LF)", "LF");
    m_lineEndingCombo->addItem("Windows (CRLF)", "CRLF");
    m_lineEndingCombo->addItem("Classic Mac (CR)", "CR");

    encodingLayout->addRow(tr("Default encoding:"), m_encodingCombo);
    encodingLayout->addRow(tr("Default line ending:"), m_lineEndingCombo);

    layout->addWidget(encodingGroup);

    // Session group
    QGroupBox *sessionGroup = new QGroupBox(tr("Session"), page);
    QVBoxLayout *sessionLayout = new QVBoxLayout(sessionGroup);

    m_restoreSessionCheck = new QCheckBox(tr("Restore previous session on startup"), sessionGroup);

    sessionLayout->addWidget(m_restoreSessionCheck);

    layout->addWidget(sessionGroup);
    layout->addStretch();

    return page;
}

void PreferencesDialog::loadSettings()
{
    Settings &s = Settings::instance();

    // Editor
    m_fontCombo->setCurrentFont(QFont(s.fontFamily()));
    m_fontSizeSpin->setValue(s.fontSize());
    m_tabWidthSpin->setValue(s.tabWidth());
    m_insertSpacesCheck->setChecked(s.insertSpaces());
    m_wordWrapCheck->setChecked(s.wordWrap());
    m_lineNumbersCheck->setChecked(s.showLineNumbers());
    m_highlightLineCheck->setChecked(s.highlightCurrentLine());

    // Appearance. Rebuilt on every load: a theme saved or imported in the
    // Style Configurator since the last show is offered, and the active theme
    // is selected (W3 gate M1).
    refreshThemes(false);

    // Files
    int encodingIndex = m_encodingCombo->findText(Encoding::displayName(s.defaultEncoding()));
    if (encodingIndex >= 0) {
        m_encodingCombo->setCurrentIndex(encodingIndex);
    }

    int lineEndingIndex = m_lineEndingCombo->findData(s.defaultLineEnding());
    if (lineEndingIndex >= 0) {
        m_lineEndingCombo->setCurrentIndex(lineEndingIndex);
    }

    m_restoreSessionCheck->setChecked(s.restoreSession());
}

void PreferencesDialog::saveSettings()
{
    Settings &s = Settings::instance();

    // Editor
    s.setFontFamily(m_fontCombo->currentFont().family());
    s.setFontSize(m_fontSizeSpin->value());
    s.setTabWidth(m_tabWidthSpin->value());
    s.setInsertSpaces(m_insertSpacesCheck->isChecked());
    s.setWordWrap(m_wordWrapCheck->isChecked());
    s.setShowLineNumbers(m_lineNumbersCheck->isChecked());
    s.setHighlightCurrentLine(m_highlightLineCheck->isChecked());

    // Appearance: only a theme picked here. Writing back the combo's text
    // would undo a theme the Style Configurator applied meanwhile (E3).
    if (m_themeCombo->currentText() != m_themeAtLoad) {
        s.setTheme(m_themeCombo->currentText());
    }

    // Files
    s.setDefaultEncoding(Encoding::codecName(m_encodingCombo->currentText()));
    s.setDefaultLineEnding(m_lineEndingCombo->currentData().toString());
    s.setRestoreSession(m_restoreSessionCheck->isChecked());
}

// Lists every theme and selects the active one, or, with keepPick, a theme
// the user picked here and has not applied yet. m_themeAtLoad is the active
// theme the list was built for: a different selection is the user's pick.
void PreferencesDialog::refreshThemes(bool keepPick)
{
    const QString active = Settings::instance().theme();
    const QString picked = m_themeCombo->currentText();
    const bool keep = keepPick && m_themeCombo->count() > 0 && picked != m_themeAtLoad;
    const QSignalBlocker blocker(m_themeCombo);
    m_themeCombo->clear();
    for (const Theme &t : ThemeManager::instance().themes()) {
        m_themeCombo->addItem(t.name);
    }
    if (m_themeCombo->findText(active) < 0) {
        m_themeCombo->addItem(active);
    }
    const int pickedIndex = keep ? m_themeCombo->findText(picked) : -1;
    m_themeCombo->setCurrentIndex(pickedIndex >= 0 ? pickedIndex : m_themeCombo->findText(active));
    m_themeAtLoad = active;
}

void PreferencesDialog::apply()
{
    saveSettings();
    Settings::instance().save();
}

void PreferencesDialog::reset()
{
    Settings::instance().reset();
    loadSettings();
}

void PreferencesDialog::showEvent(QShowEvent *event)
{
    // The dialog is kept and reshown (MainWindow::showPreferences): settings
    // changed elsewhere since the last show must not be overwritten by OK.
    if (!event->spontaneous()) {
        loadSettings();
    }
    QDialog::showEvent(event);
}

void PreferencesDialog::accept()
{
    saveSettings();
    Settings::instance().save();
    QDialog::accept();
}
