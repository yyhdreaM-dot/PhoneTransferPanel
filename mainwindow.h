#pragma once

#include "httpserver.h"
#include "theme.h"

#include <QHash>
#include <QJsonObject>
#include <QMainWindow>
#include <QSettings>
#include <QTimer>

class QAction;
class QCheckBox;
class QCloseEvent;
class QComboBox;
class QEvent;
class QFrame;
class QLabel;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class QSystemTrayIcon;
class QTreeWidget;
class QTreeWidgetItem;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // Called when a second launch asks the already-running instance to come
    // back from the tray instead of starting another HTTP server.
    void showPanel();

    // Small command surface used by the Omarchy bar plugin (and by the
    // `--start`, `--stop`, ... command-line switches in main.cpp).
    void startReceiver();
    void stopReceiver();
    void toggleReceiver();
    void requestQuit();
    QString runtimeStatusJson() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void buildUi();
    void setupTray();
    void applyTheme();
    void updateServiceUi();
    void updateQrCode();
    void updateSavePathLabel();
    void refreshLocalIp();
    void regenerateToken();
    void rotateAccessToken();
    QString receiverUrl() const;
    void startServer();
    void stopServer();
    void toggleServer();
    void chooseSaveDirectory();
    void setSaveDirectory(const QString &path);
    void loadSettings();
    void applyReceiveOptions();
    void notifyFileReceived(const QString &fileName,
                            const QString &savedPath,
                            qint64 bytes);
    void copyAddress();
    void quitApplication();
    void restoreWindow();
    void hideToTray();
    void showTrayHint();
    void applyLogColors();
    void insertLogRow(QTreeWidgetItem *item);
    void removeEmptyLogPlaceholder();
    void onUploadStarted(const QString &id, const QString &fileName);
    void onUploadProgress(const QString &id, qint64 bytes);
    void onUploadFinished(const QString &id,
                          const QString &fileName,
                          const QString &savedPath,
                          qint64 bytes,
                          bool success,
                          const QString &error);
    void onBatchRejected(const QString &reason);
    void writeRuntimeStatus(bool appRunning = true);
    QJsonObject statusObject(bool appRunning) const;
    static QString findLanAddress();
    static QString formatBytes(qint64 bytes);
    static void repolish(QWidget *widget);

    HttpServer m_server;
    Theme m_theme;
    QSettings m_settings;
    QTimer m_networkTimer;

    QString m_saveDirectory;
    QString m_localIp;
    QString m_accessToken;
    QString m_lastFile;
    QString m_lastSavedPath;
    QString m_lastError;
    qint64 m_lastFileSize = 0;
    int m_receivedCount = 0;
    bool m_running = false;
    bool m_trayAvailable = false;
    bool m_quitting = false;
    bool m_trayHintShown = false;
    bool m_notifyOnReceive = true;

    QLabel *m_brandTitle = nullptr;
    QLabel *m_brandSubtitle = nullptr;
    QLabel *m_portBadge = nullptr;
    QLabel *m_qrTile = nullptr;
    QLabel *m_addressLabel = nullptr;
    QLabel *m_tokenLabel = nullptr;
    QLabel *m_statusText = nullptr;
    QLabel *m_hintLabel = nullptr;
    QLabel *m_savePathLabel = nullptr;
    QLabel *m_footerLabel = nullptr;
    QLabel *m_logModeLabel = nullptr;
    QFrame *m_statusDot = nullptr;
    QPushButton *m_toggleButton = nullptr;
    QPushButton *m_copyButton = nullptr;
    QPushButton *m_tokenButton = nullptr;
    QPushButton *m_chooseButton = nullptr;
    QPushButton *m_closeButton = nullptr;
    QCheckBox *m_dateFoldersCheck = nullptr;
    QCheckBox *m_notifyCheck = nullptr;
    QComboBox *m_rateCombo = nullptr;
    QTreeWidget *m_log = nullptr;
    QTreeWidgetItem *m_emptyLogItem = nullptr;
    QHash<QString, QTreeWidgetItem *> m_activeUploads;
    QSystemTrayIcon *m_tray = nullptr;
    QAction *m_showAction = nullptr;
    QAction *m_trayToggleAction = nullptr;
    QAction *m_quitAction = nullptr;
};
