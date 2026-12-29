// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "frequency_edit.hpp"
#include "spectrum_widget.hpp"
#include "window_visibility_toggle.hpp"
#include "wrapping_button.hpp"
#include <QAction>
#include <QComboBox>
#include <QDialog>
#include <QKeySequence>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <cmath>
#include <utility>

namespace qw {
void MainWindow::setupBookmarks(QMenu* bookmarksMenu) {
    bookmarkWindow_=new QDialog(this);
    bookmarkWindow_->setObjectName(QStringLiteral("bookmarkWindow"));
    bookmarkWindow_->setWindowTitle(tr("Bookmarks"));
    bookmarkWindow_->resize(480,400);
    auto* bookmarkLayout=new QVBoxLayout(bookmarkWindow_);
    bookmarkList_=new QTreeWidget(bookmarkWindow_);bookmarkList_->setObjectName(QStringLiteral("bookmarkList"));
    configureBookmarkColumns(bookmarkList_,tr("Name"),tr("Frequency (Hz)"));
    bookmarkLayout->addWidget(bookmarkList_);
    editBookmarkButton_=new WrappingButton(tr("Edit selected bookmark…"),bookmarkWindow_);editBookmarkButton_->setObjectName(QStringLiteral("editSelectedBookmark"));bookmarkLayout->addWidget(editBookmarkButton_);
    connect(editBookmarkButton_,&QPushButton::clicked,this,[this]{auto* item=bookmarkList_->currentItem();if(item && item->parent())editBookmark(item->data(0,Qt::UserRole).toInt());});
    connect(bookmarkList_,&QTreeWidget::currentItemChanged,this,[this]{if(worker_)refreshControls();});
    bookmarkList_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(bookmarkList_,&QWidget::customContextMenuRequested,this,[this](const QPoint& pos){auto* item=bookmarkList_->itemAt(pos);if(!item||!item->parent()||busy_)return;const int index=item->data(0,Qt::UserRole).toInt();QMenu menu(bookmarkList_);auto* edit=menu.addAction(tr("Edit bookmark…"));auto* remove=menu.addAction(tr("Delete bookmark…"));auto* chosen=menu.exec(bookmarkList_->viewport()->mapToGlobal(pos));if(chosen==edit)editBookmark(index);else if(chosen==remove)deleteBookmark(index);});
    auto* showBookmarks=bookmarksMenu->addAction(tr("Bookmark list"));
    showBookmarks->setObjectName(QStringLiteral("showBookmarkList"));
    new WindowVisibilityToggle(showBookmarks,bookmarkWindow_,QKeySequence(QStringLiteral("Ctrl+B")));
    auto* showSpectrumBookmarks=bookmarksMenu->addAction(tr("Show bookmarks on spectrum"));
    showSpectrumBookmarks->setObjectName(QStringLiteral("showSpectrumBookmarks"));showSpectrumBookmarks->setCheckable(true);
    showSpectrumBookmarks->setChecked(QSettings().value(QStringLiteral("bookmarks/spectrumVisible"),true).toBool());
    spectrumWidget_->setBookmarksVisible(showSpectrumBookmarks->isChecked());
    connect(showSpectrumBookmarks,&QAction::toggled,this,[this](bool visible){spectrumWidget_->setBookmarksVisible(visible);QSettings().setValue(QStringLiteral("bookmarks/spectrumVisible"),visible);});
    connect(spectrumWidget_,&SpectrumWidget::bookmarkSelected,this,[this](int index){const auto store=loadBookmarks();if(index>=0 && index<store.entries.size() && !busy_ && opened_)recallBookmark(store.entries[index]);});
    connect(bookmarkList_,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem* item,int){
        if(!item || !item->parent() || busy_ || !opened_) return;
        const int index=item->data(0,Qt::UserRole).toInt();const auto store=loadBookmarks();
        if(index>=0 && index<store.entries.size()) recallBookmark(store.entries[index]);
    });
    refreshBookmarkList();
}

