// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QTcpServer>
#include <QTcpSocket>
#include <QPointer>
#include <QStringList>
#include <functional>
#include <optional>

namespace qw {
// Hamlib dump_state filter lines, using the same limits as the receiver.
QString rigFilterRows();
struct RigRequest {
    QString command;
    QStringList args;
    QChar separator; // null = standard response, '+' = extended newline
};
struct RigResponse {
    int error=0;
    QList<QPair<QString,QString>> values;
    QString raw; // multiline protocol discovery response
};
class RigControl final : public QObject {
public:
    using Handler=std::function<std::optional<RigResponse>(const RigRequest&)>;
    explicit RigControl(Handler handler,QObject* parent=nullptr);
    bool start(quint16 port);
    void stop();
    quint16 port() const { return server_.serverPort(); }
    QString errorString() const { return server_.errorString(); }
    void complete(int error);
private:
    void pump(QTcpSocket* socket);
    void respond(QTcpSocket* socket,const RigRequest& req,const RigResponse& response);
    QTcpServer server_;
    Handler handler_;
    QPointer<QTcpSocket> pending_;
    std::optional<RigRequest> pendingRequest_;
};
}
