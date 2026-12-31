//
// Created by nils on 11/4/21.
//

#ifndef LUNAR_CLIENT_QT_MAINWINDOW_H
#define LUNAR_CLIENT_QT_MAINWINDOW_H

#include <QMainWindow>
#include <QListWidget>
#include <QStackedWidget>
#include <QPushButton>
#include <QComboBox>
#include <QStandardPaths>

#include "auth/accountstore.h"
#include "auth/msauth.h"
#include "launch/offlinelauncher.h"
#include "launch/launcher.h"
#include "pages/configurationpage.h"
#include "pages/generalpage.h"
#include "pages/accountpage.h"
#include "pages/agentspage.h"
#include "pages/modspage.h"
#include "pages/helperspage.h"
#include "config/config.h"

#ifdef INCLUDE_UPDATER
#include "updater/updatechecker.h"
#endif

class MainWindow : public QMainWindow {
Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    void launch();
    void launchWithAccount(const AccountData* account);
    void closeEvent(QCloseEvent* closeEvent) override;
    void apply();
    void load();
private slots:
    void resetLaunchButtons();
    void onAccountChanged(const AccountData& account);
    void onLaunchRefreshSucceeded(const AccountData& account);
    void onLaunchRefreshFailed(const QString& errorMessage);
    void errorCallback(const QString& message);

#ifdef INCLUDE_UPDATER
    void updateAvailable(const QString& url);
    void noUpdatesAvailable();
#endif
private:
    QListWidget* pageList;
    QStackedWidget* pageStack;
    QPushButton* launchButton;
    QComboBox* versionSelect;
    QComboBox* modLoaderSelect;

    QList<ConfigurationPage*> pages;
    AccountPage* accountPage;

    OfflineLauncher offlineLauncher;
    MicrosoftAuth launchAuth;

    Config config;

#ifdef INCLUDE_UPDATER
    UpdateChecker updaterChecker;
#endif
};


#endif //LUNAR_CLIENT_QT_MAINWINDOW_H
