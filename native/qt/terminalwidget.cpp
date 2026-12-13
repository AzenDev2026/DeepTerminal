#include "terminalwidget.h"

#include "apppaths.h"
#include "dtinfo.h"

#include "pty_process.h"
#include "terminal.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>
#include <QUrl>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace {

constexpr int kPadX = 8;
constexpr int kPadY = 8;
constexpr int kScrollbarWidth = 10;
constexpr int kRepaintMs = 8;
constexpr int kBlinkMs = 530;
constexpr int kWheelLines = 3;
constexpr int kAutoFontSettleMs = 120;
constexpr int kPromptInjectDelayMs = 50;
constexpr int kAutoscrollMs = 40;
constexpr int kAutoscrollMaxStep = 6;
constexpr int kSearchRefreshMs = 180;
constexpr int kSearchLimit = 5000;

int modifierArgument(Qt::KeyboardModifiers modifiers) {
    int value = 1;
    if (modifiers & Qt::ShiftModifier) {
        value += 1;
    }
    if (modifiers & Qt::AltModifier) {
        value += 2;
    }
    if (modifiers & Qt::ControlModifier) {
        value += 4;
    }
    return value;
}

QByteArray cursorSequence(const char *final, int argument, bool app_cursor) {
    if (argument == 1) {
        return QByteArray(app_cursor ? "\x1bO" : "\x1b[") + final;
    }
    return QByteArray("\x1b[1;") + QByteArray::number(argument) + final;
}

QByteArray tildeSequence(int code, int argument) {
    if (argument == 1) {
        return QByteArray("\x1b[") + QByteArray::number(code) + "~";
    }
    return QByteArray("\x1b[") + QByteArray::number(code) + ";" +
           QByteArray::number(argument) + "~";
}

QColor xtermColor(int index) {
    static const int components[] = {0, 95, 135, 175, 215, 255};
    if (index >= 16 && index <= 231) {
        const int value = index - 16;
        return QColor(components[value / 36], components[(value % 36) / 6],
                      components[value % 6]);
    }
    if (index >= 232) {
        const int level = 8 + (index - 232) * 10;
        return QColor(level, level, level);
    }
    return QColor(0, 0, 0);
}

QString randomCodeoutLine() {
    struct Entry {
        const char *tag;
        const char *rgb;
        const char *message;
    };
    static const Entry entries[] = {
        {"successful", "0;255;90", "eating a pizza"},
        {"error", "255;60;60", "dont want to go to school"},
        {"loading", "255;150;30", "system DeepTerminal"},
        {"ok", "0;255;90", "kernel module loaded"},
        {"info", "255;255;255", "no errors found in the universe"},
        {"debug", "255;255;255", "checking /dev/null for leaks"},
        {"failed", "255;60;60", "coffee level below threshold"},
        {"warning", "255;255;255", "penguins detected in the server room"},
        {"successful", "0;255;90", "compiled 42 files in 0.000s"},
        {"error", "255;60;60", "segmentation fault in a parallel universe"},
        {"loading", "255;150;30", "warming up the flux capacitor"},
        {"ok", "0;255;90", "all your base are belong to us"},
        {"info", "255;255;255", "DeepTerminal native core is online"},
        {"debug", "255;255;255", "allocating 4096 tiny whales"},
        {"successful", "0;255;90", "shell prompt injected successfully"},
        {"loading", "255;150;30", "reading /proc/self/feelings"},
        {"warning", "255;255;255", "unexpectedly wholesome output"},
        {"ok", "0;255;90", "TTY handshake completed"},
        {"error", "255;60;60", "cannot find the any key"},
        {"info", "255;255;255", "Qt6 and C++ walked into a bar"},
    };
    const Entry &entry = entries[QRandomGenerator::global()->bounded(int(std::size(entries)))];
    return QString("\x1b[1;38;2;%1m[%2]\x1b[0m [%3] %4")
        .arg(QString::fromLatin1(entry.rgb))
        .arg(QString::fromLatin1(entry.tag))
        .arg(QString::number(QRandomGenerator::global()->bounded(1000)).rightJustified(4, '0'))
        .arg(QString::fromLatin1(entry.message));
}

const char *kCodeoutHelp =
    "codeout — fake system-boot show\r\n"
    "  codeout [time] [speed]   start (time: 3s, 500ms; speed: slow/normal/fast/super)\r\n"
    "  codeout stop             stop the show\r\n"
    "  codeout help             this text\r\n";

} // namespace

TerminalWidget::TerminalWidget(Config *config, ShellProfile profile,
                               const QString &working_dir, QWidget *parent)
    : QWidget(parent), config_(config), profile_(std::move(profile)),
      start_dir_(working_dir), theme_(config->theme()) {
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled, true);
    setMouseTracking(true);
    setCursor(Qt::IBeamCursor);
    setAutoFillBackground(false);

    scrollbar_ = new QScrollBar(Qt::Vertical, this);
    scrollbar_->setFocusPolicy(Qt::NoFocus);
    scrollbar_->setSingleStep(1);
    connect(scrollbar_, &QScrollBar::valueChanged, this, [this](int value) {
        const int offset = scrollbar_->maximum() - value;
        if (offset != scroll_offset_) {
            scroll_offset_ = offset;
            update();
        }
    });

    pty_timer_.setInterval(4);
    connect(&pty_timer_, &QTimer::timeout, this, &TerminalWidget::pollPty);

    repaint_timer_.setSingleShot(true);
    repaint_timer_.setInterval(kRepaintMs);
    connect(&repaint_timer_, &QTimer::timeout, this, qOverload<>(&QWidget::update));

    blink_timer_.setInterval(kBlinkMs);
    connect(&blink_timer_, &QTimer::timeout, this, &TerminalWidget::blink);

    grid_timer_.setSingleShot(true);
    grid_timer_.setInterval(kAutoFontSettleMs);
    connect(&grid_timer_, &QTimer::timeout, this, &TerminalWidget::gridTimer);

    autoscroll_timer_.setInterval(kAutoscrollMs);
    connect(&autoscroll_timer_, &QTimer::timeout, this, &TerminalWidget::autoscrollStep);

    prompt_timer_.setSingleShot(true);
    prompt_timer_.setInterval(kPromptInjectDelayMs);
    connect(&prompt_timer_, &QTimer::timeout, this, &TerminalWidget::writePrompt);

    startup_timer_.setSingleShot(true);
    startup_timer_.setInterval(150);
    connect(&startup_timer_, &QTimer::timeout, this, &TerminalWidget::runStartup);

    search_timer_.setSingleShot(true);
    search_timer_.setInterval(kSearchRefreshMs);
    connect(&search_timer_, &QTimer::timeout, this, &TerminalWidget::refreshSearch);

    codeout_timer_.setInterval(200);
    connect(&codeout_timer_, &QTimer::timeout, this, [this]() {
        if (codeout_remaining_ms_ <= 0) {
            codeout_timer_.stop();
            return;
        }
        const QByteArray line = QString("\r\n" + randomCodeoutLine()).toUtf8();
        screen_->feed(line.constData(), size_t(line.size()));
        codeout_remaining_ms_ -= codeout_interval_ms_;
        ++codeout_lines_;
        if (codeout_lines_ >= 60) {
            codeout_lines_ = 0;
            screen_->delete_top_lines(30);
            scroll_offset_ = std::min(scroll_offset_, maxOffset());
        }
        syncScrollbar();
        scheduleRepaint();
    });

    applyFont();
    applyTheme();
    screen_ = std::make_unique<dt::Screen>(80, 24, config_->getInt("scrollback"));
    startShell();
}

