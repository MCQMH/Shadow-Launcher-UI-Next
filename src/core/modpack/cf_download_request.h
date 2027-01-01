// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QNetworkRequest>
#include <optional>

namespace ShadowDownloader {

inline void configureCfAuthentication(QNetworkRequest& request, const QString& key)
{
    const QUrl url = request.url();
    const bool authenticated = !key.isEmpty() && url.scheme() == "https"
        && url.host() == "edge.forgecdn.net" && url.port(443) == 443 && url.userInfo().isEmpty();
    request.setRawHeader("x-api-key", authenticated ? key.toUtf8() : QByteArray());
    // edge 会正常跳转到 CF 文件 CDN。手动重发认证请求的跳转，避免把 Key 带到目标域名。
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, authenticated
        ? QNetworkRequest::ManualRedirectPolicy : QNetworkRequest::NoLessSafeRedirectPolicy);
}

inline std::optional<QNetworkRequest> redirectedCfRequest(const QNetworkRequest& original,
                                                          const QUrl& location, const QString& key, int redirects)
{
    if (!original.hasRawHeader("x-api-key") || location.isEmpty() || redirects >= 10) return std::nullopt;
    const QUrl target = original.url().resolved(location);
    if (!target.isValid() || target.scheme() != "https" || target.host().isEmpty()
        || !target.userInfo().isEmpty()) return std::nullopt;
    QNetworkRequest request = original;
    request.setUrl(target);
    // 保留 Range、超时和 HTTP 配置。重新按目标地址决定是否带 Key。
    configureCfAuthentication(request, key);
    return request;
}

} // namespace ShadowDownloader
