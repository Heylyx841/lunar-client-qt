//
// Created by nils on 11/4/21.
//

#include "mainwindow.h"

#include <QCoreApplication>
#include <QGridLayout>
#include <QListWidgetItem>
#include <QComboBox>
#include <QStatusBar>
#include <QScrollArea>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QMessageBox>
#include <QFileSystemModel>
#include <QIODevice>
#include <QLabel>

#include "pages/configurationpage.h"
#include "pages/generalpage.h"
#include "pages/minecraftpage.h"
#include "launch/launcher.h"
#include "buildconfig.h"
#include "widgets/widgetutils.h"
#include "util/fs.h"
#include "util/utils.h"

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), config(Config::load()), offlineLauncher(config, false, NULL){
    setWindowTitle(QStringLiteral("Lunar Client Qt v") + BuildConfig::VERSION);
    static QString icon = FS::combinePaths(QCoreApplication::applicationDirPath(), QStringLiteral("icon.ico"));
    if (QFile::exists(icon))
        setWindowIcon(QIcon(icon));
    else {
        QString lcloc =
#if defined(Q_OS_WIN)
            QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/Programs/Lunar Client/Lunar Client.exe");
        if (!QFile::exists(lcloc)) {
            lcloc = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/Programs/lunarclient/Lunar Client.exe");
        }
#elif defined(Q_OS_DARWIN)
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/lunarclient/Lunar Client"; //Need location
#else
            QDir::homePath() + "/lunarclient/Lunar Client"; // Need location
#endif
        QFileInfo fin(lcloc);
        if (fin.exists()) {
            QFileSystemModel* model = new QFileSystemModel(this);
            QIcon ic = model->fileIcon(model->index(fin.filePath()));
            QPixmap pixmap = ic.pixmap(ic.actualSize(QSize(1028, 1028)));
            if (!pixmap.isNull()) {
                setWindowIcon(pixmap);
                QFile file(icon);
                if (file.open(QIODevice::WriteOnly)) {
                    pixmap.save(&file, "ICO");
                }
            }
        }
    }
    

    QWidget* centralWidget = new QWidget();

    QGridLayout* mainLayout = new QGridLayout();

    pageList = new QListWidget();
    pageStack = new QStackedWidget();

    pageStack->setContentsMargins(30, 10, 30, 10);

    pageList->setIconSize(QSize(32, 32));

    accountPage = new AccountPage(config);

    pages = {
        new GeneralPage(config),
        accountPage,
        new MinecraftPage(config),
        new AgentsPage(config),
        new ModsPage(config),
        new HelpersPage(config)
    };

    for(ConfigurationPage* page : pages){
        new QListWidgetItem(page->icon(), page->title(), pageList);
        pageStack->addWidget(page);
    }

    connect(pageList, &QListWidget::currentRowChanged, pageStack, &QStackedWidget::setCurrentIndex);

    pageList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pageList->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
    pageList->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Expanding);
    QFont font;
    font.setPointSize(11);
    pageList->setFont(font);

    versionSelect = new QComboBox();
    versionSelect->addItems(Utils::getOrderedAvailableVersions());

    modLoaderSelect = new QComboBox();
    modLoaderSelect->addItems(Utils::getAvailableModLoaders(versionSelect->currentText()));
    connect(versionSelect, &QComboBox::currentTextChanged, [&](const QString text) {modLoaderSelect->clear(); modLoaderSelect->addItems(Utils::getAvailableModLoaders(text));});

    launchButton = new QPushButton();
    launchButton->setMinimumHeight(80);
    connect(launchButton, &QPushButton::clicked, this, &MainWindow::launch);

    connect(&offlineLauncher, &OfflineLauncher::error, this, &MainWindow::errorCallback);
    connect(accountPage, &AccountPage::accountChanged, this, &MainWindow::onAccountChanged);
    connect(&launchAuth, &MicrosoftAuth::succeeded, this, &MainWindow::onLaunchRefreshSucceeded);
    connect(&launchAuth, &MicrosoftAuth::failed, this, &MainWindow::onLaunchRefreshFailed);

    resetLaunchButtons();

    mainLayout->addWidget(pageList);
    mainLayout->addWidget(versionSelect, 1, 0);
    mainLayout->addWidget(modLoaderSelect, 2, 0);
    mainLayout->addWidget(launchButton, 4, 0);


    QFrame *frame = new QFrame;
    frame->setFrameShape(QFrame::StyledPanel);
    frame->setFrameShadow(QFrame::Sunken);

    QLabel *title = new QLabel;
    QFont titleFont;
    titleFont.setPointSize(13);
    title->setFont(titleFont);
    QLabel *description = new QLabel;

    QVBoxLayout *frameLayout = new QVBoxLayout(frame);

#ifdef INCLUDE_UPDATER
    QHBoxLayout *titleBtnLayout = new QHBoxLayout;
    QPushButton *checkForUpdates = new QPushButton("Check for updates");
    titleBtnLayout->addWidget(title, 1);
    titleBtnLayout->addWidget(checkForUpdates);

    frameLayout->addLayout(titleBtnLayout);

    connect(checkForUpdates, &QPushButton::clicked, [this]{updaterChecker.checkForUpdates(true);});
