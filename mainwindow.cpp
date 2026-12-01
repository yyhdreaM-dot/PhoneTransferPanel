#include "mainwindow.h"

#include "QZXing.h"

#include <QAbstractItemView>
#include <QAbstractSocket>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QSaveFile>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTime>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

namespace {
constexpr int kMaxLogRows = 400;
constexpr int kQrTileSize = 208;
constexpr int kQrCodeSize = 168;
constexpr qint64 kDefaultRateLimit = 10LL * 1024 * 1024;

enum class RowState {
    Progress = 0,
    Success = 1,
    Failure = 2,
    Neutral = 3
};

QFont fixedFont(int pointSize)
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPointSize(pointSize);
    return font;
}

// The default route identifies the interface a phone is most likely able to
// reach. Parsing /proc avoids shelling out and works on every Linux desktop.
QString defaultRouteInterface()
{
    QFile route(QStringLiteral("/proc/net/route"));
    if (!route.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};

    const QList<QByteArray> lines = route.readAll().split('\n');
    for (qsizetype index = 1; index < lines.size(); ++index) {
        const QList<QByteArray> fields = lines.at(index).simplified().split(' ');
        if (fields.size() < 8)
            continue;
        bool flagsOk = false;
        const uint flags = fields.at(3).toUInt(&flagsOk, 16);
        if (fields.at(1) == "00000000" && flagsOk && (flags & 0x3) == 0x3)
            return QString::fromLatin1(fields.at(0));
    }
    return {};
}

int privateAddressScore(quint32 address)
{
    if ((address & 0xffff0000u) == 0xc0a80000u) // 192.168.0.0/16
        return 55;
    if ((address & 0xff000000u) == 0x0a000000u) // 10.0.0.0/8
        return 48;
    if ((address & 0xfff00000u) == 0xac100000u) // 172.16.0.0/12
        return 48;
    if ((address & 0xffc00000u) == 0x64400000u) // 100.64.0.0/10 (CGNAT)
        return 12;
    return -1;
}

bool looksVirtual(const QString &interfaceName)
{
    static const QStringList markers = {
        QStringLiteral("docker"), QStringLiteral("veth"), QStringLiteral("virbr"),
        QStringLiteral("br-"), QStringLiteral("podman"), QStringLiteral("vbox"),
        QStringLiteral("vmnet"), QStringLiteral("tun"), QStringLiteral("tap"),
        QStringLiteral("wireguard"), QStringLiteral("tailscale"), QStringLiteral("mihoro"),
        QStringLiteral("zt"), QStringLiteral("wg")
    };
    const QString lower = interfaceName.toLower();
    for (const QString &marker : markers) {
        if (lower.contains(marker))
            return true;
    }
    return false;
}

QString friendlyServerError(const QString &error)
{
    if (error.contains(QStringLiteral("in use"), Qt::CaseInsensitive)
        || error.contains(QStringLiteral("address already"), Qt::CaseInsensitive)) {
        return QStringLiteral("端口 8877 已被占用，请关闭占用该端口的程序后重试");
    }
    return error;
}

// The Omarchy bar plugin reads one small JSON file and one PNG from the
// per-user runtime directory. Keeping the bridge outside QSettings means the
// shell never has to parse or write the application's configuration.
QString runtimeDirectory()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty())
        base = QDir::tempPath();

    const QString directory = QDir(base).filePath(QStringLiteral("PhoneTransferPanel"));
    QDir().mkpath(directory);
    QFile::setPermissions(directory,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner
                              | QFileDevice::ExeOwner);
    return directory;
}

