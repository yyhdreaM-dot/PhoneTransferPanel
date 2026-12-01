#include "mainwindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>

#include <unistd.h>

namespace {
QString singleInstanceSocket()
{
    // XDG_RUNTIME_DIR is already private to the user, so the socket name can
    // stay stable and predictable for the Omarchy bar plugin. Only the /tmp
    // fallback needs the uid to avoid clashes between users.
    const QString directory =
        QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (directory.isEmpty()) {
        return QDir(QDir::tempPath())
            .filePath(QStringLiteral("PhoneTransferPanel-%1.sock").arg(::getuid()));
    }
    return QDir(directory).filePath(QStringLiteral("PhoneTransferPanel.sock"));
}

struct CommandResult {
    bool connected = false;
    QByteArray response;
};

// A second launch talks to the running instance over a private Unix socket.
// The same channel drives the Omarchy bar plugin: show, start, stop, toggle,
// status and quit are all deliberately tiny verbs.
CommandResult sendCommand(const QString &socketPath, const QByteArray &command)
{
    QLocalSocket socket;
    socket.connectToServer(socketPath, QIODevice::ReadWrite);
    if (!socket.waitForConnected(500))
        return {};

    socket.write(command + '\n');
    socket.flush();
    socket.waitForBytesWritten(500);

    QByteArray response;
    while (socket.state() == QLocalSocket::ConnectedState
           && socket.waitForReadyRead(500)) {
        response += socket.readAll();
        if (response.endsWith('\n'))
            break;
    }
    response += socket.readAll();

    socket.disconnectFromServer();
    if (socket.state() != QLocalSocket::UnconnectedState)
        socket.waitForDisconnected(300);
    return {true, response};
}

QByteArray offlineStatus()
{
    QJsonObject status;
    status.insert(QStringLiteral("app"), QStringLiteral("PhoneTransferPanel"));
    status.insert(QStringLiteral("appRunning"), false);
    status.insert(QStringLiteral("running"), false);
    status.insert(QStringLiteral("port"), 8877);
    status.insert(QStringLiteral("url"), QString());
    status.insert(QStringLiteral("saveDirectory"), QString());
    status.insert(QStringLiteral("dateFolders"), true);
    status.insert(QStringLiteral("rateLimitBytesPerSecond"), 10.0 * 1024 * 1024);
    status.insert(QStringLiteral("sessionBytes"), 0);
    status.insert(QStringLiteral("sessionLimitBytes"), 2.0 * 1024 * 1024 * 1024);
    status.insert(QStringLiteral("notifyOnReceive"), true);
    status.insert(QStringLiteral("lastFile"), QString());
    status.insert(QStringLiteral("lastFileSize"), 0);
    status.insert(QStringLiteral("receivedCount"), 0);
    status.insert(QStringLiteral("lastError"), QString());
    status.insert(QStringLiteral("qrPath"), QString());
    status.insert(QStringLiteral("updatedAt"),
                  QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    return QJsonDocument(status).toJson(QJsonDocument::Compact);
}

void printUsage()
{
    QTextStream out(stdout);
    out << "PhoneTransferPanel - LAN file receiver\n\n"
        << "Usage: PhoneTransferPanel [--show|--start|--stop|--toggle|--status|--quit]\n\n"
        << "  --show       Open the receiver window (default)\n"
        << "  --start      Start accepting uploads\n"
        << "  --stop       Stop accepting uploads\n"
        << "  --toggle     Toggle the receiver\n"
        << "  --status     Print the runtime status as JSON\n"
        << "  --quit       Quit the running instance\n"
        << "  --background Start a new instance in the tray without showing it\n"
        << Qt::endl;
}

void printStatus(const QByteArray &json)
{
    QTextStream out(stdout);
    out << QString::fromUtf8(json).trimmed() << Qt::endl;
}
} // namespace

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);

    // QSettings, the Wayland app id, the desktop entry and the tray
    // association all use this metadata, so set it before MainWindow (and
    // QSettings) is constructed.
    QCoreApplication::setOrganizationName(QStringLiteral("PhoneTransferPanel"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("phonetransferpanel.local"));
    QCoreApplication::setApplicationName(QStringLiteral("PhoneTransferPanel"));
#ifndef PHONETRANSFERPANEL_VERSION
#define PHONETRANSFERPANEL_VERSION "1.1.2"
#endif
    QCoreApplication::setApplicationVersion(
        QStringLiteral(PHONETRANSFERPANEL_VERSION));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("PhoneTransferPanel"));
    QGuiApplication::setDesktopFileName(
        QStringLiteral("io.github.dartist.PhoneTransferPanel"));

    QFont interfaceFont = application.font();
    interfaceFont.setPointSizeF(10.0);
    application.setFont(interfaceFont);
    application.setQuitOnLastWindowClosed(true);

    QString command = QStringLiteral("show");
    bool background = false;
    const QStringList arguments = QCoreApplication::arguments();
    for (int index = 1; index < arguments.size(); ++index) {
        const QString argument = arguments.at(index);
        if (argument == QStringLiteral("--help") || argument == QStringLiteral("-h")) {
            printUsage();
            return 0;
        }
        if (argument == QStringLiteral("--version") || argument == QStringLiteral("-v")) {
            QTextStream(stdout) << QCoreApplication::applicationVersion() << Qt::endl;
            return 0;
        }
        if (argument == QStringLiteral("--show") || argument == QStringLiteral("show"))
            command = QStringLiteral("show");
        else if (argument == QStringLiteral("--start") || argument == QStringLiteral("start"))
            command = QStringLiteral("start");
        else if (argument == QStringLiteral("--stop") || argument == QStringLiteral("stop"))
            command = QStringLiteral("stop");
        else if (argument == QStringLiteral("--toggle") || argument == QStringLiteral("toggle"))
            command = QStringLiteral("toggle");
        else if (argument == QStringLiteral("--status") || argument == QStringLiteral("status"))
            command = QStringLiteral("status");
        else if (argument == QStringLiteral("--quit") || argument == QStringLiteral("quit"))
            command = QStringLiteral("quit");
        else if (argument == QStringLiteral("--background")
                 || argument == QStringLiteral("--hidden")
                 || argument == QStringLiteral("-b"))
            background = true;
    }

    const QString instanceSocket = singleInstanceSocket();
    const CommandResult existing = sendCommand(instanceSocket, command.toUtf8());
    if (existing.connected) {
        if (command == QStringLiteral("status"))
            printStatus(existing.response.isEmpty() ? offlineStatus() : existing.response);
        return 0;
    }

    if (command == QStringLiteral("status")) {
        printStatus(offlineStatus());
        return 0;
    }
    if (command == QStringLiteral("stop")
        || command == QStringLiteral("toggle")
        || command == QStringLiteral("quit")) {
        // Nothing is running, so there is nothing to stop or quit.
        return 0;
    }

    QLocalServer instanceServer;
    if (!instanceServer.listen(instanceSocket)) {
        // A previous crash can leave a stale socket behind. Remove it once,
        // then listen again; a second process winning the race is fine too.
        if (sendCommand(instanceSocket, QByteArrayLiteral("show")).connected)
            return 0;
        QLocalServer::removeServer(instanceSocket);
        instanceServer.listen(instanceSocket);
    }

    MainWindow window;
    if (instanceServer.isListening()) {
        QObject::connect(&instanceServer, &QLocalServer::newConnection,
                         &application, [&instanceServer, &window] {
            while (QLocalSocket *connection = instanceServer.nextPendingConnection()) {
                QObject::connect(connection, &QLocalSocket::disconnected,
                                 connection, &QLocalSocket::deleteLater);
                QObject::connect(connection, &QLocalSocket::readyRead,
                                 connection, [connection, &window] {
                    const QByteArray command = connection->readAll().trimmed();
                    QByteArray response;
                    if (command.isEmpty() || command == "show") {
                        window.showPanel();
                        response = "ok\n";
                    } else if (command == "start") {
                        window.startReceiver();
                        response = "ok\n";
                    } else if (command == "stop") {
                        window.stopReceiver();
                        response = "ok\n";
                    } else if (command == "toggle") {
                        window.toggleReceiver();
                        response = "ok\n";
                    } else if (command == "status") {
                        response = window.runtimeStatusJson().toUtf8() + '\n';
                    } else if (command == "quit") {
                        response = "ok\n";
                        connection->write(response);
                        connection->flush();
                        connection->disconnectFromServer();
                        QTimer::singleShot(0, &window, &MainWindow::requestQuit);
                        return;
                    } else {
                        response = "error: unknown command\n";
                    }

                    connection->write(response);
                    connection->flush();
                    connection->disconnectFromServer();
                });
            }
        });
    }

    if (!background)
        window.show();
    return QApplication::exec();
}
