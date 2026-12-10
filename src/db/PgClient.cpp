#include "db/PgClient.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QLocalSocket>
#include <QMessageAuthenticationCode>
#include <QNetworkProxy>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QSet>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpSocket>
#include <QtEndian>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#endif

namespace {

struct Text {
    Q_DECLARE_TR_FUNCTIONS(PgClient)
};

constexpr qint32 kProtocol30 = 196608;     // 3 << 16
constexpr qint32 kSslRequest = 80877103;   // 1234 << 16 | 5679
constexpr qint32 kCancelRequest = 80877102;  // 1234 << 16 | 5678
constexpr int kConnectTimeoutMs = 10000;
constexpr int kExportBatchRows = 1000;

// pg_type oids
constexpr quint32 kBool = 16, kBytea = 17, kInt8 = 20, kInt2 = 21, kInt4 = 23, kOid = 26, kFloat4 = 700,
                  kFloat8 = 701, kNumeric = 1700;

enum ColumnFlag : quint8 { NotNull = 1, AutoIncrement = 2, PrimaryKey = 4 };

void appendInt32(QByteArray &out, qint32 value)
{
    const qint32 big = qToBigEndian(value);
    out.append(reinterpret_cast<const char *>(&big), 4);
}

void appendInt16(QByteArray &out, qint16 value)
{
    const qint16 big = qToBigEndian(value);
    out.append(reinterpret_cast<const char *>(&big), 2);
}

QByteArray message(char type, const QByteArray &body = {})
{
    QByteArray out;
    out.reserve(body.size() + 5);
    out += type;
    appendInt32(out, qint32(body.size() + 4));
    out += body;
    return out;
}

QByteArray cstring(const QByteArray &text)
{
    return text + '\0';
}

// Reads the fields of a message body in order. A read past the end returns zero/empty.
class Reader {
public:
    explicit Reader(const QByteArray &body) : m_body(body) {}

