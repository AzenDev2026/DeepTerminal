#include "mainwindow.h"

#include "apppaths.h"
#include "dtinfo.h"
#include "finddialog.h"
#include "qtconfig.h"
#include "settingsdialog.h"
#include "shellprofile.h"
#include "terminalwidget.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QInputDialog>
#include <QLineEdit>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSplitter>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>

#include <algorithm>

namespace {

const char *kAppName = "DeepTerminal";

} // namespace

MainWindow::MainWindow(Config *config, const QString &shell_key,
                       const QString &command_override, const QString &working_dir,
                       QWidget *parent)
    : QMainWindow(parent), config_(config), initial_shell_(shell_key),
      initial_working_dir_(working_dir), command_override_(command_override) {
    setWindowTitle(kAppName);
    setWindowIcon(QIcon(AppPaths::iconPath()));
    resize(1080, 700);
    if (!config_->geometry().isEmpty()) {
        restoreGeometry(config_->geometry());
    }
    if (!command_override_.trimmed().isEmpty()) {
        config_->set("custom_shell", command_override_);
    }

    buildActions();
    buildMenus();
    buildStatusBar();
    applyTheme();

    root_tabs_ = makeTabWidget(true);
    panes_.append(root_tabs_);
    root_splitter_ = new QSplitter(Qt::Horizontal, this);
    root_splitter_->setChildrenCollapsible(false);
    root_splitter_->setHandleWidth(2);
    root_splitter_->addWidget(root_tabs_);
    setCentralWidget(root_splitter_);

    find_dialog_ = new FindDialog(this);
    applyTheme();

    if (!restoreSession()) {
        if (!centralWidget()) {
            clearPanes();
        }
        if (panes_.isEmpty() || !centralWidget()) {
            clearPanes();
            root_tabs_ = makeTabWidget(true);
            panes_.append(root_tabs_);
            root_splitter_ = new QSplitter(Qt::Horizontal, this);
            root_splitter_->setChildrenCollapsible(false);
            root_splitter_->setHandleWidth(2);
            root_splitter_->addWidget(root_tabs_);
            setCentralWidget(root_splitter_);
        }
        QString shell = initial_shell_.trimmed().isEmpty() ? config_->getStr("shell") : initial_shell_;
        if (!newTab(shell, initial_working_dir_)) {
            if (shell != "bash") {
                newTab("bash");
            }
        }
    }
    updateStatus();
    updateWindowTitle();
}

MainWindow::~MainWindow() = default;

