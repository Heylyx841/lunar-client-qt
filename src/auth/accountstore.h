#ifndef LUNAR_CLIENT_QT_ACCOUNTSTORE_H
#define LUNAR_CLIENT_QT_ACCOUNTSTORE_H

#include <QDateTime>
#include <QString>

struct AccountData {
    QString localId;
    QString uuid;
    QString username;
    QString xuid;
    QString mcAccessToken;
    QDateTime mcExpiresAt;
    QString msRefreshToken;

    bool isSignedIn() const;
    bool hasValidAccessToken(int marginSeconds = 300) const;
    bool hasRefreshToken() const;
    QString formattedUuid() const;
};

class AccountStore {
public:
    static QString storeFilePath();
    static QString lunarAccountsFilePath();

    static AccountData load();
    static bool save(const AccountData& account, QString* errorOut = nullptr);
    static bool clear(QString* errorOut = nullptr);

    static bool syncToLunarAccounts(const AccountData& account, QString* errorOut = nullptr);
    static bool removeFromLunarAccounts(const QString& localId, const QString& uuid, QString* errorOut = nullptr);
};

#endif // LUNAR_CLIENT_QT_ACCOUNTSTORE_H
