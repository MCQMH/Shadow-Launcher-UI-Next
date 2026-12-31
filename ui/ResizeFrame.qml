// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import ShadowLauncher.Next

// MCQMH: 无边框窗口的四边/四角拖拽缩放（PCL 同款：边 8px、角 13px）
// 无边框窗口没有系统边框，没有这一层就彻底无法调尺寸；过窄时内容会互相压住。
// 尺寸下限由 Main.qml 的 minimumWidth/minimumHeight（810×470，对齐 PCL）兜住，
// 这里只负责给出可点中的边缘热区。
Item {
    id: root
    property Window hostWindow: null
    readonly property int edge: 8
    readonly property int corner: 13

    function _resize(edges) {
        if (!root.hostWindow) return
        if (root.hostWindow.visibility !== Window.Windowed && root.hostWindow.visibility !== Window.Maximized) return
        root.hostWindow.startSystemResize(edges)
    }

    // ── 四条边 ──
    MouseArea {
        x: root.corner
        y: 0
        width: Math.max(0, root.width - root.corner * 2)
        height: root.edge
        cursorShape: Qt.SizeVerCursor
        acceptedButtons: Qt.LeftButton
        onPressed: root._resize(Qt.TopEdge)
    }
    MouseArea {
        x: root.corner
        y: root.height - root.edge
        width: Math.max(0, root.width - root.corner * 2)
        height: root.edge
        cursorShape: Qt.SizeVerCursor
        acceptedButtons: Qt.LeftButton
        onPressed: root._resize(Qt.BottomEdge)
    }
    MouseArea {
        x: 0
        y: root.corner
        width: root.edge
        height: Math.max(0, root.height - root.corner * 2)
        cursorShape: Qt.SizeHorCursor
        acceptedButtons: Qt.LeftButton
        onPressed: root._resize(Qt.LeftEdge)
    }
    MouseArea {
        x: root.width - root.edge
        y: root.corner
        width: root.edge
        height: Math.max(0, root.height - root.corner * 2)
        cursorShape: Qt.SizeHorCursor
        acceptedButtons: Qt.LeftButton
        onPressed: root._resize(Qt.RightEdge)
    }

    // ── 四个角 ──
    MouseArea {
        x: 0
        y: 0
        width: root.corner
        height: root.corner
        cursorShape: Qt.SizeFDiagCursor
        acceptedButtons: Qt.LeftButton
        onPressed: root._resize(Qt.TopEdge | Qt.LeftEdge)
    }
    MouseArea {
        x: root.width - root.corner
        y: 0
        width: root.corner
        height: root.corner
        cursorShape: Qt.SizeBDiagCursor
        acceptedButtons: Qt.LeftButton
        onPressed: root._resize(Qt.TopEdge | Qt.RightEdge)
    }
    MouseArea {
        x: 0
        y: root.height - root.corner
        width: root.corner
        height: root.corner
        cursorShape: Qt.SizeBDiagCursor
        acceptedButtons: Qt.LeftButton
        onPressed: root._resize(Qt.BottomEdge | Qt.LeftEdge)
    }
    MouseArea {
        x: root.width - root.corner
        y: root.height - root.corner
        width: root.corner
        height: root.corner
        cursorShape: Qt.SizeFDiagCursor
        acceptedButtons: Qt.LeftButton
        onPressed: root._resize(Qt.BottomEdge | Qt.RightEdge)
    }
}
