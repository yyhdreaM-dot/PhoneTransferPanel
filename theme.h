#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QIcon>
#include <QObject>
#include <QPalette>
#include <QTimer>

// Follows the active Omarchy theme without touching any Omarchy config.
// Widgets get a palette and a small stylesheet derived from colors.toml.
class Theme : public QObject
{
    Q_OBJECT

public:
    struct Colors {
        bool dark = true;
        QColor background;
        QColor surface;
        QColor sunken;
        QColor foreground;
        QColor muted;
        QColor accent;
        QColor accentForeground;
        QColor border;
        QColor success;
        QColor danger;
        QColor selection;
    };

    explicit Theme(QObject *parent = nullptr);

    const Colors &colors() const { return m_colors; }
    QPalette palette() const;
    QString styleSheet() const;
    QIcon icon() const;

signals:
    void changed();

private:
    void reload();
    void armWatcher();
    static QString readValue(const QString &text, const QString &key);
    static QColor accentTextColor(const QColor &accent);

    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QTimer m_poll;
    QString m_stateDirectory;
    QString m_colorsPath;
    QByteArray m_lastContent;
    Colors m_colors;
};
