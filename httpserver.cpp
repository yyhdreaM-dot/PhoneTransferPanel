#include "httpserver.h"

#include "multipartparser.h"
#include "uploadpage.h"

#include <QAbstractSocket>
#include <QDate>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <algorithm>
#include <limits>
#include <memory>
#include <vector>

namespace {
constexpr qsizetype kMaxRequestHeadBytes = 32 * 1024;
constexpr int kMaxConnections = 16;
constexpr int kMaxFilesPerBatch = 1000;
constexpr qint64 kMaxRequestBodyBytes = HttpServer::MaxBatchBytes + 16LL * 1024 * 1024;
constexpr qint64 kProgressIntervalMs = 100;
// A small burst keeps TCP from stalling at the start of a throttled transfer.
constexpr qint64 kRateBurstBytes = 128 * 1024;

QByteArray statusText(int status)
{
    switch (status) {
    case 200: return "OK";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    case 507: return "Insufficient Storage";
    default: return "Error";
    }
}

QByteArray headerValue(const QByteArray &headers, const QByteArray &name)
{
    const QList<QByteArray> lines = headers.split('\n');
    for (QByteArray line : lines) {
        if (line.endsWith('\r'))
            line.chop(1);
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0)
            continue;
        if (line.left(colon).trimmed().compare(name, Qt::CaseInsensitive) == 0)
            return line.mid(colon + 1).trimmed();
    }
    return {};
}

// Reads `name` from a raw query string. Only the plain, non-encoded value is
// needed: the token is restricted to [A-Za-z0-9].
QByteArray queryParameter(const QByteArray &queryString, const QByteArray &name)
{
    const QList<QByteArray> pairs = queryString.split('&');
    for (const QByteArray &pair : pairs) {
        const qsizetype equals = pair.indexOf('=');
        const QByteArray key = equals >= 0 ? pair.left(equals) : pair;
        if (key != name)
            continue;
        return equals >= 0 ? pair.mid(equals + 1) : QByteArray();
    }
    return {};
}

QString unescapeQuoted(const QString &value)
{
    QString result;
    result.reserve(value.size());
    for (qsizetype index = 0; index < value.size(); ++index) {
        if (value.at(index) == QLatin1Char('\\') && index + 1 < value.size()) {
            result.append(value.at(++index));
        } else {
            result.append(value.at(index));
        }
    }
    return result;
}

