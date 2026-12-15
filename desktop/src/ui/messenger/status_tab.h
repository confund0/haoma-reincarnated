
#pragma once

#include <QLabel>
#include <QList>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include "src/core/store.h"

namespace haoma::desktop {

class StatusTab final : public QWidget {
    Q_OBJECT

   public:
    explicit StatusTab(const Store* store, QWidget* parent = nullptr);

    void Follow();
    void Show(int section);

   signals:
    void ResetTorWanted();
    void ExportLogsWanted();
    void SnoozeWanted();

   protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

   private:
    struct Row {
        QLabel* name = nullptr;
        QLabel* value = nullptr;
    };

    [[nodiscard]] QWidget* BuildInfo();
    [[nodiscard]] QWidget* BuildTor();
    [[nodiscard]] static Row AddRow(QVBoxLayout* layout, const QString& name);
    void FollowConnectivity(qint64 nowSecs);
    void FollowVersions(qint64 nowSecs);
    void FollowBinaries();
    void FollowTor(qint64 nowSecs);
    void FollowNotices(qint64 nowMs);

    const Store* store_;
    QStackedWidget* sections_;
    QList<QPushButton*> sectionItems_;
    QTimer tick_;
    Row ipc_;
    Row haomad_;
    Row bootstrap_;
    Row external_;
    Row selfProbe_;
    Row nick_;
    Row notesVersion_;
    Row haomaVersion_;
    Row haomadVersion_;
    Row torVersion_;
    Row notesUptime_;
    Row haomaUptime_;
    Row haomadUptime_;
    Row torUptime_;
    QVBoxLayout* binariesLayout_ = nullptr;
    qsizetype binariesShown_ = -1;
    QLabel* torHealth_ = nullptr;
    Row torTorVersion_;
    Row torExternal_;
    QLabel* slots_ = nullptr;
    QLabel* noSlots_ = nullptr;
    QPushButton* resetTor_ = nullptr;
    QPushButton* exportLogs_ = nullptr;
    QWidget* notices_ = nullptr;
    QVBoxLayout* noticesLayout_ = nullptr;
    QString noticesShown_;
};

}  
