#ifndef LUNAR_CLIENT_QT_MSAUTH_H
#define LUNAR_CLIENT_QT_MSAUTH_H

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include "accountstore.h"

class MicrosoftAuth : public QObject {
    Q_OBJECT
public:
    explicit MicrosoftAuth(QObject* parent = nullptr);
    ~MicrosoftAuth() override;

    static QUrl authorizationUrl();
    static QString extractAuthCode(const QString& input, QString* errorOut = nullptr);

    bool isBusy() const;
    void signInWithCode(const QString& codeOrUrl);
    void refreshSession(const AccountData& existingAccount);
    void cancel();

signals:
    void statusChanged(const QString& status);
    void succeeded(const AccountData& account);
    void failed(const QString& errorMessage);

private:
    void startTokenRequest(const QByteArray& formBody, const QString& fallbackRefreshToken, const QString& existingLocalId);
    void authenticateXboxLive(const QString& msAccessToken);
    void authorizeXsts(const QString& xblToken);
    void loginMinecraftWithXbox(const QString& uhs, const QString& xstsToken);
    void fetchMinecraftProfile(const QString& mcAccessToken);

    void finishWithError(const QString& message);
    void resetState();
    static QJsonObject parseJwtPayload(const QString& jwt);
    static QString xstsErrorMessage(qint64 xerr);

    QNetworkAccessManager networkManager;
    QPointer<QNetworkReply> activeReply;
    bool busy = false;
    AccountData pendingAccount;
};

#endif // LUNAR_CLIENT_QT_MSAUTH_H
