//
// Created by nils on 11/4/21.
//

#include "offlinelauncher.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QProcess>
#include <QDir>
#include <QDirIterator>
#include <QScreen>
#include <QSize>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QElapsedTimer>
#include <QIODevice>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include "util/fs.h"
#include "util/utils.h"

namespace {

QSize getPrimaryDisplayNativeSize() {
#ifdef Q_OS_WIN
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)
        && dm.dmPelsWidth > 0 && dm.dmPelsHeight > 0) {
        return QSize(static_cast<int>(dm.dmPelsWidth), static_cast<int>(dm.dmPelsHeight));
    }
#endif
    if (QScreen* screen = QGuiApplication::primaryScreen()) {
        const qreal dpr = screen->devicePixelRatio();
        const QSize logical = screen->size();
        const int w = static_cast<int>(std::lround(logical.width() * dpr));
        const int h = static_cast<int>(std::lround(logical.height() * dpr));
        if (w > 0 && h > 0) {
            return QSize(w, h);
        }
    }
    return {};
}

} // namespace

OfflineLauncher::OfflineLauncher(const Config& config, const bool useCustomAssetIndex, const QString& customAssetIndex, QObject *parent) : Launcher(config, useCustomAssetIndex, customAssetIndex, parent) {
}


bool OfflineLauncher::launch() {
    return launch(nullptr);
}

bool OfflineLauncher::launch(const AccountData* account) {
    if (config.gameVersion.isEmpty()) {
        emit error("No version selected!\nDo you have lunar installed?");
        return false;
    }

    const bool hasAuthSession = account && account->isSignedIn() && !account->mcAccessToken.isEmpty();
    if (hasAuthSession) {
        QString syncErr;
        if (!AccountStore::syncToLunarAccounts(*account, &syncErr)) {
            emit error(QStringLiteral("Failed to sync account to Lunar accounts.json:\n%1").arg(syncErr));
            return false;
        }
    }

    QProcess process;
    process.setProgram(config.useCustomJre ? config.customJrePath : findJavaExecutable());

    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());

    QString workingDir = FS::combinePaths(
        FS::getLunarDirectory(),
        "offline",
        "multiver"
    );

    process.setWorkingDirectory(workingDir);

    QStringList workingDirFiles = QDir(workingDir).entryList(QDir::Files, QDir::Time | QDir::Reversed);

    QFileInfoList libsList = QDir(FS::getLibsDirectory()).entryInfoList(QDir::Files);

    QStringList classPath = Utils::getClassPath(workingDirFiles, config.gameVersion, config.modLoader);

    QStringList ichorClassPath = classPath;

    QString nativesFile = Utils::getNativesFile(workingDirFiles, config.gameVersion);

    for(const QFileInfo& info : libsList) {
        classPath << info.absoluteFilePath();
    }

    QStringList args{
         "--add-modules", "jdk.naming.dns",
         "--add-exports", "jdk.naming.dns/com.sun.jndi.dns=java.naming",
         "-Djna.boot.library.path=" + nativesFile,
         "-Dlog4j2.formatMsgNoLookups=true",
         "--add-opens", "java.base/java.io=ALL-UNNAMED",
         "-XX:+UseStringDeduplication",
         QString("-Xms%1m").arg(config.initialMemory),
         QString("-Xmx%1m").arg(config.maximumMemory),
         "-Djava.library.path=" + nativesFile,
         "-cp", classPath.join(QDir::listSeparator())
    };

    args << Utils::getAgentFlags("NativesPrepare", nativesFile);

    for(const Agent& agent : config.agents)
        if(agent.enabled)
            args << "-javaagent:" + agent.path + '=' + agent.option;

    if(config.useWeave)
        args << Utils::getAgentFlags("WeaveLoader");

    args << QProcess::splitCommand(config.jvmArgs);

    int launchWidth = config.windowWidth;
    int launchHeight = config.windowHeight;
    if (config.borderlessFullscreen) {
        args << QStringLiteral("-Dorg.lwjgl.opengl.Window.undecorated=true");
        const QSize nativeSize = getPrimaryDisplayNativeSize();
        if (nativeSize.isValid()) {
            launchWidth = nativeSize.width();
            launchHeight = nativeSize.height();
        }
    }

    // Do NOT pass the real Minecraft JWT on the process command line:
    // Lunar Genesis/ClientGameBootstrap expects "--accessToken 0" on CLI and loads
    // the real session via AccountManager from accounts.json (calling bridge$setSession).
    // Keeping the JWT off CLI prevents exposure via OS process lists or crash reports.
    args << QStringList{
            "com.moonsworth.lunar.genesis.Genesis",
            "--version", Utils::getGameVersion(config.gameVersion),
            "--accessToken", "0",
            "--assetIndex", useCustomAssetIndex ? customAssetIndex : Utils::getAssetsIndex(config.gameVersion),
            "--userProperties", "{}",
            "--gameDir", config.useCustomMinecraftDir ? config.customMinecraftDir : FS::getMinecraftDirectory(),
            "--launcherVersion", "3.1.3",
            "--width", QString::number(launchWidth),
            "--height", QString::number(launchHeight),
            "--workingDirectory", ".",
            "--classpathDir", ".",
            "--ichorClassPath", ichorClassPath.join(QString(",")),
            "--ichorExternalFiles", Utils::getExternalFiles(workingDirFiles, config.gameVersion, config.modLoader).join(QString(","))
    };

    if(config.joinServerOnLaunch)
        args << "--server" << config.serverIp;

    process.setArguments(args);

    //Removes the windir environment variable, preventing lunar from reading your hosts file and executing tasklist on windows

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove("windir");
    env.remove("JAVA_OPTS");
    env.remove("_JAVA_OPTS");
    env.remove("JAVA_OPTIONS");
    env.remove("_JAVA_OPTIONS");
    env.remove("JAVA_TOOL_OPTIONS");
    env.remove("_JAVA_TOOL_OPTIONS");
    env.remove("JDK_JAVA_OPTIONS");
    env.remove("_JDK_JAVA_OPTIONS");

    process.setProcessEnvironment(env);
    const QString logDir = FS::combinePaths(FS::getLunarDirectory(), "logs", "launcher");
    QDir().mkpath(logDir);
    process.setStandardOutputFile(FS::combinePaths(logDir, "lcqt-stdout.log"), QIODevice::Truncate);
    process.setStandardErrorFile(FS::combinePaths(logDir, "lcqt-stderr.log"), QIODevice::Truncate);

    if(!process.startDetached()){
        emit error("Failed to start process: " + process.errorString());
        return false;
    }

    if (!config.helpers.isEmpty())
    {
        foreach(const QString & path, config.helpers)
            HelperLaunch(path);
    }

    return true;
}

