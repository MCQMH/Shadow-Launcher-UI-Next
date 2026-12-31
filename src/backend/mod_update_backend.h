// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "../core/mod_updates.h"
#include <QObject>
#include <QVariantList>

namespace ShadowLauncher {

class ModUpdateBackend final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString versionId READ versionId NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString scope READ scope NOTIFY changed)
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
public:
    using Resolve = std::function<ModUpdates::Context(const QString&)>;
    ModUpdateBackend(Resolve resolve, std::function<QString()> cfKey, QObject* parent);
    ~ModUpdateBackend() override;

    Q_INVOKABLE void check(const QString& id);
    Q_INVOKABLE void apply(const QString& id, const QVariantList& indices);
    Q_INVOKABLE void cancel();
    bool busy() const { return bool(m_cancel); }
    QString versionId() const { return m_id; }
    QString summary() const { return m_summary; }
    QString scope() const;
    QVariantList items() const;
signals:
    void changed();
    void filesChanged(const QString& id);
private:
    void finish(const QString& message);
    bool stillValid(const ModUpdates::Context& now) const;
    Resolve m_resolve;
    std::function<QString()> m_cfKey;
    QString m_id, m_summary;
    ModUpdates::Context m_ctx;
    ModUpdates::Cancel m_cancel;
    QList<ModUpdates::Candidate> m_items;
};

} // namespace ShadowLauncher
