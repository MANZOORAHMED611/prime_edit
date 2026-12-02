#include "themeeditor.h"
#include "ui/untrustedtext.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QScrollArea>
#include <QColorDialog>
#include <QPainter>
#include <QFileDialog>
#include <QMessageBox>
#include <QInputDialog>
#include <QSplitter>
#include <QLabel>
#include <QJsonDocument>
#include <QMainWindow>
#include <QShowEvent>
#include <QStatusBar>

#include "utils/settings.h"

// ColorButton implementation
ColorButton::ColorButton(QWidget *parent)
    : QPushButton(parent)
    , m_color(Qt::white)
{
    setMinimumSize(80, 30);
    setMaximumHeight(30);
}

void ColorButton::setColor(const QColor &color)
{
    if (m_color != color) {
        m_color = color;
        update();
        emit colorChanged(color);
    }
}

void ColorButton::paintEvent(QPaintEvent *event)
{
    QPushButton::paintEvent(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // Draw color swatch
    QRect colorRect = rect().adjusted(4, 4, -4, -4);
    painter.fillRect(colorRect, m_color);
    painter.setPen(Qt::black);
    painter.drawRect(colorRect);

    // Draw color name
    painter.setPen(Qt::white);
    painter.drawText(colorRect, Qt::AlignCenter, m_color.name());
}

void ColorButton::mouseReleaseEvent(QMouseEvent *event)
{
    QPushButton::mouseReleaseEvent(event);

    QColor newColor = QColorDialog::getColor(m_color, this, "Select Color");
    if (newColor.isValid()) {
        setColor(newColor);
    }
}

namespace {

#define TR(text) QT_TRANSLATE_NOOP("ThemeEditorDialog", text)

struct ColorSection {
    const char *title;
    QVector<ThemeColorField> fields;
};

// Every colour the dialog edits, grouped as shown. The margin and feature
// group holds plain Theme fields the dialog did not offer before (spec
// 2026-12-01 §3.3).
const ColorSection kColorSections[] = {
    {TR("Editor Colors"), {
        {"background", TR("Background"), &Theme::background},
        {"foreground", TR("Foreground"), &Theme::foreground},
        {"selectionBackground", TR("Selection Background"), &Theme::selectionBackground},
        {"selectionForeground", TR("Selection Foreground"), &Theme::selectionForeground},
        {"currentLineBackground", TR("Current Line"), &Theme::currentLineBackground},
        {"lineNumberForeground", TR("Line Number Foreground"), &Theme::lineNumberForeground},
        {"lineNumberBackground", TR("Line Number Background"), &Theme::lineNumberBackground},
    }},
    {TR("Syntax Colors"), {
        {"keyword", TR("Keyword"), &Theme::keyword},
        {"string", TR("String"), &Theme::string},
        {"comment", TR("Comment"), &Theme::comment},
        {"number", TR("Number"), &Theme::number},
        {"function", TR("Function"), &Theme::function},
        {"type", TR("Type"), &Theme::type},
        {"variable", TR("Variable"), &Theme::variable},
        {"operator", TR("Operator"), &Theme::operator_},
    }},
    {TR("Margin and Feature Colors"), {
        {"foldMarginBackground", TR("Fold Margin"), &Theme::foldMarginBackground},
        {"bookmarkMarginBackground", TR("Bookmark Margin"), &Theme::bookmarkMarginBackground},
        {"indentGuideColor", TR("Indent Guide"), &Theme::indentGuideColor},
        {"whitespaceColor", TR("Whitespace Symbols"), &Theme::whitespaceColor},
        {"markHighlightColor", TR("Mark Highlight"), &Theme::markHighlightColor},
        {"bracketMatchBackground", TR("Matching Brace"), &Theme::bracketMatchBackground},
        {"bracketErrorBackground", TR("Unmatched Brace"), &Theme::bracketErrorBackground},
    }},
    {TR("UI Colors"), {
        {"menuBackground", TR("Menu Background"), &Theme::menuBackground},
        {"menuForeground", TR("Menu Foreground"), &Theme::menuForeground},
        {"toolbarBackground", TR("Toolbar Background"), &Theme::toolbarBackground},
        {"statusBarBackground", TR("Status Bar Background"), &Theme::statusBarBackground},
        {"statusBarForeground", TR("Status Bar Foreground"), &Theme::statusBarForeground},
        {"tabActiveBackground", TR("Active Tab Background"), &Theme::tabActiveBackground},
        {"tabInactiveBackground", TR("Inactive Tab Background"), &Theme::tabInactiveBackground},
        {"tabForeground", TR("Tab Foreground"), &Theme::tabForeground},
    }},
    {TR("Accent Colors"), {
        {"accentPrimary", TR("Primary Accent"), &Theme::accentPrimary},
        {"accentSecondary", TR("Secondary Accent"), &Theme::accentSecondary},
        {"borderColor", TR("Border Color"), &Theme::borderColor},
    }},
    {TR("Diagnostic Colors"), {
        {"errorForeground", TR("Error"), &Theme::errorForeground},
        {"warningForeground", TR("Warning"), &Theme::warningForeground},
        {"infoForeground", TR("Info"), &Theme::infoForeground},
        {"hintForeground", TR("Hint"), &Theme::hintForeground},
    }},
};

#undef TR

} // namespace

// ThemeEditorDialog implementation
ThemeEditorDialog::ThemeEditorDialog(QWidget *parent)
    : QDialog(parent)
    , m_theme(Theme::defaultDark())
    , m_themeAtOpen(ThemeManager::instance().currentTheme())
{
    setWindowTitle(tr("Style Configurator"));
    resize(1200, 800);
    setupUI();
    setTheme(m_theme);
}

void ThemeEditorDialog::setupUI()
{
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);

    // Left side: editor controls
    QWidget *editorWidget = new QWidget;
    QVBoxLayout *editorLayout = new QVBoxLayout(editorWidget);
    QScrollArea *scrollArea = new QScrollArea;
    scrollArea->setWidgetResizable(true);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    QWidget *scrollContent = new QWidget;
    QVBoxLayout *scrollLayout = new QVBoxLayout(scrollContent);

    createMetadataSection(scrollContent);
    for (const ColorSection &section : kColorSections) {
        createColorSection(scrollContent, section.title, section.fields);
    }

    scrollLayout->addStretch();
    scrollArea->setWidget(scrollContent);
    editorLayout->addWidget(scrollArea);

    // Right side: preview
    QWidget *previewWidget = new QWidget;
    new QVBoxLayout(previewWidget);
    createPreviewSection(previewWidget);

    splitter->addWidget(editorWidget);
    splitter->addWidget(previewWidget);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    mainLayout->addWidget(splitter);
    createButtonSection(this);
}

