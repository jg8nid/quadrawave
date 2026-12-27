// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "iq_stream.hpp"
#include <QStringList>
#include <QVector>
#include <optional>
class QWidget;
class QTreeWidget;
namespace qw {
struct Bookmark {
    QString name,category;
    qint64 frequency=0;
    DemodMode mode=DemodMode::AM;
    int bandwidth=defaultAmBandwidthHz,sideband=0,deemphasis=50,agc=0,squelch=0;
    int ssbLowCut=300;
    int cwPitch=800;
    bool operator==(const Bookmark&) const = default;
    bool valid() const;
};
struct BookmarkStore { QStringList categories; QVector<Bookmark> entries; };
QStringList bookmarkCategories(const BookmarkStore& store);
QVector<int> bookmarkIndexes(const BookmarkStore& store,const QString& category);
BookmarkStore loadBookmarks();
bool saveBookmarks(const BookmarkStore& store);
QString bookmarkDetails(const Bookmark& bookmark);
void configureBookmarkColumns(QTreeWidget* tree,const QString& nameLabel,const QString& frequencyLabel);
std::optional<Bookmark> addBookmarkDialog(QWidget* parent,const Bookmark& current,QStringList& categories);
std::optional<Bookmark> manageBookmarksDialog(QWidget* parent,BookmarkStore& store);
}
