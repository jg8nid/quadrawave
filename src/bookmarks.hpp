#pragma once
#include "iq_stream.hpp"
#include <QStringList>
#include <QVector>
#include <optional>
class QWidget;
namespace qw {
struct Bookmark {
    QString name,category;
    qint64 frequency=0;
    DemodMode mode=DemodMode::AM;
    int bandwidth=6000,sideband=0,deemphasis=50,agc=0,squelch=0;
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
std::optional<Bookmark> addBookmarkDialog(QWidget* parent,const Bookmark& current,QStringList& categories);
std::optional<Bookmark> manageBookmarksDialog(QWidget* parent,BookmarkStore& store);
}