    qint32 int32()
    {
        if (m_pos + 4 > m_body.size()) {
            m_pos = int(m_body.size());
            return 0;
        }
        const qint32 v = qFromBigEndian<qint32>(m_body.constData() + m_pos);
        m_pos += 4;
        return v;
    }
    qint16 int16()
    {
        if (m_pos + 2 > m_body.size()) {
            m_pos = int(m_body.size());
            return 0;
        }
        const qint16 v = qFromBigEndian<qint16>(m_body.constData() + m_pos);
        m_pos += 2;
        return v;
    }
    char byte() { return m_pos < m_body.size() ? m_body[m_pos++] : '\0'; }
    QByteArray cstring()
    {
        const int end = int(m_body.indexOf('\0', m_pos));
        const int stop = end < 0 ? int(m_body.size()) : end;
        const QByteArray s = m_body.mid(m_pos, stop - m_pos);
        m_pos = end < 0 ? int(m_body.size()) : end + 1;
        return s;
    }
    QByteArray bytes(int n)
    {
        const QByteArray s = m_body.mid(m_pos, n);
        m_pos = qMin(int(m_body.size()), m_pos + n);
        return s;
    }
    QByteArray rest() { return bytes(int(m_body.size()) - m_pos); }
    bool atEnd() const { return m_pos >= m_body.size(); }

private:
    const QByteArray &m_body;
    int m_pos = 0;
};

struct ServerError {
    QString text;     // message, with detail and hint on lines of their own
    QString code;     // SQLSTATE
    bool hasPosition = false;
};

ServerError parseError(const QByteArray &body)
{
    Reader r(body);
    QString message, detail, hint;
    ServerError e;
    while (!r.atEnd()) {
        const char field = r.byte();
        if (field == '\0')
            break;
        const QString value = QString::fromUtf8(r.cstring());
        switch (field) {
        case 'M': message = value; break;
        case 'D': detail = value; break;
        case 'H': hint = value; break;
        case 'C': e.code = value; break;
        case 'P': e.hasPosition = true; break;
        default: break;
        }
    }
    e.text = message;
    if (!detail.isEmpty())
        e.text += QStringLiteral("\nDETAIL: ") + detail;
    if (!hint.isEmpty())
        e.text += QStringLiteral("\nHINT: ") + hint;
    return e;
}

void applyError(QueryResult *result, const ServerError &e)
{
    if (!result->ok())
        return;  // the first failure is the one that matters
    result->error = e.text;
    result->sqlState = e.code;
    if (e.code == QLatin1String("42703"))
        result->errorKind = ErrorKind::UnknownColumn;
    else if (e.code == QLatin1String("3D000") || e.code == QLatin1String("3F000"))
        result->errorKind = ErrorKind::UnknownDatabase;
}

// The number at the end of a command tag: "INSERT 0 5", "UPDATE 3", "DELETE 0".
quint64 tagCount(const QByteArray &tag)
{
    const QList<QByteArray> words = tag.split(' ');
    bool ok = false;
    const quint64 n = words.size() > 1 ? words.last().toULongLong(&ok) : 0;
    return ok ? n : 0;
}

bool changesSchema(const QByteArray &tag)
{
    return tag.startsWith("CREATE") || tag.startsWith("ALTER") || tag.startsWith("DROP") || tag.startsWith("COMMENT");
}

bool numericType(quint32 oid)
{
    switch (oid) {
    case kInt2: case kInt4: case kInt8: case kOid: case kFloat4: case kFloat8: case kNumeric: return true;
    default: return false;
    }
}

// A server socket is a directory with .s.PGSQL.<port> in it, or the socket file itself.
QString socketFile(const ConnectTarget &t)
{
    const QString path = t.socketPath.isEmpty() ? QStringLiteral("/tmp") : t.socketPath;
    return QFileInfo(path).isDir() ? path + QStringLiteral("/.s.PGSQL.%1").arg(t.port) : path;
}

// "127.0.0.1:5432", "[::1]:5432"
QString hostAndPort(const QString &host, int port)
{
    return (host.contains(QLatin1Char(':')) ? QLatin1Char('[') + host + QLatin1Char(']') : host)
           + QLatin1Char(':') + QString::number(port);
}

#ifdef Q_OS_WIN
// Windows answers a refused connection only after sending the SYN twice more, about 2 s per
// address, and "localhost" tries ::1 and then 127.0.0.1. On the loopback interface no packet
// is lost, so the retries only delay the answer: this connects without them. Returns the
// connected socket; -1 with *handled false when an address is not loopback (Qt connects
// then), -1 with *handled true and *error set when every address failed.
qintptr connectLoopback(const QString &host, quint16 port, int timeoutMs, bool *handled, QString *error)
{
    *handled = false;
    QHostAddress literal;
    const QList<QHostAddress> addresses =
        literal.setAddress(host) ? QList<QHostAddress>{literal} : QHostInfo::fromName(host).addresses();
    if (addresses.isEmpty())
        return -1;
    for (const QHostAddress &a : addresses)
        if (!a.isLoopback())
            return -1;
    *handled = true;
    // Qt starts Winsock only once it opens a socket of its own; it may not have yet.
    static const int started = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data);
    }();
    if (started != 0) {
        *error = qt_error_string(started);
        return -1;
    }
    QElapsedTimer clock;
    clock.start();
    int lastError = 0;
    for (const QHostAddress &a : addresses) {
        sockaddr_storage storage{};
        int length = 0;
        if (a.protocol() == QAbstractSocket::IPv6Protocol) {
            auto *in6 = reinterpret_cast<sockaddr_in6 *>(&storage);
            in6->sin6_family = AF_INET6;
            in6->sin6_port = htons(port);
            const Q_IPV6ADDR bytes = a.toIPv6Address();
            memcpy(&in6->sin6_addr, bytes.c, 16);
            length = sizeof(sockaddr_in6);
        } else {
            auto *in4 = reinterpret_cast<sockaddr_in *>(&storage);
            in4->sin_family = AF_INET;
            in4->sin_port = htons(port);
            in4->sin_addr.s_addr = htonl(a.toIPv4Address());
            length = sizeof(sockaddr_in);
        }
        const SOCKET s = ::socket(storage.ss_family, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) {
            lastError = WSAGetLastError();
            continue;
        }
        TCP_INITIAL_RTO_PARAMETERS rto{TCP_INITIAL_RTO_UNSPECIFIED_RTT, TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS};
        DWORD returned = 0;
        // Best effort: without it the connection still works, only slower to fail.
        (void)WSAIoctl(s, SIO_TCP_INITIAL_RTO, &rto, sizeof(rto), nullptr, 0, &returned, nullptr, nullptr);
        u_long nonBlocking = 1;
        ioctlsocket(s, FIONBIO, &nonBlocking);
        int result = ::connect(s, reinterpret_cast<const sockaddr *>(&storage), length);
        if (result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
            const qint64 left = qMax<qint64>(0, timeoutMs - clock.elapsed());
            fd_set writable, failed;
            FD_ZERO(&writable);
            FD_ZERO(&failed);
            FD_SET(s, &writable);
            FD_SET(s, &failed);
            timeval wait{long(left / 1000), long(left % 1000) * 1000};
            const int ready = ::select(0, nullptr, &writable, &failed, &wait);
            if (ready == 0) {
                result = SOCKET_ERROR;
                WSASetLastError(WSAETIMEDOUT);
            } else if (FD_ISSET(s, &failed)) {
                int code = 0;
                int size = sizeof(code);
                getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&code), &size);
                result = SOCKET_ERROR;
                WSASetLastError(code ? code : WSAECONNREFUSED);
            } else {
                result = 0;
            }
        }
        if (result == 0)
            return qintptr(s);
        lastError = WSAGetLastError();
        closesocket(s);
    }
    // Qt's own wording, which QAbstractSocket would have given.
    if (lastError == WSAECONNREFUSED)
        *error = QCoreApplication::translate("QNativeSocketEngine", "Connection refused");
    else if (lastError == WSAETIMEDOUT)
        *error = QCoreApplication::translate("QNativeSocketEngine", "Network operation timed out");
    else
        *error = qt_error_string(lastError);
    return -1;
}
#endif

