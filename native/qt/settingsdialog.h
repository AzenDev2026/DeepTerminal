/* Native Qt6 settings dialog (general / appearance / prompt). */
#ifndef DEEPTERMINAL_SETTINGSDIALOG_H
#define DEEPTERMINAL_SETTINGSDIALOG_H

#include <QDialog>

class Config;
class QCheckBox;
class QComboBox;
class QFontComboBox;
class QLineEdit;
class QSpinBox;

class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    explicit SettingsDialog(Config *config, QWidget *parent = nullptr);

private:
    void load();
    void save();
    void accept() override;

    Config *config_;
    QComboBox *shell_ = nullptr;
    QLineEdit *custom_shell_ = nullptr;
    QLineEdit *startup_ = nullptr;
    QLineEdit *working_dir_ = nullptr;
    QCheckBox *auto_clear_ = nullptr;
    QCheckBox *restore_session_ = nullptr;
    QCheckBox *copy_on_select_ = nullptr;
    QCheckBox *paste_guard_ = nullptr;

    QComboBox *theme_ = nullptr;
    QFontComboBox *font_ = nullptr;
    QSpinBox *font_size_ = nullptr;
    QSpinBox *scrollback_ = nullptr;
    QCheckBox *cursor_blink_ = nullptr;
    QCheckBox *auto_font_ = nullptr;

    QComboBox *prompt_style_ = nullptr;
    QLineEdit *prompt_symbol_ = nullptr;
    QLineEdit *prompt_format_ = nullptr;
    QCheckBox *prompt_user_host_ = nullptr;
    QComboBox *powerline_mode_ = nullptr;
};

#endif // DEEPTERMINAL_SETTINGSDIALOG_H
