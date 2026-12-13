#include "finddialog.h"

#include "terminalwidget.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

FindDialog::FindDialog(QWidget *parent) : QWidget(parent) {
    setWindowFlags(Qt::Tool);
    setWindowTitle("Find");
    setAttribute(Qt::WA_StyledBackground, true);
    setObjectName("findDialog");

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(6);
    edit_ = new QLineEdit(this);
    edit_->setPlaceholderText("Find in terminal…");
    edit_->setClearButtonEnabled(true);
    edit_->setMinimumWidth(260);
    layout->addWidget(edit_);

    count_ = new QLabel("0", this);
    count_->setMinimumWidth(42);
    count_->setAlignment(Qt::AlignCenter);
    layout->addWidget(count_);

    auto *previous = new QPushButton("↑", this);
    previous->setToolTip("Previous match (Shift+Enter)");
    previous->setFixedWidth(28);
    layout->addWidget(previous);

    auto *next = new QPushButton("↓", this);
    next->setToolTip("Next match (Enter)");
    next->setFixedWidth(28);
    layout->addWidget(next);

    auto *close = new QPushButton("×", this);
    close->setToolTip("Close (Esc)");
    close->setFixedWidth(28);
    layout->addWidget(close);

    connect(edit_, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (view_) {
            view_->setSearch(text);
        }
        updateCount();
    });
    connect(edit_, &QLineEdit::returnPressed, this, [this]() { step(1); });
    connect(previous, &QPushButton::clicked, this, [this]() { step(-1); });
    connect(next, &QPushButton::clicked, this, [this]() { step(1); });
    connect(close, &QPushButton::clicked, this, &QWidget::hide);
    hide();
}

void FindDialog::openFor(TerminalWidget *view) {
    view_ = view;
    if (!view_) {
        return;
    }
    edit_->setText(view_->searchQuery());
    if (!edit_->hasFocus()) {
        edit_->setFocus();
        edit_->selectAll();
    }
    show();
    raise();
    activateWindow();
    updateCount();
}

void FindDialog::clearView() {
    view_ = nullptr;
    edit_->clear();
    hide();
}

void FindDialog::updateCount() {
    if (!view_) {
        count_->setText("0");
        return;
    }
    const int total = view_->searchMatches().size();
    const int index = view_->searchPosition();
    count_->setText(total == 0 ? "0" : QString("%1/%2").arg(index + 1).arg(total));
}

void FindDialog::step(int delta) {
    if (!view_) {
        return;
    }
    view_->searchStep(delta);
    updateCount();
}

void FindDialog::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        hide();
        return;
    }
    QWidget::keyPressEvent(event);
}
