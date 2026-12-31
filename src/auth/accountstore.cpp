#include "accountstore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include "util/fs.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace {

#ifdef Q_OS_WIN
bool protectSecret(const QString& plaintext, QString& encodedOut, QString* errorOut) {
    if (plaintext.isEmpty()) {
        encodedOut.clear();
        return true;
    }

    QByteArray utf8 = plaintext.toUtf8();
    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(utf8.data());
    inBlob.cbData = static_cast<DWORD>(utf8.size());

    DATA_BLOB outBlob{};
    const BOOL ok = CryptProtectData(&inBlob, L"lunar-client-qt-auth", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob);
    if (!utf8.isEmpty()) {
        SecureZeroMemory(utf8.data(), static_cast<SIZE_T>(utf8.size()));
    }
    if (!ok) {
        if (errorOut) {
            *errorOut = QStringLiteral("Windows DPAPI encryption failed (error %1).").arg(GetLastError());
        }
        return false;
    }

    QByteArray cipher(reinterpret_cast<const char*>(outBlob.pbData), static_cast<int>(outBlob.cbData));
    LocalFree(outBlob.pbData);
    encodedOut = QString::fromLatin1(cipher.toBase64());
    return true;
}

bool unprotectSecret(const QString& encoded, QString& plaintextOut) {
    if (encoded.isEmpty()) {
        plaintextOut.clear();
        return true;
    }

    QByteArray cipher = QByteArray::fromBase64(encoded.toLatin1());
    if (cipher.isEmpty()) {
        plaintextOut.clear();
        return false;
    }

    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(cipher.data());
    inBlob.cbData = static_cast<DWORD>(cipher.size());

    DATA_BLOB outBlob{};
    if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        plaintextOut.clear();
        return false;
    }

    QByteArray utf8(reinterpret_cast<const char*>(outBlob.pbData), static_cast<int>(outBlob.cbData));
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    plaintextOut = QString::fromUtf8(utf8);
    if (!utf8.isEmpty()) {
        SecureZeroMemory(utf8.data(), static_cast<SIZE_T>(utf8.size()));
    }
    return true;
}
#else
bool protectSecret(const QString& plaintext, QString& encodedOut, QString* /*errorOut*/) {
    encodedOut = QString::fromLatin1(plaintext.toUtf8().toBase64());
    return true;
}

bool unprotectSecret(const QString& encoded, QString& plaintextOut) {
    if (encoded.isEmpty()) {
        plaintextOut.clear();
        return true;
    }
    plaintextOut = QString::fromUtf8(QByteArray::fromBase64(encoded.toLatin1()));
    return true;
}
#endif

QString normalizedHexUuid(const QString& raw) {
    QString s = raw.trimmed().toLower();
    s.remove('-');
    return s;
}

} // namespace

bool AccountData::isSignedIn() const {
    return !uuid.isEmpty() && !username.isEmpty();
}

bool AccountData::hasValidAccessToken(int marginSeconds) const {
    if (mcAccessToken.isEmpty() || !mcExpiresAt.isValid()) {
        return false;
    }
    return QDateTime::currentDateTimeUtc().addSecs(marginSeconds) < mcExpiresAt.toUTC();
}

bool AccountData::hasRefreshToken() const {
    return !msRefreshToken.isEmpty();
}

QString AccountData::formattedUuid() const {
    const QString hex = normalizedHexUuid(uuid);
    if (hex.size() != 32) {
        return uuid;
    }
    return QStringLiteral("%1-%2-%3-%4-%5")
        .arg(hex.mid(0, 8), hex.mid(8, 4), hex.mid(12, 4), hex.mid(16, 4), hex.mid(20, 12));
}

QString AccountStore::storeFilePath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/lunar-client-qt/account.json");
}

QString AccountStore::lunarAccountsFilePath() {
    return FS::combinePaths(FS::getLunarDirectory(), QStringLiteral("settings"), QStringLiteral("game"), QStringLiteral("accounts.json"));
}

AccountData AccountStore::load() {
    AccountData account;
    QFile file(storeFilePath());
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return account;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isObject()) {
        return account;
    }

    const QJsonObject obj = doc.object();
    account.localId = obj.value(QStringLiteral("localId")).toString();
    account.uuid = normalizedHexUuid(obj.value(QStringLiteral("uuid")).toString());
    account.username = obj.value(QStringLiteral("username")).toString();
    account.xuid = obj.value(QStringLiteral("xuid")).toString();

    const QString expiresStr = obj.value(QStringLiteral("expiresAt")).toString();
    if (!expiresStr.isEmpty()) {
        account.mcExpiresAt = QDateTime::fromString(expiresStr, Qt::ISODate).toUTC();
    }

