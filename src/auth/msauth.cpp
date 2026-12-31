#include "msauth.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QSslSocket>
#include <QTimeZone>
#include <QUrlQuery>

namespace {

constexpr const char* kLiveClientId = "00000000402b5328";
constexpr const char* kLiveRedirectUri = "https://login.live.com/oauth20_desktop.srf";
constexpr const char* kLiveScope = "service::user.auth.xboxlive.com::MBI_SSL";
constexpr const char* kLiveAuthorizeEndpoint = "https://login.live.com/oauth20_authorize.srf";
constexpr const char* kLiveTokenEndpoint = "https://login.live.com/oauth20_token.srf";
constexpr const char* kXblAuthenticateEndpoint = "https://user.auth.xboxlive.com/user/authenticate";
constexpr const char* kXstsAuthorizeEndpoint = "https://xsts.auth.xboxlive.com/xsts/authorize";
constexpr const char* kMcLoginXboxEndpoint = "https://api.minecraftservices.com/authentication/login_with_xbox";
constexpr const char* kMcProfileEndpoint = "https://api.minecraftservices.com/minecraft/profile";
constexpr int kRequestTimeoutMs = 20000;

QNetworkRequest makeRequest(const QUrl& url, const QByteArray& contentType = QByteArray()) {
    QNetworkRequest req(url);
    req.setTransferTimeout(kRequestTimeoutMs);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("lunar-client-qt/1.6"));
    if (!contentType.isEmpty()) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
    }
    req.setRawHeader("Accept", "application/json");
    return req;
}

} // namespace

MicrosoftAuth::MicrosoftAuth(QObject* parent) : QObject(parent) {
}

MicrosoftAuth::~MicrosoftAuth() {
    cancel();
}

QUrl MicrosoftAuth::authorizationUrl() {
    QUrl url(QString::fromLatin1(kLiveAuthorizeEndpoint));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client_id"), QString::fromLatin1(kLiveClientId));
    query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    query.addQueryItem(QStringLiteral("scope"), QString::fromLatin1(kLiveScope));
    query.addQueryItem(QStringLiteral("redirect_uri"), QString::fromLatin1(kLiveRedirectUri));
    query.addQueryItem(QStringLiteral("prompt"), QStringLiteral("select_account"));
    url.setQuery(query);
    return url;
}

QString MicrosoftAuth::extractAuthCode(const QString& input, QString* errorOut) {
    QString trimmed = input.trimmed();
    if (trimmed.startsWith('"') && trimmed.endsWith('"') && trimmed.size() >= 2) {
        trimmed = trimmed.mid(1, trimmed.size() - 2).trimmed();
    }
    if (trimmed.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Please paste the redirect URL or authorization code.");
        }
        return {};
    }

    if (trimmed.contains(QStringLiteral("://")) || trimmed.contains(QStringLiteral("code=")) || trimmed.contains(QStringLiteral("error="))) {
        QUrl url = trimmed.contains(QStringLiteral("://"))
            ? QUrl(trimmed)
            : QUrl(QStringLiteral("https://login.live.com/oauth20_desktop.srf?") + trimmed);
        QUrlQuery query(url);
        if (query.hasQueryItem(QStringLiteral("error"))) {
            if (errorOut) {
                const QString err = query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
                const QString desc = query.queryItemValue(QStringLiteral("error_description"), QUrl::FullyDecoded);
                *errorOut = desc.isEmpty()
                    ? QStringLiteral("Microsoft sign-in returned error: %1").arg(err)
                    : QStringLiteral("Microsoft sign-in returned error (%1): %2").arg(err, desc);
            }
            return {};
        }
        if (query.hasQueryItem(QStringLiteral("code"))) {
            const QString code = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded).trimmed();
            if (!code.isEmpty()) {
                return code;
            }
        }
        if (errorOut) {
            *errorOut = QStringLiteral("Could not find 'code=' in the pasted URL. Make sure you completed login and copied the final redirect URL.");
        }
        return {};
    }

    return trimmed;
}

bool MicrosoftAuth::isBusy() const {
    return busy;
}

