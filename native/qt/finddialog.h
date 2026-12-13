/* Small non-modal find bar for the Qt6 terminal. */
#ifndef DEEPTERMINAL_FINDDIALOG_H
#define DEEPTERMINAL_FINDDIALOG_H

#include <QWidget>

class QLineEdit;
class QKeyEvent;
class QLabel;
class TerminalWidget;

class FindDialog : public QWidget {
    Q_OBJECT

public:
    explicit FindDialog(QWidget *parent = nullptr);
    void openFor(TerminalWidget *view);
    void clearView();
    TerminalWidget *currentView() const { return view_; }

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    void updateCount();
    void step(int delta);

    TerminalWidget *view_ = nullptr;
    QLineEdit *edit_ = nullptr;
    QLabel *count_ = nullptr;
};

#endif // DEEPTERMINAL_FINDDIALOG_H
