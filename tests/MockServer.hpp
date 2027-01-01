#pragma once

#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QTcpServer>
#include <QTcpSocket>

// Local HTTP server for tests. Never contacts the network.
class MockServer : public QTcpServer {
public:
  struct Response {
    int status = 200;
    QByteArray body;
    QHash<QByteArray, QByteArray> headers;
  };
  struct Request {
    QByteArray path;
    QHash<QByteArray, QByteArray> headers;
  };

  QHash<QByteArray, Response> routes;
  QList<Request> requests;
  bool conditional = false;

  bool start() { return listen(QHostAddress::LocalHost, 0); }
  QString url(const QString &path) const {
    return QStringLiteral("http://") + QHostAddress(QHostAddress::LocalHost).toString() +
           QStringLiteral(":%1").arg(serverPort()) + path;
  }

protected:
  void incomingConnection(qintptr handle) override {
    auto *socket = new QTcpSocket(this);
    socket->setSocketDescriptor(handle);
    connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
      QByteArray data = socket->property("buffer").toByteArray() + socket->readAll();
      socket->setProperty("buffer", data);
      if (!data.contains("\r\n\r\n") || socket->property("done").toBool())
        return;
      socket->setProperty("done", true);
      const QList<QByteArray> lines = data.split('\n');
      Request req;
      const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
      req.path = first.value(1);
      for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon > 0)
          req.headers.insert(line.left(colon).toLower(), line.mid(colon + 1).trimmed());
      }
      requests << req;
      Response resp;
      const QByteArray path = req.path.left(req.path.indexOf('?') >= 0 ? req.path.indexOf('?') : req.path.size());
      if (routes.contains(path))
        resp = routes.value(path);
      else
        resp.status = 404;
      if (conditional && resp.status == 200 && resp.headers.contains("ETag") &&
          req.headers.value("if-none-match") == resp.headers.value("ETag")) {
        resp.status = 304;
        resp.body.clear();
      }
      QByteArray out = "HTTP/1.1 " + QByteArray::number(resp.status) + " Test\r\n";
      for (auto it = resp.headers.cbegin(); it != resp.headers.cend(); ++it)
        out += it.key() + ": " + it.value() + "\r\n";
      if (resp.status != 304)
        out += "Content-Length: " + QByteArray::number(resp.body.size()) + "\r\n";
      out += "Connection: close\r\n\r\n";
      socket->write(out);
      socket->write(resp.body);
      socket->disconnectFromHost();
    });
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
  }
};
