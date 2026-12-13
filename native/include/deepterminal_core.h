/*
 * DeepTerminal native core — C ABI.
 *
 * The C++ core owns the VT/xterm screen state and the pseudo-terminal child
 * process.  The Python/Qt layer talks to it through this flat C interface so
 * no Python extension module or pybind11 dependency is required.
 *
 * Pointers returned by dt_screen_screen_row(), dt_screen_history_row() and
 * dt_screen_cell() remain valid until the next operation that changes the
 * screen (feed, resize, reset, delete_top_lines, ...).  Callers must copy the
 * cells before calling back into the library.
 */
#ifndef DEEPTERMINAL_CORE_H
#define DEEPTERMINAL_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DT_CORE_VERSION "6.0.0"
#define DT_CELL_DATA_SIZE 8

typedef struct DtScreen DtScreen;
typedef struct DtPty DtPty;

typedef struct DtCell {
    /* UTF-8 bytes of this cell's grapheme (one char for normal cells). */
    char data[DT_CELL_DATA_SIZE];
    uint8_t len;      /* valid bytes in data */
    uint8_t width;    /* 0 = wide-char stub, 1 = normal, 2 = wide */
    uint8_t flags;    /* DT_FLAG_* */
    uint8_t fg_kind;  /* DT_COLOR_* */
    uint8_t bg_kind;  /* DT_COLOR_* */
    uint8_t reserved[3];
    uint32_t fg;      /* ANSI index (0-255) or 0xRRGGBB */
    uint32_t bg;
} DtCell;

enum {
    DT_FLAG_BOLD = 1 << 0,
    DT_FLAG_ITALIC = 1 << 1,
    DT_FLAG_UNDERLINE = 1 << 2,
    DT_FLAG_STRIKE = 1 << 3,
    DT_FLAG_REVERSE = 1 << 4,
    DT_FLAG_BLINK = 1 << 5,
    DT_FLAG_DIM = 1 << 6,
    DT_FLAG_HIDDEN = 1 << 7
};

enum {
    DT_COLOR_DEFAULT = 0,
    DT_COLOR_ANSI = 1,
    DT_COLOR_RGB = 2
};

/* -- screen ------------------------------------------------------------ */
DtScreen *dt_screen_new(int columns, int rows, int history);
void dt_screen_free(DtScreen *screen);

void dt_screen_feed(DtScreen *screen, const char *data, size_t length);
void dt_screen_resize(DtScreen *screen, int rows, int columns);
void dt_screen_reset(DtScreen *screen);
void dt_screen_clear_history(DtScreen *screen);
int dt_screen_delete_top_lines(DtScreen *screen, int count);

int dt_screen_rows(const DtScreen *screen);
int dt_screen_columns(const DtScreen *screen);
int dt_screen_history_size(const DtScreen *screen);
int dt_screen_scroll_count(const DtScreen *screen);
int dt_screen_alt(const DtScreen *screen);
uint64_t dt_screen_generation(const DtScreen *screen);

const DtCell *dt_screen_screen_row(DtScreen *screen, int row);
const DtCell *dt_screen_history_row(DtScreen *screen, int index);
const DtCell *dt_screen_cell(DtScreen *screen, int row, int column);

void dt_screen_cursor(DtScreen *screen, int *x, int *y, int *hidden);
const char *dt_screen_title(DtScreen *screen);
int dt_screen_app_cursor(DtScreen *screen);
int dt_screen_mouse_mode(DtScreen *screen);
int dt_screen_mouse_sgr(DtScreen *screen);
int dt_screen_bracketed_paste(DtScreen *screen);
int dt_screen_focus_events(DtScreen *screen);
void dt_screen_set_mode(DtScreen *screen, int mode, int enable);

int dt_screen_take_bell(DtScreen *screen);
int dt_screen_take_reply(DtScreen *screen, char *buffer, int capacity);

/* -- pseudo terminal --------------------------------------------------- */
DtPty *dt_pty_spawn(const char *const *argv, int argc,
                    const char *cwd,
                    const char *const *envp, int envc,
                    int rows, int columns, int echo_off,
                    char *error, int error_capacity);
void dt_pty_free(DtPty *pty);

/* Returns queued bytes (0 when nothing is pending). */
int dt_pty_read(DtPty *pty, char *buffer, int capacity);
int dt_pty_write(DtPty *pty, const char *data, int length);
int dt_pty_resize(DtPty *pty, int rows, int columns);
void dt_pty_terminate(DtPty *pty);

int dt_pty_pid(const DtPty *pty);
int dt_pty_alive(const DtPty *pty);
int dt_pty_exited(const DtPty *pty);
int dt_pty_exit_code(const DtPty *pty);

/* -- metadata ---------------------------------------------------------- */
const char *dt_core_version(void);
const char *dt_core_build_info(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* DEEPTERMINAL_CORE_H */