TerminalWidget::~TerminalWidget() {
    shutdown();
}

/* -- shell lifecycle --------------------------------------------------- */
void TerminalWidget::startShell() {
    if (!screen_) {
        screen_ = std::make_unique<dt::Screen>(80, 24, config_->getInt("scrollback"));
    }
    exited_ = false;
    shell_ready_ = false;
    closing_ = false;
    selection_.reset();
    sel_anchor_.reset();
    scroll_offset_ = 0;
    seen_scroll_ = 0;
    title_.clear();
    last_title_.clear();
    style_cache_.clear();

    QString directory = start_dir_;
    if (directory.isEmpty() || !QFileInfo(directory).isDir()) {
        directory = config_->workingDir();
    }
    if (!QFileInfo(directory).isDir()) {
        pending_notice_ = QString("[DeepTerminal] %1 is not a directory; starting in %2.")
                              .arg(directory, QDir::homePath());
        directory = QDir::homePath();
    }
    if (!pending_notice_.isEmpty()) {
        writeMessage("\r\n" + pending_notice_ + "\r\n");
        pending_notice_.clear();
    }

    std::vector<std::string> arguments;
    for (const QString &argument : profile_.argv) {
        arguments.push_back(argument.toUtf8().toStdString());
    }
    std::vector<std::string> environment;
    const QProcessEnvironment env = ShellProfile::environment();
    for (const QString &entry : env.toStringList()) {
        environment.push_back(entry.toUtf8().toStdString());
    }

    std::string error;
    pty_.reset(dt::Pty::spawn(arguments, directory.toUtf8().toStdString(), environment,
                              rows(), columns(), profile_.echoOff, error));
    if (!pty_) {
        writeMessage(QString("\r\n[DeepTerminal] %1\r\n")
                         .arg(QString::fromStdString(error)));
        exited_ = true;
        title_ = profile_.label + " (error)";
        emit titleChanged(title_);
        emit processExited(127);
        update();
        return;
    }

    pty_timer_.start();
    if (!profile_.promptCommand.isEmpty()) {
        prompt_timer_.start();
    }
    if (!config_->getStr("startup_cmd").trimmed().isEmpty()) {
        startup_timer_.start();
    }
    if (config_->getBool("cursor_blink")) {
        blink_timer_.start();
    } else {
        blink_timer_.stop();
        blink_phase_ = true;
    }
    if (first_shell_ && profile_.key == "custom") {
        QTimer::singleShot(80, this, &TerminalWidget::showDtinfo);
    }
    first_shell_ = false;
    setFocus();
    update();
}

void TerminalWidget::writePrompt() {
    if (pty_ && !profile_.promptCommand.isEmpty()) {
        pty_->write(profile_.promptCommand.constData(), profile_.promptCommand.size());
    }
}

void TerminalWidget::runStartup() {
    const QString command = config_->getStr("startup_cmd");
    if (pty_ && !command.trimmed().isEmpty()) {
        QByteArray data = command.toUtf8();
        data += '\r';
        pty_->write(data.constData(), data.size());
    }
}

void TerminalWidget::shutdown() {
    closing_ = true;
    pty_timer_.stop();
    blink_timer_.stop();
    repaint_timer_.stop();
    grid_timer_.stop();
    autoscroll_timer_.stop();
    prompt_timer_.stop();
    startup_timer_.stop();
    search_timer_.stop();
    codeout_timer_.stop();
    if (pty_) {
        pty_->terminate();
        pty_.reset();
    }
}

void TerminalWidget::restart() {
    shutdown();
    screen_->reset();
    startShell();
    syncScrollbar();
    update();
}

/* -- PTY --------------------------------------------------------------- */
void TerminalWidget::pollPty() {
    if (!pty_) {
        return;
    }
    char buffer[65536];
    QByteArray chunks;
    for (int i = 0; i < 4; ++i) {
        const int count = pty_->read(buffer, int(sizeof(buffer)));
        if (count <= 0) {
            break;
        }
        chunks.append(buffer, count);
    }
    if (!chunks.isEmpty()) {
        handleOutput(chunks);
    }
    if (pty_ && pty_->exited()) {
        const int code = pty_->exit_code();
        pty_timer_.stop();
        onProcessExit(code);
    }
}

void TerminalWidget::handleOutput(const QByteArray &data) {
    shell_ready_ = true;
    processOutput(data);

    int bells = screen_->take_bell();
    while (bells-- > 0) {
        QApplication::beep();
        emit bell();
    }
    char replies[4096];
    for (int i = 0; i < 16; ++i) {
        const int length = screen_->take_reply(replies, int(sizeof(replies)));
        if (length <= 0) {
            break;
        }
        if (pty_) {
            pty_->write(replies, length);
        }
    }

    if (screen_->alt_screen() && scroll_offset_ != 0) {
        scroll_offset_ = 0;
    }
    const int scroll_delta = screen_->scroll_count() - seen_scroll_;
    if (scroll_delta > 0) {
        seen_scroll_ = screen_->scroll_count();
        shiftSelection(scroll_delta);
        if (scroll_offset_ > 0) {
            scroll_offset_ += scroll_delta;
        }
    }
    const QString new_title = QString::fromUtf8(screen_->title().c_str());
    if (new_title != last_title_) {
        last_title_ = new_title;
        title_ = new_title;
        emit titleChanged(title_);
    }
    if (!data.isEmpty() && !isVisible()) {
        emit activity();
    }
    if (!search_query_.trimmed().isEmpty() && !search_timer_.isActive()) {
        search_timer_.start();
    }
    syncScrollbar();
    scheduleRepaint();
}

void TerminalWidget::onProcessExit(int code) {
    if (exited_) {
        return;
    }
    exited_ = true;
    blink_timer_.stop();
    writeMessage(QString("\r\n[process exited with code %1]").arg(code));
    title_ = profile_.label + " (exited)";
    emit titleChanged(title_);
    emit processExited(code);
    update();
}

void TerminalWidget::writeMessage(const QString &text) {
    if (!screen_) {
        return;
    }
    QByteArray data = text.toUtf8();
    screen_->feed(data.constData(), size_t(data.size()));
    syncScrollbar();
    scheduleRepaint();
}