#ifdef Q_OS_WIN
    unprotectSecret(obj.value(QStringLiteral("accessTokenDpapi")).toString(), account.mcAccessToken);
    unprotectSecret(obj.value(QStringLiteral("refreshTokenDpapi")).toString(), account.msRefreshToken);
#else
    unprotectSecret(obj.value(QStringLiteral("accessTokenB64")).toString(), account.mcAccessToken);
    unprotectSecret(obj.value(QStringLiteral("refreshTokenB64")).toString(), account.msRefreshToken);
#endif

    if (account.localId.isEmpty() && !account.uuid.isEmpty()) {
        account.localId = account.uuid;
    }

    return account;
}

bool AccountStore::save(const AccountData& account, QString* errorOut) {
    const QString path = storeFilePath();
    QDir dir(QFileInfo(path).absolutePath());
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to create config directory: %1").arg(dir.absolutePath());
        }
        return false;
    }

    QString protectedAccess;
    QString protectedRefresh;
    if (!protectSecret(account.mcAccessToken, protectedAccess, errorOut)
        || !protectSecret(account.msRefreshToken, protectedRefresh, errorOut)) {
        return false;
    }

    QJsonObject obj;
    obj[QStringLiteral("version")] = 1;
    obj[QStringLiteral("localId")] = account.localId.isEmpty() ? normalizedHexUuid(account.uuid) : account.localId;
    obj[QStringLiteral("uuid")] = normalizedHexUuid(account.uuid);
    obj[QStringLiteral("username")] = account.username;
    obj[QStringLiteral("xuid")] = account.xuid;
    if (account.mcExpiresAt.isValid()) {
        obj[QStringLiteral("expiresAt")] = account.mcExpiresAt.toUTC().toString(Qt::ISODate);
    }
#ifdef Q_OS_WIN
    obj[QStringLiteral("accessTokenDpapi")] = protectedAccess;
    obj[QStringLiteral("refreshTokenDpapi")] = protectedRefresh;
#else
    obj[QStringLiteral("accessTokenB64")] = protectedAccess;
    obj[QStringLiteral("refreshTokenB64")] = protectedRefresh;
#endif

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to open account store for writing: %1").arg(file.errorString());
        }
        return false;
    }

    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to write account store: %1").arg(file.errorString());
        }
        file.cancelWriting();
        return false;
    }

#ifndef Q_OS_WIN
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif

    if (!file.commit()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to commit account store: %1").arg(file.errorString());
        }
        return false;
    }

    return true;
}

bool AccountStore::clear(QString* errorOut) {
    const QString path = storeFilePath();
    if (!QFile::exists(path)) {
        return true;
    }
    if (!QFile::remove(path)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to remove account store file.");
        }
        return false;
    }
    return true;
}