QByteArray hmac(const QByteArray &key, const QByteArray &data)
{
    return QMessageAuthenticationCode::hash(data, key, QCryptographicHash::Sha256);
}

QByteArray sha256(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

QByteArray md5Hex(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex();
}

// "a=1,b=2" -> {a: 1, b: 2}
QHash<char, QByteArray> scramAttributes(const QByteArray &text)
{
    QHash<char, QByteArray> out;
    for (const QByteArray &part : text.split(','))
        if (part.size() >= 2 && part[1] == '=')
            out.insert(part[0], part.mid(2));
    return out;
}

} // namespace

PgClient::PgClient() = default;

PgClient::~PgClient()
{
    close();
}

QString PgClient::clientLibrary()
{
    return QStringLiteral("PostgreSQL protocol 3.0 (Qt Network %1)").arg(QString::fromLatin1(qVersion()));
}

bool PgClient::connect(const ConnectTarget &target, QString *error, ErrorKind *errorKind)
{
    close();
    m_target = target;
    if (errorKind)
        *errorKind = ErrorKind::Other;
    QString message;
    if (!openSocket(target, &message) || !negotiateTls(target, &message) || !authenticate(target, &message, errorKind)) {
        close();
        if (error)
            *error = message.isEmpty() ? Text::tr("サーバーとの接続が切れました。") : message;
        return false;
    }
    return true;
}

bool PgClient::openSocket(const ConnectTarget &t, QString *error)
{
    if (t.hostType == HostType::Socket) {
        m_local = std::make_unique<QLocalSocket>();
        m_local->connectToServer(socketFile(t));
        if (!m_local->waitForConnected(kConnectTimeoutMs)) {
            *error = m_local->errorString();
            return false;
        }
        m_device = m_local.get();
        return true;
    }
    const QString host = t.host.isEmpty() ? QStringLiteral("127.0.0.1") : t.host;
    // The socket's own message ("Connection refused") does not say where it tried.
    const auto fail = [&](const QString &reason) {
        *error = Text::tr("%1 に接続できません（%2）").arg(hostAndPort(host, t.port), reason);
        return false;
    };
    m_tcp = std::make_unique<QSslSocket>();
    m_tcp->setProxy(QNetworkProxy::NoProxy);
    bool connected = false;
#ifdef Q_OS_WIN
    bool handled = false;
    QString reason;
    const qintptr fd = connectLoopback(host, quint16(t.port), kConnectTimeoutMs, &handled, &reason);
    if (handled && fd == -1)
        return fail(reason);
    if (handled) {
        if (!m_tcp->setSocketDescriptor(fd)) {
            closesocket(SOCKET(fd));
            return fail(m_tcp->errorString());
        }
        m_tcp->setPeerVerifyName(host);  // verify-full checks the certificate against it
        connected = true;
    }
#endif
    if (!connected) {
        m_tcp->connectToHost(host, quint16(t.port));
        if (!m_tcp->waitForConnected(kConnectTimeoutMs))
            return fail(m_tcp->errorString());
    }
    m_tcp->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    m_tcp->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
    m_device = m_tcp.get();
    return true;
}