QString fileNameFromDisposition(const QByteArray &headers)
{
    const QByteArray dispositionRaw = headerValue(headers, "content-disposition");
    if (dispositionRaw.isEmpty())
        return {};

    const QString disposition = QString::fromUtf8(dispositionRaw).trimmed();
    if (!disposition.startsWith(QStringLiteral("form-data"), Qt::CaseInsensitive))
        return {};

    // filename* uses RFC 5987 percent encoding and is preferred when present.
    const QRegularExpression extendedExpression(
        QStringLiteral("filename\\*\\s*=\\s*([^;\\r\\n]+)"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch extendedMatch = extendedExpression.match(disposition);
    if (extendedMatch.hasMatch()) {
        QString encoded = extendedMatch.captured(1).trimmed();
        if (encoded.startsWith(QLatin1Char('"')) && encoded.endsWith(QLatin1Char('"')))
            encoded = encoded.mid(1, encoded.size() - 2);

        const qsizetype marker = encoded.indexOf(QStringLiteral("''"));
        if (marker >= 0)
            encoded = encoded.mid(marker + 2);
        const QString decoded = QUrl::fromPercentEncoding(encoded.toUtf8());
        if (!decoded.isEmpty())
            return decoded;
    }

    const QRegularExpression quotedExpression(
        QStringLiteral("filename\\s*=\\s*\"((?:\\\\.|[^\"\\\\])*)\""),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch quotedMatch = quotedExpression.match(disposition);
    if (quotedMatch.hasMatch())
        return unescapeQuoted(quotedMatch.captured(1));

    const QRegularExpression plainExpression(
        QStringLiteral("filename\\s*=\\s*([^;\\r\\n]+)"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch plainMatch = plainExpression.match(disposition);
    if (!plainMatch.hasMatch())
        return {};

    QString value = plainMatch.captured(1).trimmed();
    if (value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
        value = value.mid(1, value.size() - 2);
    return value;
}

QByteArray boundaryFromContentType(const QByteArray &contentType)
{
    const QRegularExpression expression(
        QStringLiteral("boundary\\s*=\\s*(?:\"([^\"]+)\"|([^;\\s]+))"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = expression.match(QString::fromLatin1(contentType));
    if (!match.hasMatch())
        return {};
    const QString value = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
    if (value.isEmpty() || value.size() > 200
        || value.contains(QLatin1Char('\r')) || value.contains(QLatin1Char('\n'))) {
        return {};
    }
    return value.toUtf8();
}

QString splitExtension(const QString &name)
{
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0)
        return {};
    const QString extension = name.mid(dot);
    return extension.toUtf8().size() <= 32 ? extension : QString();
}
} // namespace

struct HttpServer::Part {
    QString id;
    QString fileName;
    QString path;
    QString directory;
    bool directoryCreated = false;
    std::unique_ptr<QSaveFile> file;
    qint64 bytes = 0;
    bool committed = false;
    QElapsedTimer progressClock;
};

struct HttpServer::Connection {
    QTcpSocket *socket = nullptr;
    QByteArray incoming;
    std::unique_ptr<MultipartParser> parser;
    std::vector<std::unique_ptr<Part>> parts;
    bool headersParsed = false;
    bool isUpload = false;
    bool resolved = false;
    bool responded = false;
    bool success = false;
    bool rateTimerPending = false;
    quint64 rateGeneration = 0;
    qint64 contentLength = 0;
    qint64 bodyBytes = 0;
    qint64 fileBytes = 0;
    int failureStatus = 400;
    QElapsedTimer rateClock;
    qint64 rateBytes = 0;
};

QString HttpServer::generateAccessToken()
{
    static const QString upper = QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    static const QString lower = QStringLiteral("abcdefghijklmnopqrstuvwxyz");
    static const QString digits = QStringLiteral("0123456789");
    const QString alphabet = upper + lower + digits;

    auto pick = [](const QString &from) {
        return from.at(QRandomGenerator::system()->bounded(int(from.size())));
    };

    // Guarantee every character class, then fill the remaining 13 positions
    // and shuffle so the fixed classes are not in a predictable order.
    QString token;
    token.reserve(16);
    token.append(pick(upper));
    token.append(pick(lower));
    token.append(pick(digits));
    while (token.size() < 16)
        token.append(pick(alphabet));

    for (qsizetype index = token.size() - 1; index > 0; --index) {
        const qsizetype swapWith =
            QRandomGenerator::system()->bounded(int(index) + 1);
        std::swap(token[index], token[swapWith]);
    }
    return token;
}

HttpServer::HttpServer(QObject *parent)
    : QObject(parent)
{
    m_server.setMaxPendingConnections(kMaxConnections);
    connect(&m_server, &QTcpServer::newConnection, this, &HttpServer::acceptConnections);
}

HttpServer::~HttpServer()
{
    // MainWindow's slots must not run while its children are being destroyed.
    stopInternal(false, false);
}

bool HttpServer::start(quint16 port)
{
    if (m_server.isListening())
        return true;

    m_errorString.clear();
    m_server.close();

    if (!m_server.listen(QHostAddress::AnyIPv4, port)) {
        m_errorString = m_server.errorString();
        return false;
    }

    emit started(m_server.serverPort());
    return true;
}

void HttpServer::stop()
{
    stopInternal(true, true);
}

void HttpServer::stopInternal(bool notifyUi, bool emitSignal)
{
    const bool wasRunning = m_server.isListening() || !m_connections.isEmpty();

    m_server.close();

    const QList<Connection *> connections = m_connections.values();
    m_connections.clear();

    for (Connection *connection : connections) {
        if (connection->socket)
            QObject::disconnect(connection->socket, nullptr, this, nullptr);

        if (!connection->resolved && connection->isUpload) {
            if (notifyUi)
                failBatch(connection, 0, QStringLiteral("接收服务已停止"), false);
            else
                rollbackParts(connection);
        } else if (!connection->resolved) {
            rollbackParts(connection);
        }

        if (connection->socket) {
            connection->socket->abort();
            connection->socket->deleteLater();
            connection->socket = nullptr;
        }
        delete connection;
    }

    m_reservedPaths.clear();

    if (emitSignal && wasRunning)
        emit stopped();
}

void HttpServer::setDestinationDirectory(const QString &path)
{
    m_destinationDirectory = QDir(path).absolutePath();
}

void HttpServer::setRateLimit(qint64 bytesPerSecond)
{
    m_rateLimit = qMax<qint64>(0, bytesPerSecond);
}

void HttpServer::setAccessToken(const QString &token)
{
    m_accessToken = token;
}

bool HttpServer::requestIsAuthorized(const QByteArray &presentedToken) const
{
    const QByteArray expected = m_accessToken.toUtf8();
    if (expected.isEmpty() || presentedToken.isEmpty())
        return false;

    // Compare every byte so a wrong token cannot be recovered from timing.
    if (presentedToken.size() != expected.size())
        return false;

    unsigned char difference = 0;
    for (qsizetype index = 0; index < expected.size(); ++index)
        difference |= static_cast<unsigned char>(expected.at(index)
                                                 ^ presentedToken.at(index));
    return difference == 0;
}

void HttpServer::respondAuthRequired(Connection *connection)
{
    static const char kPage[] =
        "<!doctype html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        "<title>需要访问令牌</title><style>"
        "body{margin:0;min-height:100vh;display:flex;align-items:center;"
        "justify-content:center;background:#0f1218;color:#e6ebf5;"
        "font:15px/1.6 ui-monospace,SFMono-Regular,Menlo,monospace}"
        "main{max-width:22rem;padding:28px;border:1px solid #2a3242;"
        "border-radius:10px;background:#141922}"
        "h1{margin:0 0 10px;font-size:17px;letter-spacing:.04em;color:#7dd3fc}"
        "p{margin:0;color:#9aa6bb}strong{color:#e6ebf5}</style></head><body>"
        "<main><h1>LINK REQUIRED // 需要令牌</h1>"
        "<p>这个地址需要电脑面板上当前显示的访问令牌。"
        "请用手机扫描电脑上的二维码，或复制完整的接收地址。</p>"
        "<p style=\"margin-top:10px\">每次启动程序都会生成新令牌，旧链接立即失效。</p>"
        "</main></body></html>";
    respond(connection, 403, "text/html; charset=utf-8",
            QByteArray(kPage, qsizetype(qstrlen(kPage))));
}

void HttpServer::acceptConnections()
{
    while (m_server.hasPendingConnections()) {
        QTcpSocket *socket = m_server.nextPendingConnection();

        if (m_connections.size() >= kMaxConnections) {
            const QByteArray body("Too many connections");
            const QByteArray response =
                "HTTP/1.1 503 Service Unavailable\r\n"
                "Connection: close\r\n"
                "Content-Type: text/plain; charset=utf-8\r\n"
                "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
            socket->write(response);
            socket->disconnectFromHost();
            socket->deleteLater();
            continue;
        }

        auto *connection = new Connection;
        connection->socket = socket;
        m_connections.insert(socket, connection);

        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);

        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            readRequest(socket);
        });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            removeConnection(socket, QStringLiteral("连接已中断"));
        });

        if (socket->bytesAvailable() > 0)
            readRequest(socket);
    }
}

void HttpServer::readRequest(QTcpSocket *socket)
{
    Connection *connection = m_connections.value(socket);
    if (!connection || connection->resolved)
        return;

    if (!connection->headersParsed) {
        connection->incoming += socket->read(kMaxRequestHeadBytes);

        const qsizetype headerEnd = connection->incoming.indexOf("\r\n\r\n");
        if (headerEnd < 0) {
            if (connection->incoming.size() > kMaxRequestHeadBytes) {
                respondError(connection, 431, QStringLiteral("请求头过大"));
            }
            return;
        }
        if (headerEnd + 4 > kMaxRequestHeadBytes) {
            respondError(connection, 431, QStringLiteral("请求头过大"));
            return;
        }

        const QByteArray headerBlock = connection->incoming.left(headerEnd);
        connection->incoming.remove(0, headerEnd + 4);
        connection->headersParsed = true;

        if (!handleRequestHead(connection, headerBlock))
            return;
    }

    if (connection->isUpload && !connection->resolved)
        pumpUpload(connection);
}

bool HttpServer::handleRequestHead(Connection *connection, const QByteArray &headerBlock)
{
    const QList<QByteArray> lines = headerBlock.split('\n');
    if (lines.isEmpty()) {
        respondError(connection, 400, QStringLiteral("请求格式无效"));
        return false;
    }

    QByteArray requestLine = lines.first();
    if (requestLine.endsWith('\r'))
        requestLine.chop(1);
    const QList<QByteArray> requestParts = requestLine.split(' ');
    if (requestParts.size() != 3) {
        respondError(connection, 400, QStringLiteral("请求行无效"));
        return false;
    }

    const QByteArray method = requestParts.at(0);
    QByteArray target = requestParts.at(1);
    const QByteArray version = requestParts.at(2);
    if (version != "HTTP/1.1" && version != "HTTP/1.0") {
        respondError(connection, 400, QStringLiteral("仅支持 HTTP/1.0 和 HTTP/1.1"));
        return false;
    }
    if (target.size() > 2048 || !target.startsWith('/')) {
        respondError(connection, 400, QStringLiteral("请求地址无效"));
        return false;
    }

    const qsizetype query = target.indexOf('?');
    const QByteArray queryString = query >= 0 ? target.mid(query + 1) : QByteArray();
    if (query >= 0)
        target = target.left(query);
    const QString path = QString::fromLatin1(target);

    QHash<QByteArray, QByteArray> headers;
    for (qsizetype index = 1; index < lines.size(); ++index) {
        QByteArray line = lines.at(index);
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.isEmpty())
            continue;
        if (line.startsWith(' ') || line.startsWith('\t')) {
            respondError(connection, 400, QStringLiteral("不支持折叠的 HTTP 头"));
            return false;
        }
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0) {
            respondError(connection, 400, QStringLiteral("HTTP 头无效"));
            return false;
        }
        const QByteArray name = line.left(colon).trimmed().toLower();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (name == "content-length" && headers.contains(name)) {
            respondError(connection, 400, QStringLiteral("重复的 Content-Length"));
            return false;
        }
        headers.insert(name, value);
    }

    if (headers.contains("transfer-encoding")) {
        respondError(connection, 411, QStringLiteral("仅支持带 Content-Length 的上传"));
        return false;
    }

    QByteArray presentedToken = queryParameter(queryString, "t");
    if (presentedToken.isEmpty())
        presentedToken = headers.value("x-upload-token");

    if (method == "GET") {
        if (path == QStringLiteral("/favicon.ico")) {
            respond(connection, 204, "text/plain; charset=utf-8", {});
            return false;
        }
        if (!requestIsAuthorized(presentedToken)) {
            respondAuthRequired(connection);
            return false;
        }
        if (path == QStringLiteral("/")) {
            respond(connection, 200,
                    "text/html; charset=utf-8",
                    QByteArray(kUploadPage, qsizetype(qstrlen(kUploadPage))));
        } else {
            // There is intentionally no static-file handler. Nothing under
            // the receiver's home directory can be reached through HTTP.
            respondError(connection, 404, QStringLiteral("Not Found"));
        }
        return false;
    }

    if (method != "POST") {
        respondError(connection, 405, QStringLiteral("Method Not Allowed"));
        return false;
    }

    if (path != QStringLiteral("/upload")) {
        respondError(connection, 404, QStringLiteral("Not Found"));
        return false;
    }

    if (!requestIsAuthorized(presentedToken)) {
        rejectUpload(connection, 403,
                     QStringLiteral("访问令牌无效或已过期，请重新扫描电脑上的二维码。"));
        return false;
    }

    connection->isUpload = true;

    const QByteArray contentType = headers.value("content-type");
    if (!contentType.toLower().startsWith("multipart/form-data")) {
        respondError(connection, 400, QStringLiteral("上传必须使用 multipart/form-data"));
        return false;
    }

    const QByteArray boundary = boundaryFromContentType(contentType);
    if (boundary.isEmpty()) {
        respondError(connection, 400, QStringLiteral("multipart 边界无效"));
        return false;
    }

    bool lengthOk = false;
    const qint64 contentLength = headers.value("content-length").toLongLong(&lengthOk);
    if (!headers.contains("content-length") || !lengthOk || contentLength <= 0) {
        respondError(connection, 411, QStringLiteral("缺少有效的 Content-Length"));
        return false;
    }

    if (contentLength > kMaxRequestBodyBytes) {
        rejectUpload(connection, 413,
                     QStringLiteral("单次上传总大小超过 2 GB，已拒绝接收。"));
        return false;
    }

    if (m_sessionBytes + contentLength > MaxSessionBytes) {
        rejectUpload(connection, 413,
                     QStringLiteral("本次会话累计接收已达 2 GB 上限，"
                                    "请重启接收服务后再试。"));
        return false;
    }

    connection->contentLength = contentLength;
    connection->bodyBytes = 0;
    connection->fileBytes = 0;
    connection->failureStatus = 400;
    connection->parser = std::make_unique<MultipartParser>(
        boundary,
        [this, connection](const QByteArray &partHeaders, QString *error) {
            return beginPart(connection, partHeaders, error);
        },
        [this, connection](const QByteArray &data, QString *error) {
            return writePart(connection, data, error);
        },
        [this, connection](QString *error) {
            return endPart(connection, error);
        });

    if (headers.value("expect").compare("100-continue", Qt::CaseInsensitive) == 0) {
        connection->socket->write("HTTP/1.1 100 Continue\r\n\r\n");
        connection->socket->flush();
    }

    return true;
}

