/* Native Qt6 terminal widget: C++ screen + PTY, QPainter rendering. */
#ifndef DEEPTERMINAL_TERMINALWIDGET_H
#define DEEPTERMINAL_TERMINALWIDGET_H

#include <QByteArray>
#include <QFont>
#include <QHash>
#include <QPointF>
#include <QRegularExpression>
#include <QString>
#include <QVector>
#include <QTimer>
#include <QWidget>

#include <memory>
#include <optional>

#include "deepterminal_core.h"
#include "qtconfig.h"
#include "shellprofile.h"

class QScrollBar;
class QKeyEvent;
class QMouseEvent;
class QWheelEvent;
class QInputMethodEvent;
class QFocusEvent;

namespace dt {
class Screen;
class Pty;
} // namespace dt

class TerminalWidget : public QWidget {
    Q_OBJECT

public:
    struct Selection {
        int top_fb = 0;
        int top_column = 0;
        int bottom_fb = 0;
        int bottom_column = 0;
    };
    struct SearchMatch {
        int fb = 0;
        int start = 0;
        int end = 0;
    };

    explicit TerminalWidget(Config *config, ShellProfile profile,
                            const QString &working_dir = QString(),
                            QWidget *parent = nullptr);
    ~TerminalWidget() override;

    QString screenText() const;
    QString title() const { return title_; }
    QString shellLabel() const { return profile_.label; }
    QString shellKey() const { return profile_.key; }
    QByteArray promptCommand() const { return profile_.promptCommand; }
    QString currentDirectory() const;
    int rows() const;
    int columns() const;
    bool altScreen() const;
    bool codeoutActive() const { return codeout_timer_.isActive(); }
    bool hasSelection() const { return selection_.has_value(); }

    QString selectionText() const;
    QString allText() const;
    int copyAllOutput();
    void copySelection();
    void pasteClipboard();
    void selectAll();
    void clearScrollback();
    void resetTerminal();
    void writeInput(const QByteArray &data);
    void sendRaw(const QByteArray &data);

    int search(const QString &query, bool jump = true);
    void searchStep(int delta);
    void clearSearch();
    QString searchQuery() const { return search_query_; }
    int searchPosition() const { return search_index_; }
    const QVector<SearchMatch> &searchMatches() const { return search_matches_; }

signals:
    void titleChanged(const QString &title);
    void bell();
    void processExited(int code);
    void restartRequested();
    void sizeChanged();
    void findRequested();
    void activity();
    void inputWritten(const QByteArray &data);

public slots:
    void restart();
    void shutdown();
    void applySettings();
    void zoom(int direction);
    void scrollBy(int lines);
    void setSearch(const QString &query);

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

private slots:
    void pollPty();
    void blink();
    void gridTimer();
    void autoscrollStep();
    void writePrompt();
    void runStartup();
    void refreshSearch();

private:
    struct CachedStyle {
        QColor fg;
        QColor bg;
        QFont font;
        bool underline = false;
        bool strike = false;
    };

    void startShell();
    void handleOutput(const QByteArray &data);
    void processOutput(const QByteArray &data);
    void handleCodeout(const QByteArray &payload);
    void showDtinfo();
    void onProcessExit(int code);

    const DtCell *lineCells(int fb) const;
    QString lineText(int fb) const;
    int totalLines() const;
    int maxOffset() const;
    void syncScrollbar();
    void scheduleRepaint();
    void applyFont(double point = -1.0);
    void applyTheme();
    void applyAutoFont();
    void updateGrid();
    void writeMessage(const QString &text);

    QColor cellColor(const DtCell &cell, bool foreground) const;
    CachedStyle styleFor(const DtCell &cell);
    void drawRun(QPainter &painter, double x, double y, const QString &text,
                 const CachedStyle &style, int cells);
    void paintSelection(QPainter &painter, int offset);
    void paintSearch(QPainter &painter, int offset);
    void paintCursor(QPainter &painter);

    QByteArray encodeKey(const QKeyEvent *event) const;
    void writeKey(QKeyEvent *event);
    void pasteText(const QString &text);
    void updateSelectionForPoint(const QPointF &point);
    void stopAutoscroll();
    void updateAutoscroll(const QPointF &point);
    void sendMouse(int fb, int column, int button, bool press, bool motion = false);
    QString linkAt(int fb, int column) const;
    bool openLinkAt(int fb, int column);
    void showContextMenu(const QPoint &position);
    void shiftSelection(int delta);
    QRect cursorRect() const;
    std::pair<int, int> cellAtClamped(const QPointF &point) const;
    std::optional<std::pair<int, int>> cellAt(const QPointF &point) const;

    Config *config_;
    ShellProfile profile_;
    QString start_dir_;
    Theme theme_;
    QFont font_;
    double cell_w_ = 1.0;
    double cell_h_ = 1.0;
    double ascent_ = 1.0;
    int font_point_ = 11;
    QSize auto_ref_;
    double auto_base_ = 11.0;

    std::unique_ptr<dt::Screen> screen_;
    std::unique_ptr<dt::Pty> pty_;
    QTimer pty_timer_;
    QTimer repaint_timer_;
    QTimer blink_timer_;
    QTimer grid_timer_;
    QTimer autoscroll_timer_;
    QTimer prompt_timer_;
    QTimer startup_timer_;
    QTimer search_timer_;

    QScrollBar *scrollbar_ = nullptr;
    int scroll_offset_ = 0;
    int seen_scroll_ = 0;
    bool blink_phase_ = true;
    bool exited_ = false;
    bool shell_ready_ = false;
    bool first_shell_ = true;
    bool closing_ = false;
    QString title_;
    QString last_title_;

    std::optional<Selection> selection_;
    std::optional<std::pair<int, int>> sel_anchor_;
    QPointF drag_point_;
    bool mouse_down_ = false;
    int mouse_button_ = 0;
    int autoscroll_dir_ = 0;
    int autoscroll_speed_ = 1;

    QString preedit_;
    QString search_query_;
    QVector<SearchMatch> search_matches_;
    int search_index_ = -1;

    QByteArray marker_tail_;
    QTimer codeout_timer_;
    int codeout_lines_ = 0;
    int codeout_interval_ms_ = 200;
    int codeout_remaining_ms_ = 0;

    QHash<quint64, CachedStyle> style_cache_;
    QString pending_notice_;
};

#endif // DEEPTERMINAL_TERMINALWIDGET_H