// SslMode follows libpq's sslmode: Preferred = prefer, Required = require (no certificate
// check), VerifyCa = verify-ca (chain only), VerifyIdentity = verify-full (chain and host name).
bool PgClient::negotiateTls(const ConnectTarget &t, QString *error)
{
    const SslMode mode = t.ssl.mode;
    if (!m_tcp || mode == SslMode::Disabled)
        return true;
    const bool required = mode != SslMode::Preferred;
    if (!QSslSocket::supportsSsl()) {
        if (required)
            *error = Text::tr("この環境では TLS を使えません。SSL モードを PREFERRED か DISABLED にしてください。");
        return !required;
    }
    QByteArray request;
    appendInt32(request, 8);
    appendInt32(request, kSslRequest);
    if (!send(request)) {
        *error = m_tcp->errorString();
        return false;
    }
    // One byte answers; nothing else follows until the handshake starts.
    while (m_tcp->bytesAvailable() < 1) {
        if (!m_tcp->waitForReadyRead(kConnectTimeoutMs)) {
            *error = m_tcp->errorString();
            return false;
        }
    }
    char answer = 0;
    m_tcp->read(&answer, 1);
    if (answer == 'N') {
        if (required)
            *error = Text::tr("サーバーが TLS 接続を受け付けていません。");
        return !required;
    }
    if (answer != 'S') {
        *error = Text::tr("サーバーから想定外の応答がありました。");
        return false;
    }

    QSslConfiguration conf = m_tcp->sslConfiguration();
    const bool verify = mode == SslMode::VerifyCa || mode == SslMode::VerifyIdentity;
    conf.setPeerVerifyMode(verify ? QSslSocket::VerifyPeer : QSslSocket::VerifyNone);
    if (verify && !t.ssl.caPath.isEmpty()) {
        const QList<QSslCertificate> cas = QSslCertificate::fromPath(t.ssl.caPath);
        if (cas.isEmpty()) {
            *error = Text::tr("CA 証明書を読み込めません: %1").arg(t.ssl.caPath);
            return false;
        }
        conf.setCaCertificates(cas);
    }
    if (!t.ssl.certPath.isEmpty() && !t.ssl.keyPath.isEmpty()) {
        const QList<QSslCertificate> certs = QSslCertificate::fromPath(t.ssl.certPath);
        QFile keyFile(t.ssl.keyPath);
        if (certs.isEmpty() || !keyFile.open(QIODevice::ReadOnly)) {
            *error = Text::tr("クライアント証明書か秘密鍵を読み込めません。");
            return false;
        }
        const QByteArray pem = keyFile.readAll();
        QSslKey key(pem, QSsl::Rsa);
        if (key.isNull())
            key = QSslKey(pem, QSsl::Ec);
        if (key.isNull()) {
            *error = Text::tr("秘密鍵を読み込めません: %1").arg(t.ssl.keyPath);
            return false;
        }
        conf.setLocalCertificate(certs.first());
        conf.setPrivateKey(key);
    }
    m_tcp->setSslConfiguration(conf);
    if (mode == SslMode::VerifyCa) {
        // verify-ca checks the chain only.
        QSslSocket *socket = m_tcp.get();
        QObject::connect(socket, &QSslSocket::sslErrors, socket, [socket](const QList<QSslError> &errors) {
            for (const QSslError &e : errors)
                if (e.error() != QSslError::HostNameMismatch)
                    return;
            socket->ignoreSslErrors();
        });
    }
    m_tcp->startClientEncryption();
    if (!m_tcp->waitForEncrypted(kConnectTimeoutMs)) {
        QStringList reasons;
        for (const QSslError &e : m_tcp->sslHandshakeErrors())
            reasons << e.errorString();
        *error = reasons.isEmpty() ? m_tcp->errorString() : reasons.join(QLatin1Char('\n'));
        return false;
    }
    return true;
}

