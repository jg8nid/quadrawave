// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QAction>
#include <QEvent>
#include <QKeySequence>
#include <QObject>
#include <QWidget>

namespace qw {
class WindowVisibilityToggle final : public QObject {
public:
    WindowVisibilityToggle(QAction* action,QWidget* window,const QKeySequence& shortcut)
        :QObject(action),action_(action),window_(window) {
        action_->setCheckable(true);
        action_->setChecked(window_->isVisible());
        action_->setShortcut(shortcut);
        action_->setShortcutContext(Qt::ApplicationShortcut);
        window_->installEventFilter(this);
        connect(action_,&QAction::triggered,window_,[this](bool checked) {
            if(window_->isMinimized()) {
                window_->showNormal();action_->setChecked(true);
            } else if(checked)window_->show();
            else {window_->hide();return;}
            window_->raise();window_->activateWindow();
        });
    }
protected:
    bool eventFilter(QObject* watched,QEvent* event) override {
        if(watched==window_) {
            if(event->type()==QEvent::Show)action_->setChecked(true);
            else if(event->type()==QEvent::Close || (event->type()==QEvent::Hide && !window_->isMinimized()))action_->setChecked(false);
        }
        return QObject::eventFilter(watched,event);
    }
private:
    QAction* action_;
    QWidget* window_;
};
}
