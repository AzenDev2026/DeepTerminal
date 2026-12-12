/* C ABI wrapper around the C++ terminal and PTY engines. */
#include "deepterminal_core.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "pty_process.h"
#include "terminal.h"

namespace {

dt::Screen *as_screen(DtScreen *screen) {
    return reinterpret_cast<dt::Screen *>(screen);
}

const dt::Screen *as_screen(const DtScreen *screen) {
    return reinterpret_cast<const dt::Screen *>(screen);
}

dt::Pty *as_pty(DtPty *pty) {
    return reinterpret_cast<dt::Pty *>(pty);
}

const dt::Pty *as_pty(const DtPty *pty) {
    return reinterpret_cast<const dt::Pty *>(pty);
}

void copy_error(char *buffer, int capacity, const std::string &message) {
    if (buffer == nullptr || capacity <= 0) {
        return;
    }
    std::strncpy(buffer, message.c_str(), static_cast<size_t>(capacity - 1));
    buffer[capacity - 1] = '\0';
}

} // namespace

extern "C" {

/* -- screen ------------------------------------------------------------ */
DtScreen *dt_screen_new(int columns, int rows, int history) {
    return reinterpret_cast<DtScreen *>(new dt::Screen(columns, rows, history));
}

void dt_screen_free(DtScreen *screen) {
    delete as_screen(screen);
}

void dt_screen_feed(DtScreen *screen, const char *data, size_t length) {
    if (screen == nullptr) {
        return;
    }
    as_screen(screen)->feed(data, length);
}

void dt_screen_resize(DtScreen *screen, int rows, int columns) {
    if (screen == nullptr) {
        return;
    }
    as_screen(screen)->resize(rows, columns);
}

void dt_screen_reset(DtScreen *screen) {
    if (screen == nullptr) {
        return;
    }
    as_screen(screen)->reset();
}

void dt_screen_clear_history(DtScreen *screen) {
    if (screen == nullptr) {
        return;
    }
    as_screen(screen)->clear_history();
}

int dt_screen_delete_top_lines(DtScreen *screen, int count) {
    if (screen == nullptr) {
        return 0;
    }
    return as_screen(screen)->delete_top_lines(count);
}

int dt_screen_rows(const DtScreen *screen) {
    if (screen == nullptr) {
        return 0;
    }
    return as_screen(screen)->rows();
}

int dt_screen_columns(const DtScreen *screen) {
    if (screen == nullptr) {
        return 0;
    }
    return as_screen(screen)->columns();
}

int dt_screen_history_size(const DtScreen *screen) {
    if (screen == nullptr) {
        return 0;
    }
    return as_screen(screen)->history_size();
}

int dt_screen_scroll_count(const DtScreen *screen) {
    if (screen == nullptr) {
        return 0;
    }
    return as_screen(screen)->scroll_count();
}

int dt_screen_alt(const DtScreen *screen) {
    if (screen == nullptr) {
        return 0;
    }
    return as_screen(screen)->alt_screen() ? 1 : 0;
}

uint64_t dt_screen_generation(const DtScreen *screen) {
    if (screen == nullptr) {
        return 0;
    }
    return as_screen(screen)->generation();
}

const DtCell *dt_screen_screen_row(DtScreen *screen, int row) {
    if (screen == nullptr) {
        return nullptr;
    }
    return as_screen(screen)->screen_row(row);
}

const DtCell *dt_screen_history_row(DtScreen *screen, int index) {
    if (screen == nullptr) {
        return nullptr;
    }
    return as_screen(screen)->history_row(index);
}

const DtCell *dt_screen_cell(DtScreen *screen, int row, int column) {
    if (screen == nullptr) {
        return nullptr;
    }
    return as_screen(screen)->cell(row, column);
}

void dt_screen_cursor(DtScreen *screen, int *x, int *y, int *hidden) {
    if (screen == nullptr) {
        return;
    }
    dt::Cursor cursor = as_screen(screen)->cursor();
    if (x != nullptr) {
        *x = cursor.x;
    }
    if (y != nullptr) {
        *y = cursor.y;
    }
    if (hidden != nullptr) {
        *hidden = cursor.hidden ? 1 : 0;
    }
}

const char *dt_screen_title(DtScreen *screen) {
    if (screen == nullptr) {
        return "";
    }
    return as_screen(screen)->title().c_str();
}

int dt_screen_app_cursor(DtScreen *screen) {
    return screen == nullptr ? 0 : (as_screen(screen)->app_cursor() ? 1 : 0);
}

int dt_screen_mouse_mode(DtScreen *screen) {
    return screen == nullptr ? 0 : as_screen(screen)->mouse_mode();
}

int dt_screen_mouse_sgr(DtScreen *screen) {
    return screen == nullptr ? 0 : (as_screen(screen)->mouse_sgr() ? 1 : 0);
}

int dt_screen_bracketed_paste(DtScreen *screen) {
    return screen == nullptr ? 0 : (as_screen(screen)->bracketed_paste() ? 1 : 0);
}

int dt_screen_focus_events(DtScreen *screen) {
    return screen == nullptr ? 0 : (as_screen(screen)->focus_events() ? 1 : 0);
}

void dt_screen_set_mode(DtScreen *screen, int mode, int enable) {
    if (screen == nullptr) {
        return;
    }
    as_screen(screen)->set_mode(mode, enable != 0);
}

int dt_screen_take_bell(DtScreen *screen) {
    if (screen == nullptr) {
        return 0;
    }
    return as_screen(screen)->take_bell();
}

int dt_screen_take_reply(DtScreen *screen, char *buffer, int capacity) {
    if (screen == nullptr) {
        return 0;
    }
    return as_screen(screen)->take_reply(buffer, capacity);
}

/* -- pty --------------------------------------------------------------- */
DtPty *dt_pty_spawn(const char *const *argv, int argc,
                    const char *cwd,
                    const char *const *envp, int envc,
                    int rows, int columns, int echo_off,
                    char *error, int error_capacity) {
    if (argv == nullptr || argc <= 0) {
        copy_error(error, error_capacity, "empty command");
        return nullptr;
    }
    std::vector<std::string> arguments;
    arguments.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        if (argv[i] != nullptr) {
            arguments.emplace_back(argv[i]);
        }
    }
    if (arguments.empty()) {
        copy_error(error, error_capacity, "empty command");
        return nullptr;
    }
    std::vector<std::string> environment;
    if (envp != nullptr && envc > 0) {
        environment.reserve(static_cast<size_t>(envc));
        for (int i = 0; i < envc; ++i) {
            if (envp[i] != nullptr) {
                environment.emplace_back(envp[i]);
            }
        }
    }
    std::string message;
    dt::Pty *pty = dt::Pty::spawn(arguments, cwd != nullptr ? cwd : "",
                                  environment, rows, columns, echo_off != 0, message);
    if (pty == nullptr) {
        copy_error(error, error_capacity, message.empty() ? "cannot spawn pty" : message);
        return nullptr;
    }
    return reinterpret_cast<DtPty *>(pty);
}

