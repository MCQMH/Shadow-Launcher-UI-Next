// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import ShadowLauncher.Next

Popup {
    id: dialog
    required property var service
    required property string versionId
    required property var mods
    readonly property bool busy: !!service && service.busy
    readonly property var rows: service && service.versionId === versionId ? service.items : []
    property var selected: []
    readonly property var names: {
        var byFile = Object.create(null)
        for (const m of mods) byFile[m.fileName] = m.modName
        return byFile
    }
    function start() {
        if (!service) return
        selected = []
        open()
        if (!busy) service.check(versionId)
    }
    function toggle(i) {
        const next = selected.slice()
        const old = next.indexOf(i)
        if (old >= 0) next.splice(old, 1)
        else next.push(i)
        selected = next
    }
    function selectAll() {
        selected = selected.length === rows.length ? [] : rows.map((item, i) => i)
    }
    onRowsChanged: if (rows.length === 0) selected = []
    onVersionIdChanged: if (opened) close()
    anchors.centerIn: parent
    width: Math.min(684, parent.width - 20)
    height: Math.min(parent.height - 16, rows.length ? 194 + Math.min(5, rows.length) * 80 : 146)
    modal: true
    focus: true
    padding: 20
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle {
        radius: Theme.rMd
        color: Theme.bgCard2
        border.color: Theme.line2
    }
    contentItem: Item {
        Text {
            id: title
            text: qsTr("Mod 更新")
            font.family: Theme.fontFamily
            font.pixelSize: 16
            font.weight: Font.DemiBold
            color: Theme.fg
        }
        SElidedText {
            anchors.left: title.right
            anchors.leftMargin: 16
            anchors.right: parent.right
            anchors.verticalCenter: title.verticalCenter
            fullText: dialog.service ? dialog.service.scope : ""
            horizontalAlignment: Text.AlignRight
            font.pixelSize: 12
            color: Theme.fg2
        }
        SElidedText {
            y: 33
            width: parent.width
            fullText: dialog.service ? dialog.service.summary : ""
            font.pixelSize: 13
            color: Theme.fg
        }
        ListView {
            id: list
            y: 65
            width: parent.width
            height: Math.max(0, parent.height - 150)
            model: dialog.rows
            clip: true
            spacing: 6
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: CheckBox {
                id: choice
                required property int index
                required property var modelData
                objectName: "modUpdateChoice" + index
                width: list.width - 10
                height: 74
                readonly property bool disabledFile: modelData.file.toLowerCase().endsWith(".disabled")
                enabled: !dialog.busy
                checked: dialog.selected.indexOf(index) >= 0
                onToggled: dialog.toggle(index)
                Accessible.name: modelData.file + " " + modelData.current + " " + modelData.target
                background: Rectangle {
                    color: choice.hovered ? Theme.bgHover : Theme.bgCard
                    radius: Theme.rSm
                    border.color: choice.activeFocus ? Theme.accent : Theme.line2
                }
                indicator: Rectangle {
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    radius: 3
                    color: choice.checked ? Theme.accent : Theme.bgInput
                    border.color: choice.checked ? Theme.accent : Theme.line3
                    SIcon {
                        anchors.centerIn: parent
                        size: 12
                        name: "check"
                        color: Theme.accentFg
                        visible: choice.checked
                    }
                }
                contentItem: Item {
                    SElidedText {
                        x: 38
                        y: 1
                        width: Math.max(0, parent.width - 150)
                        fullText: dialog.names[choice.modelData.file] || choice.modelData.file
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: Theme.fg
                    }
                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        y: 2
                        text: choice.modelData.source
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.fg3
                    }
                    SElidedText {
                        x: 38
                        y: 23
                        width: Math.max(0, (parent.width - 60) / 2)
                        fullText: qsTr("当前 %1").arg(choice.modelData.current)
                        font.pixelSize: 12
                        color: Theme.fg2
                    }
                    SElidedText {
                        x: 50 + Math.max(0, (parent.width - 60) / 2)
                        y: 23
                        width: Math.max(0, (parent.width - 60) / 2)
                        fullText: qsTr("更新至 %1").arg(choice.modelData.target)
                        font.pixelSize: 12
                        color: Theme.accentText
                    }
                    SElidedText {
                        x: 38
                        y: 44
                        width: Math.max(0, parent.width - 48)
                        fullText: choice.disabledFile ? qsTr("已禁用 · %1").arg(choice.modelData.file)
                                                      : choice.modelData.file
                        elide: Text.ElideMiddle
                        font.pixelSize: 11
                        color: Theme.fg3
                    }
                }
            }
        }
        SElidedText {
            anchors.bottom: footer.top
            anchors.bottomMargin: 16
            width: parent.width
            visible: dialog.rows.length > 0
            fullText: qsTr("仅更新勾选项，保留旧文件和原启停状态。")
            font.pixelSize: 11
            color: Theme.fg3
        }
        Row {
            id: footer
            spacing: 8
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            SButton {
                objectName: "toggleAllModUpdates"
                kind: 1; radius: 2; height: 32
                visible: dialog.rows.length > 0 && !dialog.busy
                text: dialog.selected.length === dialog.rows.length ? qsTr("取消全选") : qsTr("全选")
                onClicked: dialog.selectAll()
            }
            SButton {
                kind: 1; radius: 2; height: 32
                visible: !dialog.busy
                text: qsTr("重新检查")
                onClicked: dialog.start()
            }
            SButton {
                kind: 1; radius: 2; height: 32
                text: dialog.busy ? qsTr("取消") : qsTr("关闭")
                onClicked: dialog.busy ? dialog.service.cancel() : dialog.close()
            }
            SButton {
                objectName: "applyModUpdates"
                radius: 2; height: 32; fontPx: 13
                visible: dialog.rows.length > 0 && !dialog.busy
                dimmed: dialog.selected.length === 0
                text: qsTr("更新选中项 (%1)").arg(dialog.selected.length)
                onClicked: dialog.service.apply(dialog.versionId, dialog.selected)
            }
        }
    }
}