bool PgClient::authenticate(const ConnectTarget &t, QString *error, ErrorKind *errorKind)
{
    const QByteArray user = t.user.toUtf8();
    const QByteArray password = t.password.toUtf8();
    QByteArray startup;
    appendInt32(startup, kProtocol30);
    const auto parameter = [&](const char *name, const QByteArray &value) {
        startup += cstring(name);
        startup += cstring(value);
    };
    parameter("user", user);
    if (!t.database.isEmpty())
        parameter("database", t.database.toUtf8());
    parameter("application_name", "Siren");
    parameter("client_encoding", "UTF8");
    parameter("DateStyle", "ISO");
    startup += '\0';
    QByteArray packet;
    appendInt32(packet, qint32(startup.size() + 4));
    packet += startup;
    if (!send(packet)) {
        *error = m_device->errorString();
        return false;
    }

    QByteArray clientFirstBare;
    QByteArray clientNonce;
    QByteArray authMessage;
    QByteArray saltedPassword;
    const auto unsupported = [&](const QString &what) {
        *error = Text::tr("このサーバーの認証方式（%1）には対応していません。").arg(what);
        return false;
    };
    while (true) {
        Message m;
        if (!readMessage(&m)) {
            *error = Text::tr("認証の途中でサーバーとの接続が切れました。");
            return false;
        }
        Reader r(m.body);
        switch (m.type) {
        case 'R': {
            const qint32 code = r.int32();
            switch (code) {
            case 0:  // AuthenticationOk
                break;
            case 3:  // AuthenticationCleartextPassword
                if (!sendMessage('p', cstring(password)))
                    return false;
                break;
            case 5: {  // AuthenticationMD5Password
                const QByteArray salt = r.bytes(4);
                const QByteArray hashed = "md5" + md5Hex(md5Hex(password + user) + salt);
                if (!sendMessage('p', cstring(hashed)))
                    return false;
                break;
            }
            case 10: {  // AuthenticationSASL
                QList<QByteArray> mechanisms;
                for (QByteArray name = r.cstring(); !name.isEmpty(); name = r.cstring())
                    mechanisms << name;
                if (!mechanisms.contains("SCRAM-SHA-256"))
                    return unsupported(QString::fromUtf8(mechanisms.join(", ")));
                QByteArray random(18, '\0');
                for (char &c : random)
                    c = char(QRandomGenerator::system()->bounded(256));
                clientNonce = random.toBase64();
                // The user name comes from the startup message; SCRAM's is left empty.
                clientFirstBare = "n=,r=" + clientNonce;
                const QByteArray clientFirst = "n,," + clientFirstBare;
                QByteArray body = cstring("SCRAM-SHA-256");
                appendInt32(body, qint32(clientFirst.size()));
                body += clientFirst;
                if (!sendMessage('p', body))
                    return false;
                break;
            }
            case 11: {  // AuthenticationSASLContinue
                const QByteArray serverFirst = r.rest();
                const auto attrs = scramAttributes(serverFirst);
                const QByteArray nonce = attrs.value('r');
                const QByteArray salt = QByteArray::fromBase64(attrs.value('s'));
                const int iterations = attrs.value('i').toInt();
                if (!nonce.startsWith(clientNonce) || salt.isEmpty() || iterations <= 0) {
                    *error = Text::tr("サーバーの SCRAM 応答が正しくありません。");
                    return false;
                }
                saltedPassword = QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, password, salt, iterations, 32);
                const QByteArray clientKey = hmac(saltedPassword, "Client Key");
                const QByteArray finalWithoutProof = "c=biws,r=" + nonce;
                authMessage = clientFirstBare + ',' + serverFirst + ',' + finalWithoutProof;
                const QByteArray signature = hmac(sha256(clientKey), authMessage);
                QByteArray proof = clientKey;
                for (int i = 0; i < proof.size(); ++i)
                    proof[i] = char(proof[i] ^ signature[i]);
                if (!sendMessage('p', finalWithoutProof + ",p=" + proof.toBase64()))
                    return false;
                break;
            }
            case 12: {  // AuthenticationSASLFinal: the server proves it knows the password too
                const QByteArray expected = hmac(hmac(saltedPassword, "Server Key"), authMessage);
                if (QByteArray::fromBase64(scramAttributes(r.rest()).value('v')) != expected) {
                    *error = Text::tr("サーバーの SCRAM 署名が一致しません。");
                    return false;
                }
                break;
            }
            case 7: return unsupported(QStringLiteral("GSSAPI"));
            case 9: return unsupported(QStringLiteral("SSPI"));
            default: return unsupported(QString::number(code));
            }
            break;
        }
        case 'S': {
            const QByteArray name = r.cstring();
            m_parameters.insert(name, QString::fromUtf8(r.cstring()));
            break;
        }
        case 'K':
            m_pid = quint32(r.int32());
            m_secret = quint32(r.int32());
            break;
        case 'E': {
            const ServerError e = parseError(m.body);
            *error = e.text;
            if (errorKind && (e.code == QLatin1String("3D000")))
                *errorKind = ErrorKind::UnknownDatabase;
            return false;
        }
        case 'Z':
            m_transaction = m.body.isEmpty() ? 'I' : m.body.at(0);
            return true;
        default:  // NoticeResponse, NegotiateProtocolVersion
            break;
        }
    }
}

void PgClient::close()
{
    if (m_device && m_device->isOpen()) {
        const QByteArray terminate = message('X');
        m_device->write(terminate);
        m_device->waitForBytesWritten(100);
    }
    m_device = nullptr;
    if (m_tcp) {
        m_tcp->abort();
        m_tcp.reset();
    }
    if (m_local) {
        m_local->abort();
        m_local.reset();
    }
    m_buffer.clear();
    m_read = 0;
    m_closing = false;
    m_parameters.clear();
    m_pid = 0;
    m_secret = 0;
    m_transaction = 'I';
    m_tables.clear();
}

bool PgClient::send(const QByteArray &bytes) const
{
    if (!m_device || m_device->write(bytes) != bytes.size())
        return false;
    while (m_device->bytesToWrite() > 0)
        if (!m_device->waitForBytesWritten(-1))
            return false;
    return true;
}

bool PgClient::sendMessage(char type, const QByteArray &body) const
{
    return send(message(type, body));
}

bool PgClient::takeMessage(Message *m) const
{
    const qsizetype available = m_buffer.size() - m_read;
    if (available < 5)
        return false;
    const qint32 length = qFromBigEndian<qint32>(m_buffer.constData() + m_read + 1);
    if (length < 4 || available < 1 + qsizetype(length))
        return false;
    m->type = m_buffer[m_read];
    m->body = m_buffer.mid(m_read + 5, length - 4);
    m_read += 1 + length;
    return true;
}

