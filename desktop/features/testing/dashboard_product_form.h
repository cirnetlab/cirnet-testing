#pragma once
#include "dashboard_tools.h"

namespace Testing {
class ProductEditor final : public QWidget {
    Q_OBJECT
public:
    ProductEditor(const DashboardConnection &connection, bool vietnamese, QWidget *parent = nullptr);
    ~ProductEditor() override;
    void bind(ToolsWorkspace &tools);
    void retranslate(bool vietnamese);

signals:
    void profileSaved(const QString &repository, const QString &profile);
    void readinessChanged(const QJsonArray &checks, const QSet<QString> &ready, bool verified);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
