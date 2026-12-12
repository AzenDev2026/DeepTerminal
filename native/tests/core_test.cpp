/* Native core tests: run with `ctest` or `deepterminal-core-test`. */
#include "deepterminal_core.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

int failures = 0;

void check(const char *name, bool condition, const std::string &detail = "") {
    if (condition) {
        std::printf("PASS  %s\n", name);
    } else {
        std::printf("FAIL  %s%s%s\n", name, detail.empty() ? "" : ": ", detail.c_str());
        ++failures;
    }
}

std::string row_text(DtScreen *screen, int row) {
    std::string text;
    const DtCell *cells = dt_screen_screen_row(screen, row);
    int columns = dt_screen_columns(screen);
    for (int x = 0; x < columns; ++x) {
        text.append(cells[x].data, cells[x].len);
    }
    return text;
}

std::string history_text(DtScreen *screen) {
    std::string text;
    int rows = dt_screen_rows(screen);
    for (int row = 0; row < rows; ++row) {
        text += row_text(screen, row);
        text += "\n";
    }
    return text;
}

std::string document_text(DtScreen *screen) {
    std::string text;
    for (int index = 0; index < dt_screen_history_size(screen); ++index) {
        const DtCell *cells = dt_screen_history_row(screen, index);
        int columns = dt_screen_columns(screen);
        for (int x = 0; x < columns; ++x) {
            text.append(cells[x].data, cells[x].len);
        }
    }
    text += history_text(screen);
    std::string compact;
    for (char ch : text) {
        if (ch != ' ' && ch != '\n' && ch != '\r') {
            compact.push_back(ch);
        }
    }
    return compact;
}

void feed(DtScreen *screen, const std::string &text) {
    dt_screen_feed(screen, text.data(), text.size());
}

int count_flags(DtScreen *screen, uint8_t flag) {
    int count = 0;
    for (int row = 0; row < dt_screen_rows(screen); ++row) {
        const DtCell *cells = dt_screen_screen_row(screen, row);
        for (int x = 0; x < dt_screen_columns(screen); ++x) {
            if (cells[x].flags & flag) {
                ++count;
            }
        }
    }
    return count;
}

void test_basic_text() {
    DtScreen *screen = dt_screen_new(20, 4, 100);
    feed(screen, "hello\r\nworld");
    check("basic text", row_text(screen, 0).rfind("hello", 0) == 0,
          row_text(screen, 0));
    check("second row", row_text(screen, 1).rfind("world", 0) == 0,
          row_text(screen, 1));
    int x = 0, y = 0, hidden = 0;
    dt_screen_cursor(screen, &x, &y, &hidden);
    check("cursor after text", x == 5 && y == 1 && hidden == 0,
          std::to_string(x) + "," + std::to_string(y));
    dt_screen_free(screen);
}

void test_sgr() {
    DtScreen *screen = dt_screen_new(20, 4, 100);
    feed(screen, "\x1b[38;2;18;52;86mX\x1b[0m"
                 "\x1b[38;5;196mY\x1b[0m"
                 "\x1b[1;31mZ");
    const DtCell *cells = dt_screen_screen_row(screen, 0);
    check("truecolour", cells[0].fg_kind == DT_COLOR_RGB && cells[0].fg == 0x123456,
          std::to_string(cells[0].fg));
    check("256-colour", cells[1].fg_kind == DT_COLOR_ANSI && cells[1].fg == 196,
          std::to_string(cells[1].fg));
    check("bold/base colour", cells[2].fg_kind == DT_COLOR_ANSI &&
                                  cells[2].fg == 1 &&
                                  (cells[2].flags & DT_FLAG_BOLD) != 0);
    dt_screen_free(screen);
}

void test_alt_screen() {
    DtScreen *screen = dt_screen_new(20, 4, 100);
    feed(screen, "main\r\n");
    feed(screen, "\x1b[?1049h\x1b[H\x1b[2JALT");
    check("alt screen shows alt text", row_text(screen, 0).rfind("ALT", 0) == 0,
          row_text(screen, 0));
    check("alt flag", dt_screen_alt(screen) == 1);
    feed(screen, "\x1b[?1049l");
    check("alt restores main", row_text(screen, 0).rfind("main", 0) == 0 &&
                                   dt_screen_alt(screen) == 0,
          row_text(screen, 0));
    dt_screen_free(screen);
}

void test_title() {
    DtScreen *screen = dt_screen_new(20, 4, 100);
    feed(screen, "\x1b]0;My Title\x07hello");
    check("OSC title", std::string(dt_screen_title(screen)) == "My Title",
          dt_screen_title(screen));
    check("title does not leak", row_text(screen, 0).rfind("hello", 0) == 0,
          row_text(screen, 0));
    dt_screen_free(screen);
}

void test_scrollback() {
    DtScreen *screen = dt_screen_new(20, 3, 100);
    for (int index = 0; index < 10; ++index) {
        feed(screen, "line" + std::to_string(index) + "\r\n");
    }
    check("scrollback size", dt_screen_history_size(screen) == 8,
          std::to_string(dt_screen_history_size(screen)));
    check("scroll count", dt_screen_scroll_count(screen) == 8,
          std::to_string(dt_screen_scroll_count(screen)));
    dt_screen_free(screen);
}

