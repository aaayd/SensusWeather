// the rain radar: the last hour around the place, on a map that the service draws. Nothing moves until Play is pressed.
import QtQuick 2.0

Item {
    id: pg
    property var r: null                          // the service's answer
    property var known: []                        // names as the service has them, the largest first
    property var names: here && nameId === r.id ? pick(known, map.height) : []
    property int nameId: -1
    property int zoom: 7
    property int at: -1                           // the picture shown: a place in r.frames; -1 the newest
    property bool playing: false
    property int silent: 0
    property bool here: r !== null && r.lat !== null && r.zoom === zoom      // the answer is for this zoom
    property int count: here ? r.frames.length : 0
    property int shown_: count === 0 ? -1 : at < 0 || at >= count ? count - 1 : at
    property int side: 748
    property bool ready: count > 0

    function poll() {
        app.request("GET", "radar?zoom=" + zoom, function (o) {
            if (!o || !o.frames) { if (o || ++silent > 5) silent = 99; return }
            silent = 0
            if (r === null || JSON.stringify(o) !== JSON.stringify(r)) r = o
            if (o.lat !== null && o.map && o.id !== nameId) app.request("GET", "radar/names", function (n) { if (n && n.names) { known = n.names; nameId = n.id } })
        })
    }
    function mercator(lat) { var s = Math.sin(lat * Math.PI / 180); return 0.5 - Math.log((1 + s) / (1 - s)) / (4 * Math.PI) }
    function px(lon) { var d = lon - r.lon; if (d > 180) d -= 360; if (d < -180) d += 360; return side / 2 + d / 360 * Math.pow(2, r.zoom) * side }
    function py(lat) { return side / 2 + (mercator(lat) - mercator(r.lat)) * Math.pow(2, r.zoom) * side }
    // the largest places that have room, not over each other nor over the middle
    function pick(list, high) {
        var out = [], used = [[side / 2 - 70, side / 2 - 24, side / 2 + 70, side / 2 + 50]], top = (side - high) / 2 + 42
        for (var i = 0; i < list.length && out.length < (app.tile ? 9 : 16); i++) {
            var x = px(list[i][1 + 1] / 1000), y = py(list[i][1] / 1000), w = list[i][0].length * 11 + 16, b = [x - w / 2 - 6, y - 12, x + w / 2 + 6, y + 36], free = b[0] > 6 && b[2] < side - 6 && b[1] > top + 48 && b[3] < top + high - 90
            for (var k = 0; k < used.length && free; k++) if (b[0] < used[k][2] && b[2] > used[k][0] && b[1] < used[k][3] && b[3] > used[k][1]) free = false
            if (free) { used.push(b); out.push({ name: list[i][0], x: x, y: y }) }
        }
        return out
    }
    function picture(of) { return app.base + "radar/picture?of=" + of + "&id=" + r.id }
    function setZoom(z) { zoom = z; at = -1; playing = false; poll() }
    // a round length for the bar, and how many dots it takes
    property real perDot: here ? 40075 * Math.cos(r.lat * Math.PI / 180) / Math.pow(2, r.zoom) / side : 0      // km
    property bool miles: app.speedUnit === "mph"
    property int bar: { var most = 170 * perDot / (miles ? 1.609344 : 1), n = [500, 200, 100, 50, 20, 10, 5]; for (var i = 0; i < n.length; i++) if (n[i] <= most) return n[i]; return 2 }

    Timer { interval: pg.ready && pg.r.frames.length >= pg.r.all ? 3000 : 700; repeat: true; triggeredOnStart: true; running: app.onScreen; onTriggered: pg.poll() }
    Timer {
        interval: pg.shown_ === pg.count - 1 ? 1600 : 550; repeat: true; running: pg.playing && pg.count > 1 && app.onScreen
        onTriggered: pg.at = pg.shown_ >= pg.count - 1 ? 0 : pg.shown_ + 1
    }

    Head { id: head; title: "Rain radar"; sub: app.place ? app.place.name : ""; onBack: app.page = "" }
    T { anchors.right: parent.right; anchors.rightMargin: 24; y: app.tile ? 21 : 30; kind: "small"; text: "Radar: RainViewer.com" }
    Item {
        id: map
        objectName: "map"
        y: head.height; width: parent.width; height: parent.height - y; clip: true
        Rectangle { anchors.fill: parent; color: "#14202c" }
        Item {
            id: sheet
            visible: pg.here
            width: pg.side; height: pg.side; anchors.centerIn: parent; anchors.verticalCenterOffset: -42      // the middle of what the bar leaves free
            Image { objectName: "land"; anchors.fill: parent; asynchronous: true; cache: false; source: pg.here && pg.r.map ? pg.picture("map") : "" }
            Image { objectName: "cover"; anchors.fill: parent; asynchronous: true; cache: false; smooth: true; opacity: 0.45; source: pg.here && pg.r.cover ? pg.picture("cover") : "" }
            Repeater {
                model: 7                           // from the newest back, as they come: so none is loaded twice
                Image { property int nr: pg.count - 1 - index; objectName: "rain:" + index; width: pg.side; height: pg.side; asynchronous: true; cache: false; smooth: true; visible: nr >= 0 && nr === pg.shown_; opacity: 0.85; source: pg.here && nr >= 0 ? pg.picture(pg.r.frames[nr]) : "" }
            }
            Repeater {
                model: pg.names
                Item {
                    x: modelData.x; y: modelData.y
                    Rectangle { x: -4; y: -4; width: 8; height: 8; radius: 4; color: "#ffffff"; border.width: 1; border.color: "#101820" }
                    Text { anchors.horizontalCenter: parent.left; y: 5; font.pixelSize: 20; color: "#ffffff"; style: Text.Outline; styleColor: "#101820"; text: modelData.name }
                }
            }
            Rectangle {                            // the place, or the car
                visible: pg.here && pg.r.here !== undefined
                x: visible ? pg.px(pg.r.here[1]) - 13 : 0; y: visible ? pg.py(pg.r.here[0]) - 13 : 0
                width: 26; height: 26; radius: 13; color: "#ffffff"; border.width: 7; border.color: "#1f6db3"
            }
        }
        T {
            objectName: "note"
            visible: text !== ""; anchors.centerIn: parent; anchors.verticalCenterOffset: app.tile ? -84 : -110; width: parent.width - 120; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; style: Text.Outline; styleColor: "#101820"
            text: pg.ready ? "" : app.st && !app.st.online ? "Offline: turned off in the settings" : app.isCar && app.st && app.st.gps !== "ok" && !pg.here ? "The car does not know where it is yet"
                : pg.silent === 99 ? "Restart the car's screen to finish the update" : pg.r && pg.r.error !== "" ? (pg.r.error.indexOf("radar") >= 0 ? pg.r.error : "No connection to the radar service") : "Loading the radar..."
        }
        Row {                                      // what the colours mean
            visible: pg.ready && !app.tile; x: 16; y: 14; spacing: 0
            T { kind: "small"; text: "Light  "; style: Text.Outline; styleColor: "#101820" }
            Repeater { model: ["#88ddee", "#00a3e0", "#0077aa", "#005588", "#ffee00", "#ffaa00", "#ff4400", "#c10000", "#ff77ff"]; Rectangle { y: 5; width: 26; height: 18; color: modelData } }
            T { kind: "small"; text: "  Heavy"; style: Text.Outline; styleColor: "#101820" }
        }
        Item {
            visible: pg.here; anchors.right: parent.right; anchors.rightMargin: 20; y: 12; height: 34; width: pg.perDot > 0 ? pg.bar * (pg.miles ? 1.609344 : 1) / pg.perDot : 0
            T { anchors.horizontalCenter: parent.horizontalCenter; kind: "small"; style: Text.Outline; styleColor: "#101820"; text: pg.bar + (pg.miles ? " mi" : " km") }
            Rectangle { y: 28; width: parent.width; height: 4; color: "#ffffff"; border.width: 1; border.color: "#101820" }
        }
        Rectangle {
            anchors.bottom: parent.bottom; width: parent.width; height: 84; color: "#d0101820"
            Btn { objectName: "play"; x: 10; anchors.verticalCenter: parent.verticalCenter; kind: "icon"; on: pg.count > 1; icon: pg.playing ? "pause" : "play"; iconSize: 44; onClicked: { pg.playing = !pg.playing; if (pg.playing && pg.shown_ === pg.count - 1) pg.at = 0 } }
            T { objectName: "when"; x: 96; y: 12; font.bold: true; width: 240; text: pg.ready ? app.clock(pg.r.frames[pg.shown_]) : "" }
            T { x: 96; y: 44; kind: "small"; width: 240
                text: !pg.ready ? "" : pg.r.frames.length < pg.r.all ? "Loading " + pg.r.frames.length + " of " + pg.r.all : Math.max(0, Math.round((app.now - pg.r.frames[pg.shown_]) / 60)) + " min ago" }
            Row {
                x: 330; anchors.verticalCenter: parent.verticalCenter; spacing: 4
                Repeater { model: pg.count; Rectangle { width: 22; height: 60; color: "transparent"; Rectangle { anchors.centerIn: parent; width: 16; height: index === pg.shown_ ? 34 : 14; radius: 5; color: index === pg.shown_ ? "#ffffff" : "#80ffffff" } } }
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                Btn { objectName: "out"; kind: "soft"; width: 84; label: "\u2212"; on: pg.zoom > 5; onClicked: pg.setZoom(pg.zoom - 1) }
                Btn { objectName: "in"; kind: "soft"; width: 84; label: "+"; on: pg.zoom < 7; onClicked: pg.setZoom(pg.zoom + 1) }
            }
        }
    }
}
