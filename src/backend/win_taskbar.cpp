// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
// Shadow Launcher — Windows 任务栏进度条实现

#include "win_taskbar.h"

#include <QWindow>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl.h>
#endif

namespace {
#ifdef Q_OS_WIN
constexpr int kTotal = 1000;   // 任务栏进度用千分比，够细且不需要浮点
#endif
}

WinTaskbarBackend::WinTaskbarBackend(QObject* parent)
    : QObject(parent)
{
}

WinTaskbarBackend::~WinTaskbarBackend()
{
#ifdef Q_OS_WIN
    if (m_taskbar) {
        auto* tb = static_cast<ITaskbarList3*>(m_taskbar);
        if (m_hwnd)
            tb->SetProgressState(reinterpret_cast<HWND>(m_hwnd), TBPF_NOPROGRESS);
        tb->Release();
        m_taskbar = nullptr;
    }
    if (m_comOwned) {
        CoUninitialize();
        m_comOwned = false;
    }
#endif
}

void WinTaskbarBackend::attach(QObject* window)
{
#ifdef Q_OS_WIN
    // MCQMH: 也能挂 QWidget。启动期的任务栏占位窗是 QWidget（QWindow 要自己管渲染，
    // 这里只需要一个进任务栏的 HWND），QML 那边传进来的仍然是 QWindow。
    WId id = 0;
    if (auto* w = qobject_cast<QWindow*>(window)) {
        id = w->winId();
    } else if (auto* widget = qobject_cast<QWidget*>(window)) {
        id = widget->winId();
    }
    if (!id) return;
    m_hwnd = static_cast<quintptr>(id);

    // 任务栏按钮的进度由 ITaskbarList3 提供；COM 已经在别处初始化过就不用重复
    if (!m_comTried) {
        m_comTried = true;
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        m_comOwned = SUCCEEDED(hr);
    }
    if (!m_taskbar) {
        ITaskbarList3* tb = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&tb))) && tb) {
            if (SUCCEEDED(tb->HrInit())) m_taskbar = tb;
            else tb->Release();
        }
    }
#else
    Q_UNUSED(window)
#endif
}

void WinTaskbarBackend::applyState(int tbpfState)
{
#ifdef Q_OS_WIN
    if (!m_taskbar || !m_hwnd) return;
    static_cast<ITaskbarList3*>(m_taskbar)
        ->SetProgressState(reinterpret_cast<HWND>(m_hwnd), static_cast<TBPFLAG>(tbpfState));
#else
    Q_UNUSED(tbpfState)
#endif
}

void WinTaskbarBackend::setProgress(qreal value)
{
#ifdef Q_OS_WIN
    if (!m_taskbar || !m_hwnd) return;
    auto* tb = static_cast<ITaskbarList3*>(m_taskbar);
    HWND hwnd = reinterpret_cast<HWND>(m_hwnd);

    if (value <= 0.0) {
        // 还不知道总大小：走不定态，任务栏上是来回滚动的条，比空着好看
        tb->SetProgressState(hwnd, TBPF_INDETERMINATE);
        return;
    }
    int permille = static_cast<int>(value * kTotal + 0.5);
    if (permille > kTotal) permille = kTotal;
    if (permille < 0) permille = 0;
    // 先设 NORMAL 再给值：状态为 NOPROGRESS/INDETERMINATE 时 SetProgressValue 不显示
    tb->SetProgressState(hwnd, TBPF_NORMAL);
    tb->SetProgressValue(hwnd, static_cast<ULONGLONG>(permille),
                         static_cast<ULONGLONG>(kTotal));
#else
    Q_UNUSED(value)
#endif
}

void WinTaskbarBackend::setState(const QString& state)
{
#ifdef Q_OS_WIN
    if (state == QLatin1String("error")) applyState(TBPF_ERROR);
    else if (state == QLatin1String("paused")) applyState(TBPF_PAUSED);
    else if (state == QLatin1String("indeterminate")) applyState(TBPF_INDETERMINATE);
    else if (state == QLatin1String("none")) applyState(TBPF_NOPROGRESS);
    else applyState(TBPF_NORMAL);
#else
    Q_UNUSED(state)
#endif
}

void WinTaskbarBackend::clear()
{
#ifdef Q_OS_WIN
    applyState(TBPF_NOPROGRESS);
#endif
}