/* -- markers / DTinfo -------------------------------------------------- */
void TerminalWidget::processOutput(const QByteArray &data) {
    static const QByteArray dtinfo_marker("\x1b]663;dtinfo\x07");
    static const QByteArray codeout_prefix("\x1b]663;codeout");

    QByteArray buffer = marker_tail_ + data;
    marker_tail_.clear();

    auto feed = [this](const QByteArray &part) {
        if (!part.isEmpty() && screen_) {
            screen_->feed(part.constData(), size_t(part.size()));
        }
    };

    int offset = 0;
    while (offset < buffer.size()) {
        const int dtinfo_at = buffer.indexOf(dtinfo_marker, offset);
        const int codeout_at = buffer.indexOf(codeout_prefix, offset);
        int codeout_end = -1;
        if (codeout_at >= 0) {
            codeout_end = buffer.indexOf('\x07', codeout_at + codeout_prefix.size());
        }

        int next = -1;
        bool use_dtinfo = false;
        bool use_codeout = false;
        if (dtinfo_at >= 0) {
            next = dtinfo_at;
            use_dtinfo = true;
        }
        if (codeout_at >= 0 && (next < 0 || codeout_at < next)) {
            next = codeout_at;
            use_dtinfo = false;
            use_codeout = codeout_end >= 0;
        } else if (codeout_at >= 0 && codeout_at == next) {
            // The same position cannot start both markers.
            use_codeout = codeout_end >= 0;
        }
        if (next < 0) {
            break;
        }
        feed(buffer.mid(offset, next - offset));
        if (use_dtinfo) {
            showDtinfo();
            offset = dtinfo_at + dtinfo_marker.size();
        } else if (use_codeout) {
            const QByteArray payload = buffer.mid(
                codeout_at + codeout_prefix.size(),
                codeout_end - codeout_at - codeout_prefix.size());
            handleCodeout(payload);
            offset = codeout_end + 1;
        } else {
            // Incomplete codeout marker: keep it for the next chunk.
            offset = next;
            break;
        }
    }

    QByteArray rest = buffer.mid(offset);
    int keep = 0;
    for (int length = 1; length <= std::min<int>(int(rest.size()), 256); ++length) {
        const QByteArray suffix = rest.right(length);
        if (dtinfo_marker.startsWith(suffix) || codeout_prefix.startsWith(suffix)) {
            keep = length;
        }
    }
    const int incomplete = rest.indexOf(codeout_prefix);
    if (incomplete >= 0 &&
        rest.indexOf('\x07', incomplete + codeout_prefix.size()) < 0) {
        keep = std::max(keep, int(rest.size()) - incomplete);
    }
    if (keep > 0) {
        marker_tail_ = rest.right(keep);
        rest.chop(keep);
    }
    feed(rest);
}

void TerminalWidget::handleCodeout(const QByteArray &payload) {
    const QStringList tokens =
        QString::fromUtf8(payload).trimmed().split(' ', Qt::SkipEmptyParts);
    const QString first = tokens.isEmpty() ? QString() : tokens.first().toLower();
    if (first == "stop" || first == "off") {
        codeout_timer_.stop();
        return;
    }
    if (first == "help" || first == "--help" || first == "-h") {
        writeMessage(QString::fromLatin1(kCodeoutHelp));
        return;
    }
    if (first == "conf" || first == "config") {
        writeMessage("\r\ncodeout config lives in the Python helper: "
                     "~/.config/AzenDev/DeepTerminal/codeout-conf.txt\r\n");
        return;
    }
    double seconds = 3.0;
    QString speed = "super";
    for (const QString &token : tokens) {
        const QString lower = token.toLower();
        if (lower == "slow" || lower == "normal" || lower == "fast" || lower == "super") {
            speed = lower;
        } else if (lower.endsWith("ms")) {
            seconds = lower.chopped(2).toDouble() / 1000.0;
        } else if (lower.endsWith('s')) {
            seconds = lower.chopped(1).toDouble();
        }
    }
    seconds = qBound(0.5, seconds, 60.0);
    codeout_interval_ms_ =
        speed == "super" ? 60 : speed == "fast" ? 120 : speed == "slow" ? 420 : 220;
    codeout_remaining_ms_ = int(seconds * 1000);
    codeout_lines_ = 0;
    codeout_timer_.setInterval(codeout_interval_ms_);
    codeout_timer_.start();
}

void TerminalWidget::showDtinfo() {
    if (!screen_) {
        return;
    }
    const QByteArray data = DtInfo::build(theme_, columns(), AppPaths::iconPath()).toUtf8();
    screen_->feed(data.constData(), size_t(data.size()));
    scroll_offset_ = 0;
    syncScrollbar();
    scheduleRepaint();
}

/* -- painting ---------------------------------------------------------- */
void TerminalWidget::paintEvent(QPaintEvent *) {
    if (!screen_) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(rect()), 10, 10);
    painter.setClipPath(clip);
    painter.fillRect(rect(), theme_.bg);

    const int rows_count = rows();
    const int columns_count = columns();
    const int total = totalLines();
    const int offset = std::min(scroll_offset_, std::max(0, total - rows_count));

    for (int view_row = 0; view_row < rows_count; ++view_row) {
        const int fb = offset + rows_count - 1 - view_row;
        const DtCell *cells = lineCells(fb);
        if (!cells) {
            continue;
        }
        const double y = kPadY + view_row * cell_h_;
        int run_start = 0;
        QString run_text;
        std::optional<CachedStyle> run_style;
        for (int column = 0; column < columns_count; ++column) {
            const DtCell &cell = cells[column];
            CachedStyle style = styleFor(cell);
            if (!run_style || style.fg != run_style->fg || style.bg != run_style->bg ||
                style.underline != run_style->underline || style.strike != run_style->strike ||
                style.font != run_style->font) {
                if (run_style && !run_text.isEmpty()) {
                    drawRun(painter, kPadX + run_start * cell_w_, y, run_text, *run_style,
                            column - run_start);
                }
                run_style = style;
                run_start = column;
                run_text.clear();
            }
            const int length = std::min<int>(cell.len, DT_CELL_DATA_SIZE);
            run_text += QString::fromUtf8(cell.data, length);
        }
        if (run_style && !run_text.isEmpty()) {
            drawRun(painter, kPadX + run_start * cell_w_, y, run_text, *run_style,
                    columns_count - run_start);
        }
    }

    paintSelection(painter, offset);
    paintSearch(painter, offset);
    if (offset == 0) {
        if (!preedit_.isEmpty() && screen_) {
            const dt::Cursor cursor = screen_->cursor();
            const int column = std::min(cursor.x, columns() - 1);
            const double x = kPadX + column * cell_w_;
            const double y = kPadY + cursor.y * cell_h_;
            const double width = std::max(cell_w_, preedit_.size() * cell_w_);
            painter.fillRect(QRectF(x, y, width, cell_h_), theme_.selection);
            painter.setPen(theme_.selection_text);
            painter.setFont(font_);
            painter.drawText(QPointF(x, y + ascent_), preedit_);
            painter.drawLine(QPointF(x, y + ascent_ + 1), QPointF(x + width, y + ascent_ + 1));
        } else {
            paintCursor(painter);
        }
    }
}

void TerminalWidget::drawRun(QPainter &painter, double x, double y, const QString &text,
                             const CachedStyle &style, int cells) {
    if (text.isEmpty()) {
        return;
    }
    const double width = cells * cell_w_;
    if (style.bg.rgb() != theme_.bg.rgb()) {
        painter.fillRect(QRectF(x, y, width, cell_h_), style.bg);
    }
    painter.setFont(style.font);
    painter.setPen(style.fg);
    painter.drawText(QPointF(x, y + ascent_), text);
    if (style.underline) {
        painter.drawLine(QPointF(x, y + ascent_ + 1), QPointF(x + width, y + ascent_ + 1));
    }
    if (style.strike) {
        painter.drawLine(QPointF(x, y + ascent_ * 0.6), QPointF(x + width, y + ascent_ * 0.6));
    }
}

void TerminalWidget::paintSelection(QPainter &painter, int offset) {
    if (!selection_) {
        return;
    }
    QColor color = theme_.selection;
    color.setAlpha(160);
    painter.setPen(Qt::NoPen);
    const Selection &selection = *selection_;
    for (int fb = selection.bottom_fb; fb <= selection.top_fb; ++fb) {
        const int view_row = offset + rows() - 1 - fb;
        if (view_row < 0 || view_row >= rows()) {
            continue;
        }
        const int start = fb == selection.top_fb ? selection.top_column : 0;
        const int end = fb == selection.bottom_fb ? selection.bottom_column : columns() - 1;
        if (end < start) {
            continue;
        }
        painter.fillRect(
            QRectF(kPadX + start * cell_w_, kPadY + view_row * cell_h_,
                   (end - start + 1) * cell_w_, cell_h_),
            color);
    }
}

