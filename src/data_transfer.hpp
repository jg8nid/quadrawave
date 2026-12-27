// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "bookmarks.hpp"
#include "band_plan.hpp"
#include <QJsonObject>
#include <QMap>
#include <QVariant>

namespace qw {
enum class TransferKind { Settings, Bookmarks, Bands };
struct TransferData {
    QMap<QString,QVariant> settings;
    BookmarkStore bookmarks;
    BandPlans bands;
};
QJsonObject makeTransferDocument(TransferKind kind);
bool readTransferDocument(const QJsonObject& document, TransferKind kind, TransferData& data);
bool writeTransferFile(const QString& path, const QJsonObject& document);
bool readTransferFile(const QString& path, TransferKind kind, TransferData& data);
bool restoreSettings(const QMap<QString,QVariant>& values);
bool resetSettings(bool removeBookmarks,bool removeBands);
BookmarkStore mergeBookmarks(const BookmarkStore& existing, const BookmarkStore& incoming);
BandPlans mergeBands(const BandPlans& existing, const BandPlans& incoming);
}
