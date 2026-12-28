// Lysview - the dashboard with its tiles, a browser, a game, and the place for the iPhone's picture.
//
// The window covers all 768 x 1024 pixels, see-through; view/shell.cpp sets the properties below. 748 x 856 of it are the app's in
// full view. view/screen.c draws the iPhone's picture over this page.
import QtQuick 2.0
import "Theme.js" as T

Item {
    id: plane
    width: 768; height: 1024

    property int safeX: 0
    property int safeY: 0
    property int safeWidth: 0
    property int safeHeight: 0
    property int freeY: 0                         // on the home screen a banner of the unit covers what is above
    property int layoutState: 0                   // 3: a place on the home screen, 4: full view
    property int car: 0                           // the car's CarPlay program. -2: another one than we know, -1: out of reach, 0: not found yet, 1: there, 2: with an iPhone
    property int size: 0                          // 0: the car's own, 1: full once the iPhone is unplugged, 2: full
    property int live: 0                          // 0: no, 1: the iPhone is asked, 2: its picture is there, below 0: why it ended
    property int pictureHeight: 0                 // of the iPhone's picture while it is on the screen
    property int under: 0                         // 1: that picture lies under this page, which has to be see-through there
    signal fullScreenAsked()
    signal command(int what, int value)           // 1: the full size, from the iPhone's next connection on; 2: show CarPlay, 0 ends it; 3: a finger comes down on it; 10 to 18: the browser (view/web.h)
    property int webState: 0                      // the browser's, see Browser.qml
    property int webProgress: 0
    property int webTyping: 0
    property string webUrl: ""
    property string webTitle: ""
    property bool large: size === 1 || size === 2 // what is wanted
    property bool full: layoutState === 4
    property bool showing: full && live === 2
    property date now: new Date()
    Timer { interval: 2000; repeat: true; triggeredOnStart: true; running: true; onTriggered: plane.now = new Date() }

    property string page: "home"                  // what full view shows: "home" the dashboard, "game", "web"
    onPageChanged: if (page !== "web") browser.close()
    onShowingChanged: if (showing) page = "home"
    function go(site) { page = "web"; browser.open(site) }
    onFullChanged: if (!full) { page = "home"; command(2, 0) }      // so the app always opens on its dashboard

    property string why: live === -1 ? "The car's CarPlay picture was not found." : live === -2 ? "The car's CarPlay program did not answer."
                       : live === -3 ? "The iPhone sent no picture." : live === -4 ? "The car has no second video decoder free." : ""
    property string carplay: {
        if (car === -2) return "This car has another CarPlay program. Nothing was changed."
        if (car === -1) return "The car's CarPlay program is out of reach. Nothing was changed."
        if (live === 1) return "Asking the iPhone for its picture. Tap to stop."
        if (live < 0) return why + " Tap to try once more."
        if (car === 0) return "Looking for the car's CarPlay program."
        if (car === 1) return waiting ? "Connect the iPhone. CarPlay opens here by itself." : "Connect the iPhone, then tap here."
        return size === 2 ? "The iPhone is connected. Tap to open."
             : "Opens small for now. For full view, unplug the iPhone and connect it again."
    }
    property bool waiting: false                  // CarPlay was tapped before the iPhone was there
    onCarChanged: if (car !== 1) waiting = false

    Rectangle {
        id: box
        objectName: "box"
        visible: plane.safeWidth > 0
        x: plane.safeX; y: plane.freeY
        width: plane.safeWidth; height: plane.safeY + plane.safeHeight - plane.freeY
        clip: true
        color: plane.showing && plane.under ? "transparent" : T.surface

        Item {
            anchors.fill: parent
            visible: !plane.showing
            Text {
                objectName: "clock"
                x: 36; y: 18; visible: !plane.full
                text: Qt.formatTime(plane.now, "hh:mm"); color: T.text; font.pixelSize: 64
            }
            Text {
                objectName: "heading"
                x: 36; y: 28; visible: plane.full && plane.page !== "web"
                text: plane.page === "game" ? "LIGHTS OFF" : "LYSVIEW"
                color: T.text; font.pixelSize: 38; font.bold: true
            }
            Text {
                objectName: "date"
                x: 36; y: 74; visible: plane.full && plane.page !== "web"; color: T.text2; font.pixelSize: 24
                text: Qt.formatTime(plane.now, "hh:mm") + "   " + Qt.formatDate(plane.now, "dddd d MMMM")
            }
            Item {
                id: board
                x: 36; y: 128; width: parent.width - 72; height: parent.height - y - 36
                visible: plane.full && plane.page === "home"
                property real one: (width - 48) / 4     // four columns, 16 apart
                property real two: one * 2 + 16
                Rectangle {                             // the big one
                    objectName: "carplayTile"
                    property string detail: plane.carplay
                    signal tapped()
                    width: board.two; height: 480; radius: 18; clip: true
                    opacity: enabled ? 1 : 0.6
                    enabled: plane.car > 0
                    gradient: Gradient {
                        GradientStop { position: 0; color: carplayPress.pressed ? T.line : "#060608" }
                        GradientStop { position: 1; color: carplayPress.pressed ? T.line : T.card }
                    }
                    Image { width: parent.width; height: 130; y: parent.height - height - 14; source: "car.png" }
                    Text { x: 24; y: 20; text: "CARPLAY\nFULL VIEW"; color: T.text; font.pixelSize: 38; font.bold: true; lineHeight: 0.9 }
                    Text { x: 24; y: 116; width: parent.width - 44; text: parent.detail; color: T.text2; font.pixelSize: 22; wrapMode: Text.WordWrap }
                    MouseArea { id: carplayPress; anchors.fill: parent; onClicked: parent.tapped() }
                    onTapped: {
                        if (plane.live === 1) { plane.command(2, 0); return }
                        if (!plane.large) plane.command(1, 1)
                        plane.waiting = plane.car === 1
                        plane.command(2, 1)
                    }
                }
                Tile { objectName: "newsTile"; x: board.two + 16; width: board.one; height: 232; name: "News"; picture: "news.png"; onTapped: plane.go("https://www.bbc.co.uk/news") }
                Tile { objectName: "wikiTile"; x: board.two + board.one + 32; width: board.one; height: 232; name: "Wikipedia"; picture: "wiki.png"; onTapped: plane.go("https://en.m.wikipedia.org/wiki/Main_Page") }
                Tile { objectName: "webTile"; x: board.two + 16; y: 248; width: board.two; height: 232; look: "primary"; name: "Browser"; detail: "The web"; picture: "web.png"; onTapped: plane.page = "web" }
                Tile { objectName: "videoTile"; y: 496; width: board.one; height: 196; name: "YouTube"; detail: "Coming soon"; picture: "video.png"; enabled: false; opacity: 0.75 }
                Tile { objectName: "gameTile"; x: board.one + 16; y: 496; width: board.one; height: 196; name: "Lights off"; picture: "game.png"; onTapped: plane.page = "game" }
                Tile {                                  // only says how it stands
                    objectName: "phoneTile"
                    x: board.two + 16; y: 496; width: board.two; height: 196; still: true
                    look: plane.car === 2 ? "light" : "card"; name: "iPhone"; picture: plane.car === 2 ? "phone_dark.png" : "phone.png"
                    detail: plane.car === 2 ? "Connected" : "Not connected"
                }
            }
            Text {
                objectName: "score"
                x: 36; y: 142; width: parent.width - 72; visible: plane.full && plane.page === "game"
                color: T.text2; font.pixelSize: 24
                text: game.won ? "All off after " + game.moves + " taps." : "A tap also turns the lights next to it. Taps: " + game.moves
            }
            Lights {
                id: game
                objectName: "game"
                x: 36; y: 192; width: parent.width - 72; height: 500
                visible: plane.full && plane.page === "game"
            }
            Browser {
                id: browser
                objectName: "browser"
                anchors.fill: parent
                visible: plane.full && plane.page === "web"
                state_: plane.webState; progress: plane.webProgress; typing: plane.webTyping === 1; url: plane.webUrl; title: plane.webTitle
                onCommand: plane.command(what, value)
                onLeaveAsked: plane.page = "home"
            }
            Text {
                x: 40; y: 122; width: parent.width - 80; visible: !plane.full
                color: T.text2; font.pixelSize: 28; wrapMode: Text.WordWrap
                text: plane.car === 2 ? "The iPhone is connected." : plane.car < 0 ? "This car's CarPlay cannot be used." : "Connect the iPhone for CarPlay."
            }
            Row {
                id: keys
                x: 36; spacing: 16
                anchors.bottom: parent.bottom; anchors.bottomMargin: 36
                Key { objectName: "back"; visible: plane.full && plane.page === "game"; width: (box.width - 72 - 16) / 2; label: "Dashboard"; onTapped: plane.page = "home" }
                Key { objectName: "newGame"; visible: plane.full && plane.page === "game"; width: (box.width - 72 - 16) / 2; label: "New game"; strong: game.won; onTapped: game.begin() }
                Key { objectName: "open"; visible: !plane.full; width: box.width - 72; label: "Open full view"; strong: true; onTapped: plane.fullScreenAsked() }
            }
        }

        Text {
            objectName: "again"
            x: 40; width: parent.width - 80
            anchors.bottom: parent.bottom; anchors.bottomMargin: 36
            visible: plane.showing && plane.large && plane.pictureHeight > 0 && plane.pictureHeight < 600
            color: T.text2; font.pixelSize: 24; wrapMode: Text.WordWrap
            text: "Unplug the iPhone and connect it again for the full size."
        }
        MouseArea { objectName: "touch"; anchors.fill: parent; enabled: plane.showing; onPressed: plane.command(3, 1) }
    }
}