void TerminalWidget::paintSearch(QPainter &painter, int offset) {
    if (search_matches_.isEmpty()) {
        return;
    }
    const QColor normal(255, 214, 0, 80);
    const QColor current(255, 170, 0, 190);
    for (int index = 0; index < search_matches_.size(); ++index) {
        const SearchMatch &match = search_matches_[index];
        const int view_row = offset + rows() - 1 - match.fb;
        if (view_row < 0 || view_row >= rows()) {
            continue;
        }
        painter.fillRect(
            QRectF(kPadX + match.start * cell_w_, kPadY + view_row * cell_h_,
                   (match.end - match.start + 1) * cell_w_, cell_h_),
            index == search_index_ ? current : normal);
    }
}

void TerminalWidget::paintCursor(QPainter &painter) {
    if (exited_ || !blink_phase_) {
        return;
    }
    const dt::Cursor cursor = screen_->cursor();
    if (cursor.hidden) {
        return;
    }
    const int column = std::min(cursor.x, columns() - 1);
    const double x = kPadX + column * cell_w_;
    const double y = kPadY + cursor.y * cell_h_;
    const QRectF rect(x, y, cell_w_, cell_h_);
    if (hasFocus()) {
        painter.fillRect(rect, theme_.cursor);
        painter.setFont(font_);
        painter.setPen(theme_.cursor_text);
        const DtCell *row = screen_->screen_row(cursor.y);
        if (row && column < columns()) {
            const int length = std::min<int>(row[column].len, DT_CELL_DATA_SIZE);
            painter.drawText(QPointF(x, y + ascent_),
                             QString::fromUtf8(row[column].data, length));
        }
    } else {
        painter.setPen(QPen(theme_.cursor));
        painter.drawRect(rect.adjusted(0, 0, -1, -1));
    }
}

/* -- cells / colors ---------------------------------------------------- */
const DtCell *TerminalWidget::lineCells(int fb) const {
    if (!screen_ || fb < 0) {
        return nullptr;
    }
    const int screen_lines = screen_->rows();
    if (fb < screen_lines) {
        return screen_->screen_row(screen_lines - 1 - fb);
    }
    const int index = fb - screen_lines;
    const int history = screen_->history_size();
    if (index >= 0 && index < history) {
        return screen_->history_row(history - 1 - index);
    }
    return nullptr;
}

QString TerminalWidget::lineText(int fb) const {
    const DtCell *cells = lineCells(fb);
    if (!cells) {
        return {};
    }
    QString text;
    for (int column = 0; column < columns(); ++column) {
        text += QString::fromUtf8(cells[column].data,
                                  std::min<int>(cells[column].len, DT_CELL_DATA_SIZE));
    }
    return text;
}

