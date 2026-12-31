// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
// Shadow Launcher — Windows 系统通知（安装开始 / 出错 / 成功）

#pragma once

#include <QObject>
#include <QString>

// MCQMH: 接入 Windows 系统通知（三条：开始安装 / 安装Minecraft时出错 / 成功）
//
// 走 Shell_NotifyIcon 的 NIIF_* 气泡，而不是 WinRT Toast：Win10/11 会把托盘气泡
// 正常转成系统通知进操作中心，卡片头部的应用名取自可执行文件（「Shadow Launcher」），
// 正文第一行加粗的是标题、第二行是内容 —— 正好对上稿子画的那三张卡的结构。
// WinRT 那条路要求未打包应用预先注册 AppUserModelID 的快捷方式，缺了就不弹，
// 对一个刚性的"必须弹出来"的需求不如气泡稳。
//
// 非 Windows 平台整类是空实现（available() 恒为 false），QML 侧照常调用、静默跳过。
class WinNotifyBackend : public QObject
{
    Q_OBJECT

public:
    explicit WinNotifyBackend(QObject* parent = nullptr);
    ~WinNotifyBackend() override;

    // 窗口句柄宿主（内部只取 winId()）。必须先 attach 一次，气泡才有承载窗口接收回调。
    Q_INVOKABLE void attach(QObject* window);

    // 当前平台能否真发通知
    Q_INVOKABLE bool available() const;

    // level: "info" / "warning" / "error" → NIIF_INFO / NIIF_WARNING / NIIF_ERROR
    Q_INVOKABLE void notify(const QString& title, const QString& message,
                            const QString& level = QStringLiteral("info"));

private:
    // 用整数存 HWND，避免在头文件里把 windows.h 传染给所有包含者
    quintptr m_hwnd = 0;
    quint32 m_iconId = 0x534C;   // 'SL'
    bool m_iconAdded = false;
    bool m_identity = false;
};
