#include "accountpage.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QVBoxLayout>

AccountPage::AccountPage(Config& config, QWidget* parent) : ConfigurationPage(config, parent) {
    QVBoxLayout* mainLayout = new QVBoxLayout();
    mainLayout->setSpacing(20);

    QGroupBox* accountGroup = new QGroupBox(QStringLiteral("Microsoft / Minecraft Account"));
    QFormLayout* formLayout = new QFormLayout();
    formLayout->setSpacing(10);

    usernameLabel = new QLabel(QStringLiteral("Not signed in"));
    QFont boldFont = usernameLabel->font();
    boldFont.setBold(true);
    usernameLabel->setFont(boldFont);

    uuidLabel = new QLabel(QStringLiteral("-"));
    uuidLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    sessionLabel = new QLabel(QStringLiteral("Offline mode"));
    sessionLabel->setWordWrap(true);

    statusLabel = new QLabel(QStringLiteral("Ready."));
    statusLabel->setWordWrap(true);

    formLayout->addRow(QStringLiteral("Username:"), usernameLabel);
    formLayout->addRow(QStringLiteral("UUID:"), uuidLabel);
    formLayout->addRow(QStringLiteral("Session:"), sessionLabel);
    formLayout->addRow(QStringLiteral("Status:"), statusLabel);
    accountGroup->setLayout(formLayout);

    QHBoxLayout* primaryBtnLayout = new QHBoxLayout();
    signInButton = new QPushButton(QStringLiteral("Sign in with Microsoft"));
    refreshButton = new QPushButton(QStringLiteral("Refresh Session"));
    syncButton = new QPushButton(QStringLiteral("Sync to Lunar"));
    signOutButton = new QPushButton(QStringLiteral("Sign Out"));
    cancelButton = new QPushButton(QStringLiteral("Cancel"));
    cancelButton->setVisible(false);

    primaryBtnLayout->addWidget(signInButton);
    primaryBtnLayout->addWidget(refreshButton);
    primaryBtnLayout->addWidget(syncButton);
    primaryBtnLayout->addWidget(signOutButton);
    primaryBtnLayout->addWidget(cancelButton);

    autoRefreshCheckBox = new QCheckBox(QStringLiteral("Automatically refresh Microsoft session before launching"));

    QLabel* noteLabel = new QLabel(QStringLiteral(
        "How it works:\n"
        "1. Click 'Sign in with Microsoft' to open Microsoft's official login page in your browser.\n"
        "2. After signing in, copy the final blank redirect URL (https://login.live.com/oauth20_desktop.srf?code=...) and paste it once.\n"
        "3. Your refresh token is encrypted with Windows DPAPI and kept separate from settings.json; future launches refresh automatically."
    ));
    noteLabel->setWordWrap(true);

    mainLayout->addWidget(accountGroup);
    mainLayout->addLayout(primaryBtnLayout);
    mainLayout->addWidget(autoRefreshCheckBox);
    mainLayout->addWidget(noteLabel);
    mainLayout->addStretch(1);

    setLayout(mainLayout);

    connect(signInButton, &QPushButton::clicked, this, &AccountPage::onSignInClicked);
    connect(refreshButton, &QPushButton::clicked, this, &AccountPage::onRefreshClicked);
    connect(syncButton, &QPushButton::clicked, this, &AccountPage::onSyncClicked);
    connect(signOutButton, &QPushButton::clicked, this, &AccountPage::onSignOutClicked);
    connect(cancelButton, &QPushButton::clicked, this, &AccountPage::onCancelClicked);

    connect(&auth, &MicrosoftAuth::statusChanged, this, &AccountPage::onAuthStatusChanged);
    connect(&auth, &MicrosoftAuth::succeeded, this, &AccountPage::onAuthSucceeded);
    connect(&auth, &MicrosoftAuth::failed, this, &AccountPage::onAuthFailed);

    reloadAccount();
}

QString AccountPage::title() {
    return QStringLiteral("Account");
}

QString AccountPage::description() {
    return QStringLiteral("Microsoft account login and Lunar Client session sync.");
}

QIcon AccountPage::icon() {
    return QIcon(QStringLiteral(":/res/icons/account.svg"));
}

void AccountPage::apply() {
    config.autoRefreshAccount = autoRefreshCheckBox->isChecked();
}