void test_reflow() {
    DtScreen *screen = dt_screen_new(20, 4, 100);
    feed(screen, "hello world this is a long line of text\r\n"
                 "second line with more words here\r\n");
    std::string before = document_text(screen);
    dt_screen_resize(screen, 4, 8);
    check("reflow narrow keeps text", document_text(screen) == before,
          document_text(screen));
    dt_screen_resize(screen, 4, 14);
    check("reflow wide rejoins text", document_text(screen) == before,
          document_text(screen));
    dt_screen_free(screen);
}

void test_resize_padding() {
    DtScreen *screen = dt_screen_new(80, 24, 100);
    feed(screen, "hi\r\n");
    dt_screen_resize(screen, 30, 100);
    check("growing rows pads full-width blanks", dt_screen_rows(screen) == 30 &&
                                                       dt_screen_columns(screen) == 100,
          std::to_string(dt_screen_rows(screen)) + "x" +
              std::to_string(dt_screen_columns(screen)));
    check("growing keeps content", row_text(screen, 0).rfind("hi", 0) == 0,
          row_text(screen, 0));
    dt_screen_resize(screen, 8, 40);
    check("shrinking rows keeps content", row_text(screen, 0).rfind("hi", 0) == 0,
          row_text(screen, 0));
    dt_screen_free(screen);
}

void test_modes() {
    DtScreen *screen = dt_screen_new(20, 4, 100);
    feed(screen, "\x1b[?1000h\x1b[?1006h\x1b[?2004h\x1b[?1h");
    check("mouse mode", dt_screen_mouse_mode(screen) == 1000);
    check("mouse sgr", dt_screen_mouse_sgr(screen) == 1);
    check("bracketed paste", dt_screen_bracketed_paste(screen) == 1);
    check("app cursor", dt_screen_app_cursor(screen) == 1);
    feed(screen, "\x1b[?1000l\x1b[?2004l\x1b[?1l");
    check("modes reset", dt_screen_mouse_mode(screen) == 0 &&
                             dt_screen_bracketed_paste(screen) == 0 &&
                             dt_screen_app_cursor(screen) == 0);
    dt_screen_free(screen);
}

void test_delete_lines() {
    DtScreen *screen = dt_screen_new(20, 6, 200);
    for (int index = 0; index < 20; ++index) {
        char line[32];
        std::snprintf(line, sizeof(line), "flood-%02d\r\n", index);
        feed(screen, line);
    }
    check("flood history", dt_screen_history_size(screen) == 15,
          std::to_string(dt_screen_history_size(screen)));
    check("delete history rows", dt_screen_delete_top_lines(screen, 5) == 5 &&
                                      dt_screen_history_size(screen) == 10);
    check("delete spills into screen", dt_screen_delete_top_lines(screen, 12) == 12);
    std::string text = history_text(screen);
    check("oldest rows gone", text.find("flood-00") == std::string::npos &&
                                  text.find("flood-16") == std::string::npos);
    check("newest rows survive", text.find("flood-17") != std::string::npos &&
                                     text.find("flood-19") != std::string::npos);
    dt_screen_free(screen);
}

void test_split_sequences() {
    DtScreen *screen = dt_screen_new(20, 4, 10);
    feed(screen, "\x1b]0;Spl");
    feed(screen, "it\x07\xe4\xbd");
    feed(screen, "\xa0\r\n");
    check("OSC split across feeds", std::string(dt_screen_title(screen)) == "Split",
          dt_screen_title(screen));
    check("UTF-8 split across feeds", row_text(screen, 0).rfind("\xe4\xbd\xa0", 0) == 0,
          row_text(screen, 0));
    dt_screen_free(screen);
}

void test_graphics_and_erase() {
    DtScreen *screen = dt_screen_new(10, 2, 10);
    feed(screen, "\x1b(0lqqk\x1b(B");
    check("DEC graphics charset", row_text(screen, 0).rfind("\xe2\x94\x8c", 0) == 0,
          row_text(screen, 0));
    DtScreen *colored = dt_screen_new(10, 2, 10);
    feed(colored, "\x1b[44m\x1b[2J");
    const DtCell *cells = dt_screen_screen_row(colored, 0);
    check("erase uses current background",
          cells[0].bg_kind == DT_COLOR_ANSI && cells[0].bg == 4,
          std::to_string(cells[0].bg));
    dt_screen_free(colored);
    dt_screen_free(screen);
}

void test_csi_editing() {
    DtScreen *screen = dt_screen_new(10, 2, 10);
    feed(screen, "abcdef");
    feed(screen, "\x1b[1;3H\x1b[2P");
    check("delete characters", row_text(screen, 0).rfind("abef", 0) == 0,
          row_text(screen, 0));
    feed(screen, "\x1b[2@");
    check("insert characters", row_text(screen, 0).rfind("ab  ef", 0) == 0,
          row_text(screen, 0));
    dt_screen_free(screen);
}

} // namespace

int main() {
    test_basic_text();
    test_sgr();
    test_alt_screen();
    test_title();
    test_scrollback();
    test_reflow();
    test_resize_padding();
    test_modes();
    test_delete_lines();
    test_split_sequences();
    test_graphics_and_erase();
    test_csi_editing();
    if (failures > 0) {
        std::printf("\n%d native core failure(s)\n", failures);
        return 1;
    }
    std::printf("\nNative core checks passed.\n");
    return 0;
}
