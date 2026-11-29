#include "theme.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QRegularExpression>
#include <cmath>

namespace {
QColor mix(const QColor &from, const QColor &to, qreal amount)
{
    const qreal keep = 1.0 - amount;
    return QColor::fromRgbF(
        from.redF() * keep + to.redF() * amount,
        from.greenF() * keep + to.greenF() * amount,
        from.blueF() * keep + to.blueF() * amount);
}

QString css(const QColor &color)
{
    return color.name(QColor::HexRgb);
}
} // namespace

Theme::Theme(QObject *parent)
    : QObject(parent)
    , m_stateDirectory(QDir::homePath() + QStringLiteral("/.local/state/omarchy/current"))
    , m_colorsPath(m_stateDirectory + QStringLiteral("/theme/colors.toml"))
{
    // A fallback palette that matches Omarchy's usual dark presentation even
    // when the app is started outside an Omarchy session.
    m_colors.background = QColor(QStringLiteral("#1b2029"));
    m_colors.surface = QColor(QStringLiteral("#242a35"));
    m_colors.sunken = QColor(QStringLiteral("#121720"));
    m_colors.foreground = QColor(QStringLiteral("#d8dee9"));
    m_colors.muted = QColor(QStringLiteral("#8b95a7"));
    m_colors.accent = QColor(QStringLiteral("#81a1c1"));
    m_colors.accentForeground = accentTextColor(m_colors.accent);
    m_colors.border = QColor(QStringLiteral("#394252"));
    m_colors.success = QColor(QStringLiteral("#a3be8c"));
    m_colors.danger = QColor(QStringLiteral("#bf616a"));
    m_colors.selection = QColor(QStringLiteral("#434c5e"));

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] {
        m_debounce.start();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        m_debounce.start();
    });

    // Theme switches replace a symlink target. QFileSystemWatcher can miss
    // that on some desktops, so a tiny stat-only poll makes theme switching
    // reliable without continuously reading the file.
    m_poll.setInterval(2500);
    connect(&m_poll, &QTimer::timeout, this, [this] {
        static QString lastCanonical;
        static QDateTime lastModified;
        const QFileInfo info(m_colorsPath);
        const QString canonical = info.canonicalFilePath();
        const QDateTime modified = info.lastModified();
        if (canonical != lastCanonical || modified != lastModified) {
            lastCanonical = canonical;
            lastModified = modified;
            m_debounce.start();
        }
    });
    m_poll.start();

    reload();
    armWatcher();
}