qint64 HttpServer::rateBudget(Connection *connection) const
{
    if (m_rateLimit <= 0)
        return std::numeric_limits<qint64>::max();

    if (!connection->rateClock.isValid())
        connection->rateClock.start();

    const qint64 earned = kRateBurstBytes
        + (m_rateLimit * connection->rateClock.elapsed()) / 1000;
    return earned - connection->rateBytes;
}

void HttpServer::scheduleRateResume(Connection *connection)
{
    if (!connection || connection->resolved || connection->rateTimerPending
        || m_rateLimit <= 0) {
        return;
    }

    connection->rateTimerPending = true;
    const quint64 generation = ++connection->rateGeneration;
    qint64 deficit = -rateBudget(connection);
    if (deficit < 1)
        deficit = 1;

    // Wake soon enough for the next byte, but never busy-loop. The upper
    // bound only matters if the system clock jumps or the rate is tiny.
    const qint64 delayMs = std::clamp<qint64>(
        (deficit * 1000 + m_rateLimit - 1) / m_rateLimit, 5, 250);

    QPointer<QTcpSocket> socket = connection->socket;
    QTimer::singleShot(int(delayMs), this, [this, socket, generation] {
        QTcpSocket *pendingSocket = socket.data();
        if (!pendingSocket)
            return;
        Connection *pending = m_connections.value(pendingSocket);
        if (!pending || pending->rateGeneration != generation)
            return;
        pending->rateTimerPending = false;
        readRequest(pending->socket);
    });
}

