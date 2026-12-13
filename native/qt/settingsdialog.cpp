#include "settingsdialog.h"

#include "qtconfig.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(Config *config, QWidget *parent)
    : QDialog(parent), config_(config) {
    setWindowTitle("DeepTerminal Settings");
    resize(560, 480);

    auto *tabs = new QTabWidget(this);
    auto *general = new QWidget(tabs);
    auto *appearance = new QWidget(tabs);
    auto *prompt = new QWidget(tabs);
    tabs->addTab(general, "General");
    tabs->addTab(appearance, "Appearance");
    tabs->addTab(prompt, "Prompt");

    auto *general_form = new QFormLayout(general);
    shell_ = new QComboBox(general);
    shell_->addItem("PowerShell 7", "pwsh");
    shell_->addItem("Bash", "bash");
    shell_->addItem("Custom command", "custom");
    general_form->addRow("Default shell", shell_);

    custom_shell_ = new QLineEdit(general);
    custom_shell_->setPlaceholderText("fish -i");
    general_form->addRow("Custom command", custom_shell_);

    startup_ = new QLineEdit(general);
    startup_->setPlaceholderText("optional command typed into every new tab");
    general_form->addRow("Startup command", startup_);

    working_dir_ = new QLineEdit(general);
    working_dir_->setPlaceholderText("default: home directory");
    general_form->addRow("Start directory", working_dir_);

    auto_clear_ = new QCheckBox("Clear the screen when a shell starts", general);
    general_form->addRow(QString(), auto_clear_);
    restore_session_ = new QCheckBox("Restore tabs, splits and folders on start", general);
    general_form->addRow(QString(), restore_session_);
    copy_on_select_ = new QCheckBox("Copy selected text automatically", general);
    general_form->addRow(QString(), copy_on_select_);
    paste_guard_ = new QCheckBox("Ask before pasting several lines", general);
    general_form->addRow(QString(), paste_guard_);

    auto *appearance_form = new QFormLayout(appearance);
    theme_ = new QComboBox(appearance);
    theme_->addItem("Dark", "dark");
    theme_->addItem("Light", "light");
    theme_->addItem("Pure Black", "pureblack");
    appearance_form->addRow("Theme", theme_);

    font_ = new QFontComboBox(appearance);
    appearance_form->addRow("Terminal font", font_);

    font_size_ = new QSpinBox(appearance);
    font_size_->setRange(6, 32);
    appearance_form->addRow("Font size", font_size_);

    scrollback_ = new QSpinBox(appearance);
    scrollback_->setRange(500, 100000);
    scrollback_->setSingleStep(500);
    appearance_form->addRow("Scrollback lines", scrollback_);

    cursor_blink_ = new QCheckBox("Blinking cursor", appearance);
    appearance_form->addRow(QString(), cursor_blink_);
    auto_font_ = new QCheckBox("Scale the font with the window", appearance);
    appearance_form->addRow(QString(), auto_font_);

    auto *prompt_form = new QFormLayout(prompt);
    prompt_style_ = new QComboBox(prompt);
    prompt_style_->addItem("Arrow", "arrow");
    prompt_style_->addItem("Angled", "angled");
    prompt_style_->addItem("Minimal", "minimal");
    prompt_style_->addItem("Powerline", "powerline");
    prompt_style_->addItem("Whale", "whale");
    prompt_style_->addItem("Custom format", "custom");
    prompt_style_->addItem("Shell default", "none");
    prompt_form->addRow("Style", prompt_style_);

    prompt_symbol_ = new QLineEdit(prompt);
    prompt_symbol_->setPlaceholderText("preset symbol");
    prompt_form->addRow("Symbol", prompt_symbol_);

    prompt_format_ = new QLineEdit(prompt);
    prompt_format_->setPlaceholderText("DT ({path})::: ");
    prompt_form->addRow("Custom format", prompt_format_);

    prompt_user_host_ = new QCheckBox("Show username@host in the prompt", prompt);
    prompt_form->addRow(QString(), prompt_user_host_);

    powerline_mode_ = new QComboBox(prompt);
    powerline_mode_->addItem("User + path", "full");
    powerline_mode_->addItem("Path only", "path_only");
    powerline_mode_->addItem("User only", "user_only");
    prompt_form->addRow("Powerline content", powerline_mode_);

    auto *note = new QLabel(
        "<span style='color:#8a8a8a'>Powerline colours and the full prompt "
        "designer remain available in the legacy Python UI "
        "(<code>deepter.py --legacy</code>); this page edits the shared "
        "settings.</span>",
        prompt);
    note->setWordWrap(true);
    prompt_form->addRow(note);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    load();
}

void SettingsDialog::load() {
    int index = shell_->findData(config_->getStr("shell"));
    shell_->setCurrentIndex(index >= 0 ? index : 0);
    custom_shell_->setText(config_->getStr("custom_shell"));
    startup_->setText(config_->getStr("startup_cmd"));
    working_dir_->setText(config_->getStr("working_dir"));
    auto_clear_->setChecked(config_->getBool("auto_clear"));
    restore_session_->setChecked(config_->getBool("restore_session"));
    copy_on_select_->setChecked(config_->getBool("copy_on_select"));
    paste_guard_->setChecked(config_->getBool("paste_guard"));

    index = theme_->findData(config_->getStr("theme"));
    theme_->setCurrentIndex(index >= 0 ? index : 0);
    const QString family = config_->getStr("font_family").trimmed();
    font_->setCurrentFont(QFont(family.isEmpty() ? Config::defaultFontFamily() : family));
    font_size_->setValue(config_->getInt("font_size"));
    scrollback_->setValue(config_->getInt("scrollback"));
    cursor_blink_->setChecked(config_->getBool("cursor_blink"));
    auto_font_->setChecked(config_->getBool("auto_font"));

    index = prompt_style_->findData(config_->getStr("prompt_style"));
    prompt_style_->setCurrentIndex(index >= 0 ? index : 0);
    prompt_symbol_->setText(config_->getStr("prompt_symbol"));
    prompt_format_->setText(config_->getStr("prompt"));
    prompt_user_host_->setChecked(config_->getBool("prompt_user_host"));
    index = powerline_mode_->findData(config_->getStr("powerline_mode"));
    powerline_mode_->setCurrentIndex(index >= 0 ? index : 0);
}

void SettingsDialog::save() {
    config_->set("shell", shell_->currentData().toString());
    config_->set("custom_shell", custom_shell_->text().trimmed());
    config_->set("startup_cmd", startup_->text());
    config_->set("working_dir", working_dir_->text().trimmed());
    config_->set("auto_clear", auto_clear_->isChecked());
    config_->set("restore_session", restore_session_->isChecked());
    config_->set("copy_on_select", copy_on_select_->isChecked());
    config_->set("paste_guard", paste_guard_->isChecked());

    config_->set("theme", theme_->currentData().toString());
    config_->set("font_family", font_->currentFont().family());
    config_->set("font_size", font_size_->value());
    config_->set("scrollback", scrollback_->value());
    config_->set("cursor_blink", cursor_blink_->isChecked());
    config_->set("auto_font", auto_font_->isChecked());

    config_->set("prompt_style", prompt_style_->currentData().toString());
    config_->set("prompt_symbol", prompt_symbol_->text());
    config_->set("prompt", prompt_format_->text());
    config_->set("prompt_user_host", prompt_user_host_->isChecked());
    config_->set("powerline_mode", powerline_mode_->currentData().toString());
    config_->sync();
}

void SettingsDialog::accept() {
    save();
    QDialog::accept();
}
