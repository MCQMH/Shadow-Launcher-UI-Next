// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import ShadowLauncher.Next

Window {
    id: appWindow
    visible: true
    flags: Qt.FramelessWindowHint | Qt.Window
    // MCQMH: 最小尺寸对齐 PCL（FormMain.xaml 的 MinWidth=810 / MinHeight=470）
    // 无边框窗口的拖动缩放由 ResizeFrame 提供，所以这里必须同时给出下限：
    // 没有下限时把窗口压窄，侧栏与内容区会互相压住（错位只在这一侧出现）。
    minimumWidth: 810
    minimumHeight: 470
    width: 1100
    height: 720
    title: "Shadow Launcher"
    // 窗口底色必须是**不透明的深色**，不能是 transparent：
    // 无边框 + DWM 圆角下，回退动画里内容会短暂留出 1~3px 的缝（位移/缩放各留一条），
    // 透明窗口在这些缝上露的是桌面/别的窗口 —— 用户看到的就是「一圈白边」。
    // 换成深色实底后，同样的缝露的是自己的底色，肉眼不可见；圆角仍由 DWM 裁，不受影响。
    color: "#08090d"

    // 首帧渲染完成由 C++ 置 true（main_release 的 frameSwapped）——
    // 启动动画必须等这一刻才开演，否则会在 QML 同步构建期间被"快进"掉。
    property bool firstFrame: false

    // MCQMH: 「准备就绪时才显示」（个性化最底部开关，C++ 传 bootWaitReady 进来）。
    // 开启时启动不弹封面窗，改由任务栏按钮 + 不定态进度当反馈；窗口由 C++ 先搬到屏幕外，
    // 首帧渲染完成后再搬回屏幕中央。这里只留一个状态标记供 C++ 判断是否还没就绪。
    // 不用 opacity/visible 来做：visible=false 不渲染（等不到首帧回调），
    // opacity=0 会让窗口变成 layered window，DWM 圆角就没了。
    property bool bootWaiting: (typeof bootWaitReady !== "undefined") ? bootWaitReady : false

    readonly property var windowSettings: (typeof backend !== "undefined" && backend) ? backend.settings() : null
    readonly property bool windowResizeEnabled: windowSettings ? windowSettings.windowResizeEnabled : false
    property bool geometryReady: false
    readonly property bool sizeOverride: Qt.application.arguments.indexOf("--ui-size") >= 0

    // 默认尺寸沿用原先的 1100×720 及小屏适配，重置时使用当前屏幕。
    function defaultWindowSize() {
        var lw = screen ? Math.floor(screen.width) : 0
        var lh = screen ? Math.floor(screen.height) : 0
        return Qt.size(lw > 0 && lw < 1000 ? Math.max(minimumWidth, lw - 40) : 1100,
                       lh > 0 && lh < 640 ? Math.max(minimumHeight, lh - 40) : 720)
    }
    function resetDefaultSize() {
        geometryReady = false
        saveWindowSizeTimer.stop()
        var size = defaultWindowSize()
        width = size.width
        height = size.height
        if (windowSettings && !sizeOverride) windowSettings.setSavedWindowSize(0, 0)
        geometryReady = true
    }
    function scheduleWindowSizeSave() {
        if (geometryReady && windowResizeEnabled && !sizeOverride && visibility === Window.Windowed)
            saveWindowSizeTimer.restart()
    }
    onWidthChanged: scheduleWindowSizeSave()
    onHeightChanged: scheduleWindowSizeSave()
    onClosing: if (saveWindowSizeTimer.running && windowSettings) {
        saveWindowSizeTimer.stop()
        windowSettings.setSavedWindowSize(width, height)
    }
    Timer {
        id: saveWindowSizeTimer
        interval: 350
        onTriggered: if (appWindow.windowSettings)
            appWindow.windowSettings.setSavedWindowSize(appWindow.width, appWindow.height)
    }

    Component.onCompleted: {
        var size = appWindow.defaultWindowSize()
        appWindow.width = size.width
        appWindow.height = size.height
        if (appWindow.windowSettings && appWindow.windowSettings.savedWindowWidth > 0
                && appWindow.windowSettings.savedWindowHeight > 0) {
            var screenWidth = appWindow.screen ? appWindow.screen.width : appWindow.windowSettings.savedWindowWidth
            var screenHeight = appWindow.screen ? appWindow.screen.height : appWindow.windowSettings.savedWindowHeight
            appWindow.width = Math.max(appWindow.minimumWidth, Math.min(screenWidth, appWindow.windowSettings.savedWindowWidth))
            appWindow.height = Math.max(appWindow.minimumHeight, Math.min(screenHeight, appWindow.windowSettings.savedWindowHeight))
        }
        var args = Qt.application.arguments
        var i = args.indexOf("--ui-size")
        if (i >= 0 && i + 1 < args.length) {
            var parts = args[i + 1].toLowerCase().split("x")
            if (parts.length === 2) {
                var w = parseInt(parts[0], 10)
                var h = parseInt(parts[1], 10)
                if (w > 0 && h > 0) { appWindow.width = w; appWindow.height = h }
            }
        }
        appWindow.geometryReady = true
    }

    StageShell {
        anchors.fill: parent
        hostWindow: appWindow
    }

    // MCQMH: 无边框窗口的边缘拖动缩放（放在最上层，只占 8/13px 的热区）
    ResizeFrame {
        anchors.fill: parent
        hostWindow: appWindow
        enabled: appWindow.windowResizeEnabled
        visible: enabled
        z: 9000
    }

    // 启动动画（方案 A）。盖在外壳上面，首帧上屏后自己演完、自己隐藏。
    // 关掉的条件（--no-intro / 系统减少动画 / 设置项）在 C++ 那边统一判定，这里只看 startupIntro。
    StartupIntro {
        anchors.fill: parent
        hostWindow: appWindow
        enabled: startupIntro
        firstFrame: appWindow.firstFrame
    }

    // 更新卡片预览（--ui-update-card）：独立置顶透明窗口，与真实安装卡片同形态。
    // 必须直接实例化同模块类型：用 Loader { source: "UpdateCardWindow.qml" } 会报
    // "No such file or directory"（qrc 模块内相对 URL 不按文件路径解析）。
    UpdateCardWindow {
        mode: Qt.application.arguments.indexOf("--ui-update-card") >= 0
    }
}