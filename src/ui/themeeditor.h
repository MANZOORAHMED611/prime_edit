#ifndef THEMEEDITOR_H
#define THEMEEDITOR_H

#include <QDialog>
#include <QColor>
#include <QPushButton>
#include <QLineEdit>
#include <QCheckBox>
#include <QTextEdit>
#include <QMap>
#include <QPair>
#include <QVector>
#include "theme.h"

class ColorButton : public QPushButton
{
    Q_OBJECT
public:
    explicit ColorButton(QWidget *parent = nullptr);

    QColor color() const { return m_color; }
    void setColor(const QColor &color);

signals:
    void colorChanged(const QColor &color);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QColor m_color;
};

// One colour the Style Configurator edits.
struct ThemeColorField {
    const char *key;    // Theme member name; its button is named "color_<key>"
    const char *label;
    QColor Theme::*member;
};

// Settings > Style Configurator (spec 2026-12-01 §3.3 T5). Edits a working
// copy of a theme. Apply shows it live in every editor and the window
// without writing a file or changing Settings::theme; Save writes it through
// ThemeManager (T1/T2) and, when the working copy is the one applied, makes
// it Settings::theme. Close, Esc and the title-bar close restore the theme
// named by Settings::theme if an applied change was not saved.
class ThemeEditorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ThemeEditorDialog(QWidget *parent = nullptr);
    ~ThemeEditorDialog() override = default;

    void setTheme(const Theme &theme);
    Theme theme() const { return m_theme; }

    // Every way of closing the dialog ends here (T5).
    void done(int result) override;

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void onMetadataChanged();
    void updatePreview();
    void applyTheme();
    void saveTheme();
    void loadTheme();
    void exportTheme();
    void importTheme();
    void resetToDefaults();

private:
    void setupUI();
    void createMetadataSection(QWidget *container);
    void createColorSection(QWidget *container, const char *title, const QVector<ThemeColorField> &fields);
    void createPreviewSection(QWidget *container);
    void createButtonSection(QWidget *container);
    bool chooseWritableName();
    void restoreActiveTheme();
    void showStatus(const QString &text);

    Theme m_theme;
    // The theme applied when the dialog was shown; restored if Settings::theme
    // names no known theme.
    Theme m_themeAtOpen;
    // Apply was pressed and the applied copy has not been saved; the name of
    // the theme it applied (gate m2: only saving that theme activates it).
    bool m_appliedUnsaved = false;
    QString m_appliedName;

    // Metadata widgets
    QLineEdit *m_nameEdit = nullptr;
    QLineEdit *m_authorEdit = nullptr;
    QCheckBox *m_isDarkCheckbox = nullptr;

    // One button per editable colour, with the Theme member it edits.
    QVector<QPair<ColorButton *, QColor Theme::*>> m_colorButtons;

    // Preview
    QTextEdit *m_previewEdit = nullptr;
    QWidget *m_previewContainer = nullptr;
};

#endif // THEMEEDITOR_H
