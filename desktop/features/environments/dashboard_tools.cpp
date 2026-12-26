#include "dashboard_tools.h"
#include <QResizeEvent>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QPainter>
#include <QStyledItemDelegate>

namespace DashboardTools {

const QList<ToolDefinition> &catalog()
{
    static const auto tools = [] {
        QList<ToolDefinition> result;
        QFile source(":/cirnet/environment-tools.json");
        if (!source.open(QIODevice::ReadOnly) || source.size() > 64 * 1024) {
            qWarning("Environment tool profile is unavailable.");
            return result;
        }
        const auto document = QJsonDocument::fromJson(source.readAll()).object();
        const auto rows = document.value("tools").toArray();
        if (document.value("schemaVersion").toInt() != 1 || rows.isEmpty() || rows.size() > 64) {
            qWarning("Environment tool profile has an unsupported schema.");
            return result;
        }
        const QRegularExpression identifier("\\A[a-z0-9][a-z0-9-]{0,63}\\z");
        QSet<QString> identities;
        for (const auto &value : rows) {
            const auto item = value.toObject();
            ToolDefinition tool{item.value("id").toString(), item.value("name").toString(),
                                item.value("program").toString(), item.value("adapter").toString(),
                                item.value("needs").toString(), item.value("needsVi").toString(),
                                item.value("reference").toString()};
            if (!identifier.match(tool.id).hasMatch() || identities.contains(tool.id) ||
                !identifier.match(tool.program).hasMatch() || tool.name.isEmpty() ||
                (!tool.adapter.isEmpty() && !identifier.match(tool.adapter).hasMatch())) {
                qWarning("Environment tool profile has an invalid or duplicate tool.");
                return QList<ToolDefinition>{};
            }
            identities.insert(tool.id);
            result.append(std::move(tool));
        }
        return result;
    }();
    return tools;
}

// Project declarations extend discovery only. They cannot assign executable adapters,
// replace trusted programs, mutate provisioned toolchains or trigger version commands.
QList<ToolDefinition> loadCatalog(const QString &checkout, QString *error)
{
    error->clear();
    auto tools = catalog();
    if (checkout.isEmpty()) return tools;
    const QFileInfo folder(QDir(checkout).filePath(".cirnet"));
    const QFileInfo file(QDir(folder.absoluteFilePath()).filePath("environment-tools.json"));
    const auto invalid = [&] {
        *error = file.absoluteFilePath();
        return catalog();
    };
    if (folder.isSymLink() || folder.isJunction() || file.isSymLink() || file.isJunction()) return invalid();
    if (!file.exists()) return tools;
    QFile source(file.absoluteFilePath());
    if (!file.isFile() || !source.open(QIODevice::ReadOnly)) return invalid();
    const auto bytes = source.read(65537);
    if (bytes.size() > 65536 || source.error() != QFileDevice::NoError) return invalid();
    const auto document = QJsonDocument::fromJson(bytes).object();
    const auto rows = document.value("tools").toArray();
    if (document.size() != 2 || document.value("schemaVersion").toInt() != 1 ||
        rows.isEmpty() || rows.size() > 64) return invalid();

    static const QRegularExpression id(R"(\A[a-z0-9][a-z0-9-]{0,63}\z)");
    static const QRegularExpression version(R"(\A[0-9]{1,6}(?:\.[0-9]{1,6}){0,3}\z)");
    static const QRegularExpression path(R"(\A(?:[a-zA-Z0-9_-]+/)*[a-zA-Z0-9_-]+(?:\.exe)?\z)");
    static const QSet<QString> fields{"id","name","program","needs","needsVi","path","minimumVersion","dependencies"};
    QSet<QString> known;
    for (const auto &tool : tools) known.insert(tool.id);
    for (const auto &row : rows) {
        const auto item = row.toObject();
        for (auto it = item.begin(); it != item.end(); ++it) {
            if (!fields.contains(it.key())) return invalid();
            if (it.key() == "dependencies") {
                if (!it.value().isArray()) return invalid();
            } else if (!it.value().isString() || it.value().toString().size() > 256 ||
                       it.value().toString().contains(QChar::Null)) return invalid();
        }
        ToolDefinition tool;
        tool.id = item.value("id").toString();
        tool.name = item.value("name").toString().trimmed();
        tool.program = item.value("program").toString();
        tool.relativePath = item.value("path").toString();
        tool.needs = item.value("needs").toString();
        tool.needsVi = item.value("needsVi").toString(tool.needs);
        tool.minimumVersion = item.value("minimumVersion").toString();
        tool.discoveryOnly = true;
        if (!id.match(tool.id).hasMatch() || known.contains(tool.id) || tool.name.isEmpty() ||
            !id.match(tool.program).hasMatch() ||
            (!tool.minimumVersion.isEmpty() && !version.match(tool.minimumVersion).hasMatch()) ||
            (!tool.relativePath.isEmpty() && (!path.match(tool.relativePath).hasMatch() ||
             QFileInfo(tool.relativePath).completeBaseName() != tool.program))) return invalid();
        for (const auto &dependency : item.value("dependencies").toArray()) {
            const QString name = dependency.toString();
            // Ordered prerequisites exclude cycles, self-references and missing IDs.
            if (!known.contains(name) || tool.dependencies.contains(name)) return invalid();
            tool.dependencies << name;
        }
        known.insert(tool.id);
        tools.append(tool);
    }
    return tools;
}

class StatusDelegate final : public DashboardTableRowDelegate {
public:
    using DashboardTableRowDelegate::DashboardTableRowDelegate;

    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        DashboardTableRowDelegate::initStyleOption(option, index);
        const auto *model = static_cast<const ToolFilter *>(index.model());
        const int state = model->flagsAt(model->mapToSource(index).row());
        QPixmap marker(24, 24);
        marker.fill(Qt::transparent);
        QPainter painter(&marker);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(state & ToolFilter::Detected ? QColor("#159675")
                         : state & ToolFilter::Attention ? QColor("#d48718") : QColor("#8293a7"));
        painter.drawEllipse(3, 3, 18, 18);
        painter.end();
        option->icon = QIcon(marker);
        option->decorationSize = QSize(12, 12);
        option->features |= QStyleOptionViewItem::HasDecoration;
    }
};

void installStatusIndicators(QTableView *table)
{
    table->setItemDelegateForColumn(2, new StatusDelegate(table));
}

AdaptiveSplit::AdaptiveSplit(const char *name, int threshold)
    : DashboardSplitter(Qt::Horizontal), threshold_(threshold)
{
    setObjectName(name);
    setChildrenCollapsible(false);
}

void AdaptiveSplit::resizeEvent(QResizeEvent *event)
{
    const auto direction = event->size().width() < threshold_ ? Qt::Vertical : Qt::Horizontal;
    if (orientation() != direction)
        setOrientation(direction);
    QSplitter::resizeEvent(event);
}

void ToolFilter::setCriteria(int status, const QString &query)
{
    status_ = status;
    query_ = query.trimmed();
    invalidate();
}

void ToolFilter::setMetadata(QStringList paths, QList<int> flags)
{
    paths_ = std::move(paths);
    flags_ = std::move(flags);
    invalidate();
}

bool ToolFilter::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    if (status_ && !(flags_.value(row) & status_)) return false;
    if (query_.isEmpty() || paths_.value(row).contains(query_, Qt::CaseInsensitive)) return true;
    for (int i = 0; i < sourceModel()->columnCount(); ++i)
        if (sourceModel()->index(row, i, parent).data().toString().contains(query_, Qt::CaseInsensitive))
            return true;
    return false;
}

}
