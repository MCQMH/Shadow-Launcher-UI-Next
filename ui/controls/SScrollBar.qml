// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
import QtQuick
import QtQuick.Controls.Basic
import ShadowLauncher.Next

// 全站统一的滚动条（MCQMH 2026-01-02）
//
// 外观按 Windows 11：没有轨道、没有上下箭头按钮，只有一根细圆头滑块；
// 行为也按 Windows 11：平时淡出，滚动或把光标压上去才显现，2 秒不动再淡出。
//
// 为什么不用默认 ScrollBar：默认样式是「一直显形 + 带轨道」的老式外观，
// 在半透明卡片列表上非常抢眼；项目里此前散着三种写法（6px 带轨道、裸默认、
// 自绘 3px 矩形），同一份界面能同时看到两种条。
//
// 覆盖式：它不参与布局宽度。列表行里右对齐的内容要么自己有内边距，
// 要么按 `width - bar.width` 让开（见 ResourceDetailPage.oldList 的注释）。
ScrollBar {
    id: bar

    policy: ScrollBar.AsNeeded
    // 命中区 10px，滑块本体 6px（左右各留 2px 空隙），比 Win11 略宽一点便于拖中
    implicitWidth: 10
    implicitHeight: 10
    padding: 2

    // 是否处于「刚滚过 / 刚悬停」的活跃期；超时就淡出
    property bool hot: false
    readonly property bool overHot: hoverH.hovered || bar.pressed
    readonly property int handleThickness: 6

    function wake() {
        bar.hot = true
        idle.restart()
    }

    opacity: (bar.hot || bar.overHot) ? 1 : 0
    Behavior on opacity {
        NumberAnimation { duration: Theme.durFast; easing.type: Theme.easeStandard }
    }

    // 2 秒不用就藏起来
    Timer {
        id: idle
        interval: 2000
        onTriggered: bar.hot = false
    }

    onPositionChanged: bar.wake()
    onSizeChanged: bar.wake()
    onActiveChanged: if (bar.active) bar.wake()
    onPressedChanged: if (bar.pressed) bar.wake()

    HoverHandler {
        id: hoverH
        onHoveredChanged: if (hoverH.hovered) bar.wake()
    }

    contentItem: Rectangle {
        implicitWidth: bar.handleThickness
        implicitHeight: bar.handleThickness
        radius: bar.handleThickness / 2
        color: (hoverH.hovered || bar.pressed) ? Theme.fg4 : Theme.line3
        Behavior on color {
            ColorAnimation { duration: Theme.durFast; easing.type: Theme.easeStandard }
        }
    }

    // Win11 没有轨道：整条底槽一律不画
    background: Item {}
}