QColor TerminalWidget::cellColor(const DtCell &cell, bool foreground) const {
    const uint8_t kind = foreground ? cell.fg_kind : cell.bg_kind;
    const uint32_t value = foreground ? cell.fg : cell.bg;
    if (kind == DT_COLOR_DEFAULT) {
        return foreground ? theme_.fg : theme_.bg;
    }
    if (kind == DT_COLOR_RGB) {
        return QColor((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
    }
    if (kind == DT_COLOR_ANSI) {
        if (value < 16) {
            return theme_.ansi(int(value));
        }
        return xtermColor(int(value));
    }
    return foreground ? theme_.fg : theme_.bg;
}

TerminalWidget::CachedStyle TerminalWidget::styleFor(const DtCell &cell) {
    DtCell styled = cell;
    if (styled.flags & DT_FLAG_REVERSE) {
        std::swap(styled.fg_kind, styled.bg_kind);
        std::swap(styled.fg, styled.bg);
    }
    if ((styled.flags & DT_FLAG_BOLD) && styled.fg_kind == DT_COLOR_ANSI && styled.fg < 8) {
        styled.fg += 8;
    }
    const quint64 key = (quint64(styled.fg_kind) << 58) |
                        (quint64(styled.bg_kind) << 56) |
                        (quint64(styled.flags) << 48) |
                        (quint64(styled.fg & 0xFFFFFF) << 24) |
                        quint64(styled.bg & 0xFFFFFF);
    auto found = style_cache_.find(key);
    if (found != style_cache_.end()) {
        return found.value();
    }
    CachedStyle style;
    style.fg = cellColor(styled, true);
    style.bg = cellColor(styled, false);
    style.font = font_;
    if (styled.flags & DT_FLAG_BOLD) {
        style.font.setWeight(QFont::Bold);
    }
    if (styled.flags & DT_FLAG_ITALIC) {
        style.font.setItalic(true);
    }
    style.underline = (styled.flags & DT_FLAG_UNDERLINE) != 0;
    style.strike = (styled.flags & DT_FLAG_STRIKE) != 0;
    style_cache_.insert(key, style);
    return style;
}

/* -- geometry ---------------------------------------------------------- */
int TerminalWidget::rows() const {
    return screen_ ? screen_->rows() : 24;
}

int TerminalWidget::columns() const {
    return screen_ ? screen_->columns() : 80;
}

bool TerminalWidget::altScreen() const {
    return screen_ && screen_->alt_screen();
}

int TerminalWidget::totalLines() const {
    return screen_ ? screen_->history_size() + screen_->rows() : rows();
}

int TerminalWidget::maxOffset() const {
    if (!screen_ || screen_->alt_screen()) {
        return 0;
    }
    return std::max(0, totalLines() - screen_->rows());
}

void TerminalWidget::syncScrollbar() {
    if (!scrollbar_) {
        return;
    }
    const int maximum = maxOffset();
    scroll_offset_ = std::min(scroll_offset_, maximum);
    scrollbar_->setRange(0, maximum);
    scrollbar_->setPageStep(rows());
    scrollbar_->setValue(maximum - scroll_offset_);
    scrollbar_->setVisible(maximum > 0);
    scrollbar_->setGeometry(width() - kScrollbarWidth, 0, kScrollbarWidth, height());
}

void TerminalWidget::scheduleRepaint() {
    if (!repaint_timer_.isActive()) {
        repaint_timer_.start();
    }
}

void TerminalWidget::applyFont(double point) {
    QString family = config_->getStr("font_family").trimmed();
    if (family.isEmpty()) {
        family = Config::defaultFontFamily();
    }
    font_point_ = int(point > 0 ? point : config_->getInt("font_size"));
    font_ = QFont(family);
    font_.setStyleHint(QFont::Monospace);
    font_.setFixedPitch(true);
    font_.setPointSizeF(font_point_);
    const QFontMetricsF metrics(font_);
    cell_w_ = std::max(1.0, metrics.horizontalAdvance("M"));
    cell_h_ = std::max(1.0, metrics.height());
    ascent_ = metrics.ascent();
    style_cache_.clear();
}

void TerminalWidget::applyTheme() {
    theme_ = config_->theme();
    style_cache_.clear();
    if (scrollbar_) {
        scrollbar_->setStyleSheet(
            QString("QScrollBar:vertical { background: %1; width: %2px; margin: 0; }"
                    "QScrollBar::handle:vertical { background: %3; min-height: 24px; "
                    "border-radius: 4px; }"
                    "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
                    "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }")
                .arg(theme_.bg.name(), QString::number(kScrollbarWidth), theme_.border.name()));
    }
    update();
}

void TerminalWidget::applyAutoFont() {
    if (!config_->getBool("auto_font")) {
        return;
    }
    const int w = width();
    const int h = height();
    if (w <= 0 || h <= 0) {
        return;
    }
    if (auto_ref_.isEmpty() || auto_base_ <= 0) {
        auto_ref_ = QSize(w, h);
        auto_base_ = font_point_;
        return;
    }
    const double scale = std::sqrt(double(w * h) / double(auto_ref_.width() * auto_ref_.height()));
    const double target = std::clamp(std::round(auto_base_ * scale), 6.0, 32.0);
    if (int(target) != int(font_point_)) {
        applyFont(target);
    }
}

void TerminalWidget::updateGrid() {
    applyAutoFont();
    const double available_width = std::max(1.0, double(width()) - kScrollbarWidth - 2 * kPadX);
    const double available_height = std::max(1.0, double(height()) - 2 * kPadY);
    const int columns_count = std::max(2, int(available_width / cell_w_));
    const int rows_count = std::max(2, int(available_height / cell_h_));
    if (screen_ && (rows_count != screen_->rows() || columns_count != screen_->columns())) {
        screen_->resize(rows_count, columns_count);
        if (pty_) {
            pty_->resize(rows_count, columns_count);
        }
        scroll_offset_ = std::min(scroll_offset_, maxOffset());
        if (!search_query_.trimmed().isEmpty()) {
            const int index = search_index_;
            search(search_query_, false);
            if (!search_matches_.isEmpty()) {
                search_index_ = std::clamp(index, 0, int(search_matches_.size()) - 1);
            }
        }
        emit sizeChanged();
    }
    syncScrollbar();
}

void TerminalWidget::gridTimer() {
    updateGrid();
}

void TerminalWidget::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (scrollbar_) {
        scrollbar_->setGeometry(width() - kScrollbarWidth, 0, kScrollbarWidth, height());
    }
    grid_timer_.start();
}

void TerminalWidget::applySettings() {
    applyFont();
    if (config_->getBool("auto_font") && width() > 0 && height() > 0) {
        auto_ref_ = QSize(width(), height());
        auto_base_ = config_->getInt("font_size");
    } else {
        auto_ref_ = QSize();
    }
    applyTheme();
    if (config_->getBool("cursor_blink") && !exited_) {
        blink_timer_.start();
    } else {
        blink_timer_.stop();
        blink_phase_ = true;
    }
    updateGrid();
    update();
}

void TerminalWidget::zoom(int direction) {
    int size = config_->getInt("font_size");
    if (direction == 0) {
        size = 11;
    } else {
        size = std::clamp(size + direction, 6, 32);
    }
    config_->set("font_size", size);
    applyFont();
    if (config_->getBool("auto_font")) {
        auto_ref_ = QSize(width(), height());
        auto_base_ = size;
    }
    updateGrid();
    update();
}

void TerminalWidget::blink() {
    if (!hasFocus() || !config_->getBool("cursor_blink")) {
        blink_phase_ = true;
        return;
    }
    blink_phase_ = !blink_phase_;
    update();
}

/* -- scrolling / selection --------------------------------------------- */
void TerminalWidget::scrollBy(int lines) {
    if (altScreen()) {
        return;
    }
    scroll_offset_ = std::clamp(scroll_offset_ + lines, 0, maxOffset());
    syncScrollbar();
    update();
}

QString TerminalWidget::screenText() const {
    QStringList rows_text;
    for (int row = 0; row < rows(); ++row) {
        rows_text << lineText(rows() - 1 - row);
    }
    return rows_text.join('\n');
}

QString TerminalWidget::selectionText() const {
    if (!selection_) {
        return {};
    }
    const Selection &selection = *selection_;
    QStringList rows_text;
    for (int fb = selection.top_fb; fb >= selection.bottom_fb; --fb) {
        const QString text = lineText(fb);
        if (text.isEmpty()) {
            rows_text << QString();
            continue;
        }
        const int start = fb == selection.top_fb ? selection.top_column : 0;
        const int end = fb == selection.bottom_fb ? selection.bottom_column : columns() - 1;
        if (start > end || start >= text.size()) {
            rows_text << QString();
            continue;
        }
        QString part = text.mid(start, end - start + 1);
        while (part.endsWith(' ')) {
            part.chop(1);
        }
        rows_text << part;
    }
    return rows_text.join('\n');
}

QString TerminalWidget::allText() const {
    QStringList rows_text;
    if (altScreen()) {
        for (int row = 0; row < rows(); ++row) {
            rows_text << lineText(rows() - 1 - row);
        }
    } else {
        const int total = totalLines();
        for (int fb = total - 1; fb >= 0; --fb) {
            rows_text << lineText(fb);
        }
    }
    while (!rows_text.isEmpty() && rows_text.last().trimmed().isEmpty()) {
        rows_text.removeLast();
    }
    while (!rows_text.isEmpty() && rows_text.first().trimmed().isEmpty()) {
        rows_text.removeFirst();
    }
    return rows_text.join('\n');
}

int TerminalWidget::copyAllOutput() {
    const QString text = allText();
    if (text.isEmpty()) {
        return 0;
    }
    QGuiApplication::clipboard()->setText(text);
    return text.count('\n') + 1;
}

void TerminalWidget::copySelection() {
    const QString text = selectionText();
    if (!text.isEmpty()) {
        QGuiApplication::clipboard()->setText(text);
    }
}

void TerminalWidget::selectAll() {
    selection_ = Selection{totalLines() - 1, 0, 0, columns() - 1};
    update();
}

void TerminalWidget::clearScrollback() {
    if (screen_) {
        screen_->clear_history();
    }
    scroll_offset_ = 0;
    syncScrollbar();
    update();
}

void TerminalWidget::resetTerminal() {
    if (screen_) {
        screen_->reset();
    }
    selection_.reset();
    sel_anchor_.reset();
    scroll_offset_ = 0;
    syncScrollbar();
    update();
}

void TerminalWidget::shiftSelection(int delta) {
    if (delta == 0) {
        return;
    }
    if (selection_) {
        selection_->top_fb += delta;
        selection_->bottom_fb += delta;
    }
    if (sel_anchor_) {
        sel_anchor_->first += delta;
    }
}

std::pair<int, int> TerminalWidget::cellAtClamped(const QPointF &point) const {
    int column = int((point.x() - kPadX) / cell_w_);
    int view_row = int((point.y() - kPadY) / cell_h_);
    column = std::clamp(column, 0, columns() - 1);
    view_row = std::clamp(view_row, 0, rows() - 1);
    const int fb = scroll_offset_ + rows() - 1 - view_row;
    return {fb, column};
}

std::optional<std::pair<int, int>> TerminalWidget::cellAt(const QPointF &point) const {
    if (point.x() < kPadX || point.y() < kPadY) {
        return std::nullopt;
    }
    return cellAtClamped(point);
}

void TerminalWidget::updateSelectionForPoint(const QPointF &point) {
    if (!sel_anchor_) {
        return;
    }
    const auto cell = cellAtClamped(point);
    const auto anchor = *sel_anchor_;
    if (cell.first > anchor.first ||
        (cell.first == anchor.first && cell.second >= anchor.second)) {
        selection_ = Selection{cell.first, cell.second, anchor.first, anchor.second};
    } else {
        selection_ = Selection{anchor.first, anchor.second, cell.first, cell.second};
    }
    update();
}

void TerminalWidget::stopAutoscroll() {
    autoscroll_dir_ = 0;
    autoscroll_timer_.stop();
}

void TerminalWidget::updateAutoscroll(const QPointF &point) {
    const double bottom =
        std::min(double(height()) - kPadY, kPadY + rows() * cell_h_);
    int direction = 0;
    double overshoot = 0.0;
    if (point.y() < kPadY) {
        direction = 1;
        overshoot = kPadY - point.y();
    } else if (point.y() > bottom) {
        direction = -1;
        overshoot = point.y() - bottom;
    }
    const int maximum = maxOffset();
    if (direction == 0 || altScreen() || maximum == 0 ||
        (direction < 0 && scroll_offset_ == 0) ||
        (direction > 0 && scroll_offset_ >= maximum)) {
        stopAutoscroll();
        return;
    }
    autoscroll_dir_ = direction;
    autoscroll_speed_ =
        std::clamp(1 + int(overshoot / std::max(1.0, cell_h_)), 1, kAutoscrollMaxStep);
    if (!autoscroll_timer_.isActive()) {
        autoscroll_timer_.start();
    }
}

void TerminalWidget::autoscrollStep() {
    if (autoscroll_dir_ == 0 || !sel_anchor_ || drag_point_.isNull()) {
        stopAutoscroll();
        return;
    }
    const int before = scroll_offset_;
    scrollBy(autoscroll_dir_ * autoscroll_speed_);
    if (scroll_offset_ == before) {
        stopAutoscroll();
        return;
    }
    updateSelectionForPoint(drag_point_);
}

/* -- input ------------------------------------------------------------- */
void TerminalWidget::keyPressEvent(QKeyEvent *event) {
    const auto modifiers = event->modifiers();
    const bool ctrl = modifiers & Qt::ControlModifier;
    const bool shift = modifiers & Qt::ShiftModifier;
    const auto key = event->key();

    if (ctrl && shift && key == Qt::Key_C) {
        copySelection();
        return;
    }
    if (ctrl && shift && key == Qt::Key_A) {
        copyAllOutput();
        return;
    }
    if (ctrl && shift && key == Qt::Key_V) {
        pasteClipboard();
        return;
    }
    if (shift && key == Qt::Key_Insert) {
        pasteClipboard();
        return;
    }
    if (ctrl && key == Qt::Key_Insert) {
        copySelection();
        return;
    }
    if (ctrl && (key == Qt::Key_Equal || key == Qt::Key_Plus)) {
        zoom(1);
        return;
    }
    if (ctrl && key == Qt::Key_Minus) {
        zoom(-1);
        return;
    }
    if (ctrl && key == Qt::Key_0) {
        zoom(0);
        return;
    }

    const QByteArray data = encodeKey(event);
    if (!data.isEmpty()) {
        writeInput(data);
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

QByteArray TerminalWidget::encodeKey(const QKeyEvent *event) const {
    const auto key = event->key();
    const auto modifiers = event->modifiers();
    const bool ctrl = modifiers & Qt::ControlModifier;
    const bool alt = modifiers & Qt::AltModifier;
    const bool shift = modifiers & Qt::ShiftModifier;
    const int argument = modifierArgument(modifiers);
    Q_UNUSED(shift);

    if (key == Qt::Key_Escape) {
        return "\x1b";
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        return "\r";
    }
    if (key == Qt::Key_Tab) {
        return "\t";
    }
    if (key == Qt::Key_Backtab) {
        return "\x1b[Z";
    }
    if (key == Qt::Key_Backspace) {
        return ctrl ? QByteArray("\x08") : QByteArray("\x7f");
    }
    if (key == Qt::Key_Delete) {
        return tildeSequence(3, argument);
    }
    if (key == Qt::Key_Insert) {
        return tildeSequence(2, argument);
    }
    if (key == Qt::Key_PageUp) {
        return tildeSequence(5, argument);
    }
    if (key == Qt::Key_PageDown) {
        return tildeSequence(6, argument);
    }
    if (key == Qt::Key_Up) {
        return cursorSequence("A", argument, screen_->app_cursor());
    }
    if (key == Qt::Key_Down) {
        return cursorSequence("B", argument, screen_->app_cursor());
    }
    if (key == Qt::Key_Right) {
        return cursorSequence("C", argument, screen_->app_cursor());
    }
    if (key == Qt::Key_Left) {
        return cursorSequence("D", argument, screen_->app_cursor());
    }
    if (key == Qt::Key_Home) {
        return cursorSequence("H", argument, screen_->app_cursor());
    }
    if (key == Qt::Key_End) {
        return cursorSequence("F", argument, screen_->app_cursor());
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F4) {
        const char final = "PQRS"[key - Qt::Key_F1];
        if (argument == 1) {
            return QByteArray("\x1b") + final;
        }
        return QByteArray("\x1b[1;") + QByteArray::number(argument) + final;
    }
    if (key >= Qt::Key_F5 && key <= Qt::Key_F12) {
        static const int codes[] = {15, 17, 18, 19, 20, 21, 23, 24};
        return tildeSequence(codes[key - Qt::Key_F5], argument);
    }
    if (ctrl && !alt) {
        if (key == Qt::Key_Space) {
            return QByteArray(1, '\0');
        }
        if (key >= Qt::Key_A && key <= Qt::Key_Z) {
            return QByteArray(1, char(key - Qt::Key_A + 1));
        }
        if (key == Qt::Key_BracketLeft) {
            return "\x1b";
        }
        if (key == Qt::Key_Backslash) {
            return "\x1c";
        }
        if (key == Qt::Key_BracketRight) {
            return "\x1d";
        }
        if (key == Qt::Key_AsciiCircum) {
            return "\x1e";
        }
        if (key == Qt::Key_Underscore || key == Qt::Key_Slash) {
            return "\x1f";
        }
    }
    const QString text = event->text();
    if (!text.isEmpty()) {
        bool control = false;
        for (const QChar character : text) {
            if (character.unicode() < 0x20) {
                control = true;
                break;
            }
        }
        if (control && !alt) {
            return {};
        }
        QByteArray data = text.toUtf8();
        if (alt && !ctrl) {
            data.prepend('\x1b');
        }
        return data;
    }
    return {};
}

void TerminalWidget::writeInput(const QByteArray &data) {
    if (!pty_ || data.isEmpty()) {
        return;
    }
    if (data == "\x03" && codeout_timer_.isActive()) {
        codeout_timer_.stop();
    }
    if (scroll_offset_ > 0) {
        scroll_offset_ = 0;
        syncScrollbar();
    }
    pty_->write(data.constData(), data.size());
    emit inputWritten(data);
    update();
}

void TerminalWidget::sendRaw(const QByteArray &data) {
    if (pty_ && !data.isEmpty()) {
        pty_->write(data.constData(), data.size());
    }
}

void TerminalWidget::pasteClipboard() {
    const QString text = QGuiApplication::clipboard()->text();
    if (!text.isEmpty()) {
        pasteText(text);
    }
}

void TerminalWidget::pasteText(const QString &text) {
    if (config_->getBool("paste_guard") && (text.contains('\n') || text.contains('\r'))) {
        const int lines = text.count('\n') + text.count('\r') + 1;
        const auto answer = QMessageBox::question(
            window(), "Paste several lines?",
            QString("The clipboard contains %1 lines.\n\n"
                    "Pasting line breaks into a shell can run commands immediately.")
                .arg(lines),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            return;
        }
    }
    QString normalized = text;
    normalized.replace("\r\n", "\r");
    normalized.replace('\n', '\r');
    QByteArray data = normalized.toUtf8();
    if (screen_ && screen_->bracketed_paste()) {
        data.prepend("\x1b[200~");
        data.append("\x1b[201~");
    }
    writeInput(data);
}

/* -- mouse ------------------------------------------------------------- */
void TerminalWidget::sendMouse(int fb, int column, int button, bool press, bool motion) {
    if (!pty_) {
        return;
    }
    const int row = rows() - fb;
    int modifiers = 0;
    const auto state = QGuiApplication::keyboardModifiers();
    if (state & Qt::AltModifier) {
        modifiers += 8;
    }
    if (state & Qt::ControlModifier) {
        modifiers += 16;
    }
    if (state & Qt::ShiftModifier) {
        modifiers += 4;
    }
    int code = button + modifiers;
    if (motion) {
        code += 32;
    }
    if (!press && !screen_->mouse_sgr()) {
        code = 3 + modifiers;
    }
    if (screen_->mouse_sgr()) {
        const char final = press ? 'M' : 'm';
        const QByteArray sequence = QString("\x1b[<%1;%2;%3%4")
                                        .arg(code)
                                        .arg(column + 1)
                                        .arg(row)
                                        .arg(QChar(final))
                                        .toUtf8();
        pty_->write(sequence.constData(), sequence.size());
    } else {
        const int x = std::min(222, column + 1);
        const int y = std::min(222, row);
        QByteArray sequence = "\x1b[M";
        sequence.append(char(32 + code));
        sequence.append(char(32 + x));
        sequence.append(char(32 + y));
        pty_->write(sequence.constData(), sequence.size());
    }
}

void TerminalWidget::mousePressEvent(QMouseEvent *event) {
    setFocus();
    const auto modifiers = event->modifiers();
    const bool reporting = screen_ && screen_->mouse_mode() != 0 &&
                           !(modifiers & Qt::ShiftModifier) && scroll_offset_ == 0;
    const auto cell = cellAt(event->position());
    if (event->button() == Qt::LeftButton) {
        if (reporting && cell) {
            mouse_down_ = true;
            mouse_button_ = 0;
            sendMouse(cell->first, cell->second, 0, true);
            return;
        }
        if (cell && (modifiers & Qt::ControlModifier) && openLinkAt(cell->first, cell->second)) {
            return;
        }
        if (cell) {
            sel_anchor_ = cell;
            selection_ = Selection{cell->first, cell->second, cell->first, cell->second};
            drag_point_ = event->position();
            stopAutoscroll();
            update();
        }
        return;
    }
    if (event->button() == Qt::MiddleButton) {
        if (reporting && cell) {
            sendMouse(cell->first, cell->second, 1, true);
            sendMouse(cell->first, cell->second, 1, false);
        } else {
            const QClipboard *clipboard = QGuiApplication::clipboard();
            QString text;
            if (clipboard->supportsSelection()) {
                text = clipboard->text(QClipboard::Selection);
            }
            if (text.isEmpty()) {
                text = clipboard->text();
            }
            if (!text.isEmpty()) {
                pasteText(text);
            }
        }
        return;
    }
    if (event->button() == Qt::RightButton) {
        if (reporting && cell) {
            mouse_down_ = true;
            mouse_button_ = 2;
            sendMouse(cell->first, cell->second, 2, true);
            return;
        }
        showContextMenu(event->position().toPoint());
        return;
    }
    QWidget::mousePressEvent(event);
}

void TerminalWidget::mouseMoveEvent(QMouseEvent *event) {
    const auto point = event->position();
    if (!mouse_down_ && (event->modifiers() & Qt::ControlModifier)) {
        const auto cell = cellAt(point);
        const bool over_link = cell && !linkAt(cell->first, cell->second).isEmpty();
        setCursor(over_link ? Qt::PointingHandCursor : Qt::IBeamCursor);
    }
    const bool reporting = screen_ && screen_->mouse_mode() != 0 &&
                           !(event->modifiers() & Qt::ShiftModifier) && scroll_offset_ == 0;
    if (reporting && (screen_->mouse_mode() == 1002 || screen_->mouse_mode() == 1003)) {
        const auto cell = cellAt(point);
        if (cell) {
            if (mouse_down_) {
                sendMouse(cell->first, cell->second, mouse_button_, true, true);
            } else if (screen_->mouse_mode() == 1003) {
                sendMouse(cell->first, cell->second, 3, true, true);
            }
        }
        return;
    }
    if (sel_anchor_ && (event->buttons() & Qt::LeftButton)) {
        drag_point_ = point;
        updateSelectionForPoint(point);
        updateAutoscroll(point);
        return;
    }
}

void TerminalWidget::mouseReleaseEvent(QMouseEvent *event) {
    stopAutoscroll();
    drag_point_ = QPointF();
    const auto cell = cellAt(event->position());
    const bool reporting = screen_ && screen_->mouse_mode() != 0 &&
                           !(event->modifiers() & Qt::ShiftModifier) && scroll_offset_ == 0;
    if (mouse_down_ && cell && reporting) {
        sendMouse(cell->first, cell->second, mouse_button_, false);
        mouse_down_ = false;
        return;
    }
    sel_anchor_.reset();
    if (selection_ && selection_->top_fb == selection_->bottom_fb &&
        selection_->top_column == selection_->bottom_column) {
        selection_.reset();
    }
    if (selection_ && config_->getBool("copy_on_select")) {
        copySelection();
    }
    update();
}

void TerminalWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    const bool reporting = screen_ && screen_->mouse_mode() != 0 &&
                           !(event->modifiers() & Qt::ShiftModifier) && scroll_offset_ == 0;
    if (reporting) {
        return;
    }
    const auto cell = cellAt(event->position());
    if (!cell) {
        return;
    }
    const QString text = lineText(cell->first);
    int start = cell->second;
    int end = cell->second;
    while (start > 0 && text[start - 1].isLetterOrNumber()) {
        --start;
    }
    while (end + 1 < text.size() && text[end + 1].isLetterOrNumber()) {
        ++end;
    }
    selection_ = Selection{cell->first, end, cell->first, start};
    update();
}

void TerminalWidget::wheelEvent(QWheelEvent *event) {
    const int delta = event->angleDelta().y();
    if (delta == 0) {
        return;
    }
    const bool reporting = screen_ && screen_->mouse_mode() != 0 &&
                           !(event->modifiers() & Qt::ShiftModifier);
    if (reporting) {
        const int button = delta > 0 ? 64 : 65;
        auto cell = cellAt(event->position());
        if (!cell) {
            cell = std::pair<int, int>{0, 0};
        }
        sendMouse(cell->first, cell->second, button, true);
        return;
    }
    scrollBy(delta > 0 ? kWheelLines : -kWheelLines);
}

/* -- links ------------------------------------------------------------- */
QString TerminalWidget::linkAt(int fb, int column) const {
    static const QRegularExpression pattern(
        QStringLiteral("(?:https?://|ftp://|file://)[^\\s<>\"'`]+"
                       "|www\\.[^\\s<>\"'`]+"
                       "|(?:~|\\.\\.?)?/[^\\s<>\"'`:]+"
                       "|[A-Za-z0-9_.-]+\\.(?:py|md|txt|c|h|cpp|json|sh|toml|ini|conf|log|rs|go|js|ts|html|css|yml|yaml)"
                       "(?::\\d+){0,2}\\b"));
    const QString text = lineText(fb);
    if (text.trimmed().isEmpty()) {
        return {};
    }
    auto iterator = pattern.globalMatch(text);
    while (iterator.hasNext()) {
        const auto match = iterator.next();
        const int start = match.capturedStart();
        const int end = match.capturedEnd();
        if (column >= start && column < std::max(end, start + 1)) {
            QString token = match.captured();
            while (!token.isEmpty() && QString(".,;:!?)]}>'\"").contains(token.back())) {
                token.chop(1);
            }
            if (token.size() > 3) {
                return token;
            }
        }
    }
    return {};
}

bool TerminalWidget::openLinkAt(int fb, int column) {
    QString token = linkAt(fb, column);
    if (token.isEmpty()) {
        return false;
    }
    if (token.startsWith("www.")) {
        token.prepend("https://");
    }
    if (token.startsWith("http://") || token.startsWith("https://") ||
        token.startsWith("ftp://") || token.startsWith("file://")) {
        QDesktopServices::openUrl(QUrl(token));
        return true;
    }
    QStringList candidates{token};
    static const QRegularExpression suffix(R"(^(.*?):(\d+)(?::\d+)?$)");
    const auto match = suffix.match(token);
    if (match.hasMatch()) {
        candidates.prepend(match.captured(1));
    }
    for (QString candidate : candidates) {
        if (candidate.startsWith("~/")) {
            candidate = QDir::homePath() + candidate.mid(1);
        }
        if (!QDir::isAbsolutePath(candidate)) {
            candidate = QDir(currentDirectory()).filePath(candidate);
        }
        if (QFileInfo::exists(candidate)) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(candidate).absoluteFilePath()));
            return true;
        }
    }
    return false;
}

