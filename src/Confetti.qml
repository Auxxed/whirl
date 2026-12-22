import QtQuick

// Paper thrown from the middle, falling under its own weight. Every piece is
// worked out from one clock, so there is a single animation to run.
Item {
    id: confetti
    property real time: 0
    property var pieces: []

    function burst() {
        const colors = [theme.accent, theme.colors.red, theme.colors.yellow, theme.colors.green, theme.colors.blue, theme.colors.magenta]
        const made = []
        for (let i = 0; i < 90; ++i) {
            const angle = -Math.PI / 2 + (Math.random() - .5) * 2.6
            const speed = 380 + Math.random() * 620
            made.push({ vx: Math.cos(angle) * speed, vy: Math.sin(angle) * speed, spin: (Math.random() - .5) * 1100,
                        size: 6 + Math.random() * 8, color: colors[i % colors.length] })
        }
        pieces = made
        clock.restart()
    }
    function clear() {
        clock.stop()
        pieces = []
    }

    NumberAnimation {
        id: clock
        target: confetti
        property: "time"
        from: 0
        to: 2.4
        duration: 2400
        onFinished: confetti.pieces = []
    }

    Repeater {
        model: confetti.pieces
        delegate: Rectangle {
            required property var modelData
            readonly property real t: confetti.time
            // Air drag: a piece covers less ground the longer it flies.
            readonly property real reach: (1 - Math.exp(-1.6 * t)) / 1.6
            x: confetti.width / 2 + modelData.vx * reach
            y: confetti.height / 2 + modelData.vy * reach + 330 * t * t
            width: modelData.size
            height: modelData.size * .55
            color: modelData.color
            rotation: modelData.spin * t
            opacity: Math.min(1, (2.4 - t) * 1.6)
        }
    }
}