bool AccountStore::syncToLunarAccounts(const AccountData& account, QString* errorOut) {
    if (!account.isSignedIn() || account.mcAccessToken.isEmpty() || !account.mcExpiresAt.isValid()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Cannot sync to Lunar accounts.json: incomplete or expired session.");
        }
        return false;
    }

    const QString targetPath = lunarAccountsFilePath();
    QDir dir(QFileInfo(targetPath).absolutePath());
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to create Lunar game settings directory: %1").arg(dir.absolutePath());
        }
        return false;
    }

    // One-time backup of a non-empty pre-existing accounts.json before modifying.
    if (QFile::exists(targetPath)) {
        const QFileInfo existingInfo(targetPath);
        const QString backupPath = targetPath + QStringLiteral(".lcqt-backup");
        if (existingInfo.size() > 25 && !QFile::exists(backupPath)) {
            QFile::copy(targetPath, backupPath);
        }
    }

    QJsonObject root;
    {
        QFile existingFile(targetPath);
        if (existingFile.exists() && existingFile.open(QIODevice::ReadOnly)) {
            const QJsonDocument existingDoc = QJsonDocument::fromJson(existingFile.readAll());
            if (existingDoc.isObject()) {
                root = existingDoc.object();
            }
            existingFile.close();
        }
    }

    QJsonObject accountsObj = root.value(QStringLiteral("accounts")).toObject();

    const QString uuidHex = normalizedHexUuid(account.uuid);
    const QString localId = account.localId.isEmpty() ? uuidHex : account.localId;
    const QString remoteId = account.xuid.isEmpty() ? uuidHex : account.xuid;

    // Remove duplicate entries referencing the same Minecraft profile ID or username under another key.
    QStringList keysToRemove;
    for (auto it = accountsObj.constBegin(); it != accountsObj.constEnd(); ++it) {
        if (it.key() == localId) {
            continue;
        }
        const QJsonObject entry = it.value().toObject();
        const QJsonObject profile = entry.value(QStringLiteral("minecraftProfile")).toObject();
        const QString entryUuid = normalizedHexUuid(profile.value(QStringLiteral("id")).toString());
        const QString entryUsername = entry.value(QStringLiteral("username")).toString();
        if ((!entryUuid.isEmpty() && entryUuid == uuidHex)
            || (!entryUsername.isEmpty() && entryUsername.compare(account.username, Qt::CaseInsensitive) == 0)) {
            keysToRemove.append(it.key());
        }
    }
    for (const QString& key : keysToRemove) {
        accountsObj.remove(key);
    }

    QJsonObject profileObj;
    profileObj[QStringLiteral("id")] = uuidHex;
    profileObj[QStringLiteral("name")] = account.username;

    // Schema verified against Lunar Client 1.8.9 lunar.jar bytecode:
    // Note Lunar's exact spelling "userProperites" (sic) and ISO-8601 UTC Instant string.
    QJsonObject entryObj;
    entryObj[QStringLiteral("accessToken")] = account.mcAccessToken;
    entryObj[QStringLiteral("accessTokenExpiresAt")] = account.mcExpiresAt.toUTC().toString(Qt::ISODate);
    entryObj[QStringLiteral("eligibleForMigration")] = false;
    entryObj[QStringLiteral("hasMultipleProfiles")] = false;
    entryObj[QStringLiteral("legacy")] = false;
    entryObj[QStringLiteral("localId")] = localId;
    entryObj[QStringLiteral("minecraftProfile")] = profileObj;
    entryObj[QStringLiteral("persistent")] = true;
    entryObj[QStringLiteral("remoteId")] = remoteId;
    entryObj[QStringLiteral("type")] = QStringLiteral("Xbox");
    entryObj[QStringLiteral("userProperites")] = QJsonArray();
    entryObj[QStringLiteral("username")] = account.username;

    accountsObj[localId] = entryObj;
    root[QStringLiteral("activeAccountLocalId")] = localId;
    root[QStringLiteral("accounts")] = accountsObj;

    QSaveFile outFile(targetPath);
    if (!outFile.open(QIODevice::WriteOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to open Lunar accounts.json for writing: %1").arg(outFile.errorString());
        }
        return false;
    }

    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (outFile.write(payload) != payload.size()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to write Lunar accounts.json: %1").arg(outFile.errorString());
        }
        outFile.cancelWriting();
        return false;
    }

    if (!outFile.commit()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to save Lunar accounts.json: %1").arg(outFile.errorString());
        }
        return false;
    }

    return true;
}

bool AccountStore::removeFromLunarAccounts(const QString& localId, const QString& uuid, QString* errorOut) {
    const QString targetPath = lunarAccountsFilePath();
    QFile existingFile(targetPath);
    if (!existingFile.exists() || !existingFile.open(QIODevice::ReadOnly)) {
        return true;
    }

    const QJsonDocument existingDoc = QJsonDocument::fromJson(existingFile.readAll());
    existingFile.close();
    if (!existingDoc.isObject()) {
        return true;
    }

    QJsonObject root = existingDoc.object();
    QJsonObject accountsObj = root.value(QStringLiteral("accounts")).toObject();
    const QString uuidHex = normalizedHexUuid(uuid);

    QStringList keysToRemove;
    if (!localId.isEmpty() && accountsObj.contains(localId)) {
        keysToRemove.append(localId);
    }
    if (!uuidHex.isEmpty()) {
        for (auto it = accountsObj.constBegin(); it != accountsObj.constEnd(); ++it) {
            const QJsonObject entry = it.value().toObject();
            const QJsonObject profile = entry.value(QStringLiteral("minecraftProfile")).toObject();
            if (normalizedHexUuid(profile.value(QStringLiteral("id")).toString()) == uuidHex) {
                if (!keysToRemove.contains(it.key())) {
                    keysToRemove.append(it.key());
                }
            }
        }
    }

    if (keysToRemove.isEmpty()) {
        return true;
    }

    for (const QString& key : keysToRemove) {
        accountsObj.remove(key);
    }
    root[QStringLiteral("accounts")] = accountsObj;

    const QString currentActive = root.value(QStringLiteral("activeAccountLocalId")).toString();
    if (keysToRemove.contains(currentActive)) {
        if (!accountsObj.isEmpty()) {
            root[QStringLiteral("activeAccountLocalId")] = accountsObj.constBegin().key();
        } else {
            root.remove(QStringLiteral("activeAccountLocalId"));
        }
    }

    QSaveFile outFile(targetPath);
    if (!outFile.open(QIODevice::WriteOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to update Lunar accounts.json: %1").arg(outFile.errorString());
        }
        return false;
    }

    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (outFile.write(payload) != payload.size() || !outFile.commit()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to save Lunar accounts.json: %1").arg(outFile.errorString());
        }
        outFile.cancelWriting();
        return false;
    }

    return true;
}