void HttpServer::pumpUpload(Connection *connection)
{
    if (!connection || !connection->parser || connection->resolved)
        return;

    QTcpSocket *socket = connection->socket;
    if (!socket)
        return;

    // This invocation owns the connection now; any older timer will see the
    // generation changed and simply return after re-entering readRequest.
    connection->rateTimerPending = false;
    ++connection->rateGeneration;

    while (!connection->resolved) {
        const qint64 remainingBody = connection->contentLength - connection->bodyBytes;
        if (remainingBody <= 0)
            return;

        qint64 budget = rateBudget(connection);
        if (budget <= 0) {
            scheduleRateResume(connection);
            return;
        }

        // Feed anything the header read already pulled in before touching the
        // socket again, so ordering and Content-Length accounting stay exact.
        if (!connection->incoming.isEmpty()) {
            const qint64 take = std::min({qint64(connection->incoming.size()),
                                          budget, remainingBody});
            const QByteArray chunk = connection->incoming.left(qsizetype(take));
            connection->incoming.remove(0, qsizetype(take));
            connection->rateBytes += take;
            if (!feedChunk(connection, chunk))
                return;
            continue;
        }

        if (socket->bytesAvailable() <= 0)
            return;

        budget = rateBudget(connection);
        if (budget <= 0) {
            scheduleRateResume(connection);
            return;
        }

        const qint64 maxRead = std::min(budget, remainingBody);
        const QByteArray chunk = socket->read(maxRead);
        if (chunk.isEmpty())
            return;

        connection->rateBytes += chunk.size();
        if (!feedChunk(connection, chunk))
            return;
    }
}