QString TerminalWidget::currentDirectory() const {
    if (!pty_ || pty_->pid() <= 0) {
        return QDir::homePath();
    }
    const QFileInfo info(QString("/proc/%1/cwd").arg(pty_->pid()));
    const QString target = info.symLinkTarget();
    return target.isEmpty() ? QDir::homePath() : target;
}

/* -- context menu ------------------------------------------------------ */
void TerminalWidget::showContextMenu(const QPoint &position) {
    QMenu menu(this);
    QAction *copy = menu.addAction("Copy");
    copy->setEnabled(selection_.has_value());
    connect(copy, &QAction::triggered, this, &TerminalWidget::copySelection);
    QAction *copy_all = menu.addAction("Copy All Output (Ctrl+Shift+A)");
    connect(copy_all, &QAction::triggered, this, &TerminalWidget::copyAllOutput);
    QAction *paste = menu.addAction("Paste");
    connect(paste, &QAction::triggered, this, &TerminalWidget::pasteClipboard);
    menu.addSeparator();
    QAction *select_all = menu.addAction("Select All");
    connect(select_all, &QAction::triggered, this, &TerminalWidget::selectAll);
    QAction *clear = menu.addAction("Clear Screen");
    connect(clear, &QAction::triggered, this, [this]() { writeInput("\x0c"); });
    QAction *clear_scroll = menu.addAction("Clear Scrollback");
    connect(clear_scroll, &QAction::triggered, this, &TerminalWidget::clearScrollback);
    QAction *reset = menu.addAction("Reset Terminal");
    connect(reset, &QAction::triggered, this, &TerminalWidget::resetTerminal);
    menu.addSeparator();
    QAction *find = menu.addAction("Find…");
    connect(find, &QAction::triggered, this, &TerminalWidget::findRequested);
    QAction *restart = menu.addAction("Restart Shell");
    connect(restart, &QAction::triggered, this, &TerminalWidget::restartRequested);
    menu.exec(mapToGlobal(position));
}