/* -- actions / menus --------------------------------------------------- */
void MainWindow::buildActions() {
    auto *new_tab = new QAction("New Tab", this);
    new_tab->setShortcut(QKeySequence("Ctrl+Shift+T"));
    connect(new_tab, &QAction::triggered, this, &MainWindow::newDefaultTab);
    addAction(new_tab);

    auto *close_tab = new QAction("Close Tab", this);
    close_tab->setShortcut(QKeySequence("Ctrl+W"));
    connect(close_tab, &QAction::triggered, this, &MainWindow::closeCurrentTab);
    addAction(close_tab);

    auto *split_h = new QAction("Split Left/Right", this);
    split_h->setShortcut(QKeySequence("Ctrl+Shift+E"));
    connect(split_h, &QAction::triggered, this, &MainWindow::splitHorizontal);
    addAction(split_h);

    auto *split_v = new QAction("Split Top/Bottom", this);
    split_v->setShortcut(QKeySequence("Ctrl+Shift+O"));
    connect(split_v, &QAction::triggered, this, &MainWindow::splitVertical);
    addAction(split_v);

    auto *next_tab = new QAction("Next Tab", this);
    next_tab->setShortcut(QKeySequence("Ctrl+Tab"));
    connect(next_tab, &QAction::triggered, this, &MainWindow::nextTab);
    addAction(next_tab);

    auto *previous_tab = new QAction("Previous Tab", this);
    previous_tab->setShortcut(QKeySequence("Ctrl+Shift+Tab"));
    connect(previous_tab, &QAction::triggered, this, &MainWindow::previousTab);
    addAction(previous_tab);

    auto *copy = new QAction("Copy", this);
    copy->setShortcut(QKeySequence("Ctrl+Shift+C"));
    connect(copy, &QAction::triggered, this, &MainWindow::copySelection);
    addAction(copy);

    auto *paste = new QAction("Paste", this);
    paste->setShortcut(QKeySequence("Ctrl+Shift+V"));
    connect(paste, &QAction::triggered, this, &MainWindow::pasteClipboard);
    addAction(paste);

    auto *copy_all = new QAction("Copy All Output", this);
    copy_all->setShortcut(QKeySequence("Ctrl+Shift+A"));
    connect(copy_all, &QAction::triggered, this, &MainWindow::copyAllOutput);
    addAction(copy_all);

    auto *select_all = new QAction("Select All", this);
    connect(select_all, &QAction::triggered, this, &MainWindow::selectAll);
    addAction(select_all);

    auto *find = new QAction("Find…", this);
    find->setShortcut(QKeySequence("Ctrl+Shift+F"));
    connect(find, &QAction::triggered, this, &MainWindow::openFind);
    addAction(find);

    auto *settings = new QAction("Settings…", this);
    settings->setShortcut(QKeySequence("Ctrl+,"));
    connect(settings, &QAction::triggered, this, &MainWindow::openSettings);
    addAction(settings);

    broadcast_action_ = new QAction("Broadcast Input", this);
    broadcast_action_->setCheckable(true);
    broadcast_action_->setShortcut(QKeySequence("Ctrl+Shift+I"));
    connect(broadcast_action_, &QAction::triggered, this, &MainWindow::toggleBroadcast);
    addAction(broadcast_action_);

    immersive_action_ = new QAction("Immersive Fullscreen", this);
    immersive_action_->setCheckable(true);
    immersive_action_->setShortcut(QKeySequence("F11"));
    connect(immersive_action_, &QAction::triggered, this, &MainWindow::toggleImmersive);
    addAction(immersive_action_);

    auto *zoom_in = new QAction("Zoom In", this);
    zoom_in->setShortcut(QKeySequence("Ctrl+="));
    connect(zoom_in, &QAction::triggered, this, &MainWindow::zoomIn);
    addAction(zoom_in);

    auto *zoom_out = new QAction("Zoom Out", this);
    zoom_out->setShortcut(QKeySequence("Ctrl+-"));
    connect(zoom_out, &QAction::triggered, this, &MainWindow::zoomOut);
    addAction(zoom_out);

    auto *zoom_reset = new QAction("Reset Zoom", this);
    zoom_reset->setShortcut(QKeySequence("Ctrl+0"));
    connect(zoom_reset, &QAction::triggered, this, &MainWindow::zoomReset);
    addAction(zoom_reset);

    auto *about = new QAction("About DeepTerminal", this);
    connect(about, &QAction::triggered, this, &MainWindow::openAbout);
    addAction(about);

    auto *quit = new QAction("Quit", this);
    quit->setShortcut(QKeySequence("Ctrl+Q"));
    connect(quit, &QAction::triggered, this, &QWidget::close);
    addAction(quit);
}

void MainWindow::buildMenus() {
    QMenu *file = menuBar()->addMenu("&File");
    file->addAction("New Tab", QKeySequence("Ctrl+Shift+T"), this, &MainWindow::newDefaultTab);
    file->addAction("Close Tab", QKeySequence("Ctrl+W"), this, &MainWindow::closeCurrentTab);
    file->addSeparator();
    file->addAction("Quit", QKeySequence("Ctrl+Q"), this, &QWidget::close);

    new_menu_ = new QMenu("New Tab", this);
    new_menu_->addAction("PowerShell 7", this, [this]() { newTab("pwsh"); });
    new_menu_->addAction("Bash", this, [this]() { newTab("bash"); });
    new_menu_->addAction("Custom command", this, [this]() { newTab("custom"); });

    QMenu *edit = menuBar()->addMenu("&Edit");
    edit->addAction("Copy", QKeySequence("Ctrl+Shift+C"), this, &MainWindow::copySelection);
    edit->addAction("Paste", QKeySequence("Ctrl+Shift+V"), this, &MainWindow::pasteClipboard);
    edit->addAction("Copy All Output", QKeySequence("Ctrl+Shift+A"), this, &MainWindow::copyAllOutput);
    edit->addAction("Select All", this, &MainWindow::selectAll);
    edit->addSeparator();
    edit->addAction("Find…", QKeySequence("Ctrl+Shift+F"), this, &MainWindow::openFind);

    QMenu *view = menuBar()->addMenu("&View");
    view->addAction("Split Left/Right", QKeySequence("Ctrl+Shift+E"), this, &MainWindow::splitHorizontal);
    view->addAction("Split Top/Bottom", QKeySequence("Ctrl+Shift+O"), this, &MainWindow::splitVertical);
    view->addSeparator();
    view->addAction("Zoom In", QKeySequence("Ctrl+="), this, &MainWindow::zoomIn);
    view->addAction("Zoom Out", QKeySequence("Ctrl+-"), this, &MainWindow::zoomOut);
    view->addAction("Reset Zoom", QKeySequence("Ctrl+0"), this, &MainWindow::zoomReset);
    view->addSeparator();
    view->addAction(broadcast_action_);
    view->addAction(immersive_action_);

    QMenu *help = menuBar()->addMenu("&Help");
    help->addAction("About DeepTerminal", this, &MainWindow::openAbout);
}

