/* QSettings-backed configuration and themes for the Qt6 frontend. */
#ifndef DEEPTERMINAL_QTCONFIG_H
#define DEEPTERMINAL_QTCONFIG_H

#include <QByteArray>
#include <QColor>
#include <QSettings>
#include <QString>
#include <array>
#include <memory>

struct Theme {
    QColor window_bg;
    QColor bg;
    QColor fg;
    QColor cursor;
    QColor cursor_text;
    QColor selection;
    QColor selection_text;
    QColor border;
    QColor tab_bg;
    QColor tab_active_bg;
    QColor tab_fg;
    QColor tab_active_fg;
    QColor accent;
    std::array<QColor, 16> palette;

    QColor ansi(int index) const;
};

class Config {
public:
    explicit Config(const QString &settings_path = QString());

    QString getStr(const QString &key) const;
    int getInt(const QString &key) const;
    bool getBool(const QString &key) const;
    void set(const QString &key, const QVariant &value);
    void sync();

    QString themeName() const;
    Theme theme() const;
    QString workingDir() const;
    QString customShell() const;

    QByteArray geometry() const;
    void saveGeometry(const QByteArray &geometry);

    QSettings &settings() { return *settings_; }
    QString filePath() const { return settings_->fileName(); }

    static QString defaultFontFamily();

private:
    std::unique_ptr<QSettings> settings_;
};

#endif // DEEPTERMINAL_QTCONFIG_H
