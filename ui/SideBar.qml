// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import QtQuick.Layouts
import ShadowLauncher.Next

Item {
    id: root
    property bool narrow: false
    // ── 选中项用**稳定 key**，不用显示文案 ──
    // 以前这里直接存中文 label，StageShell 也拿 label 做 `=== "下载"` 判断。
    // 一旦文案进翻译（界面语言切换），判断值会跟着变成译文，整个路由直接失效。
    // 所以：key 是逻辑标识（永不翻译），label 才是给人看的（qsTr）。
    property string currentKey: "launch"
    /// 点击前停在哪一项。currentKey 会被点击立刻改掉，
    /// 外面需要「回到上一项」时只能靠这个（全局设置页退出还原用）。
    property string previousKey: "launch"
    property Window hostWindow: null
    /// 主菜单点击（StageShell 据此切换内容区页面）；传的是 key，不是文案
    signal navActivated(string key)
    // MCQMH: 是否给宽度变化加动画（全屏页收起侧栏时由外部置 false）
    property bool foldAnimate: true
    // MCQMH: 折叠/展开请求（由顶部方框图标触发，状态由 StageShell 持有）
    signal foldToggled()

    implicitWidth: narrow ? Theme.sideWNarrow : Theme.sideW
    // MCQMH: 折叠/展开时宽度平滑过渡；全屏页把侧栏收成 0 的切换由 StageShell 关掉动画
    Behavior on width {
        enabled: root.foldAnimate
        NumberAnimation { duration: Theme.durSlow; easing.type: Theme.easeEnter }
    }
    clip: true

    // ── 选中滑块（动效系统 P1）──
    // 之前每个导航项各自长一条 2px 竖条：切换是"一条缩回去、另一条长出来"，两段无关的动作。
    // 现在整块选中态是一个对象，切页时**从旧位置滑到新位置**，方向感直接读出来。
    // 几何由每个 row 自己上报（mapToItem 到本层），因为 ColumnLayout 会重排 y。
    property var _geom: ({})
    function reportGeom(key, item) {
        var pt = item.mapToItem(root, 0, 0)
        var m = {}
        for (var k in root._geom) m[k] = root._geom[k]
        m[key] = { y: pt.y, h: item.height }
        root._geom = m
    }
    readonly property var selGeom: root._geom[root.currentKey] || null
    readonly property int rowInset: root.narrow ? 8 : 12

    // MCQMH: 图标轨道态的悬停提示（tooltip）状态：文案 + 窗口内容层坐标
    property string tipLabel: ""
    property real tipX: 0
    property real tipY: 0
    // MCQMH: 提示气泡挂到窗口内容层（根部 clip: true，放里面会被裁掉）
    readonly property Item tipHost: (root.Window.window && root.Window.window.contentItem)
                                     ? root.Window.window.contentItem : root
    // MCQMH: 在图标右侧显示功能名提示
    function showTip(text, item) {
        if (!item || !text) return
        var p = item.mapToItem(root.tipHost, item.width, item.height / 2)
        root.tipLabel = text
        root.tipX = p.x + 8
        root.tipY = p.y
    }
    // MCQMH: 收起提示
    function hideTip() { root.tipLabel = "" }
    // MCQMH: 隐藏赞助项时若正停在那，退回启动（不留一个指向已消失项的高亮）
    onHideSponsorChanged: {
        if (root.hideSponsor && root.currentKey === "sponsor") root.currentKey = "launch"
        root.hideTip()
    }
    // MCQMH: 隐藏使用指南时同样把高亮退回启动
    onHideHelpChanged: {
        if (root.hideHelp && root.currentKey === "help") root.currentKey = "launch"
        root.hideTip()
    }

    // key：逻辑标识（路由判断用，永不翻译）；label：显示文案（走翻译）
    readonly property var mainItems: [
        { key: "launch",      ic: "play",     label: qsTr("启动"),     group: "main" },
        { key: "download",    ic: "download", label: qsTr("下载"),     group: "main" },
        { key: "multiplayer", ic: "globe",    label: qsTr("联机"),     group: "main" },
        { key: "settings",    ic: "settings", label: qsTr("设置"),     group: "main" }
    ]
    // MCQMH: 隐藏赞助入口（设置→关于里可切换，见 SettingsBackend.sponsorHidden）
    property bool hideSponsor: false
    // MCQMH: 隐藏侧栏「使用指南」（帮助文档）入口
    property bool hideHelp: false
    readonly property var subItems: {
        var all = [
            { key: "progress", ic: "list",      label: qsTr("下载进度"), group: "sub" },
            { key: "help",     ic: "book-open", label: qsTr("帮助文档"), group: "sub" },
            { key: "sponsor",  ic: "heart",     label: qsTr("赞助"),     group: "sub" },
        ]
        var out = []
        for (var i = 0; i < all.length; ++i) {
            var k = all[i].key
            if (k === "sponsor" && root.hideSponsor) continue
            if (k === "help" && root.hideHelp) continue
            out.push(all[i])
        }
        // MCQMH: 正在看被隐藏的项时 → 把高亮退回启动，避免滑块停在已不存在的项上
        return out
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.sidebar
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            property point pressPos
            onPressed: (m) => { pressPos = Qt.point(m.x, m.y) }
            onPositionChanged: (m) => {
                if (!pressed || !root.hostWindow) return
                root.hostWindow.x += m.x - pressPos.x
                root.hostWindow.y += m.y - pressPos.y
            }
        }
    }

    // 选中滑块：位于导航项之下，随 currentKey 滑动
    Item {
        id: selPill
        x: root.rowInset
        width: Math.max(0, root.width - root.rowInset * 2)
        visible: root.selGeom !== null
        y: root.selGeom ? root.selGeom.y : 0
        height: root.selGeom ? root.selGeom.h : 0

        Behavior on y { NumberAnimation { duration: Theme.durSlow; easing.type: Theme.easeEnter } }
        Behavior on height { NumberAnimation { duration: Theme.durSlow; easing.type: Theme.easeEnter } }

        Rectangle {
            anchors.fill: parent
            radius: Theme.rSm
            color: Theme.bgCard
        }
        // 左侧强调条跟着滑块一起走（不再是"旧的缩回去、新的长出来"）
        Rectangle {
            width: 2
            radius: 1
            anchors.left: parent.left
            anchors.leftMargin: -6
            anchors.verticalCenter: parent.verticalCenter
            height: parent.height * 0.42
            color: Theme.accent
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: root.narrow ? 8 : 12
        anchors.rightMargin: root.narrow ? 8 : 12
        anchors.topMargin: 16
        anchors.bottomMargin: 12
        spacing: 1

        // MCQMH: 顶部品牌行 —— 展开态「SHADOW + 方框按钮」，折叠态只剩居中的方框图标
        Item {
            id: brandRow
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            Layout.bottomMargin: 18

            Text {
                id: brandWord
                visible: !root.narrow
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                // 品牌名，不翻译（不加 qsTr 是有意的）
                text: "SHADOW"
                color: Theme.fg
                font.family: Theme.fontFamily
                font.pixelSize: 14
                font.weight: Font.Bold
                font.letterSpacing: 2.2
                leftPadding: 10
                // 启动动画的落点就是这里。打一次场景坐标，供核对（差 1px 交接就抖）。
                Component.onCompleted: {
                    var p = brandWord.mapToItem(null, 0, 0)
                    console.info("[启动动画] 侧栏字标 scene", p.x, p.y, brandWord.width, brandWord.height)
                }
            }

            // MCQMH: 折叠/展开按钮（沿用现有图标：lucide box）
            Rectangle {
                id: foldBtn
                width: 26
                height: 26
                radius: Theme.rSm
                anchors.verticalCenter: parent.verticalCenter
                // 展开态贴右，折叠态居中（轨道只有图标，不做偏置）
                x: root.narrow ? (parent.width - width) / 2 : (parent.width - width)
                color: foldHover.containsMouse ? Theme.bgHover : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.durFast; easing.type: Theme.easeStandard } }

                SIcon {
                    anchors.centerIn: parent
                    name: "box"
                    size: 15
                    color: (foldHover.containsMouse || root.narrow) ? Theme.fg : Theme.fg3
                }

                MouseArea {
                    id: foldHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.foldToggled()
                    // MCQMH: 悬停提示「收起/展开侧栏」
                    onContainsMouseChanged: {
                        if (containsMouse) root.showTip(root.narrow ? qsTr("展开侧栏") : qsTr("收起侧栏"), foldBtn)
                        else root.hideTip()
                    }
                }
            }
        }

        Repeater { model: root.mainItems; delegate: navRow }

        Item { Layout.preferredHeight: 12 }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.line
            visible: !root.narrow
        }
        Item { Layout.preferredHeight: 12 }

        Repeater { model: root.subItems; delegate: navRow }

        Item { Layout.fillHeight: true }

        Text {
            visible: !root.narrow
            // appVersion 已是可直接显示的完整串（含 v 前缀，见 src/version.h），此处禁止再做任何拼接装饰
            text: ((typeof backend !== "undefined" && backend) ? backend.appVersion : "")
            color: Theme.line3
            font.family: Theme.fontFamily
            font.pixelSize: 11
            leftPadding: 10
        }
    }

    Component {
        id: navRow
        Item {
            id: row
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            readonly property bool isMain: modelData.group === "main"
            // 子项（下载进度等）也能被高亮：选中态就是"当前导航项"
            readonly property bool sel: root.currentKey === modelData.key

            // 只画 hover 底色；选中底色由 root 的滑块统一提供
            Rectangle {
                anchors.fill: parent
                radius: Theme.rSm
                color: (!row.sel && rowHover.containsMouse) ? Theme.bgCard : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.durFast; easing.type: Theme.easeStandard } }
            }
            // 几何上报：ColumnLayout 重排 / 侧栏收窄都会改 y 与高度，跟着更新滑块位置
            function sync() { root.reportGeom(modelData.key, row) }
            Component.onCompleted: row.sync()
            onYChanged: row.sync()
            onHeightChanged: row.sync()
            // MCQMH: 行内布局改成锚点直排 —— RowLayout 下图标 HCenter 不生效（格子就 17 宽），折叠态会贴左
            Item {
                anchors.fill: parent
                anchors.leftMargin: root.narrow ? 0 : 10

                SIcon {
                    id: navIcon
                    name: modelData.ic
                    size: 17
                    color: row.sel ? Theme.fg : Theme.fg2
                    anchors.verticalCenter: parent.verticalCenter
                    // 折叠态在整行里居中；展开态贴左
                    x: root.narrow ? (parent.width - width) / 2 : 0
                    // 选中瞬间轻微弹一下（过冲缓动），提示"落到这一项了"
                    scale: row.sel ? 1.0 : 0.94
                    Behavior on scale { NumberAnimation { duration: Theme.durBase; easing.type: Theme.easePop } }
                }
                Text {
                    visible: !root.narrow
                    anchors.left: navIcon.right
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.label
                    color: row.sel ? Theme.fg : Theme.fg2
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    font.weight: row.sel ? Font.DemiBold : Font.Normal
                }
            }
            MouseArea {
                id: rowHover
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                // MCQMH: 折叠态（图标轨道）把光标放上去，提示该图标的功能名称
                onContainsMouseChanged: {
                    if (containsMouse && root.narrow) root.showTip(modelData.label, row)
                    else root.hideTip()
                }
                onClicked: {
                    // 主项才改高亮；子项也要发信号，否则「下载进度」这类子项完全点不动
                    // 只对主项记录：子项（下载进度等）不参与"上一项"还原
                    if (row.isMain) {
                        root.previousKey = root.currentKey
                        root.currentKey = modelData.key
                    }
                    root.navActivated(modelData.key)
                }
            }
        }
    }

    // MCQMH: 图标轨道态的悬停提示气泡（挂在窗口内容层，位置由 showTip 上报）
    Item {
        id: tipLayer
        parent: root.tipHost
        visible: root.tipLabel.length > 0
        z: 3000
        x: root.tipX
        y: root.tipY - height / 2
        width: tipBubble.width
        height: tipBubble.height
        opacity: visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durFast; easing.type: Theme.easeStandard } }

        Rectangle {
            id: tipBubble
            width: tipText.implicitWidth + 20
            height: tipText.implicitHeight + 12
            radius: Theme.rSm
            color: Theme.bgRaised
            border.width: 1
            border.color: Theme.line2

            Text {
                id: tipText
                anchors.centerIn: parent
                text: root.tipLabel
                color: Theme.fg
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
        }
    }

    // MCQMH: 折叠状态一变就收掉残留提示
    onNarrowChanged: root.hideTip()
}