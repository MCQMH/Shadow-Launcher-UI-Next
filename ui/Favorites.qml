// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
pragma Singleton
import QtQuick

// 收藏数据的唯一真源（MCQMH）。
// 资源库卡片、资源详情页、收藏页三处都要读写同一份，早先各自解析 JSON 导致
// "在详情页收藏了，卡片上看不出来"，这里统一成一个单例：
//   · 后端只负责把 JSON 存进 QSettings（favorites/v1）
//   · 本单例负责解析、清洗（数据包 / 整合包一律不收）、增删、收藏夹管理
//   · 任何改动都会 emit changed()，三处界面的绑定会一起刷新
QtObject {
    id: store

    readonly property var b: (typeof backend !== "undefined") ? backend : null

    // items: 每项 { key, type, slug, source, title, zh, desc, icon, dl, date, ver, folders:[fid] }
    property var items: []
    property var folders: [{ id: "default", name: qsTr("默认收藏夹"), color: "#f5c542", locked: true }]
    property string currentFolder: "default"

    signal changed()

    Component.onCompleted: store.reload()

    // ── 类型 ──
    // 数据包 / 整合包不进收藏：前者安装语义完全不同（要放进单个世界），
    // 后者是"整套实例"，塞进资源夹里既装不了也说不清。历史数据在 reload() 里清掉。
    function favable(type) {
        return type === "mod" || type === "shader" || type === "resourcepack"
    }
    function keyOf(type, slug) { return type + "|" + slug }

    // ── 持久化 ──
    function reload() {
        var txt = store.b ? store.b.favoritesJson() : ""
        if (txt === null || txt === undefined) txt = ""
        txt = String(txt)
        var d = null
        if (txt.length > 0) {
            try { d = JSON.parse(txt) } catch (e) { d = null }
        }
        if (!d || typeof d !== "object") d = null

        var list = []
        if (d && d.items && d.items.length !== undefined) {
            for (var i = 0; i < d.items.length; ++i) {
                var it = d.items[i] || null
                if (!it || !it.key || !store.favable(String(it.type || ""))) continue
                if (!it.folders || !it.folders.length) it.folders = [store.currentFolder || "default"]
                list.push(it)
            }
        }
        var fs = []
        if (d && d.folders && d.folders.length > 0) {
            for (var j = 0; j < d.folders.length; ++j) {
                var f = d.folders[j]
                if (f && f.id) fs.push(f)
            }
        }
        if (fs.length === 0) fs = [{ id: "default", name: qsTr("默认收藏夹"), color: "#f5c542", locked: true }]
        // 默认夹必须存在且锁死（不允许删改），否则收藏会落进一个不存在的目录
        var hasDefault = false
        for (var k = 0; k < fs.length; ++k) if (fs[k].id === "default") { fs[k].locked = true; hasDefault = true }
        if (!hasDefault) fs.unshift({ id: "default", name: qsTr("默认收藏夹"), color: "#f5c542", locked: true })

        var cur = (d && d.cur) ? String(d.cur) : "default"
        var curOk = false
        for (var m = 0; m < fs.length; ++m) if (fs[m].id === cur) curOk = true

        store.items = list
        store.folders = fs
        store.currentFolder = curOk ? cur : "default"
        store.changed()
    }

    function save() {
        if (store.b) {
            store.b.setFavoritesJson(JSON.stringify({
                v: 1,
                items: store.items,
                folders: store.folders,
                cur: store.currentFolder
            }))
        }
        store.changed()
    }

    // ── 查询 ──
    function hasKey(key) {
        for (var i = 0; i < store.items.length; ++i)
            if (store.items[i] && store.items[i].key === key) return true
        return false
    }
    function has(type, slug) { return store.hasKey(store.keyOf(type, slug)) }
    function itemByKey(key) {
        for (var i = 0; i < store.items.length; ++i)
            if (store.items[i] && store.items[i].key === key) return store.items[i]
        return null
    }
    function countOf(fid) {
        var n = 0
        for (var i = 0; i < store.items.length; ++i) {
            var it = store.items[i]
            if (!it || !it.folders) continue
            if (it.folders.indexOf(fid) >= 0) n++
        }
        return n
    }
    function folderName(fid) {
        for (var i = 0; i < store.folders.length; ++i)
            if (store.folders[i].id === fid) return store.folders[i].name
        return fid
    }

    // ── 增删 ──
    // 返回 true 表示这次确实新增了一条
    function add(type, slug, meta, folderId) {
        if (!store.favable(type) || !slug) return false
        var fid = folderId || store.currentFolder || "default"
        var key = store.keyOf(type, slug)
        var arr = store.items.slice()
        for (var i = 0; i < arr.length; ++i) {
            if (arr[i] && arr[i].key === key) {
                // 已在夹里：只补文件夹关联，不重复加
                if (!arr[i].folders) arr[i].folders = []
                if (arr[i].folders.indexOf(fid) < 0) {
                    var it0 = {}
                    for (var k in arr[i]) it0[k] = arr[i][k]
                    it0.folders = arr[i].folders.concat([fid])
                    arr[i] = it0
                    store.items = arr
                    store.save()
                }
                return false
            }
        }
        arr.push({
            key: key, type: type, slug: String(slug),
            source: (meta && meta.source) || "Modrinth",
            title: (meta && (meta.title || meta.zh)) || String(slug),
            zh: (meta && meta.zh) || "",
            desc: (meta && (meta.desc || meta.description)) || "",
            icon: (meta && (meta.icon || meta.iconUrl)) || "",
            dl: (meta && meta.downloads) || 0,
            date: (meta && meta.dateModified) || "",
            ver: (meta && meta.ver) || "",
            folders: [fid]
        })
        store.items = arr
        store.save()
        return true
    }

    function removeByKey(key) {
        var arr = []
        for (var i = 0; i < store.items.length; ++i)
            if (store.items[i] && store.items[i].key !== key) arr.push(store.items[i])
        store.items = arr
        store.save()
    }
    function removeFromFolder(key, fid) {
        var arr = []
        for (var i = 0; i < store.items.length; ++i) {
            var it = store.items[i]
            if (!it) continue
            if (it.key !== key) { arr.push(it); continue }
            var fs = (it.folders || []).slice()
            var p = fs.indexOf(fid)
            if (p >= 0) fs.splice(p, 1)
            if (fs.length === 0) continue          // 最后一个夹也移掉了 = 取消收藏
            var it2 = {}
            for (var k in it) it2[k] = it[k]
            it2.folders = fs
            arr.push(it2)
        }
        store.items = arr
        store.save()
    }
    // 收藏/取消收藏（按当前选中的收藏夹）。返回 true = 现在是已收藏
    function toggle(type, slug, meta) {
        if (!store.favable(type) || !slug) return false
        var key = store.keyOf(type, slug)
        if (store.hasKey(key)) { store.removeByKey(key); return false }
        store.add(type, slug, meta)
        return true
    }

    // ── 收藏夹 ──
    function setCurrent(fid) {
        for (var i = 0; i < store.folders.length; ++i) {
            if (store.folders[i].id === fid) {
                if (store.currentFolder !== fid) { store.currentFolder = fid; store.save() }
                return
            }
        }
    }
    function addFolder(name) {
        var n = String(name || "").trim()
        if (n.length === 0) return ""
        var id = "f" + Date.now()
        var fs = store.folders.slice()
        fs.push({ id: id, name: n, color: "#98a1ae", locked: false })
        store.folders = fs
        store.save()
        return id
    }
    function renameFolder(id, name) {
        var n = String(name || "").trim()
        if (n.length === 0) return
        var fs = []
        for (var i = 0; i < store.folders.length; ++i) {
            var f = store.folders[i]
            if (!f) continue
            if (f.id === id && !f.locked) {
                var f2 = {}
                for (var k in f) f2[k] = f[k]
                f2.name = n
                fs.push(f2)
            } else {
                fs.push(f)
            }
        }
        store.folders = fs
        store.save()
    }
    function removeFolder(id) {
        if (id === "default") return false
        var fs = []
        for (var i = 0; i < store.folders.length; ++i)
            if (store.folders[i] && store.folders[i].id !== id) fs.push(store.folders[i])
        store.folders = fs
        // 把这个夹里的项摘掉（摘空的项整条删除）
        var arr = []
        for (var j = 0; j < store.items.length; ++j) {
            var it = store.items[j]
            if (!it) continue
            var ids = (it.folders || []).filter(function (x) { return x !== id })
            if (ids.length === 0) continue
            var it2 = {}
            for (var k in it) it2[k] = it[k]
            it2.folders = ids
            arr.push(it2)
        }
        store.items = arr
        if (store.currentFolder === id) store.currentFolder = "default"
        store.save()
        return true
    }
}