void ThemeEditorDialog::createMetadataSection(QWidget *container)
{
    QGroupBox *group = new QGroupBox(tr("Theme Information"), container);
    QFormLayout *layout = new QFormLayout(group);

    m_nameEdit = new QLineEdit(m_theme.name);
    m_authorEdit = new QLineEdit(m_theme.author);
    m_isDarkCheckbox = new QCheckBox(tr("Dark Theme"));
    m_isDarkCheckbox->setChecked(m_theme.isDark);

    layout->addRow(tr("Name:"), m_nameEdit);
    layout->addRow(tr("Author:"), m_authorEdit);
    layout->addRow(tr("Type:"), m_isDarkCheckbox);

    connect(m_nameEdit, &QLineEdit::textChanged, this, &ThemeEditorDialog::onMetadataChanged);
    connect(m_authorEdit, &QLineEdit::textChanged, this, &ThemeEditorDialog::onMetadataChanged);
    connect(m_isDarkCheckbox, &QCheckBox::toggled, this, &ThemeEditorDialog::onMetadataChanged);

    container->layout()->addWidget(group);
}

void ThemeEditorDialog::createColorSection(QWidget *container, const char *title,
                                           const QVector<ThemeColorField> &fields)
{
    QGroupBox *group = new QGroupBox(tr(title), container);
    QGridLayout *layout = new QGridLayout(group);
    int row = 0;
    for (const ThemeColorField &field : fields) {
        ColorButton *button = new ColorButton(group);
        button->setObjectName(QStringLiteral("color_") + QLatin1String(field.key));
        button->setColor(m_theme.*(field.member));
        layout->addWidget(new QLabel(tr(field.label) + QLatin1Char(':')), row, 0);
        layout->addWidget(button, row++, 1);
        QColor Theme::*member = field.member;
        connect(button, &ColorButton::colorChanged, this, [this, member](const QColor &color) {
            m_theme.*member = color;
            updatePreview();
        });
        m_colorButtons.append({button, member});
    }
    container->layout()->addWidget(group);
}