void dt_pty_free(DtPty *pty) {
    delete as_pty(pty);
}

int dt_pty_read(DtPty *pty, char *buffer, int capacity) {
    if (pty == nullptr) {
        return 0;
    }
    return as_pty(pty)->read(buffer, capacity);
}

int dt_pty_write(DtPty *pty, const char *data, int length) {
    if (pty == nullptr) {
        return 0;
    }
    return as_pty(pty)->write(data, length);
}

int dt_pty_resize(DtPty *pty, int rows, int columns) {
    if (pty == nullptr) {
        return 0;
    }
    as_pty(pty)->resize(rows, columns);
    return 1;
}

void dt_pty_terminate(DtPty *pty) {
    if (pty == nullptr) {
        return;
    }
    as_pty(pty)->terminate();
}

int dt_pty_pid(const DtPty *pty) {
    if (pty == nullptr) {
        return 0;
    }
    return as_pty(pty)->pid();
}

int dt_pty_alive(const DtPty *pty) {
    if (pty == nullptr) {
        return 0;
    }
    return as_pty(pty)->alive() ? 1 : 0;
}

int dt_pty_exited(const DtPty *pty) {
    if (pty == nullptr) {
        return 1;
    }
    return as_pty(pty)->exited() ? 1 : 0;
}

int dt_pty_exit_code(const DtPty *pty) {
    if (pty == nullptr) {
        return 0;
    }
    return as_pty(pty)->exit_code();
}

/* -- metadata ---------------------------------------------------------- */
const char *dt_core_version(void) {
    return DT_CORE_VERSION;
}

const char *dt_core_build_info(void) {
    return "DeepTerminal native core " DT_CORE_VERSION " (C++20, VT/xterm + PTY)";
}

} // extern "C"