void PgClient::receive() const
{
    // Parsed messages are dropped in one go per read, not one by one.
    if (m_read > 0) {
        m_buffer.remove(0, m_read);
        m_read = 0;
    }
    m_buffer += m_device->readAll();
}

bool PgClient::readMessage(Message *m) const
{
    if (!m_device)
        return false;
    while (!takeMessage(m)) {
        if (m_device->bytesAvailable() == 0 && !m_device->waitForReadyRead(-1) && m_device->bytesAvailable() == 0)
            return false;
        receive();
    }
    return true;
}

bool PgClient::drainUnsolicited() const
{
    m_device->waitForReadyRead(0);
    if (m_device->bytesAvailable() > 0)
        receive();
    Message m;
    while (takeMessage(&m)) {
        // Between statements an ErrorResponse is always FATAL: the server is about to close.
        if (m.type == 'E')
            m_closing = true;
    }
    return !m_closing;
}

bool PgClient::isAlive() const
{
    if (!m_device || m_closing)
        return false;
    if (!drainUnsolicited())
        return false;
    if (m_tcp)
        return m_tcp->state() == QAbstractSocket::ConnectedState;
    return m_local && m_local->state() == QLocalSocket::ConnectedState;
}

void PgClient::lost(QueryResult *result, Delivery delivery)
{
    result->error = Text::tr("Lost connection to server");
    result->sqlState.clear();
    result->delivery = delivery;
    close();
}

void PgClient::describeColumns(QueryResult *result, const QByteArray &body, QList<Column> *columns)
{
    Reader r(body);
    const int count = r.int16();
    result->hasResultSet = true;
    result->columns.clear();
    columns->clear();
    for (int i = 0; i < count; ++i) {
        ColumnInfo info;
        info.name = QString::fromUtf8(r.cstring());
        Column c;
        c.tableOid = quint32(r.int32());
        c.attnum = r.int16();
        c.typeOid = quint32(r.int32());
        r.int16();  // typlen
        r.int32();  // typmod
        r.int16();  // format
        info.numeric = numericType(c.typeOid);
        info.binary = c.typeOid == kBytea;
        result->columns << info;
        *columns << c;
    }
}

Row PgClient::decodeRow(const QByteArray &body, const QList<Column> &columns) const
{
    Reader r(body);
    const int count = r.int16();
    Row row;
    row.reserve(count);
    for (int i = 0; i < count; ++i) {
        const qint32 length = r.int32();
        if (length < 0) {
            row << QVariant();
            continue;
        }
        const QByteArray value = r.bytes(length);
        const quint32 type = columns.value(i).typeOid;
        if (type == kBytea && value.startsWith("\\x"))
            row << QVariant(QByteArray::fromHex(value.mid(2)));
        else if (type == kBytea)
            row << QVariant(value);
        else if (type == kBool)
            row << QVariant(value == "t" ? QStringLiteral("true") : value == "f" ? QStringLiteral("false") : QString::fromUtf8(value));
        else
            row << QVariant(QString::fromUtf8(value));
    }
    return row;
}

QueryResult PgClient::queryBytes(const QByteArray &sql, const Fetch &fetch)
{
    if (!isAlive()) {
        QueryResult result;
        lost(&result, Delivery::NotSent);
        return result;
    }
    QElapsedTimer timer;
    timer.start();
    bool multiple = false;
    QueryResult result = extendedQuery(sql, fetch, &multiple);
    if (multiple && isOpen())
        result = simpleQuery(sql, fetch);
    result.elapsedMs = timer.elapsed();
    return result;
}