void MicrosoftAuth::cancel() {
    if (activeReply) {
        QNetworkReply* reply = activeReply;
        activeReply.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    resetState();
}

void MicrosoftAuth::signInWithCode(const QString& codeOrUrl) {
    if (busy) {
        return;
    }

    if (!QSslSocket::supportsSsl()) {
        emit failed(QStringLiteral("Qt TLS/SSL backend is unavailable. Ensure Qt tls plugins (qschannelbackend.dll / qopensslbackend.dll) are deployed."));
        return;
    }

    QString extractError;
    const QString code = extractAuthCode(codeOrUrl, &extractError);
    if (code.isEmpty()) {
        emit failed(extractError);
        return;
    }

    QUrlQuery form;
    form.addQueryItem(QStringLiteral("client_id"), QString::fromLatin1(kLiveClientId));
    form.addQueryItem(QStringLiteral("code"), code);
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    form.addQueryItem(QStringLiteral("redirect_uri"), QString::fromLatin1(kLiveRedirectUri));
    form.addQueryItem(QStringLiteral("scope"), QString::fromLatin1(kLiveScope));

    emit statusChanged(QStringLiteral("Exchanging Microsoft authorization code..."));
    startTokenRequest(form.toString(QUrl::FullyEncoded).toUtf8(), QString(), QString());
}

void MicrosoftAuth::refreshSession(const AccountData& existingAccount) {
    if (busy) {
        return;
    }

    if (!QSslSocket::supportsSsl()) {
        emit failed(QStringLiteral("Qt TLS/SSL backend is unavailable. Ensure Qt tls plugins are deployed."));
        return;
    }

    if (existingAccount.msRefreshToken.isEmpty()) {
        emit failed(QStringLiteral("No saved refresh token. Please sign in with Microsoft again."));
        return;
    }

    QUrlQuery form;
    form.addQueryItem(QStringLiteral("client_id"), QString::fromLatin1(kLiveClientId));
    form.addQueryItem(QStringLiteral("refresh_token"), existingAccount.msRefreshToken);
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    form.addQueryItem(QStringLiteral("redirect_uri"), QString::fromLatin1(kLiveRedirectUri));
    form.addQueryItem(QStringLiteral("scope"), QString::fromLatin1(kLiveScope));

    emit statusChanged(QStringLiteral("Refreshing Microsoft session..."));
    startTokenRequest(form.toString(QUrl::FullyEncoded).toUtf8(), existingAccount.msRefreshToken, existingAccount.localId);
}

void MicrosoftAuth::startTokenRequest(const QByteArray& formBody, const QString& fallbackRefreshToken, const QString& existingLocalId) {
    busy = true;
    pendingAccount = AccountData{};
    pendingAccount.localId = existingLocalId;
    pendingAccount.msRefreshToken = fallbackRefreshToken;

    QNetworkRequest req = makeRequest(QUrl(QString::fromLatin1(kLiveTokenEndpoint)), "application/x-www-form-urlencoded");
    QNetworkReply* reply = networkManager.post(req, formBody);
    activeReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (activeReply != reply) {
            reply->deleteLater();
            return;
        }
        activeReply.clear();

        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError netErr = reply->error();
        const QString netErrStr = reply->errorString();
        reply->deleteLater();

        const QJsonObject json = QJsonDocument::fromJson(body).object();
        if (json.contains(QStringLiteral("error"))) {
            const QString err = json.value(QStringLiteral("error")).toString();
            const QString desc = json.value(QStringLiteral("error_description")).toString();
            finishWithError(desc.isEmpty()
                ? QStringLiteral("Microsoft token request failed (%1).").arg(err)
                : QStringLiteral("Microsoft token request failed (%1): %2").arg(err, desc));
            return;
        }

        if (netErr != QNetworkReply::NoError) {
            finishWithError(QStringLiteral("Microsoft token request network error (HTTP %1): %2").arg(httpStatus).arg(netErrStr));
            return;
        }

        const QString msAccessToken = json.value(QStringLiteral("access_token")).toString();
        const QString msRefreshToken = json.value(QStringLiteral("refresh_token")).toString();
        if (msAccessToken.isEmpty()) {
            finishWithError(QStringLiteral("Microsoft token response did not include an access token."));
            return;
        }
        if (!msRefreshToken.isEmpty()) {
            pendingAccount.msRefreshToken = msRefreshToken;
        }

        authenticateXboxLive(msAccessToken);
    });
}

void MicrosoftAuth::authenticateXboxLive(const QString& msAccessToken) {
    emit statusChanged(QStringLiteral("Authenticating with Xbox Live..."));

    QJsonObject props;
    props[QStringLiteral("AuthMethod")] = QStringLiteral("RPS");
    props[QStringLiteral("SiteName")] = QStringLiteral("user.auth.xboxlive.com");
    props[QStringLiteral("RpsTicket")] = msAccessToken;

    QJsonObject payload;
    payload[QStringLiteral("Properties")] = props;
    payload[QStringLiteral("RelyingParty")] = QStringLiteral("http://auth.xboxlive.com");
    payload[QStringLiteral("TokenType")] = QStringLiteral("JWT");

    QNetworkRequest req = makeRequest(QUrl(QString::fromLatin1(kXblAuthenticateEndpoint)), "application/json");
    QNetworkReply* reply = networkManager.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    activeReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (activeReply != reply) {
            reply->deleteLater();
            return;
        }
        activeReply.clear();

        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError netErr = reply->error();
        const QString netErrStr = reply->errorString();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError) {
            finishWithError(QStringLiteral("Xbox Live authentication failed (HTTP %1): %2").arg(httpStatus).arg(netErrStr));
            return;
        }

        const QJsonObject json = QJsonDocument::fromJson(body).object();
        const QString xblToken = json.value(QStringLiteral("Token")).toString();
        if (xblToken.isEmpty()) {
            finishWithError(QStringLiteral("Xbox Live authentication response did not contain a token."));
            return;
        }

        authorizeXsts(xblToken);
    });
}