/* -- search ------------------------------------------------------------ */
int TerminalWidget::search(const QString &query, bool jump) {
    search_query_ = query;
    search_matches_.clear();
    search_index_ = -1;
    if (!query.trimmed().isEmpty() && screen_) {
        const QString needle = query.toLower();
        const int total = totalLines();
        for (int fb = total - 1; fb >= 0 && search_matches_.size() < kSearchLimit; --fb) {
            const QString text = lineText(fb).toLower();
            int start = 0;
            while (search_matches_.size() < kSearchLimit) {
                const int found = text.indexOf(needle, start);
                if (found < 0) {
                    break;
                }
                search_matches_.append(SearchMatch{fb, found, int(found + query.size() - 1)});
                start = found + std::max(1, int(needle.size()));
            }
        }
    }
    if (!search_matches_.isEmpty()) {
        search_index_ = 0;
        if (jump) {
            const int fb = search_matches_.first().fb;
            scroll_offset_ = std::clamp(fb - rows() / 2, 0, maxOffset());
            syncScrollbar();
        }
    }
    update();
    return search_matches_.size();
}

void TerminalWidget::setSearch(const QString &query) {
    search(query, true);
}

void TerminalWidget::searchStep(int delta) {
    if (search_matches_.isEmpty()) {
        return;
    }
    search_index_ = (search_index_ + delta) % search_matches_.size();
    if (search_index_ < 0) {
        search_index_ += search_matches_.size();
    }
    const int fb = search_matches_[search_index_].fb;
    scroll_offset_ = std::clamp(fb - rows() / 2, 0, maxOffset());
    syncScrollbar();
    update();
}