void AccountPage::load() {
    autoRefreshCheckBox->setChecked(config.autoRefreshAccount);
    reloadAccount();
}

void AccountPage::reloadAccount() {
    currentAccount = AccountStore::load();
    updateAccountUi();
}

void AccountPage::onSignInClicked() {
    if (auth.isBusy()) {
        return;
    }

    const QUrl authUrl = MicrosoftAuth::authorizationUrl();

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Sign in with Microsoft"));
    dialog.setMinimumWidth(560);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    layout->setSpacing(12);

    QLabel* instructions = new QLabel(QStringLiteral(
        "<b>Step 1:</b> Open Microsoft Sign-In in your browser and log in with your Minecraft Microsoft account.<br>"
        "<b>Step 2:</b> After login finishes, your browser will land on a blank page whose address starts with "
        "<code>https://login.live.com/oauth20_desktop.srf?code=...</code><br>"
        "<b>Step 3:</b> Copy the entire address bar URL and paste it below."
    ));
    instructions->setWordWrap(true);
    layout->addWidget(instructions);

    QHBoxLayout* browserBtnLayout = new QHBoxLayout();
    QPushButton* openBrowserBtn = new QPushButton(QStringLiteral("Open Microsoft Sign-In in Browser"));
    QPushButton* copyUrlBtn = new QPushButton(QStringLiteral("Copy Login URL"));
    browserBtnLayout->addWidget(openBrowserBtn);
    browserBtnLayout->addWidget(copyUrlBtn);
    layout->addLayout(browserBtnLayout);

    QHBoxLayout* inputLayout = new QHBoxLayout();
    QLineEdit* redirectInput = new QLineEdit();
    redirectInput->setEchoMode(QLineEdit::Password);
    redirectInput->setPlaceholderText(QStringLiteral("Paste https://login.live.com/oauth20_desktop.srf?code=... here"));
    QPushButton* pasteBtn = new QPushButton(QStringLiteral("Paste"));
    inputLayout->addWidget(redirectInput, 1);
    inputLayout->addWidget(pasteBtn);
    layout->addLayout(inputLayout);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttonBox->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Complete Sign-In"));
    layout->addWidget(buttonBox);

    connect(openBrowserBtn, &QPushButton::clicked, &dialog, [authUrl]() {
        QDesktopServices::openUrl(authUrl);
    });
    connect(copyUrlBtn, &QPushButton::clicked, &dialog, [authUrl, copyUrlBtn]() {
        if (QClipboard* cb = QApplication::clipboard()) {
            cb->setText(authUrl.toString());
            copyUrlBtn->setText(QStringLiteral("Copied!"));
        }
    });
    connect(pasteBtn, &QPushButton::clicked, &dialog, [redirectInput]() {
        if (QClipboard* cb = QApplication::clipboard()) {
            redirectInput->setText(cb->text().trimmed());
        }
    });
    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    // Open the login page immediately for convenience.
    QDesktopServices::openUrl(authUrl);

    const int result = dialog.exec();
    const QString pasted = redirectInput->text().trimmed();
    redirectInput->clear();

    // Clear clipboard if it still contains the one-time OAuth redirect URL/code.
    if (QClipboard* cb = QApplication::clipboard()) {
        const QString cbText = cb->text();
        if (cbText.contains(QStringLiteral("oauth20_desktop.srf")) && cbText.contains(QStringLiteral("code="))) {
            cb->clear();
        }
    }

    if (result != QDialog::Accepted) {
        return;
    }

    if (pasted.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Sign-In"), QStringLiteral("No redirect URL or authorization code was entered."));
        return;
    }

    setBusyUi(true);
    auth.signInWithCode(pasted);
}

void AccountPage::onRefreshClicked() {
    if (auth.isBusy()) {
        return;
    }
    if (!currentAccount.hasRefreshToken()) {
        QMessageBox::warning(this, QStringLiteral("Refresh Session"), QStringLiteral("No saved refresh token. Please sign in with Microsoft."));
        return;
    }

    setBusyUi(true);
    auth.refreshSession(currentAccount);
}

void AccountPage::onSyncClicked() {
    if (!currentAccount.isSignedIn() || !currentAccount.hasValidAccessToken(0)) {
        QMessageBox::warning(this, QStringLiteral("Sync to Lunar"), QStringLiteral("No valid active session to sync. Sign in or refresh first."));
        return;
    }

    QString err;
    if (AccountStore::syncToLunarAccounts(currentAccount, &err)) {
        statusLabel->setText(QStringLiteral("Synced session for %1 to Lunar accounts.json.").arg(currentAccount.username));
    } else {
        QMessageBox::warning(this, QStringLiteral("Sync Failed"), err);
    }
}

