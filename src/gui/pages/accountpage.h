#ifndef LUNAR_CLIENT_QT_ACCOUNTPAGE_H
#define LUNAR_CLIENT_QT_ACCOUNTPAGE_H

#include <QCheckBox>
#include <QLabel>
#include <QPushButton>

#include "auth/accountstore.h"
#include "auth/msauth.h"
#include "configurationpage.h"

class AccountPage : public ConfigurationPage {
    Q_OBJECT
public:
    explicit AccountPage(Config& config, QWidget* parent = nullptr);

    QString title() override;
    QString description() override;
    QIcon icon() override;

    void apply() override;
    void load() override;

    void reloadAccount();

signals:
    void accountChanged(const AccountData& account);

private slots:
    void onSignInClicked();
    void onRefreshClicked();
    void onSyncClicked();
    void onSignOutClicked();
    void onCancelClicked();

    void onAuthStatusChanged(const QString& status);
    void onAuthSucceeded(const AccountData& account);
    void onAuthFailed(const QString& errorMessage);

private:
    void updateAccountUi();
    void setBusyUi(bool busy);

    AccountData currentAccount;
    MicrosoftAuth auth;

    QLabel* usernameLabel;
    QLabel* uuidLabel;
    QLabel* sessionLabel;
    QLabel* statusLabel;

    QPushButton* signInButton;
    QPushButton* refreshButton;
    QPushButton* syncButton;
    QPushButton* signOutButton;
    QPushButton* cancelButton;

    QCheckBox* autoRefreshCheckBox;
};

#endif // LUNAR_CLIENT_QT_ACCOUNTPAGE_H
