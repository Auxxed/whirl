import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Shapes

ApplicationWindow {
    id: win
    width: 1040
    height: 700
    minimumWidth: 640
    minimumHeight: 460
    visible: true
    title: "Whirl"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool talking: help.opened || editor.opened
    readonly property bool still: reel.mode === "idle" || reel.mode === "landed"
    readonly property var wheel: backend.wheels[backend.current] || null
    readonly property var pick: reel.mode === "landed" ? reel.centerChoice : null
    readonly property bool sounds: sound.available && !backend.muted
    // Which sentence goes with this landing, and how many picks in a row were
    // turned down to get here.
    property int quip: 0
    property int refusals: 0
    // The list changed during a spin or under a pick: reload before the next.
    property bool stale: false

    function wheelName(wheel) { return wheel.name || qsTr("Games") }

    function spin() {
        if (reel.mode === "spinning") {
            sound.stop()
            reel.hurry()
            return
        }
        if (!still)
            return
        if (stale || !reel.items.length)
            reload()
        confetti.clear()
        reel.spin(backend.pick())
    }
    function reload() {
        stale = false
        reel.load(backend.choices)
    }
    function selectWheel(index) {
        if (!still || index === backend.current)
            return
        refusals = 0
        confetti.clear()
        backend.selectWheel(index)
        reload()
    }
    function open() {
        if (pick && pick.link && backend.open(pick.link))
            leaving.start()
    }
    function toss() {
        if (!pick)
            return
        confetti.clear()
        ++refusals
        if (sounds) sound.toss()
        reel.toss()
    }
    function edit() {
        if (!still || !wheel)
            return
        if (wheel.editable) editor.edit(wheel.id)
        else toast.show(qsTr("Your games come from Steam and Lutris. Press N to make a wheel of your own."))
    }
    function bringBack() {
        if (!still || !backend.outTonight)
            return
        refusals = 0
        backend.bringBack()
        reload()
    }

    function quipText() {
        if (refusals >= 3)
            return [qsTr("You keep saying no. You already know what you want."),
                    qsTr("At this point the reel is just being polite."),
                    qsTr("Third time lucky was a while ago.")][quip % 3]
        return [qsTr("The reel has spoken."),
                qsTr("No take-backs. Well, a few take-backs."),
                qsTr("Fate picked this. Fate has questionable taste."),
                qsTr("Don't look at me like that."),
                qsTr("It was always going to be this one."),
                qsTr("Somewhere, a coin is jealous."),
                qsTr("Argue with it and it only gets worse."),
                qsTr("The other cards are taking it badly.")][quip % 8]
    }

    Component.onCompleted: reload()
    onActiveChanged: if (active) backend.refresh()

    Connections {
        target: backend
        function onChoicesChanged() {
            if (reel.mode === "idle") win.reload()
            else win.stale = true
        }
        function onFailed(problem, detail) {
            toast.show(problem === "open" ? qsTr("Couldn't open %1").arg(detail)
                     : problem === "read" ? qsTr("Couldn't read %1").arg(detail)
                     : problem === "save" ? qsTr("Couldn't save %1").arg(detail)
                     : problem === "trash" ? qsTr("Couldn't move %1 to the trash").arg(detail)
                     : problem === "exists" ? qsTr("There is already a wheel called %1").arg(detail)
                     : problem === "changed" ? qsTr("%1 was changed by another program. Copy your text, then open it again.").arg(detail)
                     : qsTr("Give the wheel a name, without a slash or a dot in front"))
        }
    }

    Shortcut { sequence: "?"; enabled: !editor.opened; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !editor.opened; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; enabled: !win.talking; onActivated: win.spin() }
    Shortcut { sequence: "Return"; enabled: !win.talking; onActivated: win.open() }
    Shortcut { sequence: "Enter"; enabled: !win.talking; onActivated: win.open() }
    Shortcut { sequence: "V"; enabled: !win.talking; onActivated: win.toss() }
    Shortcut { sequence: "U"; enabled: !win.talking; onActivated: win.bringBack() }
    Shortcut { sequence: "N"; enabled: !win.talking && win.still; onActivated: editor.edit("") }
    Shortcut { sequence: "E"; enabled: !win.talking; onActivated: win.edit() }
    Shortcut { sequence: "M"; enabled: !win.talking && sound.available; onActivated: win.toggleSound() }
    Shortcut { sequence: "Left"; enabled: !win.talking; onActivated: win.step(win.rightToLeft ? 1 : -1) }
    Shortcut { sequence: "Right"; enabled: !win.talking; onActivated: win.step(win.rightToLeft ? -1 : 1) }
    Instantiator {
        model: 9
        delegate: Shortcut {
            required property int index
            sequence: String(index + 1)
            enabled: !win.talking
            onActivated: if (index < backend.wheels.length) win.selectWheel(index)
        }
    }
    function step(by) {
        const count = backend.wheels.length
        if (count > 1)
            selectWheel((backend.current + by + count) % count)
    }
    function toggleSound() {
        backend.muted = !backend.muted
        if (backend.muted) sound.stop()
    }

    // Decided: the window bows out once the game or page is on its way.
    SequentialAnimation {
        id: leaving
        NumberAnimation { target: stage; property: "opacity"; to: 0; duration: 350 }
        ScriptAction { script: Qt.quit() }
    }

    // A glow behind the pointer that swells when the reel lands.
    Shape {
        id: glow
        anchors.horizontalCenter: parent.horizontalCenter
        y: reelArea.y + stage.y + reelArea.height / 2 - height / 2
        width: win.width
        height: width
        opacity: reel.mode === "landed" ? .30 : reel.mode === "spinning" ? .16 : .09
        scale: reel.mode === "landed" ? 1 : .75
        Behavior on opacity { NumberAnimation { duration: 500 } }
        Behavior on scale { NumberAnimation { duration: 700; easing.type: Easing.OutBack } }
        ShapePath {
            strokeWidth: -1
            fillGradient: RadialGradient {
                centerX: glow.width / 2; centerY: glow.height / 2; centerRadius: glow.width / 2
                focalX: centerX; focalY: centerY
                GradientStop { position: 0; color: theme.accent }
                GradientStop { position: 1; color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0) }
            }
            PathRectangle { width: glow.width; height: glow.height }
        }
    }

    Item {
        id: stage
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        // The wheels, in the middle while they fit and scrolling once they don't.
        Flickable {
            id: tabs
            anchors { top: parent.top; topMargin: 20; horizontalCenter: parent.horizontalCenter }
            width: Math.min(contentWidth, parent.width - 160)
            height: 36
            contentWidth: tabRow.width
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Row {
                id: tabRow
                spacing: 6
                Repeater {
                    model: backend.wheels
                    delegate: Rectangle {
                        id: tab
                        required property int index
                        required property var modelData
                        readonly property bool chosen: index === backend.current
                        objectName: "tab" + index
                        width: tabLabel.implicitWidth + 32
                        height: 36
                        radius: theme.radius
                        color: chosen ? theme.accent : tabMouse.containsMouse ? theme.colors.selection : "transparent"
                        Behavior on color { ColorAnimation { duration: 150 } }
                        // Keep the chosen one in view when the keys move past the edge.
                        onChosenChanged: if (chosen) tabs.contentX = Math.max(0, Math.min(x - 40, tabs.contentWidth - tabs.width))

                        Label {
                            id: tabLabel
                            anchors.centerIn: parent
                            text: win.wheelName(tab.modelData)
                            font.pixelSize: 14
                            font.bold: tab.chosen
                            color: tab.chosen ? theme.accentForeground : theme.foreground
                        }
                        MouseArea {
                            id: tabMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: win.selectWheel(tab.index)
                        }
                    }
                }
            }
        }

        Row {
            anchors { right: parent.right; rightMargin: 14; verticalCenter: tabs.verticalCenter }
            ToolButton {
                objectName: "mute"
                visible: sound.available
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                text: backend.muted ? "🔇" : "🔊"
                font.pixelSize: 15
                onClicked: win.toggleSound()
            }
            ToolButton {
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                text: "?"
                font.pixelSize: 16
                onClicked: help.open()
            }
        }

        Item {
            id: reelArea
            anchors { top: tabs.bottom; topMargin: 6; left: parent.left; right: parent.right; bottom: words.top }

            Reel {
                id: reel
                objectName: "reel"
                anchors.fill: parent
                drifting: win.active && !win.talking
                onSpun: (from, to, duration, delay) => { if (win.sounds) sound.spin(from, to, duration, delay) }
                onLanded: choice => {
                    win.quip = Math.floor(Math.random() * 24)
                    backend.landed(choice.name)
                    if (win.sounds) sound.land()
                    confetti.burst()
                    titlePop.restart()
                }
                // Off the wheel for the evening, and straight on to the next.
                onTossed: {
                    const name = choiceAt(target).name
                    backend.notTonight(name)
                    win.reload()
                    if (reel.items.length)
                        win.spin()
                }
            }

            // Nothing to spin: say why, and what to press.
            Label {
                objectName: "empty"
                anchors.centerIn: parent
                width: Math.min(parent.width - 64, 460)
                visible: reel.items.length === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                font.pixelSize: 20
                text: backend.outTonight ? qsTr("You turned down everything. Press U to bring it all back, or go to bed.")
                    : win.wheel ? qsTr("This wheel is empty. Press E to put something on it.")
                                : qsTr("No games found, and no wheels yet. Press N to make your first one.")
            }
        }

        ColumnLayout {
            id: words
            anchors { left: parent.left; right: parent.right; bottom: buttons.top; margins: 24; bottomMargin: 18 }
            spacing: 4

            Label {
                id: name
                objectName: "name"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: reel.centerChoice ? reel.centerChoice.name : ""
                font.pixelSize: 32
                font.bold: true
                color: win.pick ? theme.accent : theme.foreground
                opacity: win.pick ? 1 : reel.mode === "spinning" ? .8 : .45
                SequentialAnimation {
                    id: titlePop
                    NumberAnimation { target: name; property: "scale"; from: .8; to: 1; duration: 450; easing.type: Easing.OutBack; easing.overshoot: 3 }
                }
            }
            Label {
                objectName: "quip"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                font.pixelSize: 15
                opacity: .75
                text: win.pick ? win.quipText()
                    : reel.mode === "idle" && reel.items.length ? qsTr("Can't decide? Don't.") : " "
            }
        }

        Row {
            id: buttons
            anchors { bottom: footer.top; bottomMargin: 12; horizontalCenter: parent.horizontalCenter }
            spacing: 10

            KeyButton {
                objectName: "open"
                visible: win.pick !== null && win.pick.link !== ""
                highlighted: true
                text: win.pick && /^(steam|lutris):/.test(win.pick.link) ? qsTr("Play") : qsTr("Open")
                key: "↵"
                onClicked: win.open()
            }
            KeyButton {
                objectName: "spin"
                highlighted: !win.pick || win.pick.link === ""
                enabled: reel.items.length > 0 && reel.mode !== "tossing"
                text: reel.mode === "spinning" ? qsTr("Hurry up") : win.pick ? qsTr("Spin again") : qsTr("Spin")
                key: qsTr("Space")
                onClicked: win.spin()
            }
            KeyButton {
                objectName: "toss"
                visible: win.pick !== null
                text: qsTr("Not tonight")
                key: "V"
                onClicked: win.toss()
            }
        }

        Label {
            id: footer
            objectName: "footer"
            anchors { bottom: parent.bottom; bottomMargin: 14; horizontalCenter: parent.horizontalCenter }
            font.pixelSize: 12
            opacity: .6
            text: backend.outTonight ? qsTr("%Ln choices", "", backend.choices.length) + " · "
                                       + qsTr("%Ln out until tomorrow, U brings them back", "", backend.outTonight)
                                     : qsTr("%Ln choices", "", backend.choices.length)
        }
    }

    Confetti {
        id: confetti
        x: 0
        y: reelArea.y
        width: win.width
        height: reelArea.height
    }

    Rectangle {
        id: toast
        objectName: "toast"
        property alias text: toastLabel.text
        function show(message) {
            text = message
            opacity = 1
            fade.restart()
        }
        // Above the editor too, which is where a name can go wrong.
        parent: Overlay.overlay
        z: 1000
        anchors { horizontalCenter: parent ? parent.horizontalCenter : undefined; bottom: parent ? parent.bottom : undefined; bottomMargin: 24 }
        width: Math.min(toastLabel.implicitWidth + 40, win.width - 48)
        height: toastLabel.implicitHeight + 24
        radius: theme.radius
        color: theme.foreground
        opacity: 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
        Timer { id: fade; interval: 5000; onTriggered: toast.opacity = 0 }

        Label {
            id: toastLabel
            anchors.centerIn: parent
            width: Math.min(implicitWidth, win.width - 88)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: theme.background
        }
    }

    WheelEditor { id: editor; objectName: "editor" }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        // Material dims a dark window with white.
        Overlay.modal: Rectangle { color: "#a0000000" }
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: qsTr("Space"), action: qsTr("Spin, or hurry a spin along") },
                    { keys: "↵", action: qsTr("Open the pick and close Whirl") },
                    { keys: "V", action: qsTr("Not tonight: throw it off and spin again") },
                    { keys: "U", action: qsTr("Bring back everything thrown off") },
                    { keys: "← →  1–9", action: qsTr("Switch wheels") },
                    { keys: "N", action: qsTr("New wheel") },
                    { keys: "E", action: qsTr("Edit this wheel") },
                    { keys: "M", action: qsTr("Sound on or off") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 96
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