QueryResult PgClient::extendedQuery(const QByteArray &sql, const Fetch &fetch, bool *multipleStatements)
{
    QueryResult result;
    QList<Column> columns;
    const bool limited = !fetch.sink && fetch.rowLimit > 0;
    // One row more than the limit tells whether there were more.
    const qint32 batch = fetch.sink ? kExportBatchRows : limited ? fetch.rowLimit + 1 : 0;
    const auto execute = [&] {
        QByteArray body = cstring({});
        appendInt32(body, batch);
        return message('E', body) + message('H');
    };

    QByteArray parse = cstring({}) + cstring(sql);
    appendInt16(parse, 0);
    QByteArray bind = cstring({}) + cstring({});
    appendInt16(bind, 0);  // parameter formats
    appendInt16(bind, 0);  // parameters
    appendInt16(bind, 0);  // result formats: all text
    if (!send(message('P', parse) + message('B', bind) + message('D', "P" + cstring({})) + execute())) {
        lost(&result, Delivery::NotSent);
        return result;
    }

    bool synced = false;
    bool stopped = false;
    QByteArray tag;
    const auto sync = [&] {
        synced = true;
        return sendMessage('S', {});
    };
    while (true) {
        Message m;
        if (!readMessage(&m)) {
            lost(&result, Delivery::Unknown);
            return result;
        }
        switch (m.type) {
        case 'T': describeColumns(&result, m.body, &columns); break;
        case 'D': {
            if (stopped)
                break;
            const Row row = decodeRow(m.body, columns);
            if (fetch.sink) {
                if (!fetch.sink(result, row)) {
                    stopped = true;
                    result.truncated = true;
                }
            } else if (limited && result.rows.size() >= fetch.rowLimit) {
                result.truncated = true;
            } else {
                result.rows << row;
            }
            break;
        }
        case 's':  // PortalSuspended: the batch is out
            if (fetch.sink && !stopped) {
                if (!send(execute())) {
                    lost(&result, Delivery::Unknown);
                    return result;
                }
            } else if (!synced && !sync()) {
                lost(&result, Delivery::Unknown);
                return result;
            }
            break;
        case 'C':
            tag = Reader(m.body).cstring();
            [[fallthrough]];
        case 'I':  // EmptyQueryResponse
            if (!synced && !sync()) {
                lost(&result, Delivery::Unknown);
                return result;
            }
            break;
        case 'E': {
            const ServerError e = parseError(m.body);
            // Several statements in one text: the extended protocol takes one at a time.
            if (e.code == QLatin1String("42601") && !e.hasPosition && !result.hasResultSet && tag.isEmpty())
                *multipleStatements = true;
            applyError(&result, e);
            if (!synced && !sync()) {
                lost(&result, Delivery::Unknown);
                return result;
            }
            break;
        }
        case 'G':  // CopyInResponse: there is no data to send
            sendMessage('f', cstring("COPY FROM STDIN is not supported"));
            break;
        case 'S': {
            Reader r(m.body);
            const QByteArray name = r.cstring();
            m_parameters.insert(name, QString::fromUtf8(r.cstring()));
            break;
        }
        case 'Z':
            m_transaction = m.body.isEmpty() ? 'I' : m.body.at(0);
            if (changesSchema(tag))
                m_tables.clear();
            if (result.ok() && !result.hasResultSet)
                result.affectedRows = tagCount(tag);
            if (result.ok() && result.hasResultSet)
                fillTableMeta(&result, columns);
            return result;
        default:  // ParseComplete, BindComplete, NoData, notices, COPY OUT data
            break;
        }
    }
}

QueryResult PgClient::simpleQuery(const QByteArray &sql, const Fetch &fetch, bool describeTables)
{
    QueryResult result;
    QList<Column> columns;
    if (!sendMessage('Q', cstring(sql))) {
        lost(&result, Delivery::NotSent);
        return result;
    }
    // The first statement with rows gives the result set, the first without gives the count.
    bool keeping = false;
    bool stopped = false;
    bool counted = false;
    bool schemaChanged = false;
    while (true) {
        Message m;
        if (!readMessage(&m)) {
            lost(&result, Delivery::Unknown);
            return result;
        }
        switch (m.type) {
        case 'T':
            keeping = !result.hasResultSet;
            if (keeping)
                describeColumns(&result, m.body, &columns);
            break;
        case 'D': {
            if (!keeping || stopped)
                break;
            const Row row = decodeRow(m.body, columns);
            if (fetch.sink) {
                if (!fetch.sink(result, row)) {
                    stopped = true;
                    result.truncated = true;
                }
            } else if (fetch.rowLimit > 0 && result.rows.size() >= fetch.rowLimit) {
                result.truncated = true;
            } else {
                result.rows << row;
            }
            break;
        }
        case 'C': {
            const QByteArray tag = Reader(m.body).cstring();
            schemaChanged = schemaChanged || changesSchema(tag);
            if (!keeping && !counted && !result.hasResultSet) {
                result.affectedRows = tagCount(tag);
                counted = true;
            }
            keeping = false;
            break;
        }
        case 'E': applyError(&result, parseError(m.body)); break;
        case 'G': sendMessage('f', cstring("COPY FROM STDIN is not supported")); break;
        case 'S': {
            Reader r(m.body);
            const QByteArray name = r.cstring();
            m_parameters.insert(name, QString::fromUtf8(r.cstring()));
            break;
        }
        case 'Z':
            m_transaction = m.body.isEmpty() ? 'I' : m.body.at(0);
            if (schemaChanged)
                m_tables.clear();
            if (describeTables && result.ok() && result.hasResultSet)
                fillTableMeta(&result, columns);
            return result;
        default: break;
        }
    }
}

