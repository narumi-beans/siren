#pragma once

#include "core/ConnectionConfig.h"
#include "core/QueryResult.h"

#include <QString>
#include <functional>
#include <memory>

// Where to actually connect after any SSH tunnel has been resolved.
struct ConnectTarget {
    DbType type = DbType::MySql;
    HostType hostType = HostType::Tcp;
    QString host;
    int port = 3306;
    QString socketPath;
    QString user;
    QString password;
    QString database;  // MySQL: selected after connecting. PostgreSQL: the database connected to.
    SslConfig ssl;
    QString filePath;  // SQLite

    static ConnectTarget direct(const ConnectionConfig &config);
    static ConnectTarget viaTunnel(const ConnectionConfig &config, int localPort);
};

// How DbClient::query reads a result set. Rows are always streamed off the wire;
// this decides where they go and when to stop.
struct Fetch {
    // Rows kept in QueryResult::rows; 0 keeps all of them. When the server has more,
    // reading stops and QueryResult::truncated is set.
    int rowLimit = 0;
    // When set, each row is handed over instead of being kept (rowLimit is ignored).
    // `header` carries the columns. Return false to stop reading.
    std::function<bool(const QueryResult &header, const Row &row)> sink;
};

// Stops whatever statement a connection is running. Callable from any thread, also after the
// connection has gone; returns an error text, empty on success.
using Canceller = std::function<QString()>;

// One synchronous connection. Not thread-safe: one instance is used from exactly one thread
// at a time. Each server type has its own subclass; create() picks it.
class DbClient {
public:
    static std::unique_ptr<DbClient> create(DbType type);

    virtual ~DbClient() = default;
    DbClient(const DbClient &) = delete;
    DbClient &operator=(const DbClient &) = delete;

    virtual DbType type() const = 0;

    // errorKind tells a database that does not exist (ErrorKind::UnknownDatabase) from other failures.
    virtual bool connect(const ConnectTarget &target, QString *error, ErrorKind *errorKind = nullptr) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;

    // False once the server (or an SSH tunnel in between) has closed the connection.
    // Only meaningful between statements.
    virtual bool isAlive() const = 0;

    // Never sends a statement over a connection that is known to be dead, so a result
    // with Delivery::NotSent is safe to run again on a new connection.
    QueryResult query(const QString &sql, const Fetch &fetch = {});
    // The statement exactly as given, for scripts whose strings are not valid UTF-8.
    // QueryResult::sql stays empty.
    virtual QueryResult queryBytes(const QByteArray &sql, const Fetch &fetch = {}) = 0;

    const ConnectTarget &target() const { return m_target; }

    // The server's id for this connection (MySQL thread id, PostgreSQL backend pid); 0 for none.
    virtual quint64 connectionId() const = 0;
    virtual QString serverVersion() const = 0;  // "MySQL 8.4.3", "PostgreSQL 17.6", "SQLite 3.51.0"
    virtual QString tlsVersion() const = 0;     // "TLSv1.3"; empty when not encrypted
    // The database (MySQL) or schema (PostgreSQL) statements without one refer to.
    virtual QString currentDatabase() = 0;
    virtual Canceller canceller() const = 0;

    // The client library behind each type, e.g. "MariaDB Connector/C 3.4.11".
    static QStringList clientLibraries();

protected:
    DbClient() = default;
    ConnectTarget m_target;
};