void MainWindow::buildStatusBar() {
    status_label_ = new QLabel(this);
    status_label_->setContentsMargins(8, 0, 8, 0);
    statusBar()->addWidget(status_label_, 1);
}

/* -- panes / tabs ------------------------------------------------------ */
QTabWidget *MainWindow::makeTabWidget(bool primary) {
    auto *tabs = new QTabWidget(this);
    tabs->setTabsClosable(true);
    tabs->setMovable(true);
    tabs->setDocumentMode(true);
    tabs->setUsesScrollButtons(true);
    tabs->tabBar()->setElideMode(Qt::ElideMiddle);
    tabs->tabBar()->installEventFilter(this);
    tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    tabs->setObjectName("terminalPane");

    connect(tabs, &QTabWidget::tabCloseRequested, this,
            [this, tabs](int index) { closeTab(index, tabs); });
    connect(tabs, &QTabWidget::currentChanged, this,
            [this, tabs](int index) { onTabChanged(index, tabs); });
    connect(tabs->tabBar(), &QTabBar::customContextMenuRequested, this,
            [this, tabs](const QPoint &position) { showTabContextMenu(position, tabs); });

    if (primary) {
        auto *settings = new QToolButton(tabs);
        settings->setText("⚙");
        settings->setToolTip("Settings (Ctrl+,)");
        settings->setCursor(Qt::PointingHandCursor);
        connect(settings, &QToolButton::clicked, this, &MainWindow::openSettings);
        tabs->setCornerWidget(settings, Qt::TopLeftCorner);

        auto *add = new QToolButton(tabs);
        add->setText("＋");
        add->setToolTip("New tab (Ctrl+Shift+T)");
        add->setCursor(Qt::PointingHandCursor);
        add->setPopupMode(QToolButton::InstantPopup);
        add->setMenu(new_menu_);
        tabs->setCornerWidget(add, Qt::TopRightCorner);
    }
    return tabs;
}

TerminalWidget *MainWindow::createTerminal(QTabWidget *pane, const QString &shell_key,
                                           const QString &working_dir) {
    if (!pane) {
        return nullptr;
    }
    ShellProfile profile = ShellProfile::resolve(*config_, shell_key, command_override_);
    if (!profile.isValid()) {
        statusBar()->showMessage(profile.error, 8000);
        return nullptr;
    }
    auto *view = new TerminalWidget(config_, profile, working_dir, pane);
    view_pane_.insert(view, pane);
    tab_base_.insert(view, profile.label);
    const int index = pane->addTab(view, profile.label);
    pane->setTabToolTip(index, profile.label + " — " + profile.argv.join(' '));
    connectView(view);
    if (pane->currentWidget() != view) {
        pane->setCurrentWidget(view);
    }
    view->setFocus();
    pane->setCurrentIndex(index);
    updateStatus();
    return view;
}

void MainWindow::connectView(TerminalWidget *view) {
    connect(view, &TerminalWidget::titleChanged, this, [this, view](const QString &title) {
        const QString text = title.trimmed().isEmpty() ? view->shellLabel() : title.trimmed();
        tab_base_[view] = text;
        updateTabText(view);
        if (view == activeView()) {
            updateWindowTitle();
        }
    });
    connect(view, &TerminalWidget::activity, this, [this, view]() { onActivity(view); });
    connect(view, &TerminalWidget::inputWritten, this,
            [this, view](const QByteArray &data) { onInputWritten(view, data); });
    connect(view, &TerminalWidget::sizeChanged, this, &MainWindow::updateStatus);
    connect(view, &TerminalWidget::processExited, this, &MainWindow::updateStatus);
    connect(view, &TerminalWidget::findRequested, this, [this, view]() {
        if (find_dialog_) {
            find_dialog_->openFor(view);
        }
    });
    connect(view, &TerminalWidget::restartRequested, view, &TerminalWidget::restart);
}