QString OfflineLauncher::findJavaExecutable() {
    QDir jreDir = QDir(FS::combinePaths(FS::getLunarDirectory(), "jre"));

    QFileInfoList jreSubDirs = jreDir.entryInfoList(QDir::Dirs, QDir::Time | QDir::Reversed);

    for (QFileInfo jreSubDir : jreSubDirs) {

        if (jreSubDir.fileName().length() != 40)
            continue;

        QFileInfoList jreSubDirSubDirs = QDir(jreSubDir.absoluteFilePath()).entryInfoList(QDir::Dirs, QDir::Time | QDir::Reversed);

        for (const QFileInfo& jreSubDirSubDir : jreSubDirSubDirs) {
            QString potentialExecutable = FS::combinePaths(
                jreSubDirSubDir.absoluteFilePath(),
                "bin",
#ifdef Q_OS_WIN
                "javaw.exe"
#else
                "java"
#endif

            );

            if (QFileInfo(potentialExecutable).isExecutable())
                return potentialExecutable;
        }
    }

    return {};
}

void OfflineLauncher::HelperLaunch(const QString& helper) {
    QProcess process;
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier(([] (QProcess::CreateProcessArguments* args)
    {
        args->flags |= 0x00000010; //CREATE_NEW_CONSOLE
    }));
#endif
    process.setProgram(helper);
    process.startDetached(); 
}
