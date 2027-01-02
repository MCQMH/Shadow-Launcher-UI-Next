// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
// Shadow Launcher — Windows 系统通知实现（托盘气泡）

#include "win_notify.h"

#include <QWindow>
#include <QCoreApplication>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <QDir>
#include <QFileInfo>
#endif

WinNotifyBackend::WinNotifyBackend(QObject* parent)
    : QObject(parent)
{
}

WinNotifyBackend::~WinNotifyBackend()
{
#ifdef Q_OS_WIN
    // 托盘图标必须由创建它的线程摘掉，否则退出后留下一个"幽灵"图标直到鼠标划过
    if (m_iconAdded && m_hwnd) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = reinterpret_cast<HWND>(m_hwnd);
        nid.uID = m_iconId;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        m_iconAdded = false;
    }
#endif
}

bool WinNotifyBackend::available() const
{
#ifdef Q_OS_WIN
    return m_hwnd != 0;
#else
    return false;
#endif
}

void WinNotifyBackend::attach(QObject* window)
{
#ifdef Q_OS_WIN
    auto* w = qobject_cast<QWindow*>(window);
    if (!w) return;
    const WId id = w->winId();
    if (!id) return;
    m_hwnd = static_cast<quintptr>(id);

    // MCQMH: 这里**不**改 AppUserModelID。通知卡片头部的应用名由 exe 自己的版本信息
    // 提供（app.rc 里 ProductName = "Shadow Launcher"），保持默认身份即可；
    // 显式设一个自造的 AUMID 等于给进程换了个"包名"，会让通知归到别的应用下列表里。
#else
    Q_UNUSED(window)
#endif
}

void WinNotifyBackend::notify(const QString& title, const QString& message, const QString& level)
{
#ifdef Q_OS_WIN
    if (!m_hwnd || title.isEmpty()) return;

    HWND hwnd = reinterpret_cast<HWND>(m_hwnd);
    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    if (foregroundProcess == GetCurrentProcessId()) return;

    // 第一次发通知时把托盘图标挂上（气泡必须有图标宿主）
    if (!m_iconAdded) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd;
        nid.uID = m_iconId;
        nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
        nid.uCallbackMessage = WM_APP + 0x51;
        wcscpy_s(nid.szTip, L"Shadow Launcher");

        // 优先取 exe 自己的图标（app.rc 里的 IDI_ICON1），取不到退回系统默认图标
        const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        // 注意：Windows SDK 的 rpcndr.h 里 small/large 是宏（会展开成 char），
        // 变量名绝对不能叫 small / large，否则编译直接报 "HICON followed by char"。
        HICON hIconSmall = nullptr;
        HICON hIconLarge = nullptr;
        if (ExtractIconExW(reinterpret_cast<LPCWSTR>(exe.utf16()), 0, &hIconLarge, &hIconSmall, 1) > 0) {
            nid.hIcon = hIconSmall ? hIconSmall : hIconLarge;
        }
        if (!nid.hIcon) nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);

        if (Shell_NotifyIconW(NIM_ADD, &nid)) {
            m_iconAdded = true;
            // Win7+ 要求补一次 NIM_SETVERSION，否则气泡行为退回老版本
            NOTIFYICONDATAW ver = nid;
            ver.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &ver);
        }
        if (hIconSmall && hIconSmall != nid.hIcon) DestroyIcon(hIconSmall);
        if (hIconLarge && hIconLarge != nid.hIcon && hIconLarge != hIconSmall) DestroyIcon(hIconLarge);
        if (!m_iconAdded) return;   // 托盘没挂上就别继续，避免用无效 hWnd 发气泡
    }

    DWORD flags = NIIF_INFO;
    if (level == QLatin1String("error")) flags = NIIF_ERROR;
    else if (level == QLatin1String("warning")) flags = NIIF_WARNING;

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = m_iconId;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = flags;
    nid.uTimeout = 10000;

    const std::wstring wTitle = title.toStdWString();
    const std::wstring wMsg = message.toStdWString();
    wcsncpy_s(nid.szInfoTitle, wTitle.c_str(), _TRUNCATE);
    wcsncpy_s(nid.szInfo, wMsg.c_str(), _TRUNCATE);

    Shell_NotifyIconW(NIM_MODIFY, &nid);
#else
    Q_UNUSED(title)
    Q_UNUSED(message)
    Q_UNUSED(level)
#endif
}
