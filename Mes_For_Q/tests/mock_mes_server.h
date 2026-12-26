#pragma once

// In-process stand-in for the MES HTTP endpoint, listening on 127.0.0.1 only.
// It lets the real MesApiService and runners be exercised without the company network,
// and records what they sent so tests can assert on request counts and concurrency.

#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <functional>
#include <utility>

struct MockMesReply {
    enum class Mode { Normal, CloseSocket, NeverRespond, HeadersOnly, Chunked };
    int status = 200;
    QByteArray body;
    Mode mode = Mode::Normal;
};

inline QByteArray mock_mes_ok(const QJsonValue& description) {
    return QJsonDocument(QJsonObject{{QStringLiteral("result"), QStringLiteral("OK")},
                                     {QStringLiteral("description"), description}})
        .toJson(QJsonDocument::Compact);
}

inline QByteArray mock_mes_fail(const QString& text) {
    return QJsonDocument(QJsonObject{{QStringLiteral("result"), QStringLiteral("FAIL")},
                                     {QStringLiteral("description"), text}})
        .toJson(QJsonDocument::Compact);
}

class MockMesServer final : public QTcpServer {
public:
    using Behavior = std::function<MockMesReply(const QString& type, const QString& routing)>;

    int latency_ms = 20;
    Behavior behavior;
    QMap<QString, int> by_type;
    QHash<QString, int> by_key;
    int total = 0;
    int in_flight = 0;
    int peak = 0;
    int connections = 0;

    MockMesServer() {
        connect(this, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket* socket = nextPendingConnection()) {
                ++connections;
                connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { read(socket); });
                connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
                    buffers_.remove(socket);
                    socket->deleteLater();
                });
            }
        });
    }

    void reset() {
        ++generation_;
        by_type.clear();
        by_key.clear();
        total = 0;
        in_flight = 0;
        peak = 0;
        connections = 0;
        holding_ = false;
        held_.clear();
    }

    // Keep the first wave in flight while the test observes the admission limit.
    void hold_replies() { holding_ = true; }
    void release_replies() {
        holding_ = false;
        const auto replies = std::exchange(held_, {});
        for (const auto& respond : replies)
            respond();
    }

    // Requests that repeat an earlier (testType, routingData) pair.
    int duplicates() const {
        int count = 0;
        for (auto it = by_key.cbegin(); it != by_key.cend(); ++it) {
            count += it.value() - 1;
        }
        return count;
    }

    int count(const char* type) const { return by_type.value(QString::fromLatin1(type)); }

private:
    void read(QTcpSocket* socket) {
        QByteArray& buffer = buffers_[socket];
        buffer.append(socket->readAll());
        while (true) {
            const int header_end = buffer.indexOf("\r\n\r\n");
            if (header_end < 0) {
                return;
            }
            int content_length = 0;
            for (const QByteArray& line : buffer.left(header_end).split('\n')) {
                if (line.toLower().startsWith("content-length:")) {
                    content_length = line.mid(15).trimmed().toInt();
                }
            }
            const int total_size = header_end + 4 + content_length;
            if (buffer.size() < total_size) {
                return;
            }
            const QByteArray body = buffer.mid(header_end + 4, content_length);
            buffer.remove(0, total_size);
            handle(socket, body);
        }
    }

    void handle(QTcpSocket* socket, const QByteArray& body) {
        const QJsonObject request = QJsonDocument::fromJson(body).object();
        const QString type = request.value(QStringLiteral("testType")).toString();
        const QString routing = request.value(QStringLiteral("routingData")).toString();
        ++total;
        ++by_type[type];
        ++by_key[type + QLatin1Char('|') + routing];
        ++in_flight;
        peak = qMax(peak, in_flight);

        const MockMesReply reply = behavior ? behavior(type, routing) : MockMesReply{};
        if (reply.mode == MockMesReply::Mode::NeverRespond) {
            connect(socket, &QTcpSocket::disconnected, this, [this, generation = generation_] {
                if (generation == generation_)
                    --in_flight;
            });
            return;
        }
        const QPointer<QTcpSocket> guard(socket);
        auto respond = [this, guard, reply, generation = generation_]() {
            if (generation != generation_)
                return;
            --in_flight;
            if (guard.isNull()) {
                return;
            }
            if (reply.mode == MockMesReply::Mode::CloseSocket) {
                guard->abort();
                return;
            }
            if (reply.mode == MockMesReply::Mode::Chunked) {
                guard->write("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                             "Content-Type: application/json\r\n\r\n");
                for (qsizetype i = 0; i < reply.body.size(); i += 4096) {
                    const auto chunk = reply.body.mid(i, 4096);
                    guard->write(QByteArray::number(chunk.size(), 16) + "\r\n" + chunk + "\r\n");
                }
                guard->write("0\r\n\r\n");
                return;
            }
            const QByteArray response = "HTTP/1.1 " + QByteArray::number(reply.status)
                + (reply.status == 200 ? " OK" : " Error")
                + "\r\nContent-Type: application/json\r\nContent-Length: "
                + QByteArray::number(reply.body.size()) + "\r\nConnection: keep-alive\r\n\r\n"
                + (reply.mode == MockMesReply::Mode::HeadersOnly ? QByteArray{} : reply.body);
            guard->write(response);
        };
        if (holding_)
            held_.append(std::move(respond));
        else
            QTimer::singleShot(latency_ms, this, std::move(respond));
    }

    quint64 generation_ = 0;
    bool holding_ = false;
    QList<std::function<void()>> held_;
    QHash<QTcpSocket*, QByteArray> buffers_;
};

inline const QString& mock_mes_route_text() {
    static const QString text = QStringLiteral(
        "G1;2026/09/01 10:00:00}G2;2026/09/01 11:00:00}G3;2026/09/01 12:00:00}");
    return text;
}

// Every request succeeds unless `test_value_fails` says a TEST_VALUE_QUERY should fail.
inline MockMesServer::Behavior mock_mes_behavior(
    std::function<bool(const QString& sn, const QString& item)> test_value_fails = {}) {
    return [test_value_fails](const QString& type, const QString& routing) {
        MockMesReply reply;
        const QStringList fields = routing.split(QLatin1Char('}'));
        const QString sn = fields.value(0);
        if (type == QLatin1String("TEST_VALUE_QUERY")) {
            reply.body = test_value_fails && test_value_fails(sn, fields.value(2))
                ? mock_mes_fail(QStringLiteral("FAIL:no data"))
                : mock_mes_ok(QStringLiteral("1.5}2.0}1.0"));
        } else if (type == QLatin1String("GET_SN_ROUTE_INFO")) {
            reply.body = mock_mes_ok(mock_mes_route_text());
        } else if (type == QLatin1String("GET_SN_INFO")) {
            reply.body = mock_mes_ok(QJsonObject{
                {QStringLiteral("SN"), QStringLiteral("INT-") + sn},
                {QStringLiteral("MO"), QStringLiteral("MO1")}});
        } else if (type == QLatin1String("QUERY_FLEXIBLE_LINK")) {
            reply.body = mock_mes_ok(QJsonObject{{QStringLiteral("FlexSNinfo"), QJsonArray{
                QJsonObject{{QStringLiteral("SN"), QStringLiteral("FA-") + sn}},
                QJsonObject{{QStringLiteral("SN"), QStringLiteral("FB-") + sn}}}}});
        } else {
            reply.body = mock_mes_fail(QStringLiteral("FAIL:unknown type"));
        }
        return reply;
    };
}
