#include "qtconfig.h"

#include <QDir>
#include <QHash>
#include <QFontDatabase>
#include <QVariant>

namespace {

constexpr const char *kOrg = "AzenDev";
constexpr const char *kApp = "DeepTerminal";

QVariant defaultValue(const QString &key) {
    static const QHash<QString, QVariant> defaults = {
        {"prompt", "DT ({path})::: "},
        {"theme", "dark"},
        {"startup_cmd", ""},
        {"shell", "pwsh"},
        {"custom_shell", ""},
        {"font_family", ""},
        {"font_size", 11},
        {"scrollback", 5000},
        {"cursor_blink", true},
        {"working_dir", ""},
        {"prompt_style", "arrow"},
        {"prompt_symbol", ""},
        {"prompt_symbol_color", ""},
        {"prompt_path_color", ""},
        {"prompt_user_host", false},
        {"powerline_mode", "full"},
        {"powerline_arrow", true},
        {"powerline_user_fg", ""},
        {"powerline_user_bg", ""},
        {"powerline_path_fg", ""},
        {"powerline_path_bg", ""},
        {"auto_font", true},
        {"auto_clear", true},
        {"copy_on_select", false},
        {"paste_guard", true},
        {"restore_session", true},
    };
    return defaults.value(key, QVariant());
}

QColor makeColor(const char *value) {
    return QColor(QString::fromLatin1(value));
}

Theme makeDarkTheme() {
    Theme theme;
    theme.window_bg = makeColor("#1b1b1b");
    theme.bg = makeColor("#121212");
    theme.fg = makeColor("#d6d6d6");
    theme.cursor = makeColor("#f5f5f5");
    theme.cursor_text = makeColor("#121212");
    theme.selection = makeColor("#264f78");
    theme.selection_text = makeColor("#ffffff");
    theme.border = makeColor("#2d2d2d");
    theme.tab_bg = makeColor("#1b1b1b");
    theme.tab_active_bg = makeColor("#121212");
    theme.tab_fg = makeColor("#8a8a8a");
    theme.tab_active_fg = makeColor("#ffffff");
    theme.accent = makeColor("#4c9aff");
    theme.palette = {
        makeColor("#2e2e2e"), makeColor("#e05561"), makeColor("#8cc265"),
        makeColor("#d18f52"), makeColor("#4aa5f0"), makeColor("#c162de"),
        makeColor("#42b3c2"), makeColor("#d6d6d6"), makeColor("#6b6b6b"),
        makeColor("#ff616e"), makeColor("#a5e075"), makeColor("#f0a45d"),
        makeColor("#4dc4ff"), makeColor("#de73ff"), makeColor("#4cd1e0"),
        makeColor("#ffffff"),
    };
    return theme;
}

Theme makeLightTheme() {
    Theme theme;
    theme.window_bg = makeColor("#ececec");
    theme.bg = makeColor("#ffffff");
    theme.fg = makeColor("#1f2328");
    theme.cursor = makeColor("#1f2328");
    theme.cursor_text = makeColor("#ffffff");
    theme.selection = makeColor("#b6d7ff");
    theme.selection_text = makeColor("#0b1f33");
    theme.border = makeColor("#d0d0d0");
    theme.tab_bg = makeColor("#ececec");
    theme.tab_active_bg = makeColor("#ffffff");
    theme.tab_fg = makeColor("#595959");
    theme.tab_active_fg = makeColor("#000000");
    theme.accent = makeColor("#005a9e");
    theme.palette = {
        makeColor("#24292f"), makeColor("#cf222e"), makeColor("#116329"),
        makeColor("#953800"), makeColor("#0969da"), makeColor("#8250df"),
        makeColor("#1b7c83"), makeColor("#6e7781"), makeColor("#57606a"),
        makeColor("#a40e26"), makeColor("#1a7f37"), makeColor("#9a6700"),
        makeColor("#218bff"), makeColor("#a475f9"), makeColor("#3192aa"),
        makeColor("#8c959f"),
    };
    return theme;
}

} // namespace

QColor Theme::ansi(int index) const {
    if (index < 0 || index >= static_cast<int>(palette.size())) {
        return fg;
    }
    return palette[static_cast<size_t>(index)];
}

Config::Config(const QString &settings_path) {
    if (settings_path.isEmpty()) {
        settings_ = std::make_unique<QSettings>(QString::fromLatin1(kOrg),
                                                QString::fromLatin1(kApp));
    } else {
        settings_ = std::make_unique<QSettings>(settings_path, QSettings::IniFormat);
    }
}

QString Config::getStr(const QString &key) const {
    const QVariant fallback = defaultValue(key);
    return settings_->value(key, fallback).toString();
}

int Config::getInt(const QString &key) const {
    const QVariant fallback = defaultValue(key);
    bool ok = false;
    int value = settings_->value(key, fallback).toString().toInt(&ok);
    if (!ok) {
        value = fallback.toInt();
    }
    if (key == "font_size") {
        value = qBound(6, value, 32);
    } else if (key == "scrollback") {
        value = qBound(500, value, 100000);
    }
    return value;
}

bool Config::getBool(const QString &key) const {
    const QVariant value = settings_->value(key, defaultValue(key));
    if (value.typeId() == QMetaType::Bool) {
        return value.toBool();
    }
    const QString text = value.toString().trimmed().toLower();
    return text == "1" || text == "true" || text == "yes" || text == "on";
}

void Config::set(const QString &key, const QVariant &value) {
    settings_->setValue(key, value);
}

void Config::sync() {
    settings_->sync();
}

QString Config::themeName() const {
    return getStr("theme");
}

Theme Config::theme() const {
    const QString name = themeName().trimmed().toLower();
    Theme theme = name == "light" ? makeLightTheme() : makeDarkTheme();
    if (name == "pureblack") {
        theme.window_bg = QColor("#000000");
        theme.bg = QColor("#000000");
        theme.tab_bg = QColor("#000000");
        theme.tab_active_bg = QColor("#000000");
        theme.border = QColor("#1f1f1f");
    }
    return theme;
}

QString Config::workingDir() const {
    QString raw = getStr("working_dir").trimmed();
    if (raw.isEmpty()) {
        return QDir::homePath();
    }
    if (raw == "~") {
        return QDir::homePath();
    }
    if (raw.startsWith("~/")) {
        raw = QDir::homePath() + raw.mid(1);
    }
    return QDir(raw).absolutePath();
}

QString Config::customShell() const {
    return getStr("custom_shell");
}

QByteArray Config::geometry() const {
    const QVariant value = settings_->value("geometry");
    return value.toByteArray();
}

void Config::saveGeometry(const QByteArray &geometry) {
    settings_->setValue("geometry", geometry);
}

QString Config::defaultFontFamily() {
    const QString configured = QSettings(QString::fromLatin1(kOrg), QString::fromLatin1(kApp))
                                   .value("font_family")
                                   .toString()
                                   .trimmed();
    if (!configured.isEmpty()) {
        return configured;
    }
    const QFont system = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    return system.family().isEmpty() ? QStringLiteral("Monospace") : system.family();
}