void MainWindow::addCurrentBookmark() {
    if(busy_ || !tuningState_ || !tuningState_->receiveHz) return;
    Bookmark current;current.frequency=std::llround(*tuningState_->receiveHz);
    current.mode=configuredMode_;current.bandwidth=amBandwidth_->currentData().toInt();
    current.sideband=ecssSideband_->currentData().toInt();current.deemphasis=fmDeemphasis_->currentData().toInt();
    current.agc=dspAgc_->currentData().toInt();current.squelch=squelch_->value();
    current.ssbLowCut=ssbLowCut_->value();
    current.cwPitch=cwPitch_->value();
    current.name=QString::number(current.frequency)+QStringLiteral(" Hz");
    auto store=loadBookmarks();
    if(auto item=addBookmarkDialog(this,current,store.categories)) {
        store.entries.append(*item);
        if(!saveBookmarks(store)) QMessageBox::warning(this,tr("Bookmarks"),tr("Could not save bookmarks."));
        else refreshBookmarkList();
    }
}
void MainWindow::manageBookmarks() {
    if(busy_) return;
    auto store=loadBookmarks();
    const auto item=manageBookmarksDialog(this,store);
    refreshBookmarkList();
    if(item) recallBookmark(*item);
}
void MainWindow::editBookmark(int index) {
    if(busy_)return;
    auto store=loadBookmarks();if(index<0 || index>=store.entries.size())return;
    const auto original=store.entries[index];
    const auto changed=addBookmarkDialog(this,original,store.categories);if(!changed)return;
    auto latest=loadBookmarks();
    if(index>=latest.entries.size() || !(latest.entries[index]==original)) {
        QMessageBox::warning(this,tr("Bookmarks"),tr("The bookmark changed while it was being edited. Please try again."));refreshBookmarkList();return;
    }
    latest.entries[index]=*changed;
    if(!changed->category.isEmpty()&&!latest.categories.contains(changed->category))latest.categories.append(changed->category);
    if(!saveBookmarks(latest)) {QMessageBox::warning(this,tr("Bookmarks"),tr("Could not save bookmarks."));return;}
    refreshBookmarkList();
}
void MainWindow::deleteBookmark(int index) {
    if(busy_)return;
    const auto store=loadBookmarks();if(index<0 || index>=store.entries.size())return;
    const auto original=store.entries[index];
    if(QMessageBox::question(this,tr("Bookmarks"),tr("Delete the bookmark “%1” (%2 Hz)?").arg(original.name).arg(original.frequency),QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    auto latest=loadBookmarks();
    if(index>=latest.entries.size() || !(latest.entries[index]==original)) {
        QMessageBox::warning(this,tr("Bookmarks"),tr("The bookmark changed before it could be deleted. Please try again."));refreshBookmarkList();return;
    }
    latest.entries.removeAt(index);
    if(!saveBookmarks(latest)) {QMessageBox::warning(this,tr("Bookmarks"),tr("Could not save bookmarks."));return;}
    refreshBookmarkList();
}
void MainWindow::refreshBookmarkList() {
    if(!bookmarkList_) return;
    const auto store=loadBookmarks();bookmarkList_->clear();
    spectrumWidget_->setBookmarks(store.entries);
    struct Group { QString category; QVector<int> indexes; };
    QVector<Group> groups;
    for(const auto& category:bookmarkCategories(store)) {
        auto indexes=bookmarkIndexes(store,category);
        if(category.isEmpty()&&indexes.isEmpty()) continue;
        groups.append({category,std::move(indexes)});
    }
    for(const auto& [category,indexes]:groups) {
        auto* group=new QTreeWidgetItem(bookmarkList_,{category.isEmpty()?tr("Uncategorized"):category});
        for(const int i:indexes) {
            const auto& b=store.entries[i];auto* item=new QTreeWidgetItem(group,{b.name,QString::number(b.frequency)});
            item->setTextAlignment(1,Qt::AlignRight|Qt::AlignVCenter);
            item->setData(0,Qt::UserRole,i);item->setToolTip(0,bookmarkDetails(b));item->setToolTip(1,bookmarkDetails(b));
        }
        group->setExpanded(true);
    }
}
void MainWindow::recallBookmark(const Bookmark& bookmark) {
    if(busy_ || !opened_ || !receiveFrequency_->isEnabled()) {
        QMessageBox::warning(this,tr("Bookmarks"),tr("Attach a receiver before recalling a bookmark."));return;
    }
    pendingBookmarkTune_=bookmark;
    receiveFrequency_->setFrequency(static_cast<double>(bookmark.frequency));
    submitTuning();
}
void MainWindow::applyBookmarkSettings(const Bookmark& b) {
    if(b.mode==DemodMode::CW)cwPitch_->setValue(b.cwPitch);
    {const QSignalBlocker block(ssbLowCut_);ssbLowCut_->setValue(b.ssbLowCut);}
    selectDemod(b.mode,b.bandwidth);
    ecssSideband_->setCurrentIndex(ecssSideband_->findData(b.sideband));
    fmDeemphasis_->setCurrentIndex(fmDeemphasis_->findData(b.deemphasis));
    dspAgc_->setCurrentIndex(dspAgc_->findData(b.agc));
    squelch_->setValue(b.squelch);
    refreshControls();
}
} // namespace qw