TerminalWidget *MainWindow::newTab(const QString &shell_key, const QString &working_dir,
                                   bool activate, QTabWidget *pane) {
    QTabWidget *target = pane ? pane : activeTabs();
    if (!target) {
        return nullptr;
    }
    if (!panes_.contains(target)) {
        panes_.append(target);
    }
    TerminalWidget *view = createTerminal(target, shell_key, working_dir);
    if (!view) {
        return nullptr;
    }
    if (activate) {
        target->setCurrentWidget(view);
        view->setFocus();
    }
    updateStatus();
    return view;
}

QTabWidget *MainWindow::activeTabs() const {
    QWidget *widget = QApplication::focusWidget();
    while (widget) {
        if (auto *view = qobject_cast<TerminalWidget *>(widget)) {
            auto found = view_pane_.constFind(view);
            if (found != view_pane_.constEnd() && panes_.contains(found.value())) {
                return found.value();
            }
        }
        widget = widget->parentWidget();
    }
    for (QTabWidget *pane : panes_) {
        if (pane && pane->count() > 0) {
            return pane;
        }
    }
    return root_tabs_;
}

TerminalWidget *MainWindow::activeView() const {
    QTabWidget *tabs = activeTabs();
    return tabs ? qobject_cast<TerminalWidget *>(tabs->currentWidget()) : nullptr;
}

void MainWindow::closeTab(int index, QTabWidget *tabs) {
    if (!tabs || index < 0 || index >= tabs->count()) {
        return;
    }
    auto *view = qobject_cast<TerminalWidget *>(tabs->widget(index));
    if (view) {
        if (find_dialog_ && find_dialog_->currentView() == view) {
            find_dialog_->clearView();
        }
        view->shutdown();
        view_pane_.remove(view);
        tab_base_.remove(view);
        dirty_.remove(view);
    }
    tabs->removeTab(index);
    if (view) {
        view->deleteLater();
    }
    if (tabs->count() == 0) {
        removePane(tabs);
    }
    if (panes_.isEmpty()) {
        close();
    }
    updateStatus();
    updateWindowTitle();
}

void MainWindow::removePane(QTabWidget *pane) {
    panes_.removeAll(pane);
    QSplitter *split = qobject_cast<QSplitter *>(pane->parentWidget());
    pane->setParent(nullptr);
    pane->deleteLater();
    if (!split) {
        if (panes_.isEmpty()) {
            root_tabs_ = nullptr;
        }
        return;
    }
    if (split->count() == 1) {
        QWidget *lone = split->widget(0);
        if (split == root_splitter_ || split->parentWidget() == this) {
            root_splitter_ = nullptr;
            lone->setParent(nullptr);
            setCentralWidget(lone);
        } else if (auto *parent_split = qobject_cast<QSplitter *>(split->parentWidget())) {
            const int index = parent_split->indexOf(split);
            lone->setParent(nullptr);
            parent_split->insertWidget(index, lone);
            split->deleteLater();
        }
    }
    if (root_tabs_ == pane) {
        root_tabs_ = panes_.isEmpty() ? nullptr : panes_.first();
    }
}

