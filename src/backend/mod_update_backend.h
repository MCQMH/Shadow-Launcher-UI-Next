// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "../core/mod_updates.h"
#include <QObject>
#include <QMutex>
#include <QTimer>
#include <QVariantList>

namespace ShadowLauncher {

class ModUpdateBackend final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString versionId READ versionId NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString scope READ scope NOTIFY changed)
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QVariantList downloadItems READ downloadItems NOTIFY downloadItemsChanged)
    Q_PROPERTY(QVariantList downloadProgress READ downloadProgress NOTIFY progressChanged)
    Q_PROPERTY(qint64 downloadReceived READ downloadReceived NOTIFY progressChanged)
    Q_PROPERTY(qint64 downloadTotal READ downloadTotal NOTIFY downloadItemsChanged)
    Q_PROPERTY(qint64 downloadSpeed READ downloadSpeed NOTIFY progressChanged)
public:
    using Resolve = std::function<ModUpdates::Context(const QString&)>;
    ModUpdateBackend(Resolve resolve, std::function<QString()> cfKey, QObject* parent);
    ~ModUpdateBackend() override;

    Q_INVOKABLE void check(const QString& id);
    Q_INVOKABLE void apply(const QString& id, const QVariantList& indices);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearDownloadProgress();
    bool busy() const { return bool(m_cancel); }
    QString versionId() const { return m_id; }
    QString summary() const { return m_summary; }
    QString scope() const;
    QVariantList items() const;
    QVariantList downloadItems() const;
    QVariantList downloadProgress() const;
    qint64 downloadReceived() const;
    qint64 downloadTotal() const;
    qint64 downloadSpeed() const;
signals:
    void changed();
    void downloadItemsChanged();
    void progressChanged();
    void filesChanged(const QString& id);
private:
    void finish(const QString& message);
    bool stillValid(const ModUpdates::Context& now) const;
    void syncDownloadProgress();
    void finishDownload(const QString& message, ModUpdates::TransferStage stage);

    struct DownloadState {
        QMutex mutex;
        QList<ModUpdates::TransferProgress> progress;
    };

    Resolve m_resolve;
    std::function<QString()> m_cfKey;
    QString m_id, m_summary;
    ModUpdates::Context m_ctx;
    ModUpdates::Cancel m_cancel;
    QList<ModUpdates::Candidate> m_items;
    QList<ModUpdates::Candidate> m_downloadItems;
    QList<ModUpdates::TransferProgress> m_downloadProgress;
    std::shared_ptr<DownloadState> m_downloadState;
    QTimer m_progressTimer;
};

} // namespace ShadowLauncher
