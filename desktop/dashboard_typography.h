#pragma once

#include <QComboBox>
#include <QEvent>
#include <QFontMetrics>
#include <QLayout>
#include <QPlainTextEdit>
#include <QTextDocument>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QToolButton>
#include <QTabWidget>

#include "dashboard_icons.h"

inline bool dashboardFontEvent(QEvent::Type type)
{
    return type == QEvent::Polish || type == QEvent::FontChange || type == QEvent::StyleChange;
}

class QAbstractScrollArea;
class QScrollBar;
class QTableView;

QScrollBar *dashboardVerticalScrollBar(QAbstractScrollArea *area);
void enableDashboardOverlayScrollBar(QAbstractScrollArea *area);

class DashboardTableRowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override;
};

int dashboardTextWidth(const QFontMetricsF &metrics, const QString &text);
QString dashboardElidedText(const QFontMetricsF &metrics, const QString &text, int width);

void enableDashboardTableRowHover(QTableView *table, DashboardTableRowDelegate *delegate = nullptr);

class DashboardComboBox : public QComboBox {
public:
    explicit DashboardComboBox(QWidget *parent = nullptr);

    QSize sizeHint() const override;
    void showPopup() override;

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    virtual QString caption() const;

private:
    QRect captionRect(const QStyleOptionComboBox &option) const;
    QRect textRect(const QStyleOptionComboBox &option, QRect field) const;
};

class DashboardControlRow final : public QLayout {
    Q_OBJECT

public:
    explicit DashboardControlRow(QWidget *parent = nullptr);
    ~DashboardControlRow() override;

    void addItem(QLayoutItem *item) override;
    void addWidget(QWidget *widget, int stretch = 0);
    void insertWidget(int index, QWidget *widget, int stretch = 0);
    void addStretch(int stretch = 1);
    int count() const override;
    QLayoutItem *itemAt(int index) const override;
    QLayoutItem *takeAt(int index) override;
    QSize sizeHint() const override;
    QSize minimumSize() const override;
    Qt::Orientations expandingDirections() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    int minimumHeightForWidth(int width) const override;
    void setGeometry(const QRect &rect) override;

private:
    struct Entry {
        QLayoutItem *item = nullptr;
        int stretch = 0;
    };
    QSize measure(bool minimum) const;
    int arrange(const QRect &bounds, bool place) const;

    QList<Entry> entries_;
};

class DashboardTabBar final : public QTabBar {
    Q_OBJECT
    Q_PROPERTY(int densityHeight READ densityHeight WRITE setDensityHeight)
    Q_PROPERTY(QColor surfaceFill MEMBER surfaceFill_)
    Q_PROPERTY(QColor dividerInk MEMBER dividerInk_)
    Q_PROPERTY(QColor accentInk MEMBER accentInk_)
    Q_PROPERTY(QColor mutedInk MEMBER mutedInk_)
    Q_PROPERTY(QColor hoverFill MEMBER hoverFill_)

public:
    explicit DashboardTabBar(QWidget *parent = nullptr);
    void setTabGlyph(int index, DashboardGlyph glyph);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;
    void focusInEvent(QFocusEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    int densityHeight() const { return densityHeight_; }
    void setDensityHeight(int height);
    int barHeight() const;

    int densityHeight_ = 42;
    bool keyboardFocus_ = false;
    QColor surfaceFill_, dividerInk_, accentInk_, mutedInk_, hoverFill_;
};

class DashboardTabWidget final : public QTabWidget {
    Q_OBJECT

public:
    explicit DashboardTabWidget(QWidget *parent = nullptr);
    DashboardTabBar *navigationBar() const;
    int addNavigationTab(QWidget *page, const QString &label, DashboardGlyph glyph);

protected:
    void initStyleOption(QStyleOptionTabWidgetFrame *option) const override;
};

class DashboardSplitter : public QSplitter {
public:
    explicit DashboardSplitter(Qt::Orientation orientation, QWidget *parent = nullptr);
    bool restoreState(const QByteArray &state);

protected:
    QSplitterHandle *createHandle() override;
};

class DashboardDisclosure final : public QToolButton {
public:
    explicit DashboardDisclosure(const char *name);
    void setContent(QWidget *content);
};

class DashboardCodeView final : public QPlainTextEdit {
public:
    DashboardCodeView()
    {
        setProperty("dashboardCode", true);
    }

protected:
    bool event(QEvent *event) override
    {
        const bool handled = QPlainTextEdit::event(event);
        if (dashboardFontEvent(event->type()))
            document()->setDefaultFont(font());
        return handled;
    }
};