void MainWindow::splitView(Qt::Orientation orientation) {
    QTabWidget *target = activeTabs();
    if (!target) {
        return;
    }
    auto *pane = makeTabWidget(false);
    panes_.append(pane);
    if (!newTab(config_->getStr("shell"), QString(), true, pane)) {
        if (!newTab("bash", QString(), true, pane)) {
            panes_.removeAll(pane);
            pane->deleteLater();
            return;
        }
    }

    auto *container = qobject_cast<QSplitter *>(target->parentWidget());
    if (!container) {
        auto *split = new QSplitter(orientation, this);
        split->setChildrenCollapsible(false);
        split->setHandleWidth(2);
        QWidget *central = takeCentralWidget();
        if (central) {
            split->addWidget(central);
        } else {
            split->addWidget(target);
        }
        split->addWidget(pane);
        setCentralWidget(split);
        if (root_splitter_ == nullptr) {
            root_splitter_ = split;
        }
    } else if (container->count() == 1) {
        container->setOrientation(orientation);
        container->addWidget(pane);
    } else if (container->orientation() == orientation) {
        container->addWidget(pane);
    } else {
        auto *nested = new QSplitter(orientation, container);
        nested->setChildrenCollapsible(false);
        nested->setHandleWidth(2);
        const int index = container->indexOf(target);
        container->replaceWidget(index, nested);
        nested->addWidget(target);
        nested->addWidget(pane);
    }
    updateStatus();
}

void MainWindow::newDefaultTab() {
    newTab(config_->getStr("shell"));
}

void MainWindow::closeCurrentTab() {
    QTabWidget *tabs = activeTabs();
    if (tabs) {
        closeTab(tabs->currentIndex(), tabs);
    }
}

void MainWindow::nextTab() {
    QTabWidget *tabs = activeTabs();
    if (tabs && tabs->count() > 1) {
        tabs->setCurrentIndex((tabs->currentIndex() + 1) % tabs->count());
    }
}

void MainWindow::previousTab() {
    QTabWidget *tabs = activeTabs();
    if (tabs && tabs->count() > 1) {
        tabs->setCurrentIndex((tabs->currentIndex() - 1 + tabs->count()) % tabs->count());
    }
}

void MainWindow::splitHorizontal() {
    splitView(Qt::Horizontal);
}

void MainWindow::splitVertical() {
    splitView(Qt::Vertical);
}

/* -- tab labels / activity --------------------------------------------- */
void MainWindow::updateTabText(TerminalWidget *view) {
    QTabWidget *tabs = view_pane_.value(view);
    if (!tabs) {
        return;
    }
    const int index = tabs->indexOf(view);
    if (index < 0) {
        return;
    }
    const QString base = tab_base_.value(view, view->shellLabel());
    tabs->setTabText(index, (dirty_.contains(view) ? "● " : "") + base);
}

void MainWindow::onActivity(TerminalWidget *view) {
    QTabWidget *tabs = view_pane_.value(view);
    if (!tabs || tabs->currentWidget() == view || dirty_.contains(view)) {
        return;
    }
    dirty_.insert(view);
    updateTabText(view);
}

void MainWindow::onInputWritten(TerminalWidget *view, const QByteArray &data) {
    if (!broadcast_ || data.isEmpty()) {
        return;
    }
    for (TerminalWidget *other : view_pane_.keys()) {
        if (other != view) {
            other->sendRaw(data);
        }
    }
}

void MainWindow::onTabChanged(int index, QTabWidget *tabs) {
    Q_UNUSED(index);
    if (!tabs) {
        return;
    }
    auto *view = qobject_cast<TerminalWidget *>(tabs->currentWidget());
    if (view && dirty_.contains(view)) {
        dirty_.remove(view);
        updateTabText(view);
    }
    if (view) {
        view->setFocus();
    }
    updateWindowTitle();
    updateStatus();
}

/* -- settings / about -------------------------------------------------- */
void MainWindow::openSettings() {
    SettingsDialog dialog(config_, this);
    if (dialog.exec() == QDialog::Accepted) {
        applySettings();
    }
}

void MainWindow::applySettings() {
    applyTheme();
    for (TerminalWidget *view : view_pane_.keys()) {
        view->applySettings();
    }
    updateStatus();
}

void MainWindow::openAbout() {
    QMessageBox::about(this, "About DeepTerminal", DtInfo::aboutText(config_->theme()));
}

void MainWindow::openFind() {
    if (find_dialog_) {
        find_dialog_->openFor(activeView());
        find_dialog_->move(width() - find_dialog_->width() - 36, 64);
    }
}

void MainWindow::toggleBroadcast() {
    broadcast_ = !broadcast_;
    if (broadcast_action_) {
        broadcast_action_->setChecked(broadcast_);
    }
    statusBar()->showMessage(broadcast_ ? "Broadcast input ON — every pane receives what you type"
                                       : "Broadcast input OFF", 4000);
    updateStatus();
}

