// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
// Shadow Launcher — Windows 任务栏进度条

#pragma once

#include <QObject>
#include <QString>

// MCQMH: 任务栏进度条（下载/安装时任务栏按钮上显示百分比，与 PCL 一致）
//
// 走 ITaskbarList3::SetProgressValue / SetProgressState，任务栏按钮直接显示进度，
// 不用在标题栏或托盘上另开一处。非 Windows 整类空实现，QML 照常调用。
class WinTaskbarBackend : public QObject
{
    Q_OBJECT

public:
    explicit WinTaskbarBackend(QObject* parent = nullptr);
    ~WinTaskbarBackend() override;

    // 承载窗口（取 HWND）。必须先 attach 一次。
    Q_INVOKABLE void attach(QObject* window);

    // 0..1 的总体进度。value<=0 视为「不定态」（任务栏显示滚动条），>=1 表示完成
    Q_INVOKABLE void setProgress(qreal value);

    // "normal" / "error" / "paused" / "indeterminate" / "none"
    Q_INVOKABLE void setState(const QString& state);

    // 清掉进度（回到无进度态）
    Q_INVOKABLE void clear();

private:
    void applyState(int tbpfState);

    quintptr m_hwnd = 0;
    void* m_taskbar = nullptr;   // ITaskbarList3*，避免头文件引入 windows.h
    bool m_comTried = false;
    bool m_comOwned = false;
};