void MicrosoftAuth::authorizeXsts(const QString& xblToken) {
    emit statusChanged(QStringLiteral("Authorizing Xbox Security Token (XSTS)..."));

    QJsonArray userTokens;
    userTokens.append(xblToken);

    QJsonObject props;
    props[QStringLiteral("SandboxId")] = QStringLiteral("RETAIL");
    props[QStringLiteral("UserTokens")] = userTokens;

    QJsonObject payload;
    payload[QStringLiteral("Properties")] = props;
    payload[QStringLiteral("RelyingParty")] = QStringLiteral("rp://api.minecraftservices.com/");
    payload[QStringLiteral("TokenType")] = QStringLiteral("JWT");

    QNetworkRequest req = makeRequest(QUrl(QString::fromLatin1(kXstsAuthorizeEndpoint)), "application/json");
    QNetworkReply* reply = networkManager.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    activeReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (activeReply != reply) {
            reply->deleteLater();
            return;
        }
        activeReply.clear();

        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError netErr = reply->error();
        const QString netErrStr = reply->errorString();
        reply->deleteLater();

        const QJsonObject json = QJsonDocument::fromJson(body).object();
        if (json.contains(QStringLiteral("XErr"))) {
            const qint64 xerr = static_cast<qint64>(json.value(QStringLiteral("XErr")).toDouble());
            finishWithError(xstsErrorMessage(xerr));
            return;
        }

        if (netErr != QNetworkReply::NoError) {
            finishWithError(QStringLiteral("XSTS authorization failed (HTTP %1): %2").arg(httpStatus).arg(netErrStr));
            return;
        }

        const QString xstsToken = json.value(QStringLiteral("Token")).toString();
        const QJsonArray xui = json.value(QStringLiteral("DisplayClaims")).toObject().value(QStringLiteral("xui")).toArray();
        const QString uhs = xui.isEmpty() ? QString() : xui.first().toObject().value(QStringLiteral("uhs")).toString();

        if (xstsToken.isEmpty() || uhs.isEmpty()) {
            finishWithError(QStringLiteral("XSTS response was missing token or user hash (uhs)."));
            return;
        }

        loginMinecraftWithXbox(uhs, xstsToken);
    });
}

void MicrosoftAuth::loginMinecraftWithXbox(const QString& uhs, const QString& xstsToken) {
    emit statusChanged(QStringLiteral("Logging into Minecraft Services..."));

    QJsonObject payload;
    payload[QStringLiteral("identityToken")] = QStringLiteral("XBL3.0 x=%1;%2").arg(uhs, xstsToken);

    QNetworkRequest req = makeRequest(QUrl(QString::fromLatin1(kMcLoginXboxEndpoint)), "application/json");
    QNetworkReply* reply = networkManager.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    activeReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (activeReply != reply) {
            reply->deleteLater();
            return;
        }
        activeReply.clear();

        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError netErr = reply->error();
        const QString netErrStr = reply->errorString();
        reply->deleteLater();

        const QJsonObject json = QJsonDocument::fromJson(body).object();
        if (netErr != QNetworkReply::NoError) {
            const QString errMsg = json.value(QStringLiteral("errorMessage")).toString();
            finishWithError(errMsg.isEmpty()
                ? QStringLiteral("Minecraft login_with_xbox failed (HTTP %1): %2").arg(httpStatus).arg(netErrStr)
                : QStringLiteral("Minecraft login_with_xbox failed (HTTP %1): %2").arg(httpStatus).arg(errMsg));
            return;
        }

        const QString mcAccessToken = json.value(QStringLiteral("access_token")).toString();
        if (mcAccessToken.isEmpty()) {
            finishWithError(QStringLiteral("Minecraft Services did not return an access token."));
            return;
        }

        pendingAccount.mcAccessToken = mcAccessToken;

        const qint64 expiresIn = json.value(QStringLiteral("expires_in")).toInteger(86400);
        QDateTime expiresAt = QDateTime::currentDateTimeUtc().addSecs(expiresIn > 0 ? expiresIn : 86400);

        const QJsonObject jwtPayload = parseJwtPayload(mcAccessToken);
        if (jwtPayload.contains(QStringLiteral("exp"))) {
            const qint64 expEpoch = static_cast<qint64>(jwtPayload.value(QStringLiteral("exp")).toDouble());
            if (expEpoch > 0) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
                const QDateTime jwtExp = QDateTime::fromSecsSinceEpoch(expEpoch, QTimeZone::utc());
#else
                const QDateTime jwtExp = QDateTime::fromSecsSinceEpoch(expEpoch, Qt::UTC);
#endif
                if (jwtExp.isValid() && jwtExp < expiresAt) {
                    expiresAt = jwtExp;
                }
            }
        }
        pendingAccount.mcExpiresAt = expiresAt;

        if (json.contains(QStringLiteral("xuid"))) {
            pendingAccount.xuid = json.value(QStringLiteral("xuid")).toString();
        } else if (jwtPayload.contains(QStringLiteral("xuid"))) {
            pendingAccount.xuid = jwtPayload.value(QStringLiteral("xuid")).toString();
        }

        fetchMinecraftProfile(mcAccessToken);
    });
}