void MainWindow::toggleImmersive() {
    immersive_ = !immersive_;
    if (immersive_action_) {
        immersive_action_->setChecked(immersive_);
    }
    if (immersive_) {
        normal_geometry_ = saveGeometry();
        showFullScreen();
        menuBar()->hide();
        statusBar()->hide();
        for (QTabWidget *pane : panes_) {
            pane->tabBar()->hide();
        }
    } else {
        showNormal();
        if (!normal_geometry_.isEmpty()) {
            restoreGeometry(normal_geometry_);
        }
        menuBar()->show();
        statusBar()->show();
        for (QTabWidget *pane : panes_) {
            pane->tabBar()->show();
        }
    }
}

void MainWindow::copySelection() {
    if (TerminalWidget *view = activeView()) {
        view->copySelection();
    }
}

void MainWindow::pasteClipboard() {
    if (TerminalWidget *view = activeView()) {
        view->pasteClipboard();
    }
}

void MainWindow::copyAllOutput() {
    if (TerminalWidget *view = activeView()) {
        const int lines = view->copyAllOutput();
        statusBar()->showMessage(QString("Copied %1 lines to clipboard").arg(lines), 3500);
    }
}

void MainWindow::selectAll() {
    if (TerminalWidget *view = activeView()) {
        view->selectAll();
    }
}

void MainWindow::zoomIn() {
    if (TerminalWidget *view = activeView()) {
        view->zoom(1);
    }
}

void MainWindow::zoomOut() {
    if (TerminalWidget *view = activeView()) {
        view->zoom(-1);
    }
}

void MainWindow::zoomReset() {
    if (TerminalWidget *view = activeView()) {
        view->zoom(0);
    }
}

/* -- theme ------------------------------------------------------------- */
void MainWindow::applyTheme() {
    const Theme theme = config_->theme();
    const QString style = QString(
        "QMainWindow, QDialog, QMessageBox { background: %1; color: %2; }"
        "QWidget#terminalPane { background: %1; }"
        "QTabWidget::pane { border: 0; background: %3; }"
        "QTabBar::tab { background: %4; color: %5; padding: 7px 14px; border: 0; }"
        "QTabBar::tab:selected { background: %3; color: %6; border-bottom: 2px solid %7; }"
        "QTabBar::tab:hover { color: %6; }"
        "QToolButton { background: transparent; color: %5; border: 0; padding: 4px 8px; font-size: 15px; }"
        "QToolButton:hover { color: %6; }"
        "QStatusBar { background: %4; color: %5; }"
        "QMenuBar { background: %4; color: %5; }"
        "QMenuBar::item:selected { background: %3; color: %6; }"
        "QMenu { background: %3; color: %2; border: 1px solid %8; }"
        "QMenu::item:selected { background: %7; color: #ffffff; }"
        "QLineEdit, QComboBox, QSpinBox, QFontComboBox { background: %3; color: %2; "
        "border: 1px solid %8; border-radius: 4px; padding: 4px 6px; }"
        "QPushButton { background: %7; color: #ffffff; border: 0; border-radius: 4px; padding: 5px 14px; }"
        "QPushButton:hover { background: %9; }"
        "QCheckBox { color: %2; }"
        "QTabWidget::tab-bar { alignment: left; }")
        .arg(theme.window_bg.name(), theme.fg.name(), theme.bg.name(), theme.tab_bg.name(),
             theme.tab_fg.name(), theme.tab_active_fg.name(), theme.accent.name(),
             theme.border.name(), theme.accent.lighter(115).name());
    setStyleSheet(style);
    if (find_dialog_) {
        find_dialog_->setStyleSheet(
            QString("QWidget#findDialog { background: %1; border: 1px solid %2; border-radius: 6px; }")
                .arg(theme.tab_bg.name(), theme.border.name()));
    }
}

void MainWindow::updateStatus() {
    if (!status_label_) {
        return;
    }
    int sessions = 0;
    for (QTabWidget *pane : panes_) {
        sessions += pane ? pane->count() : 0;
    }
    TerminalWidget *view = activeView();
    QString text = QString("%1 session%2").arg(sessions).arg(sessions == 1 ? "" : "s");
    if (view) {
        text += " · " + view->shellLabel();
        text += QString(" · %1x%2").arg(view->columns()).arg(view->rows());
    }
    if (broadcast_) {
        text += " · ⇄ broadcast";
    }
    status_label_->setText(text);
}

