#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTcpServer>

class QTcpSocket;
class QDir;
class MultipartParser;

// A deliberately small HTTP server with only three routes:
//   GET  /            -> embedded upload page (requires the access token)
//   GET  /favicon.ico -> 204 (no image/static-file serving)
//   POST /upload      -> multipart file upload (requires the access token)
// Any other path, especially any path that looks like a local file, is 404.
//
// Every request except the favicon must carry the current access token, which
// is regenerated on each launch. The token travels as the `t` query parameter
// of the address encoded in the QR code.
class HttpServer : public QObject
{
    Q_OBJECT

public:
    static constexpr quint16 DefaultPort = 8877;
    static constexpr qint64 MaxFileBytes = 500LL * 1024 * 1024;
    static constexpr qint64 MaxBatchBytes = 2LL * 1024 * 1024 * 1024;
    // Everything accepted since the receiver was last started. Reset by
    // resetSessionQuota() on every start so a long-running instance cannot
    // be filled indefinitely.
    static constexpr qint64 MaxSessionBytes = 2LL * 1024 * 1024 * 1024;

    // A fresh 16-character token with upper case, lower case and digits.
    static QString generateAccessToken();

    explicit HttpServer(QObject *parent = nullptr);
    ~HttpServer() override;

    bool start(quint16 port = DefaultPort);
    void stop();

    bool isRunning() const { return m_server.isListening(); }
    quint16 port() const { return m_server.serverPort(); }
    QString errorString() const { return m_errorString; }

    void setDestinationDirectory(const QString &path);
    QString destinationDirectory() const { return m_destinationDirectory; }

    // When enabled (the default), uploads land in a YYYY-MM-DD subdirectory
    // of the destination directory.
    void setDateFoldersEnabled(bool enabled) { m_dateFoldersEnabled = enabled; }
    bool dateFoldersEnabled() const { return m_dateFoldersEnabled; }

    // Streaming upload cap in bytes per second. Zero means unlimited.
    void setRateLimit(qint64 bytesPerSecond);
    qint64 rateLimit() const { return m_rateLimit; }

    // Requests must present this token to reach the page or upload. An empty
    // token closes both routes instead of opening them.
    void setAccessToken(const QString &token);
    QString accessToken() const { return m_accessToken; }

    // Aggregate quota for one receiving session (one start/stop cycle).
    void resetSessionQuota() { m_sessionBytes = 0; }
    qint64 sessionBytes() const { return m_sessionBytes; }

signals:
    void started(quint16 port);
    void stopped();
    void uploadStarted(const QString &id, const QString &fileName);
    void uploadProgress(const QString &id, qint64 bytes);
    void uploadFinished(const QString &id,
                        const QString &fileName,
                        const QString &savedPath,
                        qint64 bytes,
                        bool success,
                        const QString &error);
    void batchRejected(const QString &reason);

private:
    struct Connection;
    struct Part;

    void acceptConnections();
    void readRequest(QTcpSocket *socket);
    bool handleRequestHead(Connection *connection, const QByteArray &headerBlock);
    bool requestIsAuthorized(const QByteArray &presentedToken) const;
    void respondAuthRequired(Connection *connection);
    void pumpUpload(Connection *connection);
    bool feedChunk(Connection *connection, const QByteArray &chunk);
    qint64 rateBudget(Connection *connection) const;
    void scheduleRateResume(Connection *connection);
    bool beginPart(Connection *connection, const QByteArray &headers, QString *error);
    bool writePart(Connection *connection, const QByteArray &data, QString *error);
    bool endPart(Connection *connection, QString *error);
    void completeBatch(Connection *connection);
    void failBatch(Connection *connection, int status, const QString &reason, bool sendResponse);
    void rollbackParts(Connection *connection);
    void respond(Connection *connection,
                 int status,
                 const QByteArray &contentType,
                 const QByteArray &body);
    void respondError(Connection *connection, int status, const QString &error);
    void rejectUpload(Connection *connection, int status, const QString &reason);
    void removeConnection(QTcpSocket *socket, const QString &reason);
    void stopInternal(bool notifyUi, bool emitSignal);
    static void cleanupPart(Part *part);

    QString chooseTargetName(const QDir &directory, const QString &requestedName) const;
    static QString sanitizeFileName(const QString &requestedName);

    QTcpServer m_server;
    QHash<QTcpSocket *, Connection *> m_connections;
    QSet<QString> m_reservedPaths;
    QString m_destinationDirectory;
    QString m_errorString;
    QString m_accessToken;
    qint64 m_sessionBytes = 0;
    bool m_dateFoldersEnabled = true;
    qint64 m_rateLimit = 0;
};