void Theme::reload()
{
    QFile file(m_colorsPath);
    QByteArray content;
    if (file.open(QIODevice::ReadOnly))
        content = file.readAll();

    // Re-reading an unchanged file should not force a full widget re-polish.
    if (content == m_lastContent && !m_lastContent.isEmpty()) {
        armWatcher();
        return;
    }
    m_lastContent = content;

    const QString text = QString::fromUtf8(content);
    const bool hasTheme = !text.isEmpty();
    const QString mode = hasTheme ? readValue(text, QStringLiteral("mode")) : QString();
    if (hasTheme)
        m_colors.dark = mode.compare(QStringLiteral("light"), Qt::CaseInsensitive) != 0;

    const QString backgroundValue = readValue(text, QStringLiteral("background"));
    const QString foregroundValue = readValue(text, QStringLiteral("foreground"));
    const QString accentValue = readValue(text, QStringLiteral("accent"));
    const QString mutedValue = readValue(text, QStringLiteral("muted"));
    const QString selectionValue = readValue(text, QStringLiteral("selection"));
    const QString redValue = readValue(text, QStringLiteral("red"));
    const QString greenValue = readValue(text, QStringLiteral("green"));

    if (QColor(backgroundValue).isValid())
        m_colors.background = QColor(backgroundValue);
    if (QColor(foregroundValue).isValid())
        m_colors.foreground = QColor(foregroundValue);
    if (QColor(accentValue).isValid())
        m_colors.accent = QColor(accentValue);
    if (QColor(mutedValue).isValid())
        m_colors.muted = QColor(mutedValue);
    if (QColor(selectionValue).isValid())
        m_colors.selection = QColor(selectionValue);
    if (QColor(redValue).isValid())
        m_colors.danger = QColor(redValue);
    if (QColor(greenValue).isValid())
        m_colors.success = QColor(greenValue);

    m_colors.accentForeground = accentTextColor(m_colors.accent);
    const QColor white(QStringLiteral("#ffffff"));
    const QColor black(QStringLiteral("#000000"));

    if (m_colors.dark) {
        m_colors.surface = mix(m_colors.background, white, 0.055);
        m_colors.sunken = mix(m_colors.background, black, 0.24);
        m_colors.border = mix(m_colors.background, m_colors.foreground, 0.16);
        if (m_colors.selection.lightnessF() < 0.16)
            m_colors.selection = mix(m_colors.background, m_colors.accent, 0.18);
    } else {
        m_colors.surface = mix(m_colors.background, white, 0.62);
        m_colors.sunken = mix(m_colors.background, black, 0.045);
        m_colors.border = mix(m_colors.background, m_colors.foreground, 0.16);
        if (m_colors.muted.lightnessF() > 0.82)
            m_colors.muted = mix(m_colors.foreground, m_colors.background, 0.42);
    }

    if (!hasTheme) {
        // Keep the intentional fallback above when Omarchy isn't present.
        m_colors.background = QColor(QStringLiteral("#1b2029"));
        m_colors.surface = QColor(QStringLiteral("#242a35"));
        m_colors.sunken = QColor(QStringLiteral("#121720"));
        m_colors.foreground = QColor(QStringLiteral("#d8dee9"));
        m_colors.muted = QColor(QStringLiteral("#8b95a7"));
        m_colors.accent = QColor(QStringLiteral("#81a1c1"));
        m_colors.accentForeground = accentTextColor(m_colors.accent);
        m_colors.border = QColor(QStringLiteral("#394252"));
        m_colors.success = QColor(QStringLiteral("#a3be8c"));
        m_colors.danger = QColor(QStringLiteral("#bf616a"));
        m_colors.selection = QColor(QStringLiteral("#434c5e"));
        m_colors.dark = true;
    }

    armWatcher();
    emit changed();
}

void Theme::armWatcher()
{
    if (!m_watcher.files().isEmpty() || !m_watcher.directories().isEmpty()) {
        m_watcher.removePaths(m_watcher.files());
        m_watcher.removePaths(m_watcher.directories());
    }

    const QFileInfo info(m_colorsPath);
    const QString themeDirectory = info.absolutePath();
    const QString currentDirectory = m_stateDirectory;

    if (info.exists())
        m_watcher.addPath(m_colorsPath);
    if (QFileInfo(themeDirectory).isDir())
        m_watcher.addPath(themeDirectory);
    if (QFileInfo(currentDirectory).isDir())
        m_watcher.addPath(currentDirectory);
}

QString Theme::readValue(const QString &text, const QString &key)
{
    const QRegularExpression expression(
        QStringLiteral(R"(^\s*%1\s*=\s*["']([^"']+)["'])").arg(QRegularExpression::escape(key)),
        QRegularExpression::MultilineOption);
    const QRegularExpressionMatch match = expression.match(text);
    return match.hasMatch() ? match.captured(1) : QString();
}