bool saveQrImage(const QString &path, const QString &url)
{
    if (url.isEmpty()) {
        QFile::remove(path);
        return false;
    }

    constexpr int kCodeSize = 448;
    constexpr int kTileSize = 512;
    const QImage code = QZXing::encodeData(
        url,
        QZXing::EncoderFormat_QR_CODE,
        QSize(kCodeSize, kCodeSize),
        QZXing::EncodeErrorCorrectionLevel_M,
        true,
        false);
    if (code.isNull())
        return false;

    QImage tile(kTileSize, kTileSize, QImage::Format_RGB32);
    tile.fill(Qt::white);
    QPainter painter(&tile);
    painter.drawImage(QPoint((kTileSize - code.width()) / 2,
                             (kTileSize - code.height()) / 2),
                      code);
    painter.end();

    if (!tile.save(path, "PNG"))
        return false;
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_settings()
{
    setWindowTitle(QStringLiteral("PhoneTransferPanel · 局域网文件接收"));
    setWindowIcon(m_theme.icon());
    setMinimumSize(620, 580);

    // The token lives only in memory for the lifetime of the process: every
    // launch (and every refresh) invalidates previously shared links.
    m_accessToken = HttpServer::generateAccessToken();
    m_server.setAccessToken(m_accessToken);

    buildUi();
    loadSettings();
    setupTray();

    // Server signals are connected before the automatic start below, so the
    // first paint already reflects a listening port.
    connect(&m_server, &HttpServer::started, this, [this] {
        updateServiceUi();
        updateQrCode();
    });
    connect(&m_server, &HttpServer::stopped, this, [this] {
        updateServiceUi();
        updateQrCode();
    });
    connect(&m_server, &HttpServer::uploadStarted,
            this, &MainWindow::onUploadStarted);
    connect(&m_server, &HttpServer::uploadProgress,
            this, &MainWindow::onUploadProgress);
    connect(&m_server, &HttpServer::uploadFinished,
            this, &MainWindow::onUploadFinished);
    connect(&m_server, &HttpServer::batchRejected,
            this, &MainWindow::onBatchRejected);

    connect(&m_theme, &Theme::changed, this, &MainWindow::applyTheme);
    applyTheme();

    connect(&m_networkTimer, &QTimer::timeout,
            this, &MainWindow::refreshLocalIp);
    m_networkTimer.setInterval(4000);
    m_networkTimer.start();

    refreshLocalIp();
    updateServiceUi();

    // Auto-start was requested, but defer it until after the first layout so
    // a port-conflict message lands in a fully constructed window.
    QTimer::singleShot(0, this, &MainWindow::startServer);
}

MainWindow::~MainWindow()
{
    m_settings.setValue(QStringLiteral("geometry"), saveGeometry());
}

void MainWindow::buildUi()
{
    // A tiling compositor (Hyprland's default) may give the window much less
    // space than its preferred 680x680 size. Scrolling keeps every control
    // reachable instead of letting layouts overlap or clip.
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("scrollArea"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->viewport()->setAutoFillBackground(false);
    setCentralWidget(scroll);

    auto *root = new QWidget;
    root->setObjectName(QStringLiteral("root"));
    scroll->setWidget(root);

    auto *outer = new QVBoxLayout(root);
    outer->setContentsMargins(16, 14, 16, 14);
    outer->setSpacing(12);

    // Header ---------------------------------------------------------------
    auto *header = new QHBoxLayout;
    header->setSpacing(10);

    auto *brandLayout = new QVBoxLayout;
    brandLayout->setSpacing(1);

    m_brandTitle = new QLabel(QStringLiteral("PHONE TRANSFER"), root);
    m_brandTitle->setObjectName(QStringLiteral("brandTitle"));
    QFont titleFont = font();
    titleFont.setPointSize(16);
    titleFont.setWeight(QFont::Black);
    titleFont.setLetterSpacing(QFont::AbsoluteSpacing, 1.4);
    m_brandTitle->setFont(titleFont);

    m_brandSubtitle = new QLabel(QStringLiteral("LOCAL FILE RECEIVER // 局域网接收"), root);
    m_brandSubtitle->setObjectName(QStringLiteral("brandSubtitle"));
    m_brandSubtitle->setFont(fixedFont(8));

    brandLayout->addWidget(m_brandTitle);
    brandLayout->addWidget(m_brandSubtitle);

    m_portBadge = new QLabel(QStringLiteral("PORT 8877"), root);
    m_portBadge->setObjectName(QStringLiteral("portBadge"));
    m_portBadge->setFont(fixedFont(8));
    m_portBadge->setAlignment(Qt::AlignCenter);
    m_portBadge->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    // Hyprland does not draw title-bar buttons, so the panel carries its own
    // close affordance in the top-right corner. Closing hides to the tray and
    // leaves the receiver listening; "退出" in the tray menu stops everything.
    m_closeButton = new QPushButton(QStringLiteral("×"), root);
    m_closeButton->setObjectName(QStringLiteral("closeButton"));
    m_closeButton->setFixedSize(28, 28);
    m_closeButton->setToolTip(QStringLiteral("关闭界面（接收服务继续在托盘运行）"));
    m_closeButton->setAccessibleName(QStringLiteral("关闭界面"));
    m_closeButton->setCursor(Qt::PointingHandCursor);
    connect(m_closeButton, &QPushButton::clicked,
            this, [this] { close(); });

    header->addLayout(brandLayout, 1);
    header->addWidget(m_portBadge, 0, Qt::AlignVCenter);
    header->addWidget(m_closeButton, 0, Qt::AlignVCenter);
    outer->addLayout(header);

    // Hero: QR card on the left, endpoint and controls on the right. --------
    auto *hero = new QHBoxLayout;
    hero->setSpacing(14);

    auto *qrCard = new QFrame(root);
    qrCard->setObjectName(QStringLiteral("qrCard"));
    qrCard->setFixedWidth(236);

    auto *qrLayout = new QVBoxLayout(qrCard);
    qrLayout->setContentsMargins(14, 13, 14, 13);
    qrLayout->setSpacing(8);

    auto *qrTitle = new QLabel(QStringLiteral("SCAN // 扫码上传"), qrCard);
    qrTitle->setObjectName(QStringLiteral("eyebrow"));
    qrTitle->setFont(fixedFont(8));

    m_qrTile = new QLabel(qrCard);
    m_qrTile->setObjectName(QStringLiteral("qrTile"));
    m_qrTile->setFixedSize(kQrTileSize, kQrTileSize);
    m_qrTile->setAlignment(Qt::AlignCenter);
    m_qrTile->setWordWrap(true);
    m_qrTile->setFont(fixedFont(9));

    auto *qrCaption = new QLabel(QStringLiteral("用手机相机对准二维码\n无需安装任何应用"), qrCard);
    qrCaption->setObjectName(QStringLiteral("hint"));
    qrCaption->setFont(fixedFont(8));
    qrCaption->setAlignment(Qt::AlignCenter);

    qrLayout->addWidget(qrTitle);
    qrLayout->addWidget(m_qrTile, 0, Qt::AlignHCenter);
    qrLayout->addWidget(qrCaption);
    hero->addWidget(qrCard, 0, Qt::AlignTop);

    auto *panel = new QVBoxLayout;
    panel->setSpacing(8);

    auto *endpointTitle = new QLabel(QStringLiteral("RECEIVE ADDRESS // 接收地址"), root);
    endpointTitle->setObjectName(QStringLiteral("eyebrow"));
    endpointTitle->setFont(fixedFont(8));
    panel->addWidget(endpointTitle);

    auto *urlRow = new QHBoxLayout;
    urlRow->setSpacing(6);

    m_addressLabel = new QLabel(QStringLiteral("服务未启动"), root);
    m_addressLabel->setObjectName(QStringLiteral("urlValue"));
    m_addressLabel->setFont(fixedFont(9));
    m_addressLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_addressLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_addressLabel->setMinimumWidth(0);

    m_copyButton = new QPushButton(QStringLiteral("复制"), root);
    m_copyButton->setObjectName(QStringLiteral("copyButton"));
    m_copyButton->setFont(fixedFont(8));
    m_copyButton->setFixedWidth(52);
    connect(m_copyButton, &QPushButton::clicked, this, &MainWindow::copyAddress);

    urlRow->addWidget(m_addressLabel, 1);
    urlRow->addWidget(m_copyButton, 0);
    panel->addLayout(urlRow);

    // Access token: part of the address, required for the page and uploads.
    auto *tokenRow = new QHBoxLayout;
    tokenRow->setSpacing(6);

    m_tokenLabel = new QLabel(root);
    m_tokenLabel->setObjectName(QStringLiteral("urlValue"));
    m_tokenLabel->setFont(fixedFont(9));
    m_tokenLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_tokenLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_tokenLabel->setMinimumWidth(0);
    m_tokenLabel->setToolTip(
        QStringLiteral("访问令牌：打开二维码链接或上传文件时必须携带。每次启动程序都会重新生成。"));

    m_tokenButton = new QPushButton(QStringLiteral("刷新"), root);
    m_tokenButton->setObjectName(QStringLiteral("copyButton"));
    m_tokenButton->setFont(fixedFont(8));
    m_tokenButton->setFixedWidth(52);
    m_tokenButton->setToolTip(QStringLiteral("生成新令牌，旧链接立即失效"));
    connect(m_tokenButton, &QPushButton::clicked,
            this, &MainWindow::regenerateToken);

    tokenRow->addWidget(m_tokenLabel, 1);
    tokenRow->addWidget(m_tokenButton, 0);
    panel->addLayout(tokenRow);

    auto *statusRow = new QHBoxLayout;
    statusRow->setSpacing(7);

    m_statusDot = new QFrame(root);
    m_statusDot->setObjectName(QStringLiteral("statusDot"));
    m_statusDot->setFixedSize(8, 8);

    m_statusText = new QLabel(QStringLiteral("已停止"), root);
    m_statusText->setObjectName(QStringLiteral("statusText"));
    m_statusText->setFont(fixedFont(9));

    m_hintLabel = new QLabel(QStringLiteral("点击“启动接收”开放上传"), root);
    m_hintLabel->setObjectName(QStringLiteral("hint"));
    m_hintLabel->setFont(fixedFont(8));
    m_hintLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_hintLabel->setMinimumWidth(0);

    statusRow->addWidget(m_statusDot, 0, Qt::AlignVCenter);
    statusRow->addWidget(m_statusText, 0, Qt::AlignVCenter);
    statusRow->addWidget(m_hintLabel, 1, Qt::AlignVCenter);
    panel->addLayout(statusRow);

    m_toggleButton = new QPushButton(QStringLiteral("启动接收"), root);
    m_toggleButton->setObjectName(QStringLiteral("primaryButton"));
    m_toggleButton->setProperty("running", QStringLiteral("false"));
    m_toggleButton->setMinimumHeight(40);
    connect(m_toggleButton, &QPushButton::clicked, this, &MainWindow::toggleServer);
    panel->addWidget(m_toggleButton);

    auto *saveCard = new QFrame(root);
    saveCard->setObjectName(QStringLiteral("saveCard"));
    auto *saveLayout = new QVBoxLayout(saveCard);
    saveLayout->setContentsMargins(12, 9, 12, 10);
    saveLayout->setSpacing(4);

    auto *saveHead = new QHBoxLayout;
    saveHead->setSpacing(8);
    auto *saveTitle = new QLabel(QStringLiteral("SAVE TO // 接收目录"), saveCard);
    saveTitle->setObjectName(QStringLiteral("saveLabel"));
    saveTitle->setFont(fixedFont(8));

    m_chooseButton = new QPushButton(QStringLiteral("更改"), saveCard);
    m_chooseButton->setObjectName(QStringLiteral("copyButton"));
    m_chooseButton->setFont(fixedFont(8));
    m_chooseButton->setFixedWidth(52);
    connect(m_chooseButton, &QPushButton::clicked,
            this, &MainWindow::chooseSaveDirectory);

    saveHead->addWidget(saveTitle, 1);
    saveHead->addWidget(m_chooseButton, 0);

    m_savePathLabel = new QLabel(saveCard);
    m_savePathLabel->setObjectName(QStringLiteral("savePath"));
    m_savePathLabel->setFont(fixedFont(8));
    m_savePathLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_savePathLabel->setMinimumWidth(0);
    m_savePathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    saveLayout->addLayout(saveHead);
    saveLayout->addWidget(m_savePathLabel);
    panel->addWidget(saveCard);

    auto *optionsCard = new QFrame(root);
    optionsCard->setObjectName(QStringLiteral("saveCard"));
    auto *optionsLayout = new QVBoxLayout(optionsCard);
    optionsLayout->setContentsMargins(12, 9, 12, 10);
    optionsLayout->setSpacing(6);

    auto *optionsTitle = new QLabel(QStringLiteral("OPTIONS // 接收选项"), optionsCard);
    optionsTitle->setObjectName(QStringLiteral("saveLabel"));
    optionsTitle->setFont(fixedFont(8));

    m_dateFoldersCheck = new QCheckBox(
        QStringLiteral("按日期归档到 YYYY-MM-DD 文件夹"), optionsCard);
    m_dateFoldersCheck->setObjectName(QStringLiteral("optionCheck"));
    m_dateFoldersCheck->setFont(fixedFont(8));

    m_notifyCheck = new QCheckBox(
        QStringLiteral("接收完成后发送通知"), optionsCard);
    m_notifyCheck->setObjectName(QStringLiteral("optionCheck"));
    m_notifyCheck->setFont(fixedFont(8));

    auto *rateRow = new QHBoxLayout;
    rateRow->setSpacing(8);
    auto *rateLabel = new QLabel(QStringLiteral("上传限速"), optionsCard);
    rateLabel->setObjectName(QStringLiteral("saveLabel"));
    rateLabel->setFont(fixedFont(8));

    m_rateCombo = new QComboBox(optionsCard);
    m_rateCombo->setObjectName(QStringLiteral("rateCombo"));
    m_rateCombo->setFont(fixedFont(8));
    m_rateCombo->addItem(QStringLiteral("不限速"), qlonglong(0));
    m_rateCombo->addItem(QStringLiteral("1 MB/s"), qlonglong(1LL * 1024 * 1024));
    m_rateCombo->addItem(QStringLiteral("2 MB/s"), qlonglong(2LL * 1024 * 1024));
    m_rateCombo->addItem(QStringLiteral("5 MB/s"), qlonglong(5LL * 1024 * 1024));
    m_rateCombo->addItem(QStringLiteral("10 MB/s"), qlonglong(10LL * 1024 * 1024));
    m_rateCombo->addItem(QStringLiteral("20 MB/s"), qlonglong(20LL * 1024 * 1024));
    m_rateCombo->addItem(QStringLiteral("50 MB/s"), qlonglong(50LL * 1024 * 1024));

    rateRow->addWidget(rateLabel, 1);
    rateRow->addWidget(m_rateCombo, 0);

    optionsLayout->addWidget(optionsTitle);
    optionsLayout->addWidget(m_dateFoldersCheck);
    optionsLayout->addWidget(m_notifyCheck);
    optionsLayout->addLayout(rateRow);
    panel->addWidget(optionsCard);

    connect(m_dateFoldersCheck, &QCheckBox::toggled,
            this, [this](bool) { applyReceiveOptions(); });
    connect(m_notifyCheck, &QCheckBox::toggled,
            this, [this](bool) { applyReceiveOptions(); });
    connect(m_rateCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { applyReceiveOptions(); });

    panel->addStretch(1);

    hero->addLayout(panel, 1);
    outer->addLayout(hero);

    // Upload log ------------------------------------------------------------
    auto *logHead = new QHBoxLayout;
    logHead->setSpacing(10);

    auto *logTitle = new QLabel(QStringLiteral("TRANSFER LOG // 接收记录"), root);
    logTitle->setObjectName(QStringLiteral("sectionTitle"));
    logTitle->setFont(fixedFont(8));

    m_logModeLabel = new QLabel(QStringLiteral("PAUSED · 服务已停止"), root);
    m_logModeLabel->setObjectName(QStringLiteral("logMode"));
    m_logModeLabel->setFont(fixedFont(8));

    logHead->addWidget(logTitle, 1);
    logHead->addWidget(m_logModeLabel, 0);
    outer->addLayout(logHead);

    m_log = new QTreeWidget(root);
    m_log->setColumnCount(4);
    m_log->setHeaderLabels({
        QStringLiteral("时间"),
        QStringLiteral("文件"),
        QStringLiteral("大小"),
        QStringLiteral("状态")
    });
    m_log->setRootIsDecorated(false);
    m_log->setUniformRowHeights(true);
    m_log->setAlternatingRowColors(false);
    m_log->setSelectionMode(QAbstractItemView::SingleSelection);
    m_log->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_log->setFocusPolicy(Qt::NoFocus);
    m_log->setIndentation(0);
    m_log->setIconSize(QSize(0, 0));
    m_log->setMinimumHeight(120);
    m_log->setFont(fixedFont(8));
    m_log->header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_log->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_log->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_log->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_log->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_log->header()->setStretchLastSection(false);
    outer->addWidget(m_log, 1);

    m_emptyLogItem = new QTreeWidgetItem(m_log);
    m_emptyLogItem->setText(0, QStringLiteral("等待手机上传文件…"));
    m_emptyLogItem->setFirstColumnSpanned(true);
    m_emptyLogItem->setFlags(Qt::NoItemFlags);
    m_log->addTopLevelItem(m_emptyLogItem);

    m_footerLabel = new QLabel(
        QStringLiteral("手机与电脑需在同一 Wi-Fi · 仅开放上传接口 · 最小化后仍在托盘运行"), root);
    m_footerLabel->setObjectName(QStringLiteral("footer"));
    m_footerLabel->setFont(fixedFont(7));
    m_footerLabel->setWordWrap(true);
    outer->addWidget(m_footerLabel);
}

void MainWindow::loadSettings()
{
    QString saveDirectory = m_settings.value(QStringLiteral("saveDirectory")).toString();
    if (saveDirectory.isEmpty())
        saveDirectory = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (saveDirectory.isEmpty())
        saveDirectory = QDir::homePath() + QStringLiteral("/Downloads");

    if (!QDir().mkpath(saveDirectory))
        saveDirectory = QDir::homePath();

    m_saveDirectory = QDir(saveDirectory).absolutePath();
    m_server.setDestinationDirectory(m_saveDirectory);
    updateSavePathLabel();

    const bool dateFolders =
        m_settings.value(QStringLiteral("dateFolders"), true).toBool();
    m_notifyOnReceive =
        m_settings.value(QStringLiteral("notifyOnReceive"), true).toBool();
    qint64 rateLimit =
        m_settings.value(QStringLiteral("rateLimitBytesPerSecond"),
                         qlonglong(kDefaultRateLimit)).toLongLong();
    if (rateLimit < 0)
        rateLimit = 0;

    m_server.setDateFoldersEnabled(dateFolders);
    m_server.setRateLimit(rateLimit);

    {
        const QSignalBlocker blockDate(m_dateFoldersCheck);
        const QSignalBlocker blockNotify(m_notifyCheck);
        const QSignalBlocker blockRate(m_rateCombo);

        if (m_dateFoldersCheck)
            m_dateFoldersCheck->setChecked(dateFolders);
        if (m_notifyCheck)
            m_notifyCheck->setChecked(m_notifyOnReceive);
        if (m_rateCombo) {
            int index = m_rateCombo->findData(qlonglong(rateLimit));
            if (index < 0)
                index = m_rateCombo->findData(qlonglong(kDefaultRateLimit));
            if (index < 0)
                index = 0;
            m_rateCombo->setCurrentIndex(index);
            m_server.setRateLimit(m_rateCombo->currentData().toLongLong());
        }
    }

    const QByteArray geometry = m_settings.value(QStringLiteral("geometry")).toByteArray();
    if (geometry.isEmpty() || !restoreGeometry(geometry)) {
        resize(680, 680);
        if (QScreen *screen = QGuiApplication::primaryScreen()) {
            const QRect available = screen->availableGeometry();
            move(available.center() - rect().center());
        }
    }
}

void MainWindow::setupTray()
{
    m_trayAvailable = QSystemTrayIcon::isSystemTrayAvailable();
    if (!m_trayAvailable)
        return;

    m_tray = new QSystemTrayIcon(this);
    m_tray->setIcon(m_theme.icon());
    m_tray->setToolTip(QStringLiteral("PhoneTransferPanel · 局域网文件接收"));

    auto *menu = new QMenu(this);
    m_showAction = menu->addAction(QStringLiteral("显示面板"));
    connect(m_showAction, &QAction::triggered, this, &MainWindow::restoreWindow);

    m_trayToggleAction = menu->addAction(QStringLiteral("启动接收"));
    connect(m_trayToggleAction, &QAction::triggered, this, &MainWindow::toggleServer);

    menu->addSeparator();
    m_quitAction = menu->addAction(QStringLiteral("退出"));
    connect(m_quitAction, &QAction::triggered, this, &MainWindow::quitApplication);

    m_tray->setContextMenu(menu);
    connect(m_tray, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                    restoreWindow();
            });
    m_tray->show();
}

void MainWindow::applyTheme()
{
    if (qApp) {
        qApp->setPalette(m_theme.palette());
        qApp->setStyleSheet(m_theme.styleSheet());
        qApp->setWindowIcon(m_theme.icon());
    }
    setWindowIcon(m_theme.icon());
    if (m_tray)
        m_tray->setIcon(m_theme.icon());
    applyLogColors();
    updateSavePathLabel();
}

void MainWindow::updateServiceUi()
{
    const bool running = m_server.isRunning();
    m_running = running;
    const QString error = friendlyServerError(m_server.errorString());
    const bool hasError = !running && !error.isEmpty();

    m_toggleButton->setText(running
        ? QStringLiteral("停止接收")
        : QStringLiteral("启动接收"));
    m_toggleButton->setProperty("running", running ? QStringLiteral("true")
                                                   : QStringLiteral("false"));
    repolish(m_toggleButton);

    m_statusText->setText(running ? QStringLiteral("接收中")
                                  : hasError ? QStringLiteral("启动失败")
                                             : QStringLiteral("已停止"));
    const QString statusState = running ? QStringLiteral("on")
        : hasError ? QStringLiteral("error") : QStringLiteral("off");
    m_statusText->setProperty("state", statusState);
    m_statusDot->setProperty("state", statusState);
    repolish(m_statusText);
    repolish(m_statusDot);

    m_portBadge->setProperty("state", running ? QStringLiteral("on")
                                               : QStringLiteral("off"));
    repolish(m_portBadge);

    m_addressLabel->setText(m_localIp.isEmpty()
        ? QStringLiteral("未检测到局域网地址")
        : receiverUrl());
    m_addressLabel->setProperty("state", running ? QStringLiteral("on")
                                                  : QStringLiteral("off"));
    repolish(m_addressLabel);
    m_copyButton->setEnabled(running && !m_localIp.isEmpty());

    if (m_tokenLabel) {
        m_tokenLabel->setText(m_accessToken);
        m_tokenLabel->setProperty("state", running ? QStringLiteral("on")
                                                   : QStringLiteral("off"));
        repolish(m_tokenLabel);
    }
    if (m_tokenButton)
        m_tokenButton->setEnabled(!m_quitting);

    if (running) {
        m_hintLabel->setText(m_localIp.isEmpty()
            ? QStringLiteral("未检测到 Wi-Fi / 以太网地址，请检查网络")
            : QStringLiteral("端口 %1 · 手机与电脑连接同一 Wi-Fi")
                  .arg(m_server.port()));
    } else if (hasError) {
        m_hintLabel->setText(QStringLiteral("无法启动：%1").arg(error));
    } else {
        m_hintLabel->setText(QStringLiteral("点击“启动接收”开放上传"));
    }
    m_hintLabel->setToolTip(m_hintLabel->text());

    m_logModeLabel->setText(running
        ? QStringLiteral("LIVE · 仅接收上传")
        : hasError ? QStringLiteral("ERROR · 服务未启动")
                   : QStringLiteral("PAUSED · 服务已停止"));
    m_logModeLabel->setProperty("state", running ? QStringLiteral("on")
                                                 : QStringLiteral("off"));
    repolish(m_logModeLabel);

    m_chooseButton->setEnabled(m_activeUploads.isEmpty());

    if (m_closeButton) {
        const bool closeKeepsReceiving = running
            && m_trayAvailable && m_tray && m_tray->isVisible();
        m_closeButton->setToolTip(closeKeepsReceiving
            ? QStringLiteral("关闭界面（接收服务继续在托盘运行）")
            : QStringLiteral("彻底退出程序"));
        m_closeButton->setAccessibleName(closeKeepsReceiving
            ? QStringLiteral("关闭界面")
            : QStringLiteral("退出程序"));
    }

    if (m_trayToggleAction)
        m_trayToggleAction->setText(running ? QStringLiteral("停止接收")
                                            : QStringLiteral("启动接收"));
    if (m_tray) {
        m_tray->setToolTip(running
            ? QStringLiteral("PhoneTransferPanel · 接收中\n%1").arg(receiverUrl())
            : QStringLiteral("PhoneTransferPanel · 已停止"));
    }
}

void MainWindow::updateQrCode()
{
    if (!m_qrTile)
        return;

    if (!m_server.isRunning()) {
        m_qrTile->setPixmap(QPixmap());
        m_qrTile->setText(QStringLiteral("服务已停止\n\n点击右侧启动"));
        m_qrTile->setToolTip(QString());
        return;
    }

    if (m_localIp.isEmpty()) {
        m_qrTile->setPixmap(QPixmap());
        m_qrTile->setText(QStringLiteral("未检测到\n局域网地址"));
        m_qrTile->setToolTip(QString());
        return;
    }

    const QString url = receiverUrl();

    const qreal dpr = qMax<qreal>(1.0, m_qrTile->devicePixelRatioF());
    const int codeSize = qRound(kQrCodeSize * dpr);
    QImage code = QZXing::encodeData(
        url,
        QZXing::EncoderFormat_QR_CODE,
        QSize(codeSize, codeSize),
        QZXing::EncodeErrorCorrectionLevel_M,
        true,
        false);

    if (code.isNull()) {
        m_qrTile->setPixmap(QPixmap());
        m_qrTile->setText(QStringLiteral("二维码生成失败"));
        return;
    }

    // QZXing adds only one quiet-zone module. Painting the QR on a larger white
    // tile gives phone cameras the four-module margin they expect.
    const int tileSize = qRound(kQrTileSize * dpr);
    QImage tile(tileSize, tileSize, QImage::Format_RGB32);
    tile.fill(Qt::white);
    QPainter painter(&tile);
    painter.drawImage(QPoint((tileSize - code.width()) / 2,
                             (tileSize - code.height()) / 2),
                      code);
    painter.end();

    QPixmap pixmap = QPixmap::fromImage(tile);
    pixmap.setDevicePixelRatio(dpr);
    m_qrTile->clear();
    m_qrTile->setPixmap(pixmap);
    m_qrTile->setToolTip(url);
}

void MainWindow::updateSavePathLabel()
{
    if (!m_savePathLabel)
        return;
    int available = m_savePathLabel->width();
    if (available < 80)
        available = 300;
    m_savePathLabel->setText(m_savePathLabel->fontMetrics().elidedText(
        QDir::toNativeSeparators(m_saveDirectory), Qt::ElideMiddle, available - 4));
    m_savePathLabel->setToolTip(QDir::toNativeSeparators(m_saveDirectory));
}

void MainWindow::refreshLocalIp()
{
    const QString ip = findLanAddress();
    if (ip == m_localIp)
        return;
    m_localIp = ip;
    updateQrCode();
    updateServiceUi();
    writeRuntimeStatus();
}

void MainWindow::startServer()
{
    if (m_server.isRunning())
        return;

    m_server.setDestinationDirectory(m_saveDirectory);
    if (!m_server.start(HttpServer::DefaultPort)) {
        const QString error = friendlyServerError(m_server.errorString());
        auto *item = new QTreeWidgetItem;
        item->setText(0, QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
        item->setText(1, QStringLiteral("接收服务"));
        item->setText(2, QStringLiteral("—"));
        item->setText(3, QStringLiteral("启动失败"));
        item->setData(3, Qt::UserRole, int(RowState::Failure));
        item->setToolTip(3, error);
        insertLogRow(item);

        m_lastError = error;
        updateServiceUi();
        updateQrCode();
        writeRuntimeStatus();
        if (m_tray && m_tray->isVisible() && QSystemTrayIcon::supportsMessages()) {
            m_tray->showMessage(QStringLiteral("无法启动接收服务"),
                                error,
                                QSystemTrayIcon::Warning, 5000);
        }
        return;
    }

    // A new receiving session: fresh quota and a fresh token, so links from
    // the previous session cannot be reused.
    m_server.resetSessionQuota();
    rotateAccessToken();

    m_lastError.clear();
    updateServiceUi();
    updateQrCode();
    writeRuntimeStatus();
}

void MainWindow::stopServer()
{
    if (!m_server.isRunning())
        return;
    m_server.stop();
    rotateAccessToken();
    updateServiceUi();
    updateQrCode();
    writeRuntimeStatus();
}

void MainWindow::toggleServer()
{
    if (m_server.isRunning())
        stopServer();
    else
        startServer();
}

void MainWindow::chooseSaveDirectory()
{
    if (!m_activeUploads.isEmpty()) {
        m_hintLabel->setText(QStringLiteral("上传进行中，结束后才能更改接收目录"));
        QTimer::singleShot(2200, this, &MainWindow::updateServiceUi);
        return;
    }

    const QString directory = QFileDialog::getExistingDirectory(
        this,
        QStringLiteral("选择接收目录"),
        m_saveDirectory,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!directory.isEmpty())
        setSaveDirectory(directory);
}

void MainWindow::setSaveDirectory(const QString &path)
{
    const QString absolute = QDir(path).absolutePath();
    if (!QDir().mkpath(absolute)) {
        m_hintLabel->setText(QStringLiteral("无法创建或访问该目录"));
        QTimer::singleShot(2200, this, &MainWindow::updateServiceUi);
        return;
    }

    m_saveDirectory = absolute;
    m_server.setDestinationDirectory(m_saveDirectory);
    m_settings.setValue(QStringLiteral("saveDirectory"), m_saveDirectory);
    updateSavePathLabel();
    writeRuntimeStatus();
    m_hintLabel->setText(QStringLiteral("接收目录已更新"));
    QTimer::singleShot(1800, this, &MainWindow::updateServiceUi);
}

void MainWindow::applyReceiveOptions()
{
    if (!m_dateFoldersCheck || !m_notifyCheck || !m_rateCombo)
        return;

    const bool dateFolders = m_dateFoldersCheck->isChecked();
    const qint64 rateLimit = m_rateCombo->currentData().toLongLong();
    m_notifyOnReceive = m_notifyCheck->isChecked();

    m_server.setDateFoldersEnabled(dateFolders);
    m_server.setRateLimit(rateLimit);

    m_settings.setValue(QStringLiteral("dateFolders"), dateFolders);
    m_settings.setValue(QStringLiteral("notifyOnReceive"), m_notifyOnReceive);
    m_settings.setValue(QStringLiteral("rateLimitBytesPerSecond"),
                        qlonglong(rateLimit));
    writeRuntimeStatus();
}

void MainWindow::notifyFileReceived(const QString &fileName,
                                    const QString &savedPath,
                                    qint64 bytes)
{
    if (!m_notifyOnReceive)
        return;

    const QString details = QStringLiteral("%1 · %2\n%3")
        .arg(fileName,
             formatBytes(bytes),
             QDir::toNativeSeparators(QFileInfo(savedPath).absolutePath()));

    // Omarchy's shell owns org.freedesktop.Notifications, so use its helper
    // instead of notify-send when it is available.
    const QString omarchyNotify =
        QStandardPaths::findExecutable(QStringLiteral("omarchy-notification-send"));
    if (!omarchyNotify.isEmpty()) {
        const QStringList arguments = {
            QStringLiteral("--app-name"), QStringLiteral("PhoneTransferPanel"),
            QStringLiteral("-u"), QStringLiteral("low"),
            QStringLiteral("-i"), QStringLiteral("io.github.dartist.PhoneTransferPanel"),
            QStringLiteral("文件已接收"),
            details
        };
        QProcess::startDetached(omarchyNotify, arguments);
        return;
    }

    if (m_tray && m_tray->isVisible() && QSystemTrayIcon::supportsMessages()) {
        m_tray->showMessage(QStringLiteral("文件已接收"), details,
                            QSystemTrayIcon::Information, 4000);
    }
}

void MainWindow::rotateAccessToken()
{
    m_accessToken = HttpServer::generateAccessToken();
    m_server.setAccessToken(m_accessToken);
}

void MainWindow::regenerateToken()
{
    rotateAccessToken();
    updateServiceUi();
    updateQrCode();
    writeRuntimeStatus();
    if (m_hintLabel) {
        m_hintLabel->setText(QStringLiteral("访问令牌已刷新，旧链接立即失效"));
        QTimer::singleShot(1800, this, &MainWindow::updateServiceUi);
    }
}

QString MainWindow::receiverUrl() const
{
    if (m_localIp.isEmpty())
        return {};
    const quint16 port = m_server.port() > 0 ? m_server.port()
                                             : HttpServer::DefaultPort;
    return QStringLiteral("http://%1:%2/?t=%3")
        .arg(m_localIp)
        .arg(port)
        .arg(m_accessToken);
}

void MainWindow::copyAddress()
{
    const QString url = receiverUrl();
    if (url.isEmpty())
        return;
    QGuiApplication::clipboard()->setText(url);
    m_hintLabel->setText(QStringLiteral("地址已复制到剪贴板"));
    QTimer::singleShot(1800, this, &MainWindow::updateServiceUi);
}

void MainWindow::startReceiver()
{
    startServer();
}

void MainWindow::stopReceiver()
{
    stopServer();
}

void MainWindow::toggleReceiver()
{
    toggleServer();
}

void MainWindow::requestQuit()
{
    quitApplication();
}

QString MainWindow::runtimeStatusJson() const
{
    return QString::fromUtf8(
        QJsonDocument(statusObject(true)).toJson(QJsonDocument::Compact));
}

QJsonObject MainWindow::statusObject(bool appRunning) const
{
    const bool running = appRunning && m_server.isRunning();
    const quint16 port = m_server.port() > 0 ? m_server.port()
                                             : HttpServer::DefaultPort;
    const QString url = m_localIp.isEmpty() ? QString() : receiverUrl();

    QJsonObject status;
    status.insert(QStringLiteral("app"), QStringLiteral("PhoneTransferPanel"));
    status.insert(QStringLiteral("version"), QCoreApplication::applicationVersion());
    status.insert(QStringLiteral("appRunning"), appRunning);
    status.insert(QStringLiteral("pid"), double(QCoreApplication::applicationPid()));
    status.insert(QStringLiteral("running"), running);
    status.insert(QStringLiteral("port"), int(port));
    status.insert(QStringLiteral("ip"), m_localIp);
    status.insert(QStringLiteral("url"), url);
    status.insert(QStringLiteral("saveDirectory"), m_saveDirectory);
    status.insert(QStringLiteral("dateFolders"), m_server.dateFoldersEnabled());
    status.insert(QStringLiteral("rateLimitBytesPerSecond"), double(m_server.rateLimit()));
    status.insert(QStringLiteral("sessionBytes"), double(m_server.sessionBytes()));
    status.insert(QStringLiteral("sessionLimitBytes"), double(HttpServer::MaxSessionBytes));
    status.insert(QStringLiteral("notifyOnReceive"), m_notifyOnReceive);
    status.insert(QStringLiteral("lastFile"), m_lastFile);
    status.insert(QStringLiteral("lastSavedPath"), m_lastSavedPath);
    status.insert(QStringLiteral("lastFileSize"), double(m_lastFileSize));
    status.insert(QStringLiteral("receivedCount"), m_receivedCount);
    status.insert(QStringLiteral("lastError"), m_lastError);
    status.insert(QStringLiteral("qrPath"),
                  running && !url.isEmpty()
                      ? QDir(runtimeDirectory()).filePath(QStringLiteral("qr.png"))
                      : QString());
    status.insert(QStringLiteral("updatedAt"),
                  QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    return status;
}

void MainWindow::writeRuntimeStatus(bool appRunning)
{
    const QString directory = runtimeDirectory();
    const QString qrPath = QDir(directory).filePath(QStringLiteral("qr.png"));
    const QJsonObject status = statusObject(appRunning);

    if (status.value(QStringLiteral("running")).toBool()
        && !status.value(QStringLiteral("url")).toString().isEmpty()) {
        saveQrImage(qrPath, status.value(QStringLiteral("url")).toString());
    } else {
        QFile::remove(qrPath);
    }

    QSaveFile file(QDir(directory).filePath(QStringLiteral("status.json")));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(status).toJson(QJsonDocument::Compact));
    if (!file.commit())
        return;
    QFile::setPermissions(file.fileName(),
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

void MainWindow::showPanel()
{
    restoreWindow();
    updateServiceUi();
    updateQrCode();
}

void MainWindow::quitApplication()
{
    m_quitting = true;
    m_settings.setValue(QStringLiteral("geometry"), saveGeometry());
    writeRuntimeStatus(false);
    m_server.stop();
    if (m_tray)
        m_tray->hide();
    QCoreApplication::quit();
}

void MainWindow::restoreWindow()
{
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::hideToTray()
{
    if (!m_tray || !m_tray->isVisible())
        return;
    m_settings.setValue(QStringLiteral("geometry"), saveGeometry());
    hide();
    showTrayHint();
}

void MainWindow::showTrayHint()
{
    if (m_trayHintShown || !m_tray || !m_tray->isVisible())
        return;
    m_trayHintShown = true;
    if (QSystemTrayIcon::supportsMessages()) {
        m_tray->showMessage(
            QStringLiteral("PhoneTransferPanel"),
            QStringLiteral("程序仍在后台运行，接收服务不会中断。点击托盘图标可恢复面板。"),
            QSystemTrayIcon::Information, 4500);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_quitting) {
        event->accept();
        return;
    }

    // While the receiver is running, closing only hides the window so uploads
    // keep working. Once the service is stopped there is nothing left to keep
    // alive in the background, so the close button becomes a real quit.
    if (m_server.isRunning()
        && m_trayAvailable
        && m_tray
        && m_tray->isVisible()) {
        event->ignore();
        hideToTray();
        return;
    }

    quitApplication();
    event->accept();
}

void MainWindow::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::WindowStateChange
        && isMinimized()
        && m_trayAvailable
        && m_tray
        && m_tray->isVisible()) {
        QTimer::singleShot(0, this, &MainWindow::hideToTray);
    }
    QMainWindow::changeEvent(event);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    updateSavePathLabel();
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    updateSavePathLabel();
}

void MainWindow::applyLogColors()
{
    if (!m_log)
        return;

    const Theme::Colors &colors = m_theme.colors();
    for (int index = 0; index < m_log->topLevelItemCount(); ++index) {
        QTreeWidgetItem *item = m_log->topLevelItem(index);
        if (!item)
            continue;
        if (item == m_emptyLogItem) {
            item->setForeground(0, colors.muted);
            continue;
        }

        item->setForeground(0, colors.muted);
        item->setForeground(1, colors.foreground);
        item->setForeground(2, colors.muted);

        const RowState state = RowState(item->data(3, Qt::UserRole).toInt());
        switch (state) {
        case RowState::Success:
            item->setForeground(3, colors.success);
            break;
        case RowState::Failure:
            item->setForeground(3, colors.danger);
            break;
        case RowState::Progress:
            item->setForeground(3, colors.accent);
            break;
        case RowState::Neutral:
            item->setForeground(3, colors.muted);
            break;
        }
    }
    m_log->viewport()->update();
}

void MainWindow::insertLogRow(QTreeWidgetItem *item)
{
    removeEmptyLogPlaceholder();
    m_log->insertTopLevelItem(0, item);

    // Keep the active uploads visible even when a very large batch pushes the
    // history past the cap.
    for (int index = m_log->topLevelItemCount() - 1;
         index >= 0 && m_log->topLevelItemCount() > kMaxLogRows; --index) {
        QTreeWidgetItem *candidate = m_log->topLevelItem(index);
        if (!candidate)
            continue;
        const QString uploadId = candidate->data(1, Qt::UserRole).toString();
        if (!uploadId.isEmpty() && m_activeUploads.contains(uploadId))
            continue;
        delete m_log->takeTopLevelItem(index);
    }

    applyLogColors();
    m_log->scrollToTop();
}

void MainWindow::removeEmptyLogPlaceholder()
{
    if (!m_emptyLogItem)
        return;
    const int index = m_log->indexOfTopLevelItem(m_emptyLogItem);
    if (index >= 0)
        delete m_log->takeTopLevelItem(index);
    m_emptyLogItem = nullptr;
}

void MainWindow::onUploadStarted(const QString &id, const QString &fileName)
{
    auto *item = new QTreeWidgetItem;
    item->setText(0, QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
    item->setText(1, fileName);
    item->setText(2, QStringLiteral("0 B"));
    item->setText(3, QStringLiteral("接收中…"));
    item->setData(1, Qt::UserRole, id);
    item->setData(3, Qt::UserRole, int(RowState::Progress));
    m_activeUploads.insert(id, item);
    m_chooseButton->setEnabled(false);
    insertLogRow(item);
}

void MainWindow::onUploadProgress(const QString &id, qint64 bytes)
{
    QTreeWidgetItem *item = m_activeUploads.value(id);
    if (!item)
        return;
    item->setText(2, formatBytes(bytes));
}

void MainWindow::onUploadFinished(const QString &id,
                                  const QString &fileName,
                                  const QString &savedPath,
                                  qint64 bytes,
                                  bool success,
                                  const QString &error)
{
    QTreeWidgetItem *item = m_activeUploads.take(id);
    if (!item) {
        item = new QTreeWidgetItem;
        item->setText(0, QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
        item->setText(1, fileName);
        insertLogRow(item);
    }

    item->setData(1, Qt::UserRole, QVariant());
    item->setText(2, formatBytes(bytes));
    item->setText(3, success ? QStringLiteral("已保存") : QStringLiteral("失败"));
    item->setData(3, Qt::UserRole,
                  int(success ? RowState::Success : RowState::Failure));
    if (success) {
        item->setToolTip(3, QDir::toNativeSeparators(savedPath));
        m_lastFile = fileName;
        m_lastSavedPath = savedPath;
        m_lastFileSize = bytes;
        ++m_receivedCount;
        m_lastError.clear();
        notifyFileReceived(fileName, savedPath, bytes);
    } else {
        item->setToolTip(3, error);
        m_lastError = error;
    }
    item->setToolTip(1, fileName);

    m_chooseButton->setEnabled(m_activeUploads.isEmpty());
    applyLogColors();
    writeRuntimeStatus();
}

void MainWindow::onBatchRejected(const QString &reason)
{
    auto *item = new QTreeWidgetItem;
    item->setText(0, QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
    item->setText(1, QStringLiteral("批次被拒绝"));
    item->setText(2, QStringLiteral("—"));
    item->setText(3, QStringLiteral("已拒绝"));
    item->setData(3, Qt::UserRole, int(RowState::Failure));
    item->setToolTip(3, reason);
    insertLogRow(item);
    m_lastError = reason;
    writeRuntimeStatus();
}

QString MainWindow::findLanAddress()
{
    QString bestAddress;
    int bestScore = -1000;
    const QString defaultInterface = defaultRouteInterface();

    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface &interface : interfaces) {
        const auto flags = interface.flags();
        if (!(flags & QNetworkInterface::IsUp)
            || !(flags & QNetworkInterface::IsRunning)
            || (flags & QNetworkInterface::IsLoopBack)) {
            continue;
        }

        int interfaceScore = 0;
        switch (interface.type()) {
        case QNetworkInterface::Wifi:
            interfaceScore += 60;
            break;
        case QNetworkInterface::Ethernet:
            interfaceScore += 52;
            break;
        case QNetworkInterface::Virtual:
            interfaceScore -= 55;
            break;
        default:
            break;
        }
        if (!defaultInterface.isEmpty() && interface.name() == defaultInterface)
            interfaceScore += 40;
        if (looksVirtual(interface.name() + QLatin1Char(' ')
                         + interface.humanReadableName())) {
            interfaceScore -= 90;
        }

        const QList<QNetworkAddressEntry> entries = interface.addressEntries();
        for (const QNetworkAddressEntry &entry : entries) {
            const QHostAddress address = entry.ip();
            if (address.protocol() != QAbstractSocket::IPv4Protocol
                || address.isLoopback()
                || address.isLinkLocal()
                || address.isNull()) {
                continue;
            }

            const quint32 value = address.toIPv4Address();
            const int addressScore = privateAddressScore(value);
            if (addressScore < 0)
                continue;

            const int score = interfaceScore + addressScore;
            if (score > bestScore) {
                bestScore = score;
                bestAddress = address.toString();
            }
        }
    }

    return bestAddress;
}

QString MainWindow::formatBytes(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(qMax<qint64>(0, bytes));

    const double kib = bytes / 1024.0;
    if (kib < 1024.0)
        return QStringLiteral("%1 KB").arg(kib, 0, 'f', kib < 10.0 ? 1 : 0);

    const double mib = kib / 1024.0;
    if (mib < 1024.0)
        return QStringLiteral("%1 MB").arg(mib, 0, 'f', mib < 10.0 ? 1 : 0);

    return QStringLiteral("%1 GB").arg(mib / 1024.0, 0, 'f', 2);
}

void MainWindow::repolish(QWidget *widget)
{
    if (!widget)
        return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}
