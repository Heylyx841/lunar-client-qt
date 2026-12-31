//
// Created by nils on 11/4/21.
//

#ifndef LUNAR_CLIENT_QT_OFFLINELAUNCHER_H
#define LUNAR_CLIENT_QT_OFFLINELAUNCHER_H

#include <QObject>

#include "auth/accountstore.h"
#include "launcher.h"


class OfflineLauncher : public Launcher{
Q_OBJECT
public:
    explicit OfflineLauncher(const Config& config, const bool useCustomAssetIndex, const QString& customAssetIndex, QObject* parent = nullptr);

    bool launch() override;
    bool launch(const AccountData* account);
signals:
    void error(const QString& message);
private:
    static QString findJavaExecutable();
    static void HelperLaunch(const QString& helper);
};


#endif //LUNAR_CLIENT_QT_OFFLINELAUNCHER_H
