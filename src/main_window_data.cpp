// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include <QAction>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <initializer_list>
#include <tuple>
#include <utility>

namespace qw {
void MainWindow::setupDataMenu(QMenu* file) {
    auto* exportMenu=file->addMenu(tr("Export"));
    auto* importMenu=file->addMenu(tr("Import"));
    for(const auto& [kind,label,id]:std::initializer_list<std::tuple<TransferKind,const char*,const char*>>{{TransferKind::Settings,QT_TR_NOOP("Settings…"),"Settings"},{TransferKind::Bookmarks,QT_TR_NOOP("Bookmarks…"),"Bookmarks"},{TransferKind::Bands,QT_TR_NOOP("Band plans…"),"Bands"}}) {
        auto* out=exportMenu->addAction(tr(label));out->setObjectName(QStringLiteral("export")+QLatin1String(id));
        auto* in=importMenu->addAction(tr(label));in->setObjectName(QStringLiteral("import")+QLatin1String(id));
        connect(out,&QAction::triggered,this,[this,kind]{exportData(kind);});connect(in,&QAction::triggered,this,[this,kind]{importData(kind);});
    }
    auto* sampleMenu=importMenu->addMenu(tr("Sample band plans"));
    sampleMenu->setObjectName(QStringLiteral("importSampleBandPlans"));
    for(int region:{1,2,3}) {
        auto* action=sampleMenu->addAction(tr("Region %1").arg(region));
        action->setObjectName(QStringLiteral("importSampleRegion%1").arg(region));
        connect(action,&QAction::triggered,this,[this,region] {
            importFile(TransferKind::Bands,QStringLiteral(":/sample-bandplan/quadrawave-bands-region-%1.json").arg(region));
        });
    }
    file->addSeparator();
    auto* reset=file->addAction(tr("Reset all settings…"));reset->setObjectName(QStringLiteral("resetAllAction"));
    connect(reset,&QAction::triggered,this,&MainWindow::resetAll);
}

void MainWindow::resetAll() {
    if(busy_) {QMessageBox::information(this,tr("Reset all settings"),tr("Please wait until the current operation finishes."));return;}
    QDialog dialog(this);dialog.setObjectName(QStringLiteral("resetAllDialog"));dialog.setWindowTitle(tr("Reset all settings"));
    QVBoxLayout layout(&dialog);
    auto* message=new QLabel(tr("Reset application and device settings and restart Quadrawave? Active reception and recordings will stop. This cannot be undone; export a backup first if needed. Recorded files and exported backups will not be deleted."),&dialog);
    message->setWordWrap(true);layout.addWidget(message);
    auto* bookmarks=new QCheckBox(tr("Also delete bookmarks"),&dialog);bookmarks->setObjectName(QStringLiteral("resetBookmarks"));layout.addWidget(bookmarks);
    auto* bands=new QCheckBox(tr("Also delete band plans"),&dialog);bands->setObjectName(QStringLiteral("resetBands"));layout.addWidget(bands);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Reset and restart"));
    buttons->button(QDialogButtonBox::Ok)->setDefault(false);
    buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    layout.addWidget(buttons);
    if(dialog.exec()!=QDialog::Accepted)return;
    pendingReset_=ResetOptions{bookmarks->isChecked(),bands->isChecked()};
    emit restartRequested();
}
void MainWindow::exportData(TransferKind kind) {
    const auto name=kind==TransferKind::Settings?QStringLiteral("quadrawave-settings.json"):kind==TransferKind::Bookmarks?QStringLiteral("quadrawave-bookmarks.json"):QStringLiteral("quadrawave-bands.json");
    const auto path=QFileDialog::getSaveFileName(this,tr("Export"),name,tr("JSON files (*.json)"));if(path.isEmpty())return;
    if(kind==TransferKind::Settings)saveCurrentSettings();
    if(!writeTransferFile(path,makeTransferDocument(kind)))QMessageBox::warning(this,tr("Export"),tr("Could not write the file."));
}
void MainWindow::importData(TransferKind kind) {
    if(busy_) {QMessageBox::information(this,tr("Import"),tr("Please wait until the current operation finishes."));return;}
    const auto path=QFileDialog::getOpenFileName(this,tr("Import"),{},tr("JSON files (*.json)"));if(path.isEmpty())return;
    importFile(kind,path);
}
void MainWindow::importFile(TransferKind kind,const QString& path) {
    if(busy_) {QMessageBox::information(this,tr("Import"),tr("Please wait until the current operation finishes."));return;}
    TransferData imported;if(!readTransferFile(path,kind,imported)){QMessageBox::warning(this,tr("Import"),tr("The file is unreadable, invalid, or not the selected data type. No changes were made."));return;}
    if(kind==TransferKind::Settings) {
        if(QMessageBox::question(this,tr("Import settings"),tr("Replace the current settings and restart Quadrawave? Active reception and recordings will stop. The previous receiver will not be connected automatically."),QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        importedSettings_=std::move(imported.settings);emit restartRequested();return;
    }
    QMessageBox choice(QMessageBox::Question,tr("Import"),tr("Add the imported items or replace the existing items?\nWhen adding, identical bookmarks and band plans with an existing ID are skipped."),QMessageBox::NoButton,this);
    choice.setObjectName(QStringLiteral("importChoice"));
    auto* add=choice.addButton(tr("Add"),QMessageBox::AcceptRole);auto* replace=choice.addButton(tr("Replace"),QMessageBox::DestructiveRole);choice.addButton(QMessageBox::Cancel);choice.exec();
    const auto* selected=choice.clickedButton();if(selected!=add && selected!=replace)return;
    if(kind==TransferKind::Bookmarks) {
        const auto result=selected==add?mergeBookmarks(loadBookmarks(),imported.bookmarks):imported.bookmarks;
        if(!saveBookmarks(result)){QMessageBox::warning(this,tr("Import"),tr("Could not save the imported data."));return;}refreshBookmarkList();
    } else {
        const auto result=selected==add?mergeBands(loadBandPlans(),imported.bands):imported.bands;
        if(!saveBandPlans(result)){QMessageBox::warning(this,tr("Import"),tr("Could not save the imported data."));return;}
        bands_=result;rebuildBandCombo();syncActiveBand();refreshControls();
    }
}
} // namespace qw
