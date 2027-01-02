// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import ShadowLauncher.Next

Item {
    id: pane
    property var toast: null

    // 上层（SettingsPage）负责弹确认窗口：这里只负责"用户想开"这个意图
    signal requestEnableFavorites()

    readonly property var b: (typeof backend !== "undefined") ? backend : null
    readonly property var s: (pane.b ? pane.b.settings() : null)

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: col.height + 60
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds

        TapHandler { onTapped: pane.forceActiveFocus() }

        Column {
            id: col
            x: 40
            y: 4
            width: Math.min(900, flick.width - 80)
            spacing: 26

            SetGroup {
                width: parent.width
                title: qsTr("启动器")

                SetRow {
                    width: parent.width
                    label: qsTr("启动器内嵌登录")
                    desc: qsTr("在启动器窗口内完成微软登录，不弹系统浏览器")
                    SSwitch {
                        checked: pane.s ? pane.s.embeddedLoginEnabled : false
                        onToggled: (c) => { if (pane.s) pane.s.embeddedLoginEnabled = c }
                    }
                }

                // MCQMH: 「收藏」是预览功能，默认关；开启必须走确认弹窗（抄一句说明）
                SetRow {
                    width: parent.width
                    divider: false
                    label: qsTr("收藏")
                    desc: qsTr("启用预览版的收藏功能：侧栏「收藏」入口、资源卡片星标、详情页收藏按钮。关闭后数据保留。")
                    SSwitch {
                        id: favSwitch
                        checked: pane.s ? pane.s.favoritesEnabled : false
                        onToggled: (c) => {
                            if (c) {
                                // 先把开关弹回去：真正的开启发生在确认弹窗里，不能点一下就生效
                                favSwitch.checked = false
                                pane.requestEnableFavorites()
                            } else {
                                if (pane.s) pane.s.favoritesEnabled = false
                            }
                        }
                    }
                    // 设置值变化时把开关同步回来（弹窗取消、或在别处改过）
                    Binding {
                        target: favSwitch
                        property: "checked"
                        value: pane.s ? pane.s.favoritesEnabled : false
                        restoreMode: Binding.RestoreNone
                    }
                }
            }

        }
    }
}
