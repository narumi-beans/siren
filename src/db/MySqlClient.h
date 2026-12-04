#pragma once

#include "core/ConnectionConfig.h"
#include "core/QueryResult.h"

#include <QString>
#include <functional>

// Where to actually connect after any SSH tunnel has been resolved.
struct ConnectTarget {
    HostType hostType = HostType::Tcp;
    QString host;
    int port = 3306;
    QString socketPath;
    QString user;
    QString password;
    QString database;
    SslConfig ssl;

    static ConnectTarget direct(const ConnectionConfig &config);
    static ConnectTarget viaTunnel(const ConnectionConfig &config, int localPort);
};

// How MySqlClient::query reads a result set. Rows are always streamed off the wire;
// this decides where they go and when to stop.
struct Fetch {
    // Rows kept in QueryResult::rows; 0 keeps all of them. When the server has more,
    // reading stops and QueryResult::truncated is set.
    int rowLimit = 0;
    // When set, each row is handed over instead of being kept (rowLimit is ignored).
    // `header` carries the columns. Return false to stop reading.
    std::function<bool(const QueryResult &header, const Row &row)> sink;
};

// Thin, synchronous wrapper over the MySQL C API. Not thread-safe:
// one instance is used from exactly one thread at a time.
class MySqlClient {
public:
    MySqlClient();
    ~MySqlClient();
    MySqlClient(const MySqlClient &) = delete;
    MySqlClient &operator=(const MySqlClient &) = delete;

    bool connect(const ConnectTarget &target, QString *error, unsigned int *errorCode = nullptr);
    void close();
    bool isOpen() const { return m_handle != nullptr; }

    // False once the server (or an SSH tunnel in between) has closed the connection.
    // Only meaningful between statements. Costs one poll() on the socket.
    bool isAlive() const;

    // Never sends a statement over a connection that is known to be dead, so a result
    // with Delivery::NotSent is safe to run again on a new connection.
    QueryResult query(const QString &sql, const Fetch &fetch = {});
    // The statement exactly as given, for scripts whose strings are not valid UTF-8.
    // QueryResult::sql stays empty.
    QueryResult queryBytes(const QByteArray &sql, const Fetch &fetch = {});

    const ConnectTarget &target() const { return m_target; }

    quint64 threadId() const;
    QString serverVersion() const;  // "MySQL 8.4.3" / "MariaDB 10.11.6"

    // The client library in use, e.g. "MariaDB Connector/C 3.4.11".
    static QString clientLibrary();

    // Opens a short-lived side connection and runs KILL QUERY <threadId>.
    static QString killQuery(const ConnectTarget &target, quint64 threadId);

private:
    void abandon(void *result);

    ConnectTarget m_target;
    // MYSQL* — the struct tag differs between MySQL (MYSQL) and MariaDB (st_mysql),
    // so the header does not name it.
    void *m_handle = nullptr;
};
