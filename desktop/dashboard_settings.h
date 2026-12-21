#pragma once

#include "core_client.h"

#include <QColor>
#include <QList>
#include <QTimer>
#include <QWidget>

#include <functional>

class DashboardProcess;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class DashboardRevisionPicker;
class QPushButton;
class QSettings;

struct DashboardAppearance {
    enum class Mode { System, Light, Dark };
    enum class Density { Compact, Standard, Comfortable };

    Mode mode = Mode::System;
    Density density = Density::Standard;
    QColor accent;
    QColor background;
    QColor foreground;
    QString fontFamily;
    int interfaceSize = 10;
    int detailSize = 10;
    int codeSize = 10;

    bool isLight() const;
    QColor effectiveAccent() const;
    QColor effectiveBackground() const;
    QColor effectiveForeground() const;
    static DashboardAppearance load(const QSettings &preferences);
    void save(QSettings &preferences) const;
    bool operator==(const DashboardAppearance &) const = default;
};

class DashboardSettings final : public QWidget {
    Q_OBJECT

public:
    DashboardSettings(const DashboardConnection &connection, bool light, bool vietnamese,
                      int fontSize, bool autoRefresh, QWidget *parent = nullptr);
    ~DashboardSettings() override;
    void retranslate(bool vietnamese);
    void setAppearance(const DashboardAppearance &appearance);
    void retryPendingConnection();
    void setTablePreferences(QSettings &preferences) { tablePreferences_ = &preferences; }
    std::function<bool()> connectionChangeAllowed;
    std::function<bool(const QStringList &)> storageConfigurationHandler;
    QString storageScript;

signals:
    void appearanceApplied(const DashboardAppearance &appearance);
    void preferencesChanged(bool vietnamese, bool autoRefresh);
    void connectionSaved(const DashboardConnection &connection);

private:
    enum class Message {
        None, NoSuggestions, SuggestionsUsed, InvalidRepository, InvalidRevision,
        InvalidEngine, InvalidShell, InvalidProfile, GitMissing, ResolvingHead, HeadUnavailable,
        HeadTimedOut, HeadResolved, CheckingRevision, RevisionUnavailable, ConnectionSaved, ActiveVerification
    };

    template<class T>
    void caption(T *widget, const char *english, const char *vietnamese);
    QString text(const char *english, const char *vietnamese) const;
    void showMessage(Message message);
    void useSuggestions();
    void resolveRevision(const QString &revision = {});
    void runGit(bool verifyRoot);
    void stopGit();
    void openStorage();
    void connectionEdited();
    void saveConnection(bool resolvedHead = false);
    void commitConnection(const DashboardConnection &next, Message message);
    DashboardConnection connectionDraft() const;
    bool connectionChanged(const DashboardConnection &next) const;
    void saveAppearance();
    void updateAppearanceControls();
    void pickAppearanceColor(QColor DashboardAppearance::*channel);
    void updateColorButton(QPushButton *button, const QColor &requested, const QColor &effective);

    QList<std::function<void(bool)>> captions_;
    DashboardConnection appliedConnection_;
    QSettings *tablePreferences_ = nullptr;
    QLineEdit *repository_ = nullptr;
    QLineEdit *revision_ = nullptr;
    DashboardRevisionPicker *revisionPicker_ = nullptr;
    QLineEdit *engine_ = nullptr;
    QLineEdit *shell_ = nullptr;
    QLineEdit *profile_ = nullptr;
    QCheckBox *fixture_ = nullptr;
    QCheckBox *autoRefresh_ = nullptr;
    QComboBox *language_ = nullptr;
    QComboBox *textSize_ = nullptr;
    DashboardAppearance appearance_;
    DashboardAppearance draft_;
    QButtonGroup *themes_ = nullptr;
    QComboBox *fontFamily_ = nullptr;
    QComboBox *detailSize_ = nullptr;
    QComboBox *codeSize_ = nullptr;
    QComboBox *density_ = nullptr;
    QComboBox *accentPreset_ = nullptr;
    QPushButton *accentColor_ = nullptr;
    QPushButton *backgroundColor_ = nullptr;
    QPushButton *foregroundColor_ = nullptr;
    QLabel *contrastNotice_ = nullptr;
    QLabel *storagePath_ = nullptr;
    bool updatingAppearance_ = false;
    QPushButton *resolveHead_ = nullptr;
    QPushButton *useSuggestions_ = nullptr;
    QLabel *status_ = nullptr;

    bool vietnamese_ = false;
    Message message_ = Message::None;
    QString gitProgram_;
    QString lookupRepository_, lookupRevision_;
    bool pendingConnection_ = false;
    QTimer connectionSaveTimer_;
    DashboardProcess *git_ = nullptr;
    QTimer lookupTimer_;
};