#else
    frameLayout->addWidget(title);
#endif
    frameLayout->addWidget(description);


    connect(pageList, &QListWidget::currentRowChanged, [this, title, description](int current) {
        title->setText(pages[current]->title());
        description->setText(pages[current]->description());
    });

    pageList->setCurrentRow(0);

    QVBoxLayout *layout = new QVBoxLayout;
    layout->addWidget(frame);
    layout->addWidget(pageStack, 1);
    mainLayout->addLayout(layout, 0, 1, -1, 1);

    setCentralWidget(WidgetUtils::layoutToWidget(mainLayout));
    resize(800, 600);

    load();

#ifdef INCLUDE_UPDATER
    connect(&updaterChecker, &UpdateChecker::updateAvailable, this, &MainWindow::updateAvailable);
    connect(&updaterChecker, &UpdateChecker::noUpdatesAvailable, this, &MainWindow::noUpdatesAvailable);

    updaterChecker.checkForUpdates(false);
#endif
}

void MainWindow::resetLaunchButtons() {
    const AccountData account = AccountStore::load();
    launchButton->setEnabled(true);
    if (account.isSignedIn()) {
        launchButton->setText(QStringLiteral("Launch\n(%1)").arg(account.username));
    } else {
        launchButton->setText(QStringLiteral("Launch\n(Offline)"));
    }
}

void MainWindow::onAccountChanged(const AccountData& /*account*/) {
    if (!launchAuth.isBusy()) {
        resetLaunchButtons();
    }
}

void MainWindow::launch() {
    if (launchAuth.isBusy()) {
        return;
    }

    apply();
    config.save();

    const AccountData account = AccountStore::load();
    if (!account.isSignedIn()) {
        launchWithAccount(nullptr);
        return;
    }

    if (account.hasValidAccessToken(300)) {
        launchWithAccount(&account);
        return;
    }

    if (config.autoRefreshAccount && account.hasRefreshToken()) {
        launchButton->setEnabled(false);
        launchButton->setText(QStringLiteral("Refreshing\nsession..."));
        launchAuth.refreshSession(account);
        return;
    }

    const auto choice = QMessageBox::question(
        this,
        QStringLiteral("Microsoft Session Expired"),
        QStringLiteral("The saved session for %1 has expired and could not be refreshed automatically.\n\nLaunch in offline mode instead?").arg(account.username),
        QMessageBox::Yes | QMessageBox::No
    );
    if (choice == QMessageBox::Yes) {
        launchWithAccount(nullptr);
    }
}

void MainWindow::launchWithAccount(const AccountData* account) {
    const bool launched = offlineLauncher.launch(account);
    resetLaunchButtons();
    if (launched && config.closeOnLaunch) {
        close();
    }
}

void MainWindow::onLaunchRefreshSucceeded(const AccountData& account) {
    QString saveErr;
    if (!AccountStore::save(account, &saveErr)) {
        errorCallback(QStringLiteral("Refreshed Microsoft session, but failed to save credentials:\n%1").arg(saveErr));
    }
    accountPage->reloadAccount();
    launchWithAccount(&account);
}

void MainWindow::onLaunchRefreshFailed(const QString& errorMessage) {
    resetLaunchButtons();
    const auto choice = QMessageBox::warning(
        this,
        QStringLiteral("Session Refresh Failed"),
        QStringLiteral("Could not refresh your Microsoft session before launching:\n\n%1\n\nLaunch in offline mode anyway?").arg(errorMessage),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No
    );
    if (choice == QMessageBox::Yes) {
        launchWithAccount(nullptr);
    }
}

void MainWindow::closeEvent(QCloseEvent *event) {
    apply();
    config.save();
    event->accept();
}

void MainWindow::apply() {
    for(ConfigurationPage *page : pages) {
        page->apply();
    }
    config.gameVersion = versionSelect->currentText();
    config.modLoader = modLoaderSelect->currentText();
}

void MainWindow::load() {
    for(ConfigurationPage* page : pages){
        page->load();
    }
    versionSelect->setCurrentText(config.gameVersion);
    modLoaderSelect->setCurrentText(config.modLoader);
}


void MainWindow::errorCallback(const QString &message) {
    QMessageBox messageBox;
    messageBox.setText(message);
    messageBox.exec();
}

#ifdef INCLUDE_UPDATER

void MainWindow::updateAvailable(const QString &url) {
    QMessageBox messageBox;
    messageBox.setWindowTitle("Update available!");
    messageBox.setText(QString(
            "A new update is available!<br>"
            "To update LC-Qt, follow the link below:<br>"
            "<a href='%1'>%1</a>"
    ).arg(url));
    messageBox.exec();
}

void MainWindow::noUpdatesAvailable() {
    QMessageBox messageBox;
    messageBox.setWindowTitle("No updates available!");
    messageBox.setText("No updates available!");
    messageBox.exec();
}

#endif