QColor Theme::accentTextColor(const QColor &accent)
{
    auto linear = [](qreal value) {
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    const qreal luminance = 0.2126 * linear(accent.redF())
        + 0.7152 * linear(accent.greenF())
        + 0.0722 * linear(accent.blueF());
    return luminance > 0.179 ? QColor(QStringLiteral("#080b10"))
                             : QColor(QStringLiteral("#f7fafc"));
}

QPalette Theme::palette() const
{
    QPalette result;
    result.setColor(QPalette::Window, m_colors.background);
    result.setColor(QPalette::WindowText, m_colors.foreground);
    result.setColor(QPalette::Base, m_colors.sunken);
    result.setColor(QPalette::AlternateBase, m_colors.surface);
    result.setColor(QPalette::Text, m_colors.foreground);
    result.setColor(QPalette::Button, m_colors.surface);
    result.setColor(QPalette::ButtonText, m_colors.foreground);
    result.setColor(QPalette::Highlight, m_colors.accent);
    result.setColor(QPalette::HighlightedText, m_colors.accentForeground);
    result.setColor(QPalette::ToolTipBase, m_colors.sunken);
    result.setColor(QPalette::ToolTipText, m_colors.foreground);
    result.setColor(QPalette::PlaceholderText, m_colors.muted);
    result.setColor(QPalette::Disabled, QPalette::Text, m_colors.muted.darker(125));
    result.setColor(QPalette::Disabled, QPalette::ButtonText, m_colors.muted.darker(125));
    return result;
}

QString Theme::styleSheet() const
{
    const QColor hoverSurface = mix(m_colors.surface, m_colors.accent, 0.10);
    const QColor pressedSurface = mix(m_colors.surface, m_colors.accent, 0.20);
    const QColor mutedButton = mix(m_colors.surface, m_colors.background, 0.35);

    return QStringLiteral(R"(
QMainWindow, QDialog {
    background: %1;
    color: %2;
}
QWidget#root {
    background: %1;
    color: %2;
}
QScrollArea {
    background: transparent;
    border: none;
}
QLabel {
    color: %2;
    background: transparent;
}
QLabel#brandTitle {
    color: %4;
}
QLabel#brandSubtitle, QLabel#eyebrow, QLabel#hint, QLabel#footer,
QLabel#saveLabel, QLabel#statusHint {
    color: %3;
}
QLabel#portBadge {
    color: %4;
    border: 1px solid %5;
    background: %6;
    padding: 5px 9px;
}
QFrame#qrCard {
    background: %6;
    border: 1px solid %4;
}
QLabel#qrTile {
    background: #f8fafc;
    color: #10141c;
    border: 1px solid %5;
    padding: 0px;
}
QLabel#urlValue {
    color: %4;
    background: %6;
    border: 1px solid %5;
    padding: 9px 10px;
}
QLabel#urlValue[state="off"] {
    color: %3;
}
QLabel#statusText {
    color: %3;
    font-weight: 600;
}
QLabel#statusText[state="on"] {
    color: %13;
}
QLabel#statusText[state="busy"] {
    color: %4;
}
QLabel#statusText[state="error"] {
    color: %14;
}
QLabel#portBadge[state="off"] {
    color: %3;
    border-color: %5;
}
QLabel#logMode {
    color: %4;
}
QLabel#logMode[state="off"] {
    color: %3;
}
QLabel#savePath {
    color: %2;
}
QPushButton {
    background: %7;
    color: %2;
    border: 1px solid %5;
    border-radius: 5px;
    padding: 8px 12px;
}
QPushButton:hover {
    background: %8;
    border-color: %4;
}
QPushButton:pressed {
    background: %9;
}
QPushButton:disabled {
    color: %3;
    background: %10;
    border-color: %5;
}
QPushButton#primaryButton {
    min-height: 24px;
    padding: 10px 14px;
    font-weight: 700;
    border-radius: 5px;
}
QPushButton#primaryButton[running="false"] {
    background: %4;
    color: %11;
    border-color: %4;
}
QPushButton#primaryButton[running="false"]:hover {
    background: %12;
    border-color: %12;
}
QPushButton#primaryButton[running="true"] {
    background: transparent;
    color: %4;
    border-color: %4;
}
QPushButton#primaryButton[running="true"]:hover {
    background: %6;
}
QPushButton#copyButton {
    padding: 7px 10px;
    background: transparent;
    color: %4;
    border-color: %5;
}
QPushButton#copyButton:hover {
    background: %6;
    border-color: %4;
}
QPushButton#closeButton {
    padding: 0;
    color: %3;
    background: transparent;
    border: 1px solid %5;
    border-radius: 5px;
    font-size: 15px;
    font-weight: 600;
}
QPushButton#closeButton:hover {
    color: %14;
    border-color: %14;
    background: %6;
}
QPushButton#closeButton:pressed {
    background: %9;
}
QFrame#saveCard {
    background: %6;
    border: 1px solid %5;
}
QCheckBox#optionCheck {
    color: %2;
    spacing: 7px;
}
QComboBox#rateCombo {
    color: %2;
    background: %7;
    border: 1px solid %5;
    border-radius: 4px;
    padding: 4px 8px;
    min-width: 92px;
}
QComboBox#rateCombo:hover {
    border-color: %4;
}
QComboBox#rateCombo QAbstractItemView {
    color: %2;
    background: %7;
    border: 1px solid %5;
    selection-background-color: %15;
    selection-color: %2;
    outline: none;
}
QFrame#statusDot {
    border: none;
    border-radius: 4px;
    background: %3;
}
QFrame#statusDot[state="on"] {
    background: %13;
}
QFrame#statusDot[state="busy"] {
    background: %4;
}
QFrame#statusDot[state="error"] {
    background: %14;
}
QLabel#sectionTitle {
    color: %2;
    font-weight: 700;
}
QTreeWidget {
    background: %6;
    alternate-background-color: %6;
    border: 1px solid %5;
    color: %2;
    selection-background-color: %15;
    selection-color: %2;
    outline: none;
}
QTreeWidget::item {
    min-height: 25px;
    padding: 3px 5px;
    border: none;
}
QTreeWidget::item:hover {
    background: %16;
}
QTreeWidget::item:selected {
    background: %15;
}
QHeaderView::section {
    background: %10;
    color: %3;
    border: none;
    border-bottom: 1px solid %5;
    padding: 6px;
    font-weight: 600;
}
QScrollBar:vertical {
    background: %6;
    width: 8px;
    margin: 0;
}
QScrollBar::handle:vertical {
    background: %5;
    min-height: 26px;
    border-radius: 4px;
}
QScrollBar::handle:vertical:hover {
    background: %3;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    height: 0;
    background: transparent;
}
QMenu {
    background: %7;
    color: %2;
    border: 1px solid %5;
    padding: 5px;
}
QMenu::item {
    padding: 6px 24px 6px 10px;
}
QMenu::item:selected {
    background: %15;
    color: %2;
}
QMenu::separator {
    height: 1px;
    background: %5;
    margin: 4px 6px;
}
QToolTip {
    background: %10;
    color: %2;
    border: 1px solid %5;
    padding: 4px 6px;
}
)")
        .arg(css(m_colors.background))          // 1
        .arg(css(m_colors.foreground))          // 2
        .arg(css(m_colors.muted))               // 3
        .arg(css(m_colors.accent))              // 4
        .arg(css(m_colors.border))              // 5
        .arg(css(m_colors.sunken))              // 6
        .arg(css(m_colors.surface))             // 7
        .arg(css(hoverSurface))                 // 8
        .arg(css(pressedSurface))               // 9
        .arg(css(mutedButton))                  // 10
        .arg(css(m_colors.accentForeground))    // 11
        .arg(css(mix(m_colors.accent, QColor(QStringLiteral("#ffffff")), 0.18))) // 12
        .arg(css(m_colors.success))             // 13
        .arg(css(m_colors.danger))              // 14
        .arg(css(m_colors.selection))           // 15
        .arg(css(mix(m_colors.sunken, m_colors.accent, 0.08))); // 16
}

QIcon Theme::icon() const
{
    QIcon result;
    for (int size : {16, 22, 32, 48, 64, 128, 256}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const qreal scale = size / 64.0;
        painter.scale(scale, scale);

        painter.setPen(Qt::NoPen);
        painter.setBrush(m_colors.accent);
        painter.drawRoundedRect(QRectF(2, 2, 60, 60), 14, 14);

        QPen glyphPen(m_colors.accentForeground, 6.0, Qt::SolidLine,
                      Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(glyphPen);
        painter.drawLine(QPointF(32, 15), QPointF(32, 39));
        painter.drawLine(QPointF(21, 30), QPointF(32, 41));
        painter.drawLine(QPointF(43, 30), QPointF(32, 41));
        painter.drawLine(QPointF(18, 49), QPointF(46, 49));
        painter.end();

        result.addPixmap(pixmap);
    }
    return result;
}
