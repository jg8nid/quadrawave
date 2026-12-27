// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rig_control.hpp"
#include <QHostAddress>
#include <QRegularExpression>
#include <QTimer>

namespace qw {
RigControl::RigControl(Handler handler,QObject* parent):QObject(parent),server_(this),handler_(std::move(handler)) {
    server_.setObjectName(QStringLiteral("rigControlListener"));
    connect(&server_,&QTcpServer::newConnection,this,[this] {
        while(auto* socket=server_.nextPendingConnection()) {
            if(server_.findChildren<QTcpSocket*>().size()>8) { socket->abort(); socket->deleteLater(); continue; }
            socket->setReadBufferSize(8192);
            connect(socket,&QTcpSocket::readyRead,this,[this,socket]{ pump(socket); });
            connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
        }
    });
}
bool RigControl::start(quint16 port) { return server_.isListening() || server_.listen(QHostAddress::LocalHost,port); }
void RigControl::stop() {
    server_.close();
    for(auto* socket:server_.findChildren<QTcpSocket*>()) { socket->abort(); socket->deleteLater(); }
}
void RigControl::respond(QTcpSocket* socket,const RigRequest& req,const RigResponse& reply) {
    if(!socket || socket->state()!=QAbstractSocket::ConnectedState) return;
    QString out;
    if(req.separator.isNull()) {
        if(reply.error) out=QStringLiteral("RPRT %1\n").arg(reply.error);
        else if(!reply.raw.isEmpty()) out=reply.raw;
        else if(reply.values.empty()) out=QStringLiteral("RPRT 0\n");
        else for(const auto& value:reply.values) out+=value.second+'\n';
    } else {
        const QChar sep=req.separator=='+'?QChar('\n'):req.separator;
        out=req.command+':';
        if(!req.args.isEmpty()) out+=' '+req.args.join(' ');
        out+=sep;
        if(!reply.error) {
            for(const auto& value:reply.values) out+=value.first+QStringLiteral(": ")+value.second+sep;
            if(!reply.raw.isEmpty()) out+=reply.raw;
        }
        out+=QStringLiteral("RPRT %1\n").arg(reply.error);
    }
    if(socket->bytesToWrite()>65536) { socket->abort(); return; }
    socket->write(out.toUtf8());
}
void RigControl::pump(QTcpSocket* socket) {
    if(pending_==socket && pendingRequest_) return;
    for(int n=0;n<32 && socket->canReadLine();++n) {
        auto line=QString::fromUtf8(socket->readLine(4097)).trimmed();
        if(line.size()>4095) { socket->abort(); return; }
        if(line.isEmpty()) continue;
        RigRequest req;
        if(QStringLiteral("+;|,").contains(line.front())) { req.separator=line.front(); line.remove(0,1); }
        auto parts=line.split(QRegularExpression(QStringLiteral("\\s+")),Qt::SkipEmptyParts);
        if(parts.empty()) continue;
        req.command=parts.takeFirst(); req.args=parts;
        if(req.command.startsWith('\\')) req.command.remove(0,1);
        static const QHash<QString,QString> names{
            {"f","get_freq"},{"F","set_freq"},{"m","get_mode"},{"M","set_mode"},
            {"l","get_level"},{"L","set_level"},{"v","get_vfo"},{"V","set_vfo"},
            {"t","get_ptt"},{"T","set_ptt"},{"q","quit"},{"1","dump_caps"},
            {"u","get_func"},{"U","set_func"},{"s","get_split_vfo"},{"S","set_split_vfo"},
            {"i","get_split_freq"},{"x","get_split_mode"},{"j","get_rit"},{"z","get_xit"}
        };
        req.command=names.value(req.command,req.command);
        if(req.command=="quit") { respond(socket,req,RigResponse{}); socket->disconnectFromHost(); return; }
        // There can be only one outstanding hardware setter across all clients.
        if(pendingRequest_) { respond(socket,req,RigResponse{-9,{},{}}); continue; }
        auto response=handler_(req);
        if(!response) { pending_=socket; pendingRequest_=req; return; }
        respond(socket,req,*response);
    }
    if(socket->canReadLine()) QTimer::singleShot(0,socket,[this,socket]{pump(socket);});
    else if(socket->bytesAvailable()>=4096) socket->abort();
}
void RigControl::complete(int error) {
    if(!pendingRequest_) return;
    auto socket=pending_; auto request=std::move(*pendingRequest_);
    pendingRequest_.reset(); pending_.clear();
    if(socket) { respond(socket,request,RigResponse{error,{},{}}); pump(socket); }
}
}