// The protocol names a column's table by oid only; its name, and whether the column is part
// of the primary key, come from the catalog once per table.
void PgClient::fillTableMeta(QueryResult *result, const QList<Column> &columns)
{
    QSet<quint32> missing;
    for (const Column &c : columns)
        if (c.tableOid != 0 && !m_tables.contains(c.tableOid))
            missing.insert(c.tableOid);
    if (!missing.isEmpty() && m_transaction != 'E') {
        QStringList oids;
        for (quint32 oid : missing)
            oids << QString::number(oid);
        const QString sql =
            QStringLiteral("SELECT a.attrelid, a.attnum, c.relname, a.attnotnull, "
                           "(a.attidentity <> '' OR COALESCE(pg_catalog.pg_get_expr(d.adbin, d.adrelid), '') LIKE 'nextval(%'), "
                           "COALESCE(a.attnum = ANY (SELECT unnest(ix.indkey::int2[]) FROM pg_catalog.pg_index ix "
                           "WHERE ix.indrelid = a.attrelid AND ix.indisprimary), false) "
                           "FROM pg_catalog.pg_attribute a JOIN pg_catalog.pg_class c ON c.oid = a.attrelid "
                           "LEFT JOIN pg_catalog.pg_attrdef d ON d.adrelid = a.attrelid AND d.adnum = a.attnum "
                           "WHERE a.attrelid IN (%1) AND a.attnum > 0 AND NOT a.attisdropped")
                .arg(oids.join(QLatin1Char(',')));
        const QueryResult meta = simpleQuery(sql.toUtf8(), {}, false);
        if (meta.ok()) {
            for (quint32 oid : missing)
                m_tables.insert(oid, {});
            for (const Row &row : meta.rows) {
                TableMeta &t = m_tables[row.value(0).toUInt()];
                t.name = row.value(2).toString();
                quint8 flags = 0;
                if (row.value(3).toString() == QLatin1String("true"))
                    flags |= NotNull;
                if (row.value(4).toString() == QLatin1String("true"))
                    flags |= AutoIncrement;
                if (row.value(5).toString() == QLatin1String("true"))
                    flags |= PrimaryKey;
                t.flags.insert(row.value(1).toInt(), flags);
            }
        }
    }
    for (int i = 0; i < columns.size() && i < result->columns.size(); ++i) {
        const auto it = m_tables.constFind(columns[i].tableOid);
        if (it == m_tables.constEnd())
            continue;
        ColumnInfo &info = result->columns[i];
        info.table = it->name;
        const quint8 flags = it->flags.value(columns[i].attnum);
        info.notNull = flags & NotNull;
        info.autoIncrement = flags & AutoIncrement;
        info.primaryKey = flags & PrimaryKey;
    }
}

QString PgClient::serverVersion() const
{
    const QString version = m_parameters.value("server_version");
    return version.isEmpty() ? QString() : QStringLiteral("PostgreSQL ") + version.section(QLatin1Char(' '), 0, 0);
}

QString PgClient::tlsVersion() const
{
    if (!m_tcp || !m_tcp->isEncrypted())
        return {};
    switch (m_tcp->sessionProtocol()) {
    case QSsl::TlsV1_3: return QStringLiteral("TLSv1.3");
    case QSsl::TlsV1_2: return QStringLiteral("TLSv1.2");
    default: return QStringLiteral("TLS");
    }
}

QString PgClient::currentDatabase()
{
    const QueryResult r = query(QStringLiteral("SELECT current_schema()"));
    return r.ok() ? r.rows.value(0).value(0).toString() : QString();
}

Canceller PgClient::canceller() const
{
    return [target = m_target, pid = m_pid, secret = m_secret]() -> QString {
        if (pid == 0)
            return {};
        QByteArray packet;
        appendInt32(packet, 16);
        appendInt32(packet, kCancelRequest);
        appendInt32(packet, qint32(pid));
        appendInt32(packet, qint32(secret));
        // The server reads the request and closes the connection without answering.
        if (target.hostType == HostType::Socket) {
            QLocalSocket socket;
            socket.connectToServer(socketFile(target));
            if (!socket.waitForConnected(kConnectTimeoutMs))
                return socket.errorString();
            socket.write(packet);
            socket.waitForBytesWritten(kConnectTimeoutMs);
            socket.waitForDisconnected(1000);
            return {};
        }
        QTcpSocket socket;
        socket.setProxy(QNetworkProxy::NoProxy);
        socket.connectToHost(target.host.isEmpty() ? QStringLiteral("127.0.0.1") : target.host, quint16(target.port));
        if (!socket.waitForConnected(kConnectTimeoutMs))
            return socket.errorString();
        socket.write(packet);
        socket.waitForBytesWritten(kConnectTimeoutMs);
        socket.waitForDisconnected(1000);
        return {};
    };
}