void ThemeEditorDialog::createPreviewSection(QWidget *container)
{
    QVBoxLayout *layout = qobject_cast<QVBoxLayout*>(container->layout());

    QLabel *label = new QLabel(tr("Live Preview"), container);
    QFont font = label->font();
    font.setBold(true);
    font.setPointSize(font.pointSize() + 2);
    label->setFont(font);
    layout->addWidget(label);

    m_previewContainer = new QWidget(container);
    QVBoxLayout *previewLayout = new QVBoxLayout(m_previewContainer);
    previewLayout->setContentsMargins(0, 0, 0, 0);

    m_previewEdit = new QTextEdit(m_previewContainer);
    m_previewEdit->setReadOnly(true);
    m_previewEdit->setPlainText(
        "// Sample code preview\n"
        "#include <iostream>\n"
        "#include <string>\n"
        "\n"
        "// This is a comment\n"
        "class Example {\n"
        "public:\n"
        "    int value = 42;\n"
        "    std::string name = \"Hello, World!\";\n"
        "    \n"
        "    void display() {\n"
        "        std::cout << \"Value: \" << value << std::endl;\n"
        "        std::cout << \"Name: \" << name << std::endl;\n"
        "    }\n"
        "    \n"
        "    int calculate(int x, int y) {\n"
        "        return x + y * 2;\n"
        "    }\n"
        "};\n"
        "\n"
        "int main() {\n"
        "    Example obj;\n"
        "    obj.display();\n"
        "    return 0;\n"
        "}\n"
    );

    previewLayout->addWidget(m_previewEdit);
    layout->addWidget(m_previewContainer);
}

void ThemeEditorDialog::createButtonSection(QWidget *container)
{
    QVBoxLayout *mainLayout = qobject_cast<QVBoxLayout*>(container->layout());
    QHBoxLayout *buttonLayout = new QHBoxLayout;

    QPushButton *saveBtn = new QPushButton(tr("Save Theme"));
    QPushButton *applyBtn = new QPushButton(tr("Apply"));
    QPushButton *loadBtn = new QPushButton(tr("Load Theme"));
    QPushButton *exportBtn = new QPushButton(tr("Export..."));
    QPushButton *importBtn = new QPushButton(tr("Import..."));
    QPushButton *resetBtn = new QPushButton(tr("Reset to Defaults"));
    QPushButton *closeBtn = new QPushButton(tr("Close"));
    // No button is the default: Enter in the name field must not save or close.
    for (QPushButton *b : {saveBtn, applyBtn, loadBtn, exportBtn, importBtn, resetBtn, closeBtn}) {
        b->setAutoDefault(false);
    }

    connect(saveBtn, &QPushButton::clicked, this, &ThemeEditorDialog::saveTheme);
    connect(applyBtn, &QPushButton::clicked, this, &ThemeEditorDialog::applyTheme);
    connect(loadBtn, &QPushButton::clicked, this, &ThemeEditorDialog::loadTheme);
    connect(exportBtn, &QPushButton::clicked, this, &ThemeEditorDialog::exportTheme);
    connect(importBtn, &QPushButton::clicked, this, &ThemeEditorDialog::importTheme);
    connect(resetBtn, &QPushButton::clicked, this, &ThemeEditorDialog::resetToDefaults);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    buttonLayout->addWidget(saveBtn);
    buttonLayout->addWidget(applyBtn);
    buttonLayout->addWidget(loadBtn);
    buttonLayout->addWidget(exportBtn);
    buttonLayout->addWidget(importBtn);
    buttonLayout->addWidget(resetBtn);
    buttonLayout->addStretch();
    buttonLayout->addWidget(closeBtn);

    mainLayout->addLayout(buttonLayout);
}

