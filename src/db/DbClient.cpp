#include "db/DbClient.h"

#include "db/MySqlClient.h"
#include "db/PgClient.h"
#include "db/SqliteClient.h"

ConnectTarget ConnectTarget::direct(const ConnectionConfig &c)
{
    ConnectTarget t;
    t.type = c.dbType;
    t.hostType = c.hostType;
    t.host = c.effectiveHost();
    t.port = c.port;
    t.socketPath = c.socketPath;
    t.user = c.user;
    t.password = c.password;
    t.database = c.database;
    t.ssl = c.ssl;
    t.filePath = c.filePath;
    return t;
}

ConnectTarget ConnectTarget::viaTunnel(const ConnectionConfig &c, int localPort)
{
    ConnectTarget t = direct(c);
    t.hostType = HostType::Tcp;
    t.host = QStringLiteral("127.0.0.1");
    t.port = localPort;
    t.socketPath.clear();
    return t;
}

std::unique_ptr<DbClient> DbClient::create(DbType type)
{
    switch (type) {
    case DbType::MySql: return std::make_unique<MySqlClient>();
    case DbType::PostgreSql: return std::make_unique<PgClient>();
    case DbType::Sqlite: return std::make_unique<SqliteClient>();
    }
    return std::make_unique<MySqlClient>();
}

QueryResult DbClient::query(const QString &sql, const Fetch &fetch)
{
    QueryResult result = queryBytes(sql.toUtf8(), fetch);
    result.sql = sql;
    return result;
}

QStringList DbClient::clientLibraries()
{
    return {MySqlClient::clientLibrary(), PgClient::clientLibrary(), SqliteClient::clientLibrary()};
}
