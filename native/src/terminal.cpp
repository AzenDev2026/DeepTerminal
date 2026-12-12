/* VT/xterm screen engine for DeepTerminal's native core.
 *
 * Implemented from scratch (no pyte): UTF-8 input, CSI/OSC/ESC parsing,
 * cursor addressing, scroll regions, alternate screen, 16/256/truecolour
 * SGR, insert/delete, tabs, charsets and reflowing scrollback.
 */
#include "terminal.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <utility>

namespace dt {
namespace {

bool is_wide(uint32_t cp) {
    if (cp < 0x1100) {
        return false;
    }
    return (cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0xA4CF && cp != 0x303F) ||
           (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
           (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x1F000 && cp <= 0x1FAFF) ||
           (cp >= 0x20000 && cp <= 0x3FFFD);
}

bool is_zero_width(uint32_t cp) {
    if (cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0xFEFF) {
        return true;
    }
    return (cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x0483 && cp <= 0x0489) ||
           (cp >= 0x0591 && cp <= 0x05BD) || (cp >= 0x0610 && cp <= 0x061A) ||
           (cp >= 0x064B && cp <= 0x065F) || (cp >= 0x06D6 && cp <= 0x06DC) ||
           (cp >= 0x0E31 && cp <= 0x0E31) || (cp >= 0x0E34 && cp <= 0x0E3A) ||
           (cp >= 0x0E47 && cp <= 0x0E4E) || (cp >= 0x1AB0 && cp <= 0x1AFF) ||
           (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF) ||
           (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0xE0100 && cp <= 0xE01EF);
}

uint32_t dec_graphics(uint32_t cp) {
    switch (cp) {
    case '`': return 0x25C6; /* ◆ */
    case 'a': return 0x2592; /* ▒ */
    case 'b': return 0x2409; /* ␉ */
    case 'c': return 0x240C; /* ␌ */
    case 'd': return 0x240D; /* ␍ */
    case 'e': return 0x240A; /* ␊ */
    case 'f': return 0x00B0; /* ° */
    case 'g': return 0x00B1; /* ± */
    case 'h': return 0x2404; /* ␄ */
    case 'i': return 0x240B; /* ␋ */
    case 'j': return 0x2518; /* ┘ */
    case 'k': return 0x2510; /* ┐ */
    case 'l': return 0x250C; /* ┌ */
    case 'm': return 0x2514; /* └ */
    case 'n': return 0x253C; /* ┼ */
    case 'o': return 0x23BA; /* ⎺ */
    case 'p': return 0x23BB; /* ⎻ */
    case 'q': return 0x2500; /* ─ */
    case 'r': return 0x23BC; /* ⎼ */
    case 's': return 0x23BD; /* ⎽ */
    case 't': return 0x251C; /* ├ */
    case 'u': return 0x2524; /* ┤ */
    case 'v': return 0x2534; /* ┴ */
    case 'w': return 0x252C; /* ┬ */
    case 'x': return 0x2502; /* │ */
    case 'y': return 0x2264; /* ≤ */
    case 'z': return 0x2265; /* ≥ */
    case '{': return 0x03C0; /* π */
    case '|': return 0x2260; /* ≠ */
    case '}': return 0x00A3; /* £ */
    case '~': return 0x00B7; /* · */
    default: return cp;
    }
}

} // namespace

/* -- cell helpers ------------------------------------------------------ */
DtCell blank_cell() {
    DtCell cell{};
    cell.data[0] = ' ';
    cell.len = 1;
    cell.width = 1;
    return cell;
}

DtCell stub_cell() {
    DtCell cell{};
    cell.len = 0;
    cell.width = 0;
    return cell;
}

DtCell cell_with_text(const std::string &text, uint8_t width, uint8_t flags,
                      uint8_t fg_kind, uint32_t fg, uint8_t bg_kind, uint32_t bg) {
    DtCell cell{};
    cell.len = static_cast<uint8_t>(std::min<size_t>(text.size(), DT_CELL_DATA_SIZE - 1));
    std::memcpy(cell.data, text.data(), cell.len);
    cell.width = width;
    cell.flags = flags;
    cell.fg_kind = fg_kind;
    cell.fg = fg;
    cell.bg_kind = bg_kind;
    cell.bg = bg;
    return cell;
}

std::string cell_text(const DtCell &cell) {
    return std::string(cell.data, cell.data + std::min<size_t>(cell.len, DT_CELL_DATA_SIZE));
}

bool cell_is_blank(const DtCell &cell) {
    if (cell.len != 0 && !(cell.len == 1 && cell.data[0] == ' ')) {
        return false;
    }
    return cell.fg_kind == DT_COLOR_DEFAULT && cell.bg_kind == DT_COLOR_DEFAULT &&
           cell.flags == 0;
}

int codepoint_width(uint32_t cp) {
    if (cp == 0) {
        return 0;
    }
    if (cp < 32 || (cp >= 0x7F && cp < 0xA0)) {
        return 0;
    }
    if (is_zero_width(cp)) {
        return 0;
    }
    if (is_wide(cp)) {
        return 2;
    }
    return 1;
}

std::string encode_utf8(uint32_t cp) {
    std::string out;
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

/* -- construction ------------------------------------------------------ */
Screen::Screen(int columns, int rows, int history)
    : rows_(std::max(1, rows)),
      columns_(std::max(2, columns)),
      history_limit_(static_cast<size_t>(std::max(0, history))) {
    lines_.assign(rows_, blank_line());
    reset_tabstops();
}

Line Screen::blank_line() const {
    Line line;
    line.cells.assign(columns_, blank_cell());
    return line;
}

DtCell Screen::erase_cell() const {
    DtCell cell = blank_cell();
    cell.flags = cursor_.pen.flags;
    cell.fg_kind = cursor_.pen.fg.kind;
    cell.fg = cursor_.pen.fg.value;
    cell.bg_kind = cursor_.pen.bg.kind;
    cell.bg = cursor_.pen.bg.value;
    return cell;
}

void Screen::ensure_rows() {
    if (static_cast<int>(lines_.size()) < rows_) {
        lines_.resize(rows_, blank_line());
    } else if (static_cast<int>(lines_.size()) > rows_) {
        lines_.resize(rows_);
    }
    for (auto &line : lines_) {
        if (static_cast<int>(line.cells.size()) < columns_) {
            line.cells.resize(columns_, blank_cell());
        } else if (static_cast<int>(line.cells.size()) > columns_) {
            line.cells.resize(columns_);
        }
    }
    cursor_.x = std::clamp(cursor_.x, 0, columns_);
    cursor_.y = std::clamp(cursor_.y, 0, rows_ - 1);
}

void Screen::put_cell(int row, int column, const DtCell &cell) {
    if (row < 0 || row >= rows_ || column < 0 || column >= columns_) {
        return;
    }
    lines_[row].cells[column] = cell;
}

/* -- public operations ------------------------------------------------- */
const DtCell *Screen::screen_row(int row) const {
    if (row < 0 || row >= static_cast<int>(lines_.size())) {
        return nullptr;
    }
    return lines_[row].cells.data();
}

const DtCell *Screen::history_row(int index) const {
    if (index < 0 || index >= static_cast<int>(history_.size())) {
        return nullptr;
    }
    return history_[index].cells.data();
}

const DtCell *Screen::cell(int row, int column) const {
    if (row < 0 || row >= rows_ || column < 0 || column >= columns_) {
        return nullptr;
    }
    return &lines_[row].cells[column];
}

int Screen::take_bell() {
    int count = bell_count_;
    bell_count_ = 0;
    return count;
}

int Screen::take_reply(char *buffer, int capacity) {
    if (capacity <= 0) {
        replies_.clear();
        return 0;
    }
    int length = static_cast<int>(std::min<size_t>(replies_.size(), capacity - 1));
    std::memcpy(buffer, replies_.data(), length);
    buffer[length] = '\0';
    replies_.erase(0, length);
    return length;
}

/* -- feed / parser ----------------------------------------------------- */
void Screen::feed(const char *data, size_t length) {
    if (data == nullptr) {
        return;
    }
    for (size_t i = 0; i < length; ++i) {
        process_byte(static_cast<uint8_t>(data[i]));
    }
    bump();
}

void Screen::process_byte(uint8_t byte) {
    switch (state_) {
    case State::Ground:
        process_ground(byte);
        break;
    case State::Escape:
        process_escape(byte);
        break;
    case State::EscIntermediate:
        process_escape_intermediate(byte);
        break;
    case State::Csi:
        process_csi(byte);
        break;
    case State::Osc:
        process_osc(byte);
        break;
    case State::OscEscape:
        if (byte == '\\') {
            dispatch_osc(osc_buffer_);
            state_ = State::Ground;
        } else if (byte == 0x1B) {
            state_ = State::Escape;
        } else {
            state_ = State::Ground;
            process_ground(byte);
        }
        break;
    case State::Dcs:
    case State::DcsEscape:
        process_dcs(byte);
        break;
    case State::CsiIgnore:
        state_ = State::Ground;
        break;
    }
}

void Screen::process_ground(uint8_t byte) {
    if (utf8_remaining_ > 0) {
        utf8_byte(byte);
        return;
    }
    if (byte == 0x1B) {
        state_ = State::Escape;
        esc_intermediate_ = 0;
        return;
    }
    if (byte < 0x20) {
        switch (byte) {
        case 0x07: ++bell_count_; break;
        case 0x08:
            if (cursor_.x > 0) {
                --cursor_.x;
            }
            break;
        case 0x09: tab_forward(1); break;
        case 0x0A: linefeed(); break;
        case 0x0B: linefeed(); break;
        case 0x0C: linefeed(); break;
        case 0x0D: carriage_return(); break;
        case 0x0E: use_g1_ = true; break;
        case 0x0F: use_g1_ = false; break;
        default: break;
        }
        return;
    }
    if (byte == 0x7F) {
        return;
    }
    if (byte < 0x80) {
        emit_codepoint(byte);
    } else {
        start_utf8(byte);
    }
}

void Screen::process_escape(uint8_t byte) {
    if (byte == 0x1B) {
        return;
    }
    if (byte == '[') {
        csi_buffer_.clear();
        csi_params_.clear();
        state_ = State::Csi;
        return;
    }
    if (byte == ']') {
        osc_buffer_.clear();
        state_ = State::Osc;
        return;
    }
    if (byte == 'P' || byte == 'X' || byte == '^' || byte == '_') {
        state_ = State::Dcs;
        return;
    }
    if (byte == '(' || byte == ')' || byte == '*' || byte == '+' || byte == '#') {
        esc_intermediate_ = byte;
        state_ = State::EscIntermediate;
        return;
    }
    if (byte == 0x18 || byte == 0x1A) {
        state_ = State::Ground;
        return;
    }
    dispatch_escape(byte);
    state_ = State::Ground;
}

void Screen::process_escape_intermediate(uint8_t byte) {
    if (byte == 0x1B) {
        state_ = State::Escape;
        return;
    }
    switch (esc_intermediate_) {
    case '(':
        g0_graphics_ = (byte == '0');
        break;
    case ')':
        g1_graphics_ = (byte == '0');
        break;
    case '#':
        if (byte == '8') {
            for (auto &line : lines_) {
                for (auto &cell : line.cells) {
                    cell = blank_cell();
                    cell.data[0] = 'E';
                }
            }
            cursor_.x = 0;
            cursor_.y = 0;
        }
        break;
    default:
        break;
    }
    state_ = State::Ground;
}

void Screen::process_csi(uint8_t byte) {
    if (byte == 0x1B) {
        state_ = State::Escape;
        return;
    }
    if (byte == 0x18 || byte == 0x1A) {
        state_ = State::Ground;
        return;
    }
    if (byte >= 0x40 && byte <= 0x7E) {
        dispatch_csi(byte);
        state_ = State::Ground;
        return;
    }
    if ((byte >= 0x20 && byte <= 0x3F) && csi_buffer_.size() < 256) {
        csi_buffer_.push_back(static_cast<char>(byte));
    }
}

void Screen::process_osc(uint8_t byte) {
    if (byte == 0x07) {
        dispatch_osc(osc_buffer_);
        state_ = State::Ground;
        return;
    }
    if (byte == 0x1B) {
        state_ = State::OscEscape;
        return;
    }
    if (byte < 0x20) {
        return;
    }
    if (osc_buffer_.size() < 8192) {
        osc_buffer_.push_back(static_cast<char>(byte));
    }
}

void Screen::process_dcs(uint8_t byte) {
    if (state_ == State::DcsEscape) {
        state_ = (byte == '\\') ? State::Ground : State::Dcs;
        return;
    }
    if (byte == 0x1B) {
        state_ = State::DcsEscape;
    }
}

void Screen::start_utf8(uint8_t byte) {
    utf8_codepoint_ = 0;
    utf8_minimum_ = 0;
    if (byte >= 0xC2 && byte <= 0xDF) {
        utf8_codepoint_ = byte & 0x1F;
        utf8_minimum_ = 0x80;
        utf8_remaining_ = 1;
    } else if (byte >= 0xE0 && byte <= 0xEF) {
        utf8_codepoint_ = byte & 0x0F;
        utf8_minimum_ = 0x800;
        utf8_remaining_ = 2;
    } else if (byte >= 0xF0 && byte <= 0xF4) {
        utf8_codepoint_ = byte & 0x07;
        utf8_minimum_ = 0x10000;
        utf8_remaining_ = 3;
    } else {
        emit_codepoint(0xFFFD);
    }
}

void Screen::utf8_byte(uint8_t byte) {
    if ((byte & 0xC0) != 0x80) {
        utf8_remaining_ = 0;
        emit_codepoint(0xFFFD);
        process_ground(byte);
        return;
    }
    utf8_codepoint_ = (utf8_codepoint_ << 6) | (byte & 0x3F);
    if (--utf8_remaining_ == 0) {
        uint32_t cp = utf8_codepoint_;
        if (cp < utf8_minimum_ || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
            cp = 0xFFFD;
        }
        emit_codepoint(cp);
    }
}

void Screen::emit_codepoint(uint32_t cp) {
    if (cp < 0x80 && ((use_g1_ && g1_graphics_) || (!use_g1_ && g0_graphics_))) {
        cp = dec_graphics(cp);
    }
    write_codepoint(cp);
}

void Screen::write_codepoint(uint32_t cp) {
    int width = codepoint_width(cp);
    if (width <= 0) {
        if (width == 0 && cp != 0) {
            /* Combine zero-width marks with the previous glyph. */
            DtCell *target = nullptr;
            if (cursor_.x > 0) {
                target = &lines_[cursor_.y].cells[cursor_.x - 1];
            } else if (cursor_.y > 0) {
                target = &lines_[cursor_.y - 1].cells[columns_ - 1];
            }
            if (target != nullptr) {
                std::string combined = cell_text(*target) + encode_utf8(cp);
                if (combined.size() <= DT_CELL_DATA_SIZE - 1) {
                    target->len = static_cast<uint8_t>(combined.size());
                    std::memcpy(target->data, combined.data(), combined.size());
                }
            }
        }
        return;
    }

    if (cursor_.x >= columns_ || (width == 2 && cursor_.x == columns_ - 1)) {
        if (auto_wrap_) {
            carriage_return();
            index();
            if (cursor_.y >= 0 && cursor_.y < rows_) {
                lines_[cursor_.y].wrapped = true;
            }
        } else {
            cursor_.x = std::max(0, columns_ - width);
        }
    }
    if (insert_mode_) {
        insert_characters(width);
    }

    DtCell cell = cell_with_text(encode_utf8(cp), static_cast<uint8_t>(width), cursor_.pen.flags,
                                 cursor_.pen.fg.kind, cursor_.pen.fg.value,
                                 cursor_.pen.bg.kind, cursor_.pen.bg.value);
    if (width == 2) {
        put_cell(cursor_.y, cursor_.x, cell);
        if (cursor_.x + 1 < columns_) {
            put_cell(cursor_.y, cursor_.x + 1, stub_cell());
        }
        cursor_.x = std::min(cursor_.x + 2, columns_);
    } else {
        put_cell(cursor_.y, cursor_.x, cell);
        cursor_.x = std::min(cursor_.x + 1, columns_);
    }
    last_cell_ = cell;
    has_last_cell_ = true;
}

/* -- cursor / scrolling ------------------------------------------------ */
void Screen::carriage_return() {
    cursor_.x = 0;
}

void Screen::linefeed() {
    index();
    if (newline_mode_) {
        carriage_return();
    }
}

void Screen::index() {
    int top = has_margins_ ? margin_top_ : 0;
    int bottom = has_margins_ ? margin_bottom_ : rows_ - 1;
    if (cursor_.y == bottom) {
        scroll_up(top, bottom, 1);
    } else if (cursor_.y < rows_ - 1) {
        ++cursor_.y;
    }
}

void Screen::reverse_index() {
    int top = has_margins_ ? margin_top_ : 0;
    int bottom = has_margins_ ? margin_bottom_ : rows_ - 1;
    if (cursor_.y == top) {
        scroll_down(top, bottom, 1);
    } else if (cursor_.y > 0) {
        --cursor_.y;
    }
}

void Screen::scroll_up(int top, int bottom, int count) {
    if (rows_ <= 0 || columns_ <= 0) {
        return;
    }
    int clamp_top = std::clamp(top, 0, rows_ - 1);
    int clamp_bottom = std::clamp(bottom, clamp_top, rows_ - 1);
    bool record_history = !alt_ && clamp_top == 0 && clamp_bottom == rows_ - 1;
    for (int n = 0; n < count; ++n) {
        if (record_history) {
            history_.push_back(lines_[0]);
            if (history_.size() > history_limit_) {
                history_.pop_front();
            }
            ++scroll_count_;
        }
        for (int y = clamp_top; y < clamp_bottom; ++y) {
            lines_[y] = std::move(lines_[y + 1]);
        }
        lines_[clamp_bottom] = blank_line();
    }
}

void Screen::scroll_down(int top, int bottom, int count) {
    int clamp_top = std::clamp(top, 0, rows_ - 1);
    int clamp_bottom = std::clamp(bottom, clamp_top, rows_ - 1);
    for (int n = 0; n < count; ++n) {
        for (int y = clamp_bottom; y > clamp_top; --y) {
            lines_[y] = std::move(lines_[y - 1]);
        }
        lines_[clamp_top] = blank_line();
    }
}

/* -- edit operations --------------------------------------------------- */
void Screen::erase_in_line(int mode) {
    if (cursor_.y < 0 || cursor_.y >= rows_) {
        return;
    }
    int from = 0;
    int to = columns_ - 1;
    if (mode == 0) {
        from = std::min(cursor_.x, columns_ - 1);
    } else if (mode == 1) {
        to = std::min(cursor_.x, columns_ - 1);
    }
    if (to >= from) {
        clear_row(cursor_.y, from, to);
    }
}

void Screen::erase_in_display(int mode) {
    if (mode == 2 || mode == 3) {
        for (auto &line : lines_) {
            line.cells.assign(columns_, erase_cell());
            line.wrapped = false;
        }
        if (mode == 3) {
            history_.clear();
        }
        return;
    }
    if (cursor_.y < 0 || cursor_.y >= rows_) {
        return;
    }
    if (mode == 0) {
        clear_row(cursor_.y, std::min(cursor_.x, columns_ - 1), columns_ - 1);
        for (int y = cursor_.y + 1; y < rows_; ++y) {
            clear_row(y, 0, columns_ - 1);
        }
    } else if (mode == 1) {
        for (int y = 0; y < cursor_.y; ++y) {
            clear_row(y, 0, columns_ - 1);
        }
        clear_row(cursor_.y, 0, std::min(cursor_.x, columns_ - 1));
    }
}

void Screen::clear_row(int row, int from, int to) {
    if (row < 0 || row >= rows_) {
        return;
    }
    from = std::clamp(from, 0, columns_ - 1);
    to = std::clamp(to, 0, columns_ - 1);
    for (int x = from; x <= to; ++x) {
        lines_[row].cells[x] = erase_cell();
    }
}

void Screen::insert_lines(int count) {
    if (cursor_.y < 0 || cursor_.y >= rows_ || count <= 0) {
        return;
    }
    int top = has_margins_ ? margin_top_ : 0;
    int bottom = has_margins_ ? margin_bottom_ : rows_ - 1;
    if (cursor_.y < top || cursor_.y > bottom) {
        return;
    }
    count = std::min(count, bottom - cursor_.y + 1);
    for (int y = bottom; y >= cursor_.y + count; --y) {
        lines_[y] = std::move(lines_[y - count]);
    }
    for (int y = cursor_.y; y < cursor_.y + count; ++y) {
        lines_[y] = blank_line();
    }
    cursor_.x = 0;
}

void Screen::delete_lines(int count) {
    if (cursor_.y < 0 || cursor_.y >= rows_ || count <= 0) {
        return;
    }
    int top = has_margins_ ? margin_top_ : 0;
    int bottom = has_margins_ ? margin_bottom_ : rows_ - 1;
    if (cursor_.y < top || cursor_.y > bottom) {
        return;
    }
    count = std::min(count, bottom - cursor_.y + 1);
    for (int y = cursor_.y; y <= bottom - count; ++y) {
        lines_[y] = std::move(lines_[y + count]);
    }
    for (int y = bottom - count + 1; y <= bottom; ++y) {
        lines_[y] = blank_line();
    }
    cursor_.x = 0;
}

void Screen::insert_characters(int count) {
    if (cursor_.y < 0 || cursor_.y >= rows_ || count <= 0) {
        return;
    }
    auto &cells = lines_[cursor_.y].cells;
    int x = std::min(cursor_.x, columns_ - 1);
    count = std::min(count, columns_ - x);
    for (int i = columns_ - 1; i >= x + count; --i) {
        cells[i] = cells[i - count];
    }
    for (int i = x; i < x + count; ++i) {
        cells[i] = blank_cell();
    }
}

void Screen::delete_characters(int count) {
    if (cursor_.y < 0 || cursor_.y >= rows_ || count <= 0) {
        return;
    }
    auto &cells = lines_[cursor_.y].cells;
    int x = std::min(cursor_.x, columns_ - 1);
    count = std::min(count, columns_ - x);
    for (int i = x; i < columns_ - count; ++i) {
        cells[i] = cells[i + count];
    }
    for (int i = columns_ - count; i < columns_; ++i) {
        cells[i] = blank_cell();
    }
}

void Screen::erase_characters(int count) {
    if (cursor_.y < 0 || cursor_.y >= rows_ || count <= 0) {
        return;
    }
    int x = std::min(cursor_.x, columns_ - 1);
    count = std::min(count, columns_ - x);
    for (int i = x; i < x + count; ++i) {
        lines_[cursor_.y].cells[i] = erase_cell();
    }
}

void Screen::scroll_up_user(int count) {
    int top = has_margins_ ? margin_top_ : 0;
    int bottom = has_margins_ ? margin_bottom_ : rows_ - 1;
    scroll_up(top, bottom, std::max(1, count));
}

void Screen::scroll_down_user(int count) {
    int top = has_margins_ ? margin_top_ : 0;
    int bottom = has_margins_ ? margin_bottom_ : rows_ - 1;
    scroll_down(top, bottom, std::max(1, count));
}

void Screen::set_cursor(int x, int y) {
    cursor_.x = std::clamp(x, 0, columns_);
    cursor_.y = std::clamp(y, 0, rows_ - 1);
}

void Screen::cursor_up(int count) {
    int limit = 0;
    if (has_margins_ && cursor_.y >= margin_top_ && cursor_.y <= margin_bottom_) {
        limit = margin_top_;
    }
    cursor_.y = std::max(limit, cursor_.y - std::max(1, count));
}

void Screen::cursor_down(int count) {
    int limit = rows_ - 1;
    if (has_margins_ && cursor_.y >= margin_top_ && cursor_.y <= margin_bottom_) {
        limit = margin_bottom_;
    }
    cursor_.y = std::min(limit, cursor_.y + std::max(1, count));
}

void Screen::cursor_forward(int count) {
    cursor_.x = std::min(columns_, cursor_.x + std::max(1, count));
}

void Screen::cursor_back(int count) {
    cursor_.x = std::max(0, cursor_.x - std::max(1, count));
}

void Screen::cursor_next_line(int count) {
    cursor_down(count);
    carriage_return();
}

void Screen::cursor_previous_line(int count) {
    cursor_up(count);
    carriage_return();
}

void Screen::set_margins(int top, int bottom) {
    if (top < 0) {
        top = 0;
    }
    if (bottom < 0 || bottom >= rows_) {
        bottom = rows_ - 1;
    }
    if (top >= bottom) {
        has_margins_ = false;
        margin_top_ = 0;
        margin_bottom_ = rows_ - 1;
    } else {
        has_margins_ = true;
        margin_top_ = top;
        margin_bottom_ = bottom;
    }
    cursor_.x = 0;
    cursor_.y = origin_mode_ ? (has_margins_ ? margin_top_ : 0) : 0;
}

/* -- alternate screen -------------------------------------------------- */
void Screen::enter_alt(bool clear) {
    if (!alt_) {
        alt_saved_lines_ = lines_;
        alt_saved_cursor_ = cursor_;
        alt_saved_has_margins_ = has_margins_;
        alt_saved_margin_top_ = margin_top_;
        alt_saved_margin_bottom_ = margin_bottom_;
        alt_saved_rows_ = rows_;
        alt_saved_columns_ = columns_;
        alt_saved_ = true;
        alt_ = true;
        lines_.assign(rows_, blank_line());
        cursor_.x = 0;
        cursor_.y = 0;
        has_margins_ = false;
        margin_top_ = 0;
        margin_bottom_ = rows_ - 1;
    } else if (clear) {
        for (auto &line : lines_) {
            line.cells.assign(columns_, blank_cell());
            line.wrapped = false;
        }
        cursor_.x = 0;
        cursor_.y = 0;
        has_margins_ = false;
    }
}

void Screen::exit_alt() {
    if (!alt_ || !alt_saved_) {
        return;
    }
    int current_rows = rows_;
    int current_columns = columns_;
    lines_ = std::move(alt_saved_lines_);
    cursor_ = alt_saved_cursor_;
    has_margins_ = alt_saved_has_margins_;
    margin_top_ = alt_saved_margin_top_;
    margin_bottom_ = alt_saved_margin_bottom_;
    rows_ = alt_saved_rows_;
    columns_ = alt_saved_columns_;
    alt_ = false;
    alt_saved_ = false;
    alt_saved_lines_.clear();
    if (current_rows != rows_ || current_columns != columns_) {
        reflow(current_rows, current_columns);
    }
    if (pending_resize_) {
        int pending_rows = pending_rows_;
        int pending_columns = pending_columns_;
        pending_resize_ = false;
        if (pending_rows != rows_ || pending_columns != columns_) {
            reflow(pending_rows, pending_columns);
        }
    }
}

void Screen::reset() {
    alt_ = false;
    alt_saved_ = false;
    alt_saved_lines_.clear();
    pending_resize_ = false;
    lines_.assign(rows_, blank_line());
    history_.clear();
    cursor_ = Cursor{};
    has_saved_cursor_ = false;
    has_margins_ = false;
    margin_top_ = 0;
    margin_bottom_ = rows_ - 1;
    origin_mode_ = false;
    auto_wrap_ = true;
    cursor_visible_ = true;
    insert_mode_ = false;
    newline_mode_ = false;
    app_cursor_ = false;
    mouse_mode_ = 0;
    mouse_sgr_ = false;
    bracketed_paste_ = false;
    focus_events_ = false;
    title_.clear();
    replies_.clear();
    bell_count_ = 0;
    scroll_count_ = 0;
    g0_graphics_ = false;
    g1_graphics_ = false;
    use_g1_ = false;
    reset_tabstops();
    has_last_cell_ = false;
    state_ = State::Ground;
    osc_buffer_.clear();
    csi_buffer_.clear();
    csi_params_.clear();
    csi_private_ = false;
    csi_private_char_ = 0;
    csi_intermediates_.clear();
    utf8_remaining_ = 0;
    bump();
}

void Screen::clear_history() {
    history_.clear();
    bump();
}

int Screen::delete_top_lines(int count) {
    count = std::max(0, count);
    int removed = 0;
    while (removed < count && !history_.empty()) {
        history_.pop_front();
        ++removed;
    }
    int remaining = count - removed;
    if (remaining > 0 && rows_ > 1) {
        int shift = std::min(remaining, rows_ - 1);
        for (int y = 0; y < rows_ - shift; ++y) {
            lines_[y] = std::move(lines_[y + shift]);
        }
        for (int y = rows_ - shift; y < rows_; ++y) {
            lines_[y] = blank_line();
        }
        removed += shift;
        cursor_.x = 0;
        cursor_.y = rows_ - 1;
        cursor_.hidden = false;
    }
    bump();
    return removed;
}

void Screen::set_mode(int mode, bool enable) {
    switch (mode) {
    case 1: app_cursor_ = enable; break;
    case 4: insert_mode_ = enable; break;
    case 6:
        origin_mode_ = enable;
        cursor_.x = 0;
        cursor_.y = enable && has_margins_ ? margin_top_ : 0;
        break;
    case 7: auto_wrap_ = enable; break;
    case 20: newline_mode_ = enable; break;
    case 25:
        cursor_visible_ = enable;
        cursor_.hidden = !enable;
        break;
    case 47:
    case 1047:
        if (enable) {
            enter_alt(false);
        } else {
            exit_alt();
        }
        break;
    case 1048:
        if (enable) {
            save_cursor();
        } else {
            restore_cursor();
        }
        break;
    case 1049:
        if (enable) {
            save_cursor();
            enter_alt(true);
        } else {
            exit_alt();
            restore_cursor();
        }
        break;
    case 1000:
    case 1002:
    case 1003:
        if (enable) {
            mouse_mode_ = mode;
        } else if (mouse_mode_ == mode) {
            mouse_mode_ = 0;
        }
        break;
    case 1004: focus_events_ = enable; break;
    case 1006: mouse_sgr_ = enable; break;
    case 2004: bracketed_paste_ = enable; break;
    default: break;
    }
    bump();
}

/* -- cursor save / restore -------------------------------------------- */
void Screen::save_cursor() {
    saved_cursor_.x = cursor_.x;
    saved_cursor_.y = cursor_.y;
    saved_cursor_.pen = cursor_.pen;
    saved_cursor_.origin = origin_mode_;
    saved_cursor_.g0_graphics = g0_graphics_;
    saved_cursor_.g1_graphics = g1_graphics_;
    has_saved_cursor_ = true;
}

void Screen::restore_cursor() {
    if (!has_saved_cursor_) {
        cursor_.x = 0;
        cursor_.y = 0;
        cursor_.pen = Pen{};
        origin_mode_ = false;
        return;
    }
    cursor_.x = saved_cursor_.x;
    cursor_.y = saved_cursor_.y;
    cursor_.pen = saved_cursor_.pen;
    origin_mode_ = saved_cursor_.origin;
    g0_graphics_ = saved_cursor_.g0_graphics;
    g1_graphics_ = saved_cursor_.g1_graphics;
}

/* -- tabs -------------------------------------------------------------- */
void Screen::reset_tabstops() {
    tabstops_.clear();
    for (int x = 8; x < columns_; x += 8) {
        tabstops_.insert(x);
    }
}

void Screen::tab_forward(int count) {
    for (int n = 0; n < std::max(1, count); ++n) {
        auto it = tabstops_.upper_bound(cursor_.x);
        if (it == tabstops_.end()) {
            cursor_.x = columns_ - 1;
            break;
        }
        cursor_.x = *it;
    }
    cursor_.x = std::min(cursor_.x, columns_ - 1);
}

void Screen::tab_backward(int count) {
    for (int n = 0; n < std::max(1, count); ++n) {
        auto it = tabstops_.lower_bound(cursor_.x);
        if (it == tabstops_.begin()) {
            cursor_.x = 0;
            break;
        }
        --it;
        cursor_.x = *it;
    }
}

void Screen::repeat_last(int count) {
    if (!has_last_cell_ || count <= 0) {
        return;
    }
    std::string text = cell_text(last_cell_);
    if (text.empty()) {
        return;
    }
    uint32_t cp = 0;
    const auto first = static_cast<unsigned char>(text[0]);
    if (first < 0x80) {
        cp = first;
    } else if ((first & 0xE0) == 0xC0 && text.size() >= 2) {
        cp = ((first & 0x1F) << 6) | (text[1] & 0x3F);
    } else if ((first & 0xF0) == 0xE0 && text.size() >= 3) {
        cp = ((first & 0x0F) << 12) | ((text[1] & 0x3F) << 6) | (text[2] & 0x3F);
    } else if ((first & 0xF8) == 0xF0 && text.size() >= 4) {
        cp = ((first & 0x07) << 18) | ((text[1] & 0x3F) << 12) |
             ((text[2] & 0x3F) << 6) | (text[3] & 0x3F);
    }
    if (cp == 0) {
        return;
    }
    for (int i = 0; i < count; ++i) {
        write_codepoint(cp);
    }
}

/* -- SGR --------------------------------------------------------------- */
void Screen::set_sgr(const std::vector<int> &params) {
    size_t count = params.size();
    for (size_t i = 0; i < count; ++i) {
        int code = params[i];
        if (code == 0) {
            cursor_.pen = Pen{};
        } else if (code == 1) {
            cursor_.pen.flags |= DT_FLAG_BOLD;
        } else if (code == 2) {
            cursor_.pen.flags |= DT_FLAG_DIM;
        } else if (code == 3) {
            cursor_.pen.flags |= DT_FLAG_ITALIC;
        } else if (code == 4) {
            cursor_.pen.flags |= DT_FLAG_UNDERLINE;
        } else if (code == 5 || code == 6) {
            cursor_.pen.flags |= DT_FLAG_BLINK;
        } else if (code == 7) {
            cursor_.pen.flags |= DT_FLAG_REVERSE;
        } else if (code == 8) {
            cursor_.pen.flags |= DT_FLAG_HIDDEN;
        } else if (code == 9) {
            cursor_.pen.flags |= DT_FLAG_STRIKE;
        } else if (code == 21 || code == 22) {
            cursor_.pen.flags &= static_cast<uint8_t>(~(DT_FLAG_BOLD | DT_FLAG_DIM));
        } else if (code == 23) {
            cursor_.pen.flags &= static_cast<uint8_t>(~DT_FLAG_ITALIC);
        } else if (code == 24) {
            cursor_.pen.flags &= static_cast<uint8_t>(~DT_FLAG_UNDERLINE);
        } else if (code == 25) {
            cursor_.pen.flags &= static_cast<uint8_t>(~DT_FLAG_BLINK);
        } else if (code == 27) {
            cursor_.pen.flags &= static_cast<uint8_t>(~DT_FLAG_REVERSE);
        } else if (code == 28) {
            cursor_.pen.flags &= static_cast<uint8_t>(~DT_FLAG_HIDDEN);
        } else if (code == 29) {
            cursor_.pen.flags &= static_cast<uint8_t>(~DT_FLAG_STRIKE);
        } else if (code >= 30 && code <= 37) {
            cursor_.pen.fg = {DT_COLOR_ANSI, static_cast<uint32_t>(code - 30)};
        } else if (code == 39) {
            cursor_.pen.fg = Color{};
        } else if (code >= 40 && code <= 47) {
            cursor_.pen.bg = {DT_COLOR_ANSI, static_cast<uint32_t>(code - 40)};
        } else if (code == 49) {
            cursor_.pen.bg = Color{};
        } else if (code >= 90 && code <= 97) {
            cursor_.pen.fg = {DT_COLOR_ANSI, static_cast<uint32_t>(code - 90 + 8)};
        } else if (code >= 100 && code <= 107) {
            cursor_.pen.bg = {DT_COLOR_ANSI, static_cast<uint32_t>(code - 100 + 8)};
        } else if (code == 38 || code == 48) {
            Color *target = (code == 38) ? &cursor_.pen.fg : &cursor_.pen.bg;
            if (i + 1 < count) {
                int mode = params[++i];
                if (mode == 5 && i + 1 < count) {
                    int index = std::clamp(params[++i], 0, 255);
                    *target = {DT_COLOR_ANSI, static_cast<uint32_t>(index)};
                } else if (mode == 2 && i + 3 < count) {
                    int r = std::clamp(params[++i], 0, 255);
                    int g = std::clamp(params[++i], 0, 255);
                    int b = std::clamp(params[++i], 0, 255);
                    *target = {DT_COLOR_RGB,
                               static_cast<uint32_t>((r << 16) | (g << 8) | b)};
                }
            }
        }
    }
}

/* -- resize / reflow --------------------------------------------------- */
void Screen::resize(int rows, int columns) {
    rows = std::max(1, rows);
    columns = std::max(2, columns);
    if (alt_) {
        pending_resize_ = true;
        pending_rows_ = rows;
        pending_columns_ = columns;
        rows_ = rows;
        columns_ = columns;
        ensure_rows();
        bump();
        return;
    }
    if (rows == rows_ && columns == columns_) {
        return;
    }
    reflow(rows, columns);
    bump();
}

void Screen::reflow(int new_rows, int new_columns) {
    new_rows = std::max(1, new_rows);
    new_columns = std::max(2, new_columns);

    std::vector<Line> document;
    document.reserve(history_.size() + lines_.size());
    for (const auto &line : history_) {
        document.push_back(line);
    }
    for (const auto &line : lines_) {
        document.push_back(line);
    }

    /* Blank rows below the content are padding, not document text: dropping
       them keeps the prompt visible when the window shrinks (instead of
       pushing it into scrollback). */
    auto empty_row = [](const Line &line) {
        for (const auto &cell : line.cells) {
            if (!cell_is_blank(cell)) {
                return false;
            }
        }
        return true;
    };
    while (!document.empty() && empty_row(document.back())) {
        document.pop_back();
    }

    /* 1. Join soft-wrapped physical rows into logical lines. */
    std::vector<std::vector<DtCell>> logical;
    bool started = false;
    std::vector<DtCell> current;
    for (size_t i = 0; i < document.size(); ++i) {
        bool continuation = i > 0 && document[i].wrapped;
        if (!continuation && started) {
            logical.push_back(std::move(current));
            current.clear();
        }
        started = true;
        std::vector<DtCell> cells = document[i].cells;
        int end = static_cast<int>(cells.size());
        while (end > 0 && cell_is_blank(cells[end - 1])) {
            --end;
        }
        if (end > 0 && end < static_cast<int>(cells.size()) &&
            cells[end - 1].width == 2 && cells[end].len == 0) {
            ++end;
        }
        cells.resize(end);
        current.insert(current.end(), cells.begin(), cells.end());
    }
    if (started) {
        logical.push_back(std::move(current));
    }

    /* 2. Re-wrap every logical line to the new width.  The first visual row
       of each logical line is not a continuation; the rest are. */
    std::vector<Line> visual;
    for (const auto &cells : logical) {
        Line line;
        line.cells.assign(new_columns, blank_cell());
        int column = 0;
        bool line_started = false;
        bool first_visual = true;

        auto flush = [&]() {
            line.wrapped = !first_visual;
            visual.push_back(std::move(line));
            line.cells.assign(new_columns, blank_cell());
            line.wrapped = false;
            first_visual = false;
            line_started = false;
            column = 0;
        };

        for (size_t i = 0; i < cells.size(); ++i) {
            const DtCell &cell = cells[i];
            if (cell.len == 0) {
                continue;
            }
            int width = cell.width > 0 ? cell.width : 1;
            if (width == 2 && column > 0 && column + 2 > new_columns) {
                flush();
            } else if (width == 1 && column >= new_columns) {
                flush();
            }
            line.cells[column] = cell;
            if (width == 2 && column + 1 < new_columns) {
                line.cells[column + 1] = stub_cell();
                if (i + 1 < cells.size() && cells[i + 1].len == 0) {
                    ++i;
                }
            }
            line_started = true;
            column += width;
            if (column >= new_columns) {
                flush();
            }
        }
        if (line_started || first_visual) {
            line.wrapped = !first_visual;
            visual.push_back(std::move(line));
        }
    }
    if (visual.empty()) {
        Line line;
        line.cells.assign(new_columns, blank_cell());
        visual.push_back(line);
    }

    /* 3. The newest new_rows rows become the screen, the rest is history. */
    int total = static_cast<int>(visual.size());
    int first_screen = std::max(0, total - new_rows);
    int history_count = std::min(first_screen, static_cast<int>(history_limit_));
    int history_start = first_screen - history_count;

    history_.clear();
    for (int i = history_start; i < first_screen; ++i) {
        history_.push_back(std::move(visual[i]));
    }
    rows_ = new_rows;
    columns_ = new_columns;
    lines_.clear();
    for (int i = first_screen; i < total; ++i) {
        lines_.push_back(std::move(visual[i]));
    }
    while (static_cast<int>(lines_.size()) < new_rows) {
        lines_.push_back(blank_line());
    }

    has_margins_ = false;
    margin_top_ = 0;
    margin_bottom_ = rows_ - 1;
    place_cursor_after_reflow();
}

void Screen::place_cursor_after_reflow() {
    int last_y = rows_ - 1;
    int last_x = 0;
    for (int y = rows_ - 1; y >= 0; --y) {
        int length = content_length(y);
        if (length > 0) {
            last_y = y;
            last_x = std::min(length, columns_ - 1);
            break;
        }
    }
    cursor_.x = last_x;
    cursor_.y = last_y;
    cursor_.hidden = false;
}

int Screen::content_length(int row) const {
    if (row < 0 || row >= rows_) {
        return 0;
    }
    int length = 0;
    for (int x = 0; x < columns_; ++x) {
        if (!cell_is_blank(lines_[row].cells[x])) {
            length = x + 1;
        }
    }
    return length;
}

bool Screen::row_has_content(int row) const {
    return content_length(row) > 0;
}

/* -- CSI dispatch ------------------------------------------------------ */
std::vector<int> Screen::split_params() const {
    std::vector<int> values;
    bool have_digit = false;
    int current = 0;
    size_t index = 0;
    if (!csi_buffer_.empty()) {
        char first = csi_buffer_[0];
        if (first == '?' || first == '>' || first == '<' || first == '=' || first == '!') {
            index = 1;
        }
    }
    for (; index < csi_buffer_.size(); ++index) {
        char byte = csi_buffer_[index];
        if (byte >= '0' && byte <= '9') {
            current = current * 10 + (byte - '0');
            have_digit = true;
        } else if (byte == ';' || byte == ':') {
            values.push_back(have_digit ? current : 0);
            current = 0;
            have_digit = false;
        } else if (byte >= 0x20 && byte <= 0x2F) {
            break;
        }
    }
    if (have_digit || !values.empty()) {
        values.push_back(have_digit ? current : 0);
    }
    return values;
}

int Screen::param(const std::vector<int> &values, size_t index, int fallback) const {
    if (index >= values.size() || values[index] <= 0) {
        return fallback;
    }
    return values[index];
}

void Screen::dispatch_csi(uint8_t final) {
    std::vector<int> params = split_params();
    bool private_mode = !csi_buffer_.empty() && csi_buffer_[0] == '?';
    char private_char = csi_buffer_.empty() ? 0 : csi_buffer_[0];

    switch (final) {
    case '@':
        insert_characters(param(params, 0, 1));
        break;
    case 'A':
        cursor_up(param(params, 0, 1));
        break;
    case 'B':
        cursor_down(param(params, 0, 1));
        break;
    case 'C':
        cursor_forward(param(params, 0, 1));
        break;
    case 'D':
        cursor_back(param(params, 0, 1));
        break;
    case 'E':
        cursor_next_line(param(params, 0, 1));
        break;
    case 'F':
        cursor_previous_line(param(params, 0, 1));
        break;
    case 'G':
    case '`':
        cursor_.x = std::min(columns_ - 1, param(params, 0, 1) - 1);
        break;
    case 'H':
    case 'f': {
        int row = param(params, 0, 1) - 1;
        int column = param(params, 1, 1) - 1;
        if (origin_mode_ && has_margins_) {
            row += margin_top_;
            row = std::min(row, margin_bottom_);
        }
        set_cursor(column, row);
        break;
    }
    case 'I':
        tab_forward(param(params, 0, 1));
        break;
    case 'J':
        erase_in_display(params.empty() ? 0 : params[0]);
        break;
    case 'K':
        erase_in_line(params.empty() ? 0 : params[0]);
        break;
    case 'L':
        insert_lines(param(params, 0, 1));
        break;
    case 'M':
        delete_lines(param(params, 0, 1));
        break;
    case 'P':
        delete_characters(param(params, 0, 1));
        break;
    case 'S':
        scroll_up_user(param(params, 0, 1));
        break;
    case 'T':
        scroll_down_user(param(params, 0, 1));
        break;
    case 'X':
        erase_characters(param(params, 0, 1));
        break;
    case 'Z':
        tab_backward(param(params, 0, 1));
        break;
    case 'b':
        repeat_last(param(params, 0, 1));
        break;
    case 'c':
        replies_ += (private_char == '>') ? "\x1b[>0;276;0c" : "\x1b[?1;2c";
        break;
    case 'd': {
        int row = param(params, 0, 1) - 1;
        if (origin_mode_ && has_margins_) {
            row += margin_top_;
            row = std::min(row, margin_bottom_);
        }
        cursor_.y = std::clamp(row, 0, rows_ - 1);
        break;
    }
    case 'e':
        cursor_down(param(params, 0, 1));
        break;
    case 'g': {
        int mode = params.empty() ? 0 : params[0];
        if (mode == 0) {
            tabstops_.erase(cursor_.x);
        } else if (mode == 3) {
            tabstops_.clear();
        }
        break;
    }
    case 'h':
    case 'l': {
        bool enable = (final == 'h');
        if (private_mode) {
            for (int value : params) {
                set_mode(value, enable);
            }
        } else {
            for (int value : params) {
                if (value == 4) {
                    insert_mode_ = enable;
                } else if (value == 20) {
                    newline_mode_ = enable;
                }
            }
        }
        break;
    }
    case 'm':
        set_sgr(params);
        break;
    case 'n': {
        int mode = params.empty() ? 0 : params[0];
        if (mode == 5) {
            replies_ += "\x1b[0n";
        } else if (mode == 6) {
            int column = std::min(cursor_.x, columns_ - 1) + 1;
            replies_ += "\x1b[" + std::to_string(cursor_.y + 1) + ";" +
                        std::to_string(column) + "R";
        }
        break;
    }
    case 'r': {
        int top = param(params, 0, 1) - 1;
        int bottom = param(params, 1, rows_) - 1;
        set_margins(top, bottom);
        break;
    }
    case 's':
        save_cursor();
        break;
    case 'u':
        restore_cursor();
        break;
    case 't':
        if (!params.empty() && params[0] == 18) {
            replies_ += "\x1b[8;" + std::to_string(rows_) + ";" +
                        std::to_string(columns_) + "t";
        }
        break;
    case 'p':
        if (csi_buffer_.find('!') != std::string::npos) {
            /* Soft terminal reset. */
            cursor_.pen = Pen{};
            insert_mode_ = false;
            origin_mode_ = false;
            auto_wrap_ = true;
            has_margins_ = false;
        }
        break;
    case 'q':
        break;
    default:
        break;
    }
}

void Screen::dispatch_escape(uint8_t final) {
    switch (final) {
    case '7':
        save_cursor();
        break;
    case '8':
        restore_cursor();
        break;
    case 'D':
        index();
        break;
    case 'E':
        carriage_return();
        index();
        break;
    case 'H':
        tabstops_.insert(cursor_.x);
        break;
    case 'M':
        reverse_index();
        break;
    case 'Z':
        replies_ += "\x1b[?1;2c";
        break;
    case 'c':
        reset();
        break;
    case '=':
    case '>':
        break;
    default:
        break;
    }
}

void Screen::dispatch_osc(const std::string &payload) {
    size_t semicolon = payload.find(';');
    std::string command = semicolon == std::string::npos ? payload : payload.substr(0, semicolon);
    std::string value = semicolon == std::string::npos ? std::string() : payload.substr(semicolon + 1);
    if (command == "0" || command == "2") {
        if (value.size() > 512) {
            value.resize(512);
        }
        title_ = value;
    }
}

} // namespace dt
