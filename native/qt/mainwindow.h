/* Native Qt6 main window: tabs, split panes, settings and session restore. */
#ifndef DEEPTERMINAL_MAINWINDOW_H
#define DEEPTERMINAL_MAINWINDOW_H

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QMainWindow>
#include <QSet>
#include <QMenu>
#include <QString>
#include <QVector>

class Config;
class FindDialog;
class QAction;
class QCloseEvent;
class QLabel;
class QSplitter;
class QTabWidget;
class QToolButton;
class TerminalWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(Config *config,
                        const QString &shell_key = QString(),
                        const QString &command_override = QString(),
                        const QString &working_dir = QString(),
                        QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void newDefaultTab();
    void closeCurrentTab();
    void splitHorizontal();
    void splitVertical();
    void nextTab();
    void previousTab();
    void openSettings();
    void openAbout();
    void openFind();
    void toggleImmersive();
    void toggleBroadcast();
    void copySelection();
    void pasteClipboard();
    void copyAllOutput();
    void selectAll();
    void zoomIn();
    void zoomOut();
    void zoomReset();
    void updateStatus();
    void onTabChanged(int index, QTabWidget *tabs);

private:
    QTabWidget *makeTabWidget(bool primary = false);
    TerminalWidget *createTerminal(QTabWidget *pane, const QString &shell_key,
                                   const QString &working_dir = QString());
    TerminalWidget *newTab(const QString &shell_key, const QString &working_dir = QString(),
                           bool activate = true, QTabWidget *pane = nullptr);
    QTabWidget *activeTabs() const;
    TerminalWidget *activeView() const;
    void closeTab(int index, QTabWidget *tabs);
    void removePane(QTabWidget *pane);
    void splitView(Qt::Orientation orientation);
    void connectView(TerminalWidget *view);
    void updateTabText(TerminalWidget *view);
    void onActivity(TerminalWidget *view);
    void onInputWritten(TerminalWidget *view, const QByteArray &data);
    void buildActions();
    void buildMenus();
    void buildStatusBar();
    void applyTheme();
    void applySettings();
    void updateWindowTitle();
    QString sessionPath() const;
    void saveSession();
    bool restoreSession();
    QJsonObject serializeNode(QWidget *widget);
    QWidget *buildNode(const QJsonObject &node, bool primary);
    void collectPanes(QWidget *root);
    void clearPanes();
    void showTabContextMenu(const QPoint &position, QTabWidget *tabs);

    Config *config_;
    QString initial_shell_;
    QString initial_working_dir_;
    QString command_override_;
    QVector<QTabWidget *> panes_;
    QHash<TerminalWidget *, QTabWidget *> view_pane_;
    QHash<TerminalWidget *, QString> tab_base_;
    QSet<TerminalWidget *> dirty_;
    QSplitter *root_splitter_ = nullptr;
    QTabWidget *root_tabs_ = nullptr;
    QMenu *new_menu_ = nullptr;
    FindDialog *find_dialog_ = nullptr;
    QLabel *status_label_ = nullptr;
    QAction *broadcast_action_ = nullptr;
    QAction *immersive_action_ = nullptr;
    bool broadcast_ = false;
    bool immersive_ = false;
    QByteArray normal_geometry_;
};

#endif // DEEPTERMINAL_MAINWINDOW_H