void MicrosoftAuth::fetchMinecraftProfile(const QString& mcAccessToken) {
    emit statusChanged(QStringLiteral("Fetching Minecraft profile..."));

    QNetworkRequest req = makeRequest(QUrl(QString::fromLatin1(kMcProfileEndpoint)));
    req.setRawHeader("Authorization", QByteArray("Bearer ") + mcAccessToken.toUtf8());

    QNetworkReply* reply = networkManager.get(req);
    activeReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (activeReply != reply) {
            reply->deleteLater();
            return;
        }
        activeReply.clear();

        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError netErr = reply->error();
        const QString netErrStr = reply->errorString();
        reply->deleteLater();

        const QJsonObject json = QJsonDocument::fromJson(body).object();
        if (httpStatus == 404 || json.value(QStringLiteral("error")).toString() == QStringLiteral("NOT_FOUND")) {
            finishWithError(QStringLiteral("This Microsoft account does not own Minecraft: Java Edition (no Minecraft profile found)."));
            return;
        }

        if (netErr != QNetworkReply::NoError) {
            const QString errMsg = json.value(QStringLiteral("errorMessage")).toString();
            finishWithError(errMsg.isEmpty()
                ? QStringLiteral("Failed to fetch Minecraft profile (HTTP %1): %2").arg(httpStatus).arg(netErrStr)
                : QStringLiteral("Failed to fetch Minecraft profile (HTTP %1): %2").arg(httpStatus).arg(errMsg));
            return;
        }

        const QString uuid = json.value(QStringLiteral("id")).toString().trimmed().toLower();
        const QString name = json.value(QStringLiteral("name")).toString().trimmed();
        if (uuid.isEmpty() || name.isEmpty()) {
            finishWithError(QStringLiteral("Minecraft profile response was missing id or name."));
            return;
        }

        pendingAccount.uuid = uuid;
        pendingAccount.username = name;
        if (pendingAccount.localId.isEmpty()) {
            pendingAccount.localId = uuid;
        }
        if (pendingAccount.xuid.isEmpty()) {
            pendingAccount.xuid = uuid;
        }

        const AccountData result = pendingAccount;
        resetState();
        emit statusChanged(QStringLiteral("Signed in as %1.").arg(result.username));
        emit succeeded(result);
    });
}

void MicrosoftAuth::finishWithError(const QString& message) {
    resetState();
    emit failed(message);
}

void MicrosoftAuth::resetState() {
    busy = false;
    pendingAccount = AccountData{};
}

QJsonObject MicrosoftAuth::parseJwtPayload(const QString& jwt) {
    const QStringList parts = jwt.split('.');
    if (parts.size() < 2) {
        return {};
    }
    const QByteArray decoded = QByteArray::fromBase64(parts.at(1).toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QJsonDocument::fromJson(decoded).object();
}

QString MicrosoftAuth::xstsErrorMessage(qint64 xerr) {
    switch (xerr) {
        case 2148916233:
            return QStringLiteral("This Microsoft account does not have an Xbox profile. Sign in once at xbox.com to create one (XErr 2148916233).");
        case 2148916235:
            return QStringLiteral("Xbox Live is unavailable in your country/region (XErr 2148916235).");
        case 2148916236:
        case 2148916237:
            return QStringLiteral("Your Microsoft account requires adult/age verification on Xbox Live (XErr %1).").arg(xerr);
        case 2148916238:
            return QStringLiteral("This is a child Microsoft account and must be added to a Microsoft Family by an adult (XErr 2148916238).");
        default:
            return QStringLiteral("Xbox XSTS authorization failed with error code %1.").arg(xerr);
    }
}