void AccountPage::onSignOutClicked() {
    if (!currentAccount.isSignedIn()) {
        return;
    }

    const auto reply = QMessageBox::question(
        this,
        QStringLiteral("Sign Out"),
        QStringLiteral("Remove saved Microsoft credentials for %1 from Lunar Client Qt?").arg(currentAccount.username),
        QMessageBox::Yes | QMessageBox::No
    );
    if (reply != QMessageBox::Yes) {
        return;
    }

    const QString oldLocalId = currentAccount.localId;
    const QString oldUuid = currentAccount.uuid;

    QString err;
    AccountStore::clear(&err);
    AccountStore::removeFromLunarAccounts(oldLocalId, oldUuid);

    currentAccount = AccountData{};
    updateAccountUi();
    statusLabel->setText(QStringLiteral("Signed out."));
    emit accountChanged(currentAccount);
}

void AccountPage::onCancelClicked() {
    auth.cancel();
    setBusyUi(false);
    statusLabel->setText(QStringLiteral("Authentication cancelled."));
}

void AccountPage::onAuthStatusChanged(const QString& status) {
    statusLabel->setText(status);
}

void AccountPage::onAuthSucceeded(const AccountData& account) {
    setBusyUi(false);

    QString saveErr;
    if (!AccountStore::save(account, &saveErr)) {
        QMessageBox::warning(this, QStringLiteral("Save Failed"), saveErr);
        statusLabel->setText(QStringLiteral("Signed in, but failed to save credentials."));
        return;
    }

    QString syncErr;
    const bool synced = AccountStore::syncToLunarAccounts(account, &syncErr);

    currentAccount = account;
    updateAccountUi();
    if (synced) {
        statusLabel->setText(QStringLiteral("Signed in as %1 and synced to Lunar accounts.json.").arg(account.username));
    } else {
        statusLabel->setText(QStringLiteral("Signed in as %1 (Lunar sync warning: %2).").arg(account.username, syncErr));
    }

    emit accountChanged(currentAccount);
}

void AccountPage::onAuthFailed(const QString& errorMessage) {
    setBusyUi(false);
    statusLabel->setText(QStringLiteral("Error: %1").arg(errorMessage));
    QMessageBox::warning(this, QStringLiteral("Microsoft Authentication Failed"), errorMessage);
}

void AccountPage::updateAccountUi() {
    if (!currentAccount.isSignedIn()) {
        usernameLabel->setText(QStringLiteral("Not signed in"));
        uuidLabel->setText(QStringLiteral("-"));
        sessionLabel->setText(QStringLiteral("Offline mode (launching will use accessToken=0)"));
    } else {
        usernameLabel->setText(currentAccount.username);
        uuidLabel->setText(currentAccount.formattedUuid());
        if (currentAccount.hasValidAccessToken(0)) {
            const QString localExpiry = currentAccount.mcExpiresAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
            sessionLabel->setText(QStringLiteral("Valid until %1").arg(localExpiry));
        } else if (currentAccount.hasRefreshToken()) {
            sessionLabel->setText(QStringLiteral("Access token expired (will auto-refresh on launch)"));
        } else {
            sessionLabel->setText(QStringLiteral("Session expired — please sign in again"));
        }
    }

    const bool busy = auth.isBusy();
    signInButton->setEnabled(!busy);
    refreshButton->setEnabled(!busy && currentAccount.hasRefreshToken());
    syncButton->setEnabled(!busy && currentAccount.isSignedIn() && currentAccount.hasValidAccessToken(0));
    signOutButton->setEnabled(!busy && currentAccount.isSignedIn());
    cancelButton->setVisible(busy);
}

void AccountPage::setBusyUi(bool busy) {
    signInButton->setEnabled(!busy);
    refreshButton->setEnabled(!busy && currentAccount.hasRefreshToken());
    syncButton->setEnabled(!busy && currentAccount.isSignedIn() && currentAccount.hasValidAccessToken(0));
    signOutButton->setEnabled(!busy && currentAccount.isSignedIn());
    cancelButton->setVisible(busy);
}
