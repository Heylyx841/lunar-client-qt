//
// Created by nils on 12/2/21.
//

#include "minecraftpage.h"

#include <QHBoxLayout>
#include <QLabel>
#include <gui/widgets/widgetutils.h>

MinecraftPage::MinecraftPage(Config &config, QWidget *parent) : ConfigurationPage(config, parent) {
    customMinecraftDir = new QCheckBox(QStringLiteral("Custom .minecraft Directory"));
    minecraftPathChooser = new FileChooser(QFileDialog::Directory);

    serverToJoin = new QLineEdit();
    serverToJoin->setDisabled(true);

    connect(serverToJoin, &QLineEdit::returnPressed, [this](){serverToJoin->clearFocus();});

    joinServerOnLaunch = new QCheckBox(QStringLiteral("Join Server On Launch"));

    connect(joinServerOnLaunch, &QCheckBox::toggled, serverToJoin, &QLineEdit::setEnabled);

    QVBoxLayout* serverContainer = new QVBoxLayout();
    serverContainer->setSpacing(6);
    serverContainer->addWidget(joinServerOnLaunch, 0, Qt::AlignHCenter);
    serverContainer->addWidget(serverToJoin);

    borderlessFullscreen = new QCheckBox(QStringLiteral("Launch in Borderless Fullscreen"));
    borderlessFullscreen->setToolTip(QStringLiteral(
        "Launches Minecraft as a borderless window matching the primary monitor's native resolution "
        "(-Dorg.lwjgl.opengl.Window.undecorated=true). Keep Minecraft's in-game Fullscreen setting OFF."
    ));

    windowWidth = new QSpinBox();
    windowHeight = new QSpinBox();

    windowWidth->setMinimum(0);
    windowWidth->setMaximum(99999);

    windowHeight->setMinimum(0);
    windowHeight->setMaximum(99999);

    connect(borderlessFullscreen, &QCheckBox::toggled, [this](bool checked) {
        windowWidth->setDisabled(checked);
        windowHeight->setDisabled(checked);
    });

    QHBoxLayout* windowResContainer = new QHBoxLayout();
    windowResContainer->setSpacing(30);
    windowResContainer->addWidget(new QLabel(QStringLiteral("Window Width")));
    windowResContainer->addWidget(windowWidth, 1);
    windowResContainer->addWidget(new QLabel(QStringLiteral("Window Height")));
    windowResContainer->addWidget(windowHeight, 1);

    QVBoxLayout* displayContainer = new QVBoxLayout();
    displayContainer->setSpacing(12);
    displayContainer->addWidget(borderlessFullscreen, 0, Qt::AlignHCenter);
    displayContainer->addLayout(windowResContainer);
        
    QVBoxLayout* mainLayout = new QVBoxLayout();
    mainLayout->setSpacing(40);
    mainLayout->addLayout(WidgetUtils::createOptional(customMinecraftDir, minecraftPathChooser));
    mainLayout->addLayout(serverContainer);
    mainLayout->addLayout(displayContainer);
    mainLayout->addStretch(1);

    setLayout(mainLayout);
}

QString MinecraftPage::title() {
    return QStringLiteral("Minecraft");
}

QIcon MinecraftPage::icon() {
    return QIcon(":/res/icons/minecraft.svg");
}

void MinecraftPage::apply() {
    config.useCustomMinecraftDir = customMinecraftDir->isChecked();
    config.customMinecraftDir = minecraftPathChooser->getPath();

    config.joinServerOnLaunch = joinServerOnLaunch->isChecked();
    config.serverIp = serverToJoin->text();

    config.windowWidth = windowWidth->value();
    config.windowHeight = windowHeight->value();
    config.borderlessFullscreen = borderlessFullscreen->isChecked();
}

void MinecraftPage::load() {
    customMinecraftDir->setChecked(config.useCustomMinecraftDir);
    minecraftPathChooser->setPath(config.customMinecraftDir);

    joinServerOnLaunch->setChecked(config.joinServerOnLaunch);
    serverToJoin->setText(config.serverIp);

    windowWidth->setValue(config.windowWidth);
    windowHeight->setValue(config.windowHeight);
    borderlessFullscreen->setChecked(config.borderlessFullscreen);
    windowWidth->setDisabled(config.borderlessFullscreen);
    windowHeight->setDisabled(config.borderlessFullscreen);
}

QString MinecraftPage::description() {
    return "Minecraft settings.";
}