void MainWindow::updateWindowTitle() {
    TerminalWidget *view = activeView();
    if (view && !view->title().trimmed().isEmpty()) {
        setWindowTitle(view->title().trimmed() + " — " + QString::fromLatin1(kAppName));
    } else {
        setWindowTitle(QString::fromLatin1(kAppName));
    }
}

/* -- session ----------------------------------------------------------- */
QString MainWindow::sessionPath() const {
    return QFileInfo(config_->filePath()).absolutePath() + "/session.json";
}

QJsonObject MainWindow::serializeNode(QWidget *widget) {
    if (auto *tabs = qobject_cast<QTabWidget *>(widget)) {
        QJsonObject node;
        node.insert("type", "pane");
        node.insert("current", tabs->currentIndex());
        QJsonArray children;
        for (int index = 0; index < tabs->count(); ++index) {
            auto *view = qobject_cast<TerminalWidget *>(tabs->widget(index));
            if (!view) {
                continue;
            }
            QJsonObject tab;
            tab.insert("shell", view->shellKey());
            tab.insert("cwd", view->currentDirectory());
            tab.insert("title", tabs->tabText(index));
            children.append(tab);
        }
        node.insert("tabs", children);
        return node;
    }
    if (auto *split = qobject_cast<QSplitter *>(widget)) {
        QJsonObject node;
        node.insert("type", "split");
        node.insert("orientation", split->orientation() == Qt::Horizontal ? "h" : "v");
        QJsonArray sizes;
        for (int value : split->sizes()) {
            sizes.append(value);
        }
        node.insert("sizes", sizes);
        QJsonArray children;
        for (int index = 0; index < split->count(); ++index) {
            children.append(serializeNode(split->widget(index)));
        }
        node.insert("items", children);
        return node;
    }
    return {};
}

void MainWindow::saveSession() {
    if (!config_->getBool("restore_session")) {
        QFile::remove(sessionPath());
        return;
    }
    QWidget *central = centralWidget();
    if (!central) {
        return;
    }
    QJsonObject root;
    root.insert("version", 3);
    root.insert("tree", serializeNode(central));
    QFile file(sessionPath());
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    }
}

void MainWindow::collectPanes(QWidget *root) {
    if (!root) {
        return;
    }
    if (auto *tabs = qobject_cast<QTabWidget *>(root)) {
        if (!panes_.contains(tabs)) {
            panes_.append(tabs);
        }
        for (int index = 0; index < tabs->count(); ++index) {
            if (auto *view = qobject_cast<TerminalWidget *>(tabs->widget(index))) {
                view_pane_.insert(view, tabs);
                tab_base_.insert(view, tabs->tabText(index));
            }
        }
        return;
    }
    if (auto *split = qobject_cast<QSplitter *>(root)) {
        for (int index = 0; index < split->count(); ++index) {
            collectPanes(split->widget(index));
        }
    }
}

QWidget *MainWindow::buildNode(const QJsonObject &node, bool primary) {
    const QString type = node.value("type").toString();
    if (type == "pane" || type == "tabs") {
        auto *tabs = makeTabWidget(primary);
        const QJsonArray children = node.value("tabs").toArray();
        for (const QJsonValue &value : children) {
            const QJsonObject tab = value.toObject();
            const QString shell = tab.value("shell").toString();
            const QString cwd = tab.value("cwd").toString();
            if (!createTerminal(tabs, shell, cwd)) {
                continue;
            }
        }
        if (tabs->count() == 0) {
            tabs->deleteLater();
            return nullptr;
        }
        tabs->setCurrentIndex(std::clamp(node.value("current").toInt(0), 0, tabs->count() - 1));
        return tabs;
    }
    if (type == "split") {
        Qt::Orientation orientation = Qt::Horizontal;
        const QJsonValue orientation_value = node.value("orientation");
        if (orientation_value.isString()) {
            orientation = orientation_value.toString() == "v" ? Qt::Vertical : Qt::Horizontal;
        } else if (orientation_value.isDouble()) {
            orientation = Qt::Orientation(orientation_value.toInt());
        }
        auto *split = new QSplitter(orientation, this);
        split->setChildrenCollapsible(false);
        split->setHandleWidth(2);
        QJsonArray children = node.value("items").toArray();
        if (children.isEmpty()) {
            children = node.value("children").toArray();
        }
        for (int index = 0; index < children.size(); ++index) {
            QWidget *child = buildNode(children[index].toObject(), primary && index == 0);
            if (child) {
                split->addWidget(child);
            }
        }
        const QJsonArray sizes = node.value("sizes").toArray();
        QList<int> size_values;
        for (const QJsonValue &value : sizes) {
            size_values.append(value.toInt());
        }
        if (size_values.size() == split->count()) {
            split->setSizes(size_values);
        }
        if (split->count() == 0) {
            split->deleteLater();
            return nullptr;
        }
        return split;
    }
    return nullptr;
}

