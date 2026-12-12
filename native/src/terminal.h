/* VT/xterm screen engine used by DeepTerminal's native core. */
#ifndef DEEPTERMINAL_TERMINAL_H
#define DEEPTERMINAL_TERMINAL_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <set>
#include <string>
#include <vector>

#include "deepterminal_core.h"

namespace dt {

/* -- cell helpers ------------------------------------------------------ */
DtCell blank_cell();
DtCell stub_cell();
DtCell cell_with_text(const std::string &text, uint8_t width, uint8_t flags,
                      uint8_t fg_kind, uint32_t fg, uint8_t bg_kind, uint32_t bg);
std::string cell_text(const DtCell &cell);
bool cell_is_blank(const DtCell &cell);
int codepoint_width(uint32_t codepoint);
std::string encode_utf8(uint32_t codepoint);

struct Color {
    uint8_t kind = DT_COLOR_DEFAULT;
    uint32_t value = 0;

    bool operator==(const Color &other) const {
        return kind == other.kind && value == other.value;
    }
};

struct Pen {
    Color fg;
    Color bg;
    uint8_t flags = 0;

    bool operator==(const Pen &other) const {
        return fg == other.fg && bg == other.bg && flags == other.flags;
    }
};

struct Line {
    std::vector<DtCell> cells;
    /* True when this row is a soft-wrapped continuation of the row above. */
    bool wrapped = false;
};

struct Cursor {
    int x = 0;
    int y = 0;
    bool hidden = false;
    Pen pen;
};

struct SavedCursor {
    int x = 0;
    int y = 0;
    Pen pen;
    bool origin = false;
    bool g0_graphics = false;
    bool g1_graphics = false;
};

/* Main screen + scrollback.  Not thread safe: use one instance per GUI tab. */
class Screen {
public:
    Screen(int columns, int rows, int history);
    ~Screen() = default;

    Screen(const Screen &) = delete;
    Screen &operator=(const Screen &) = delete;

    void feed(const char *data, size_t length);
    void resize(int rows, int columns);
    void reset();
    void clear_history();
    int delete_top_lines(int count);

    int rows() const { return rows_; }
    int columns() const { return columns_; }
    int history_size() const { return static_cast<int>(history_.size()); }
    int scroll_count() const { return scroll_count_; }
    bool alt_screen() const { return alt_; }
    uint64_t generation() const { return generation_; }
    const std::string &title() const { return title_; }

    bool app_cursor() const { return app_cursor_; }
    int mouse_mode() const { return mouse_mode_; }
    bool mouse_sgr() const { return mouse_sgr_; }
    bool bracketed_paste() const { return bracketed_paste_; }
    bool focus_events() const { return focus_events_; }

    Cursor cursor() const { return cursor_; }
    const DtCell *screen_row(int row) const;
    const DtCell *history_row(int index) const;
    const DtCell *cell(int row, int column) const;

    void set_mode(int mode, bool enable);

    int take_bell();
    int take_reply(char *buffer, int capacity);

private:
    enum class State {
        Ground,
        Escape,
        EscIntermediate,
        Csi,
        CsiIgnore,
        Osc,
        OscEscape,
        Dcs,
        DcsEscape
    };

    /* -- screen primitives --------------------------------------------- */
    Line blank_line() const;
    DtCell erase_cell() const;
    void ensure_rows();
    void bump() { ++generation_; }
    void put_cell(int row, int column, const DtCell &cell);
    void clear_row(int row, int from = 0, int to = -1);
    void scroll_up(int top, int bottom, int count);
    void scroll_down(int top, int bottom, int count);
    void index();
    void reverse_index();
    void carriage_return();
    void linefeed();
    void write_codepoint(uint32_t codepoint);
    void repeat_last(int count);
    void erase_in_display(int mode);
    void erase_in_line(int mode);
    void insert_lines(int count);
    void delete_lines(int count);
    void insert_characters(int count);
    void delete_characters(int count);
    void erase_characters(int count);
    void scroll_up_user(int count);
    void scroll_down_user(int count);
    void set_cursor(int x, int y);
    void cursor_up(int count);
    void cursor_down(int count);
    void cursor_forward(int count);
    void cursor_back(int count);
    void cursor_next_line(int count);
    void cursor_previous_line(int count);
    void set_margins(int top, int bottom);
    void enter_alt(bool clear);
    void exit_alt();
    void reflow(int new_rows, int new_columns);
    void place_cursor_after_reflow();
    int content_length(int row) const;
    bool row_has_content(int row) const;
    void save_cursor();
    void restore_cursor();
    void reset_tabstops();
    void tab_forward(int count);
    void tab_backward(int count);
    void set_sgr(const std::vector<int> &params);

    /* -- parser -------------------------------------------------------- */
    void process_byte(uint8_t byte);
    void process_ground(uint8_t byte);
    void process_escape(uint8_t byte);
    void process_escape_intermediate(uint8_t byte);
    void process_csi(uint8_t byte);
    void process_osc(uint8_t byte);
    void process_dcs(uint8_t byte);
    void dispatch_csi(uint8_t final);
    void dispatch_osc(const std::string &payload);
    void dispatch_escape(uint8_t final);
    void start_utf8(uint8_t byte);
    void utf8_byte(uint8_t byte);
    void emit_codepoint(uint32_t codepoint);
    int param(const std::vector<int> &values, size_t index, int fallback) const;
    std::vector<int> split_params() const;

    /* -- state --------------------------------------------------------- */
    int rows_;
    int columns_;
    size_t history_limit_;
    std::deque<Line> history_;
    std::vector<Line> lines_;
    Cursor cursor_;
    bool alt_ = false;

    bool has_saved_cursor_ = false;
    SavedCursor saved_cursor_;

    bool alt_saved_ = false;
    std::vector<Line> alt_saved_lines_;
    Cursor alt_saved_cursor_;
    bool alt_saved_has_margins_ = false;
    int alt_saved_margin_top_ = 0;
    int alt_saved_margin_bottom_ = 0;
    int alt_saved_rows_ = 0;
    int alt_saved_columns_ = 0;
    bool pending_resize_ = false;
    int pending_rows_ = 0;
    int pending_columns_ = 0;

    bool has_margins_ = false;
    int margin_top_ = 0;
    int margin_bottom_ = 0;

    bool origin_mode_ = false;
    bool auto_wrap_ = true;
    bool cursor_visible_ = true;
    bool insert_mode_ = false;
    bool newline_mode_ = false;

    bool app_cursor_ = false;
    int mouse_mode_ = 0;
    bool mouse_sgr_ = false;
    bool bracketed_paste_ = false;
    bool focus_events_ = false;

    std::string title_;
    std::string replies_;
    int bell_count_ = 0;
    int scroll_count_ = 0;
    uint64_t generation_ = 1;

    bool g0_graphics_ = false;
    bool g1_graphics_ = false;
    bool use_g1_ = false;

    std::set<int> tabstops_;

    /* last printed glyph (REP) */
    DtCell last_cell_;
    bool has_last_cell_ = false;

    /* parser state */
    State state_ = State::Ground;
    std::string osc_buffer_;
    std::string csi_buffer_;
    std::vector<int> csi_params_;
    bool csi_private_ = false;
    char csi_private_char_ = 0;
    std::string csi_intermediates_;
    uint8_t esc_intermediate_ = 0;

    /* UTF-8 decoder */
    uint32_t utf8_codepoint_ = 0;
    uint32_t utf8_minimum_ = 0;
    int utf8_remaining_ = 0;
};

} // namespace dt

#endif /* DEEPTERMINAL_TERMINAL_H */