void ThemeEditorDialog::setTheme(const Theme &theme)
{
    m_theme = theme;

    m_nameEdit->setText(theme.name);
    m_authorEdit->setText(theme.author);
    m_isDarkCheckbox->setChecked(theme.isDark);
    for (const auto &entry : qAsConst(m_colorButtons)) {
        entry.first->setColor(theme.*(entry.second));
    }

    updatePreview();
}

void ThemeEditorDialog::showEvent(QShowEvent *event)
{
    if (!event->spontaneous()) {
        m_themeAtOpen = ThemeManager::instance().currentTheme();
        m_appliedUnsaved = false;
    }
    QDialog::showEvent(event);
}

void ThemeEditorDialog::done(int result)
{
    if (m_appliedUnsaved) {
        restoreActiveTheme();
    }
    QDialog::done(result);
}

// Re-applies the theme named by Settings::theme (the one active when the
// dialog opened, unless Save changed it), or the opening theme if that name
// is unknown.
void ThemeEditorDialog::restoreActiveTheme()
{
    ThemeManager &manager = ThemeManager::instance();
    const QString active = Settings::instance().theme();
    bool known = false;
    for (const Theme &t : manager.themes()) {
        known = known || t.name == active;
    }
    if (known) {
        manager.applyTheme(active);
    } else {
        manager.applyTheme(m_themeAtOpen);
    }
    m_appliedUnsaved = false;
}

void ThemeEditorDialog::showStatus(const QString &text)
{
    if (auto *window = qobject_cast<QMainWindow *>(parentWidget())) {
        window->statusBar()->showMessage(text, 5000);
    }
}

void ThemeEditorDialog::onMetadataChanged()
{
    m_theme.name = m_nameEdit->text();
    m_theme.author = m_authorEdit->text();
    m_theme.isDark = m_isDarkCheckbox->isChecked();
}

void ThemeEditorDialog::updatePreview()
{
    QString style = QString(
        "QTextEdit {"
        "    background-color: %1;"
        "    color: %2;"
        "    selection-background-color: %3;"
        "    selection-color: %4;"
        "    border: 1px solid %5;"
        "}"
    ).arg(m_theme.background.name())
     .arg(m_theme.foreground.name())
     .arg(m_theme.selectionBackground.name())
     .arg(m_theme.selectionForeground.name())
     .arg(m_theme.borderColor.name());
    m_previewEdit->setStyleSheet(style);

    m_previewContainer->setStyleSheet(
        QString("QWidget { background-color: %1; }").arg(m_theme.background.name()));
}

void ThemeEditorDialog::applyTheme()
{
    onMetadataChanged();
    ThemeManager::instance().applyTheme(m_theme);
    m_appliedUnsaved = true;
    m_appliedName = m_theme.name;
    showStatus(tr("Theme '%1' applied; Save keeps it.").arg(m_theme.name));
}