bool MainWindow::restoreSession() {
    if (!config_->getBool("restore_session")) {
        return false;
    }
    QFile file(sessionPath());
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) {
        return false;
    }
    const QJsonObject tree = document.object().value("tree").toObject();
    if (tree.isEmpty()) {
        return false;
    }
    clearPanes();
    QWidget *built = buildNode(tree, true);
    if (!built) {
        return false;
    }
    setCentralWidget(built);
    panes_.clear();
    view_pane_.clear();
    tab_base_.clear();
    collectPanes(built);
    root_tabs_ = panes_.isEmpty() ? nullptr : panes_.first();
    root_splitter_ = qobject_cast<QSplitter *>(built);
    return !panes_.isEmpty();
}

void MainWindow::clearPanes() {
    for (TerminalWidget *view : view_pane_.keys()) {
        view->shutdown();
    }
    view_pane_.clear();
    tab_base_.clear();
    dirty_.clear();
    panes_.clear();
    QWidget *central = takeCentralWidget();
    if (central) {
        central->deleteLater();
    }
    root_splitter_ = nullptr;
    root_tabs_ = nullptr;
}

/* -- context menu / events --------------------------------------------- */
void MainWindow::showTabContextMenu(const QPoint &position, QTabWidget *tabs) {
    const int index = tabs ? tabs->tabBar()->tabAt(position) : -1;
    if (index < 0) {
        return;
    }
    auto *view = qobject_cast<TerminalWidget *>(tabs->widget(index));
    QMenu menu(this);
    QAction *rename = menu.addAction("Rename Tab…");
    QAction *restart = menu.addAction("Restart Shell");
    menu.addSeparator();
    QAction *close = menu.addAction("Close Tab");
    QAction *chosen = menu.exec(tabs->tabBar()->mapToGlobal(position));
    if (chosen == close) {
        closeTab(index, tabs);
    } else if (chosen == restart && view) {
        view->restart();
    } else if (chosen == rename && view) {
        bool ok = false;
        const QString text = QInputDialog::getText(this, "Rename Tab", "Tab name:",
                                                   QLineEdit::Normal, tabs->tabText(index), &ok);
        if (ok && !text.trimmed().isEmpty()) {
            tab_base_[view] = text.trimmed();
            updateTabText(view);
        }
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
    auto *bar = qobject_cast<QTabBar *>(watched);
    if (bar) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::MiddleButton) {
                const int index = bar->tabAt(mouse->position().toPoint());
                for (QTabWidget *pane : panes_) {
                    if (pane->tabBar() == bar) {
                        closeTab(index, pane);
                        return true;
                    }
                }
            }
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            const int index = bar->tabAt(mouse->position().toPoint());
            for (QTabWidget *pane : panes_) {
                if (pane->tabBar() == bar) {
                    auto *view = qobject_cast<TerminalWidget *>(pane->widget(index));
                    if (view) {
                        bool ok = false;
                        const QString text = QInputDialog::getText(
                            this, "Rename Tab", "Tab name:", QLineEdit::Normal,
                            pane->tabText(index), &ok);
                        if (ok && !text.trimmed().isEmpty()) {
                            tab_base_[view] = text.trimmed();
                            updateTabText(view);
                        }
                    }
                    return true;
                }
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (immersive_) {
        toggleImmersive();
    }
    if (find_dialog_) {
        find_dialog_->close();
        find_dialog_ = nullptr;
    }
    config_->saveGeometry(saveGeometry());
    saveSession();
    for (TerminalWidget *view : view_pane_.keys()) {
        view->shutdown();
    }
    config_->sync();
    QMainWindow::closeEvent(event);
}
