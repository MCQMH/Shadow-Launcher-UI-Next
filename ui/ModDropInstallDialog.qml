// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import ShadowLauncher.Next

// 从主页/任意页面拖入本地 Mod 后的确认弹窗（MCQMH 2026-01-02）
//
// 与 ResourceDetailPage 里那个「要安装此 Mod 吗？」不是一回事：那个绑在「下载一个项目」
// 的流程上，手上有项目元数据（page.item）；拖进来的本地文件没有项目页，全部信息只能
// 现场从 jar 里读（名字 / 描述 / 图标 / 加载器 / 要求的游戏版本）。
//
// 所以这里只做三件事：把文件列清楚、挑一个实例、告诉用户哪些可能对不上。
// 具体安装由 StageShell 的 installDroppedMods() 走下载列表的任务卡。
Popup {
    id: root

    // [{ path, fileName, name, desc, modId, loader, sizeText, icon, mcHint, parsed }]
    property var mods: []
    // [{ id, label, mcVersion, loaderType }]
    property var instances: []
    property int instIndex: -1

    signal accepted(string versionId)

    readonly property var curInst: (instIndex >= 0 && instIndex < instances.length)
                                   ? instances[instIndex] : null
    readonly property int badCount: {
        var n = 0
        for (var i = 0; i < mods.length; ++i)
            if (compatOf(mods[i]) !== "") n++
        return n
    }

    // 加载器 + 游戏版本的宽松比对：只抓「一眼就对不上」的情况。
    // 版本区间不解析（>= / ~ / * / 区间写法一律放过），否则解析错会天天误报。
    function normLoader(t) {
        var s = String(t || "").toLowerCase()
        if (s === "fabric") return "fabric"
        if (s === "forge") return "forge"
        if (s === "neoforge") return "neoforge"
        if (s === "quilt") return "quilt"
        return ""
    }
    function compatOf(m) {
        var inst = root.curInst
        if (!inst || !m) return ""
        var ml = String(m.loader || "").toLowerCase()
        var il = normLoader(inst.loaderType)
        if (ml !== "" && ml !== "unknown" && il !== "" && ml !== il) return "loader"
        var hint = String(m.mcHint || "")
        if (hint.length > 0 && inst.mcVersion) {
            if (!/[<>=~^*x]/i.test(hint)) {
                var list = hint.split("|")
                if (list.indexOf(String(inst.mcVersion)) < 0) return "mc"
            }
        }
        return ""
    }
    function compatText(m) {
        var why = root.compatOf(m)
        if (why === "loader") return qsTr("加载器不符")
        if (why === "mc") return qsTr("游戏版本不符")
        return ""
    }
    function openWith(list, insts, defaultIndex) {
        root.mods = list
        root.instances = insts
        root.instIndex = defaultIndex
        root.open()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(580, Math.max(0, (parent ? parent.width : 900) - 48))
    padding: 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    transformOrigin: Item.Center

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durBase; easing.type: Theme.easeEnter }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.durBase; easing.type: Theme.easeEnter }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.durFast; easing.type: Theme.easeExit }
            NumberAnimation { property: "scale"; from: 1; to: 0.98; duration: Theme.durFast; easing.type: Theme.easeExit }
        }
    }

    background: Rectangle {
        radius: Theme.rMd
        color: Theme.bgCard2
        border.width: 1
        border.color: Theme.line2
    }

    contentItem: Column {
        width: root.width
        padding: 18
        spacing: 12

        RowLayout {
            width: parent.width - 36
            spacing: 8
            Text {
                text: qsTr("要安装 Mod 吗")
                color: Theme.fg
                font.family: Theme.fontFamily
                font.pixelSize: 14
                font.weight: Font.DemiBold
            }
            Item { Layout.fillWidth: true }
            Text {
                text: qsTr("共 %1 个文件").arg(root.mods.length)
                color: Theme.fg3
                font.family: Theme.fontFamily
                font.pixelSize: 11
            }
        }

        // 列表：一次拖多个 jar 时这里可滚动
        Rectangle {
            width: parent.width - 36
            height: Math.min(58 * Math.max(1, root.mods.length), 290) + 2
            radius: Theme.rSm
            color: Theme.bgInput
            border.width: 1
            border.color: Theme.line

            ListView {
                id: modList
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                model: root.mods
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: SScrollBar {}

                delegate: Item {
                    id: rowItem
                    required property var modelData
                    required property int index
                    width: modList.width
                    height: 58

                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width - 24
                        anchors.horizontalCenter: parent.horizontalCenter
                        height: 1
                        color: Theme.line
                        visible: rowItem.index < root.mods.length - 1
                    }

                    Rectangle {
                        id: iconBox
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: 34
                        height: 34
                        radius: Theme.rSm
                        color: Theme.bgRaised
                        clip: true
                        Image {
                            anchors.fill: parent
                            visible: (rowItem.modelData.icon || "").length > 0
                            source: rowItem.modelData.icon || ""
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            sourceSize.width: 68
                            sourceSize.height: 68
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: (rowItem.modelData.icon || "").length === 0
                            text: ((rowItem.modelData.name || "?").charAt(0) || "?").toUpperCase()
                            color: Theme.fg3
                            font.family: Theme.fontFamily
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                        }
                    }

                    Column {
                        anchors.left: iconBox.right
                        anchors.leftMargin: 12
                        anchors.right: metaLeft.left
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3

                        RowLayout {
                            width: parent.width
                            spacing: 6
                            Text {
                                Layout.fillWidth: true
                                text: rowItem.modelData.name || rowItem.modelData.fileName || ""
                                color: Theme.fg
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            // 「可能不兼容」标黄，不阻止安装
                            Text {
                                visible: root.compatOf(rowItem.modelData) !== ""
                                text: root.compatText(rowItem.modelData)
                                color: Theme.warn
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                            }
                        }
                        Text {
                            width: parent.width
                            text: (rowItem.modelData.desc || "").length > 0
                                  ? rowItem.modelData.desc
                                  : qsTr("未读到描述文件，无法确认加载器与版本")
                            color: Theme.fg3
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            lineHeight: 1.15
                        }
                    }

                    Text {
                        id: metaLeft
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: rowItem.modelData.sizeText || ""
                        color: Theme.fg4
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }
                }
            }
        }

        // 目标实例：统一选一个，不逐个挑
        Row {
            width: parent.width - 36
            spacing: 10
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("安装到")
                color: Theme.fg2
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
            Item {
                width: parent.width - 60
                height: 34
                SSelect {
                    id: instSelect
                    anchors.fill: parent
                    fallback: root.instances.length > 0 ? qsTr("选择实例") : qsTr("还没有实例")
                    enabled: root.instances.length > 0
                    items: root.instances.map(function(it) { return it.label })
                    currentIndex: root.instIndex
                    onActivated: (index) => { root.instIndex = index }
                }
            }
        }

        Text {
            width: parent.width - 36
            visible: root.badCount > 0
            text: qsTr("其中 %1 个与所选实例对不上，装进去可能不生效，仍可继续。").arg(root.badCount)
            color: Theme.warn
            font.family: Theme.fontFamily
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }

        Text {
            width: parent.width - 36
            text: qsTr("同名文件会被覆盖；安装任务会出现在「下载进度」。")
            color: Theme.fg4
            font.family: Theme.fontFamily
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }

        Item {
            width: parent.width - 36
            height: 32
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                SButton {
                    kind: 1
                    height: 32
                    radius: 2
                    text: qsTr("取消")
                    onClicked: root.close()
                }
                SButton {
                    kind: 0
                    height: 32
                    radius: 2
                    text: root.mods.length > 1 ? qsTr("安装 %1 个").arg(root.mods.length) : qsTr("安装")
                    dimmed: !(root.instIndex >= 0 && root.instIndex < root.instances.length)
                    onClicked: {
                        if (root.instIndex < 0 || root.instIndex >= root.instances.length) return
                        var vid = root.instances[root.instIndex].id
                        root.close()
                        if (vid.length > 0) root.accepted(vid)
                    }
                }
            }
        }
    }
}
