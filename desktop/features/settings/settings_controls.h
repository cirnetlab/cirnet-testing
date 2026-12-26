#pragma once
#include "dashboard_settings.h"
#include "dashboard_typography.h"
#include "dashboard_revision_picker.h"
#include "dashboard_color_contrast.h"
#include "dashboard_color_picker.h"
#include "dashboard_columns.h"
#include "dashboard_process.h"
#include "dashboard_status.h"
#include "dashboard_icons.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QLabel>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QTabWidget>
#include <QTextDocument>
#include <QUrl>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QProcess>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyleOptionButton>
#include <QVBoxLayout>
#include <QDialog>

#include <array>
#include <utility>
#include <QTimer>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QSettings>
#include <QStyleHints>
#include <QToolButton>



namespace {
#if defined(Q_OS_WIN)
constexpr auto pathCase = Qt::CaseInsensitive;
constexpr auto exeSuffix = ".exe";
#else
constexpr auto pathCase = Qt::CaseSensitive;
constexpr auto exeSuffix = "";
#endif

inline bool localPath(const QString &path)
{
    const auto normalized = QDir::fromNativeSeparators(path);
    static const QRegularExpression control(QStringLiteral("[\\x00-\\x1f]"));
#if defined(Q_OS_WIN)
    static const QRegularExpression localDrive(QStringLiteral("\\A[A-Za-z]:/"));
    if (!localDrive.match(normalized).hasMatch())
        return false;
#endif
    return QDir::isAbsolutePath(normalized) && !normalized.startsWith("//")
        && !normalized.contains(control);
}

inline bool validRevision(const QString &revision)
{
    static const QRegularExpression exactCommit(QStringLiteral("\\A[a-f0-9]{40}\\z"));
    return exactCommit.match(revision).hasMatch();
}

inline QString canonicalDirectory(const QString &path)
{
    if (!localPath(path))
        return {};
    const QFileInfo info(path);
    const auto canonical = info.canonicalFilePath();
    return info.isDir() && localPath(canonical) ? canonical : QString{};
}

inline bool localFile(const QString &path, bool executable = false)
{
    if (!localPath(path))
        return false;
    const QFileInfo info(path);
    return info.isFile() && localPath(info.canonicalFilePath()) && (!executable || info.isExecutable());
}

inline bool worktreeRoot(const QString &root)
{
    const QFileInfo marker(QDir(root).filePath(".git"));
    return marker.isDir() || marker.isFile();
}

inline QString configuredTool(const QString &directory, const QString &name)
{
    return localPath(directory) ? QDir(directory).filePath(name + exeSuffix) : QString{};
}

inline QString firstExecutable(const QStringList &candidates, const QString &excludedDirectory = {})
{
    for (const auto &path : candidates) {
        if (!localFile(path, true))
            continue;
        const auto canonical = QFileInfo(path).canonicalFilePath();
        if (excludedDirectory.isEmpty() || !canonical.startsWith(excludedDirectory + '/', pathCase))
            return canonical;
    }
    return {};
}

inline QStringList pathCandidates(const QString &name)
{
    QStringList candidates;
    for (const auto &directory : qEnvironmentVariable("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts))
        candidates << configuredTool(directory, name);
    return candidates;
}

inline QString findGit(const QString &repository)
{
#if defined(Q_OS_WIN)
    QStringList locations;
    for (const auto *variable : {"ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA"}) {
        const auto base = qEnvironmentVariable(variable);
        if (localPath(base))
            locations << configuredTool(QDir(base).filePath(variable == QByteArray("LOCALAPPDATA") ? "Programs/Git/cmd" : "Git/cmd"), "git");
    }
#else
    QStringList locations{"/usr/bin/git", "/usr/local/bin/git"};
#endif
    return firstExecutable(locations + pathCandidates("git"), repository);
}

inline QString suggestRepository()
{
    for (const auto &start : {QCoreApplication::applicationDirPath(), QDir::currentPath()}) {
        auto parent = QDir(start);
        for (int level = 0; level < 8; ++level) {
            for (const auto &candidate : {parent.absolutePath(), parent.filePath("cirnet-devkit"),
                                          parent.filePath("cirnet-testing"), parent.filePath("cirnet-rules")}) {
                const auto root = canonicalDirectory(candidate);
                if (!root.isEmpty() && worktreeRoot(root)
                    && QFileInfo(QDir(root).filePath("desktop/read-core.ps1")).isFile()
                    && QFileInfo(QDir(root).filePath("scripts/development-plan.ps1")).isFile()) {
                    return root;
                }
            }
            if (!parent.cdUp())
                break;
        }
    }
    return {};
}

inline QString suggestEngine(const QString &repository)
{
    const auto application = QCoreApplication::applicationDirPath();
    QStringList candidates{configuredTool(application, "cirnet-task")};
    if (!repository.isEmpty()) {
        const QDir root(repository);
        candidates << configuredTool(root.filePath("target/release"), "cirnet-task")
                   << configuredTool(root.filePath("target/debug"), "cirnet-task");
    }
    return firstExecutable(candidates + pathCandidates("cirnet-task"));
}

inline QString suggestShell()
{
#if defined(Q_OS_WIN)
    QStringList candidates;
    const auto programFiles = qEnvironmentVariable("ProgramFiles");
    if (localPath(programFiles))
        candidates << configuredTool(QDir(programFiles).filePath("PowerShell/7"), "pwsh");
#else
    QStringList candidates{"/usr/bin/pwsh", "/usr/local/bin/pwsh", "/opt/microsoft/powershell/7/pwsh"};
#endif
    return firstExecutable(candidates + pathCandidates("pwsh"));
}

inline QLabel *label(const char *name)
{
    auto *widget = new QLabel;
    widget->setObjectName(name);
    widget->setTextFormat(Qt::PlainText);
    widget->setWordWrap(true);
    return widget;
}

inline QVBoxLayout *panel(QVBoxLayout *page)
{
    auto *frame = new QFrame;
    frame->setObjectName("panel");
    auto *contents = new QVBoxLayout(frame);
    contents->setContentsMargins(20, 17, 20, 18);
    contents->setSpacing(10);
    page->addWidget(frame);
    return contents;
}

inline QPushButton *button(const char *name, const char *style = "")
{
    auto *widget = new QPushButton;
    widget->setObjectName(name);
    if (*style)
        widget->setProperty(style, true);
    return widget;
}

inline QString pickerStart(const QString &path, bool folder)
{
    if (!localPath(path))
        return {};
    return folder ? canonicalDirectory(path) : canonicalDirectory(QFileInfo(path).absolutePath());
}


using DashboardColorContrast::contrastRatio;
using DashboardColorContrast::contrastingText;

constexpr auto tealAccent = "#148e86";
constexpr auto violetAccent = "#9167cd";
constexpr auto amberAccent = "#c66e28";

inline QColor configuredColor(const QSettings &preferences, const char *key)
{
    const auto value = preferences.value(QLatin1String(key)).toString();
    static const QRegularExpression hex(QStringLiteral("\\A#[0-9a-fA-F]{6}\\z"));
    return hex.match(value).hasMatch() ? QColor(value) : QColor();
}

inline QIcon colorSwatch(const QColor &color, QWidget *widget)
{
    // Render at the monitor's device-pixel ratio so swatches stay crisp on scaled desktops.
    const qreal ratio = widget->devicePixelRatioF();
    QPixmap tile(qRound(16 * ratio), qRound(16 * ratio));
    tile.setDevicePixelRatio(ratio);
    tile.fill(Qt::transparent);
    QPainter painter(&tile);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(widget->palette().color(QPalette::Mid));
    painter.setBrush(color);
    painter.drawRoundedRect(QRectF(1, 1, 14, 14), 3, 3);
    return QIcon(tile);
}

}