bool HttpServer::feedChunk(Connection *connection, const QByteArray &chunk)
{
    if (chunk.isEmpty() || connection->resolved)
        return !connection->resolved;

    connection->bodyBytes += chunk.size();

    QString error;
    if (!connection->parser->feed(chunk, &error)) {
        failBatch(connection,
                  connection->failureStatus,
                  error.isEmpty() ? QStringLiteral("上传数据无效") : error,
                  true);
        return false;
    }

    if (connection->bodyBytes == connection->contentLength) {
        if (!connection->parser->finish(&error)) {
            failBatch(connection, 400, error, true);
            return false;
        }
        if (connection->parts.empty()) {
            failBatch(connection, 400, QStringLiteral("没有收到文件"), true);
            return false;
        }
        completeBatch(connection);
        return false;
    }

    return true;
}

bool HttpServer::beginPart(Connection *connection, const QByteArray &headers, QString *error)
{
    if (connection->parts.size() >= kMaxFilesPerBatch) {
        connection->failureStatus = 413;
        *error = QStringLiteral("单批文件数量过多（最多 1000 个）");
        return false;
    }

    const QString requestedName = fileNameFromDisposition(headers);
    if (requestedName.isEmpty()) {
        *error = QStringLiteral("上传分片缺少文件名");
        return false;
    }
    const QString safeName = sanitizeFileName(requestedName);

    const QString targetDirectory = m_dateFoldersEnabled
        ? QDir(m_destinationDirectory)
              .absoluteFilePath(QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")))
        : m_destinationDirectory;

    QFileInfo destinationInfo(targetDirectory);
    bool createdDirectory = false;
    if (!destinationInfo.exists()) {
        if (!QDir().mkpath(targetDirectory)) {
            connection->failureStatus = 507;
            *error = QStringLiteral("无法创建接收目录：%1")
                         .arg(QDir::toNativeSeparators(targetDirectory));
            return false;
        }
        createdDirectory = true;
        destinationInfo.refresh();
    }
    if (!destinationInfo.isDir() || !destinationInfo.isWritable()) {
        connection->failureStatus = 507;
        *error = QStringLiteral("接收目录不存在或不可写");
        return false;
    }

    const QDir targetDir(targetDirectory);
    const QString targetName = chooseTargetName(targetDir, safeName);
    const QString targetPath = targetDir.absoluteFilePath(targetName);

    auto part = std::make_unique<Part>();
    part->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    part->fileName = targetName;
    part->path = targetPath;
    part->directory = targetDirectory;
    part->directoryCreated = createdDirectory;
    part->file = std::make_unique<QSaveFile>(targetPath);
    part->file->setDirectWriteFallback(false);
    if (!part->file->open(QIODevice::WriteOnly)) {
        const QString fileError = part->file->errorString();
        part->file.reset();
        if (createdDirectory)
            QDir().rmdir(targetDirectory);
        connection->failureStatus = 507;
        *error = QStringLiteral("无法创建接收文件：%1").arg(fileError);
        return false;
    }

    m_reservedPaths.insert(targetPath);
    part->progressClock.start();
    connection->parts.push_back(std::move(part));
    emit uploadStarted(connection->parts.back()->id, connection->parts.back()->fileName);
    return true;
}

bool HttpServer::writePart(Connection *connection, const QByteArray &data, QString *error)
{
    if (connection->parts.empty() || !connection->parts.back()->file) {
        *error = QStringLiteral("上传分片状态无效");
        return false;
    }

    Part *part = connection->parts.back().get();

    if (part->bytes + data.size() > MaxFileBytes) {
        connection->failureStatus = 413;
        *error = QStringLiteral("单个文件超过 500 MB，已拒绝接收。");
        return false;
    }

    if (connection->fileBytes + data.size() > MaxBatchBytes) {
        connection->failureStatus = 413;
        *error = QStringLiteral("单次上传总大小超过 2 GB，已拒绝接收。");
        return false;
    }

    if (m_sessionBytes + data.size() > MaxSessionBytes) {
        connection->failureStatus = 413;
        *error = QStringLiteral("本次会话累计接收已达 2 GB 上限，请重启接收服务后再试。");
        return false;
    }
    if (part->file->write(data) != data.size()) {
        connection->failureStatus = 507;
        *error = QStringLiteral("写入接收文件失败：%1").arg(part->file->errorString());
        return false;
    }

    part->bytes += data.size();
    connection->fileBytes += data.size();
    m_sessionBytes += data.size();

    if (part->progressClock.elapsed() >= kProgressIntervalMs) {
        part->progressClock.restart();
        emit uploadProgress(part->id, part->bytes);
    }
    return true;
}

bool HttpServer::endPart(Connection *connection, QString *error)
{
    if (connection->parts.empty()) {
        *error = QStringLiteral("上传分片状态无效");
        return false;
    }

    Part *part = connection->parts.back().get();
    if (!part->file) {
        *error = QStringLiteral("上传分片已关闭");
        return false;
    }

    emit uploadProgress(part->id, part->bytes);

    if (!part->file->commit()) {
        connection->failureStatus = 507;
        *error = QStringLiteral("保存文件失败：%1").arg(part->file->errorString());
        return false;
    }

    part->file.reset();
    part->committed = true;
    return true;
}

void HttpServer::completeBatch(Connection *connection)
{
    if (connection->resolved)
        return;

    connection->resolved = true;
    connection->success = true;

    QJsonArray files;
    for (const auto &part : connection->parts) {
        QJsonObject file;
        file.insert(QStringLiteral("name"), part->fileName);
        file.insert(QStringLiteral("size"), double(part->bytes));
        files.append(file);

        m_reservedPaths.remove(part->path);
        emit uploadFinished(part->id, part->fileName, part->path,
                            part->bytes, true, QString());
    }

    QJsonObject root;
    root.insert(QStringLiteral("ok"), true);
    root.insert(QStringLiteral("count"), files.size());
    root.insert(QStringLiteral("files"), files);

    const QByteArray body = QJsonDocument(root).toJson(QJsonDocument::Compact);
    connection->parts.clear();
    respond(connection, 200, "application/json; charset=utf-8", body);
}

void HttpServer::failBatch(Connection *connection, int status, const QString &reason, bool sendResponse)
{
    if (!connection || connection->resolved)
        return;

    connection->resolved = true;
    connection->failureStatus = status;

    struct Failure {
        QString id;
        QString name;
        qint64 bytes;
    };
    QList<Failure> failures;

    for (const auto &part : connection->parts) {
        failures.append({part->id, part->fileName, part->bytes});
        m_reservedPaths.remove(part->path);
        m_sessionBytes -= part->bytes;
        cleanupPart(part.get());
    }
    m_sessionBytes = qMax<qint64>(0, m_sessionBytes);
    connection->parts.clear();

    if (failures.isEmpty()) {
        emit batchRejected(reason);
    } else {
        for (const Failure &failure : failures) {
            emit uploadFinished(failure.id, failure.name, QString(),
                                failure.bytes, false, reason);
        }
    }

    if (sendResponse) {
        const int responseStatus = status > 0 ? status : 500;
        respondError(connection, responseStatus, reason);
    }
}

void HttpServer::rollbackParts(Connection *connection)
{
    for (const auto &part : connection->parts) {
        m_reservedPaths.remove(part->path);
        m_sessionBytes -= part->bytes;
        cleanupPart(part.get());
    }
    m_sessionBytes = qMax<qint64>(0, m_sessionBytes);
    connection->parts.clear();
}

void HttpServer::cleanupPart(Part *part)
{
    if (!part)
        return;

    if (part->file) {
        part->file->cancelWriting();
        part->file.reset();
    } else if (part->committed && !part->path.isEmpty()) {
        QFile::remove(part->path);
    }
    part->committed = false;

    // Remove an archive directory we created, but only if it is empty. When a
    // batch has several files, the last removal succeeds and the rest fail
    // harmlessly (or another upload is using the folder).
    if (part->directoryCreated && !part->directory.isEmpty())
        QDir().rmdir(part->directory);
}

void HttpServer::rejectUpload(Connection *connection, int status, const QString &reason)
{
    failBatch(connection, status, reason, true);
}

void HttpServer::respond(Connection *connection, int status,
                         const QByteArray &contentType, const QByteArray &body)
{
    if (!connection || !connection->socket || connection->responded)
        return;

    connection->responded = true;
    connection->resolved = true;

    QByteArray response;
    response += "HTTP/1.1 " + QByteArray::number(status) + ' ' + statusText(status) + "\r\n";
    response += "Connection: close\r\n";
    response += "Server: PhoneTransferPanel\r\n";
    response += "Cache-Control: no-store\r\n";
    response += "X-Content-Type-Options: nosniff\r\n";
    response += "X-Frame-Options: DENY\r\n";
    response += "Referrer-Policy: no-referrer\r\n";
    response += "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; "
                "script-src 'unsafe-inline'; connect-src 'self'; img-src 'none'; "
                "base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n";
    if (!contentType.isEmpty())
        response += "Content-Type: " + contentType + "\r\n";
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
    response += body;

    if (connection->socket->state() == QAbstractSocket::ConnectedState) {
        connection->socket->write(response);
        connection->socket->disconnectFromHost();
    }
}

void HttpServer::respondError(Connection *connection, int status, const QString &error)
{
    QJsonObject root;
    root.insert(QStringLiteral("ok"), false);
    root.insert(QStringLiteral("error"), error);
    respond(connection, status, "application/json; charset=utf-8",
            QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void HttpServer::removeConnection(QTcpSocket *socket, const QString &reason)
{
    Connection *connection = m_connections.take(socket);
    if (!connection)
        return;

    QObject::disconnect(socket, nullptr, this, nullptr);

    if (!connection->resolved && connection->isUpload)
        failBatch(connection, 0, reason, false);
    else
        rollbackParts(connection);

    socket->deleteLater();
    delete connection;
}

QString HttpServer::sanitizeFileName(const QString &requestedName)
{
    QString name = requestedName;
    name.replace(QLatin1Char('\\'), QLatin1Char('/'));
    name = name.section(QLatin1Char('/'), -1);
    name.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    name = name.normalized(QString::NormalizationForm_C).trimmed();

    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral(".."))
        name = QStringLiteral("received-file");

    QString extension = splitExtension(name);
    QString stem = extension.isEmpty() ? name : name.left(name.size() - extension.size());
    if (stem.isEmpty()) {
        stem = QStringLiteral("received-file");
        extension.clear();
    }

    // ext4 allows 255 bytes per name. Keep room for a " (123)" suffix.
    while ((stem + extension).toUtf8().size() > 200 && !stem.isEmpty())
        stem.chop(1);
    if (stem.isEmpty())
        stem = QStringLiteral("file");

    return stem + extension;
}

QString HttpServer::chooseTargetName(const QDir &destination,
                                     const QString &requestedName) const
{
    const QString extension = splitExtension(requestedName);
    const QString stem = extension.isEmpty()
        ? requestedName
        : requestedName.left(requestedName.size() - extension.size());

    for (int suffix = 1; suffix < 100000; ++suffix) {
        const QString candidate = suffix == 1
            ? requestedName
            : stem + QStringLiteral(" (%1)").arg(suffix - 1) + extension;
        const QString fullPath = destination.absoluteFilePath(candidate);
        const QFileInfo info(fullPath);
        if (!destination.exists(candidate)
            && !info.isSymLink()
            && !m_reservedPaths.contains(fullPath)) {
            return candidate;
        }
    }

    return stem + QStringLiteral(" (overflow)") + extension;
}