void TerminalWidget::clearSearch() {
    search_query_.clear();
    search_matches_.clear();
    search_index_ = -1;
    update();
}

void TerminalWidget::refreshSearch() {
    if (search_query_.trimmed().isEmpty()) {
        return;
    }
    const int index = search_index_;
    search(search_query_, false);
    if (!search_matches_.isEmpty()) {
        search_index_ = std::clamp(index, 0, int(search_matches_.size()) - 1);
    }
    update();
}

/* -- focus / IME ------------------------------------------------------- */
void TerminalWidget::focusInEvent(QFocusEvent *event) {
    blink_phase_ = true;
    if (screen_ && screen_->focus_events() && pty_) {
        pty_->write("\x1b[I", 3);
    }
    update();
    QWidget::focusInEvent(event);
}

void TerminalWidget::focusOutEvent(QFocusEvent *event) {
    stopAutoscroll();
    drag_point_ = QPointF();
    if (screen_ && screen_->focus_events() && pty_) {
        pty_->write("\x1b[O", 3);
    }
    update();
    QWidget::focusOutEvent(event);
}

void TerminalWidget::inputMethodEvent(QInputMethodEvent *event) {
    const QString commit = event->commitString();
    if (!commit.isEmpty()) {
        writeInput(commit.toUtf8());
    }
    preedit_ = event->preeditString();
    update();
}

QVariant TerminalWidget::inputMethodQuery(Qt::InputMethodQuery query) const {
    if (query == Qt::ImCursorRectangle) {
        return cursorRect();
    }
    if (query == Qt::ImEnabled) {
        return true;
    }
    if (query == Qt::ImCursorPosition) {
        return screen_ ? screen_->cursor().x : 0;
    }
    if (query == Qt::ImHints) {
        return int(Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText);
    }
    return {};
}

QRect TerminalWidget::cursorRect() const {
    if (!screen_) {
        return {};
    }
    const dt::Cursor cursor = screen_->cursor();
    const int column = std::min(cursor.x, columns() - 1);
    return QRect(int(kPadX + column * cell_w_), int(kPadY + cursor.y * cell_h_),
                 int(cell_w_), int(cell_h_));
}
