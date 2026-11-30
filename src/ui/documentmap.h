#ifndef DOCUMENTMAP_H
#define DOCUMENTMAP_H

#include <ScintillaEdit.h>

#include <QMetaObject>
#include <QPointer>
#include <QVector>

class Editor;

// The minimap (spec 2026-11-28-scintilla-migration.md, 3.8.3): a second
// Scintilla view attached to the active editor's buffer with
// SCI_SETDOCPOINTER, so it shows the real text and styling with no copy. It
// never sets read-only (that flag belongs to the document, 3.2), takes no
// focus and swallows keys, so nothing typed or dropped reaches the buffer
// through it. A translucent band marks the editor's visible lines; a click or
// drag moves that band, and so scrolls the editor.
//
// Scroll changes come from ScintillaEditBase::verticalScrolled, a signal of
// the editor's own base class, so no facade member was needed (G-2).
class DocumentMapWidget : public ScintillaEdit
{
    Q_OBJECT

public:
    explicit DocumentMapWidget(QWidget *parent = nullptr);
    ~DocumentMapWidget() override;

    // Follows this editor's document; null detaches and shows nothing.
    void setEditor(Editor *editor);

    // QObject's and QWidget's, not ScintillaEdit's members of the same names.
    using QWidget::setFocus;
    using QObject::setProperty;
    using QObject::property;

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    struct Band {
        int mapFirst = 0;  // first document line the map shows
        int top = 0;       // band, in viewport pixels
        int height = 0;
    };

    void setupView();
    void attachBuffer();
    void connectEditor();
    void copyStyles();
    void scheduleStyleCopy();
    void syncScroll();
    Band band() const;
    void scrollEditorTo(int y);
    int lineHeight() const;

    QPointer<Editor> m_editor;
    void *m_attachedDoc = nullptr;  // the Scintilla document this view shows
    QVector<QMetaObject::Connection> m_connections;
    bool m_styleCopyPending = false;
};

#endif // DOCUMENTMAP_H