// Built-in themes are read-only (T3): asks for another name, as Notepad++
// copies a theme. False when the user cancels.
bool ThemeEditorDialog::chooseWritableName()
{
    QString name = m_theme.name;
    while (ThemeManager::isBuiltInTheme(name)) {
        bool ok = false;
        const QString prompt = tr("'%1' is a built-in theme and cannot be changed.\nSave a copy as:").arg(name);
        name = QInputDialog::getText(this, tr("Save Theme"), prompt, QLineEdit::Normal,
                                     tr("%1 (copy)").arg(name), &ok).trimmed();
        if (!ok || name.isEmpty()) {
            return false;
        }
    }
    m_nameEdit->setText(name);
    return true;
}

void ThemeEditorDialog::saveTheme()
{
    onMetadataChanged();
    if (m_theme.name.trimmed().isEmpty()) {
        QMessageBox::warning(this, tr("Invalid Theme"), tr("Please enter a theme name."));
        return;
    }
    // Captured before a built-in's copy is named: saving the applied theme
    // as a copy still makes the copy active.
    const bool savingApplied = m_appliedUnsaved && m_appliedName == m_theme.name;
    if (!chooseWritableName()) {
        return;
    }
    // Saving the active theme (no Apply needed) shows the saved colours now.
    const bool savingActive = ThemeManager::instance().currentTheme().name == m_theme.name;
    QString error;
    if (!ThemeManager::instance().saveTheme(m_theme, &error)) {
        QMessageBox::warning(this, tr("Save Failed"), UntrustedText::richText(error));
        return;
    }
    // The saved theme is the one applied or active: it is (re)applied.
    if (savingApplied || savingActive) {
        ThemeManager::instance().applyTheme(m_theme);
        Settings::instance().setTheme(m_theme.name);
        Settings::instance().save();
        m_appliedUnsaved = false;
    }
    showStatus(tr("Theme '%1' saved.").arg(m_theme.name));
}

void ThemeEditorDialog::loadTheme()
{
    QVector<Theme> themes = ThemeManager::instance().themes();
    QStringList themeNames;
    for (const Theme &theme : themes) {
        themeNames << theme.name;
    }

    bool ok;
    QString themeName = QInputDialog::getItem(this, tr("Load Theme"), tr("Select a theme:"), themeNames, 0, false, &ok);

    if (ok && !themeName.isEmpty()) {
        Theme theme = ThemeManager::instance().theme(themeName);
        setTheme(theme);
    }
}

void ThemeEditorDialog::exportTheme()
{
    onMetadataChanged();

    QString filePath = QFileDialog::getSaveFileName(this, tr("Export Theme"),
                                                     m_theme.name + ".json",
                                                     tr("JSON Files (*.json)"));
    if (filePath.isEmpty()) {
        return;
    }

    // The working copy, with any unsaved edits (T4).
    if (ThemeManager::instance().exportTheme(m_theme, filePath)) {
        showStatus(tr("Theme exported to %1").arg(filePath));
    } else {
        QMessageBox::warning(this, tr("Export Failed"),
                             UntrustedText::richText(tr("Failed to export theme to %1").arg(filePath)));
    }
}

void ThemeEditorDialog::importTheme()
{
    QString filePath = QFileDialog::getOpenFileName(this, tr("Import Theme"),
                                                     QString(),
                                                     tr("JSON Files (*.json)"));
    if (filePath.isEmpty()) {
        return;
    }

    QString name;
    QString error;
    if (!ThemeManager::instance().importTheme(filePath, &name, &error)) {
        QMessageBox::warning(this, tr("Import Failed"), UntrustedText::richText(error));
        return;
    }
    setTheme(ThemeManager::instance().theme(name));
    showStatus(tr("Theme imported as '%1'.").arg(name));
}

void ThemeEditorDialog::resetToDefaults()
{
    auto reply = QMessageBox::question(this, tr("Reset Theme"),
                                      tr("Reset to default dark theme?"),
                                      QMessageBox::Yes | QMessageBox::No);

    if (reply == QMessageBox::Yes) {
        setTheme(Theme::defaultDark());
    }
}
