import QtQuick
import QtQuick.Shapes

// A strip of cards that slides past a pointer. `position` counts cards: at 12
// the twelfth is under the pointer, at 12.5 the pointer is between two. Only
// the cards near the pointer exist, and each is reused as the strip moves on.
Item {
    id: reel

    property var items: []
    property real position: 0
    // idle drifts, spinning runs, landed holds the pick, tossing throws it off.
    property string mode: "idle"
    property bool drifting: true
    readonly property int centerCell: Math.round(position)
    readonly property var centerChoice: items.length ? choiceAt(centerCell) : null

    signal spun(real from, real to, int duration, int delay)
    signal landed(var choice)
    signal tossed()

    readonly property int slots: 11
    readonly property real cardHeight: Math.min(height * .84, 640)
    readonly property real cardWidth: cardHeight * 2 / 3
    readonly property real pitch: cardWidth * 1.1
    readonly property int spinTime: 4400
    readonly property int windUp: 260

    // The order the cards come round in, and the cells a pick was put in.
    property var order: []
    property var landings: ({})
    property int target: 0

    function mod(a, n) { return ((a % n) + n) % n }

    function choiceAt(cell) {
        const index = landings[cell] !== undefined ? landings[cell] : order[mod(cell, order.length)]
        return items[index] || null
    }

    function load(choices) {
        motion.stop()
        hurryUp.stop()
        const shuffled = choices.map((_, i) => i)
        for (let i = shuffled.length - 1; i > 0; --i) {
            const j = Math.floor(Math.random() * (i + 1));
            [shuffled[i], shuffled[j]] = [shuffled[j], shuffled[i]]
        }
        // Emptied first, so no card looks up an old order in the new list.
        items = []
        landings = {}
        order = shuffled
        items = choices
        position = 0
        mode = "idle"
    }

    function spin(index) {
        if (!items.length || index < 0)
            return
        const start = Math.round(position)
        let cell = start + 38 + Math.floor(Math.random() * 6)
        // Don't stop next to a second copy of the pick when it can be helped.
        for (let tries = 0; tries < order.length && items.length > 3; ++tries, ++cell)
            if (order[mod(cell - 1, order.length)] !== index && order[mod(cell + 1, order.length)] !== index)
                break
        const kept = {}
        for (const at in landings)
            if (Math.abs(at - start) <= slots)
                kept[at] = landings[at]
        kept[cell] = index
        landings = kept
        target = cell
        mode = "spinning"
        windUpMove.to = position - .45
        // Coming to rest off center, almost on a neighbor, is half the fun.
        run.to = cell + (Math.random() < .5 ? -1 : 1) * (.12 + Math.random() * .3)
        spun(windUpMove.to, run.to, spinTime, windUp)
        motion.start()
    }

    // Straight to the end, for whoever can't take the suspense.
    function hurry() {
        if (mode !== "spinning" || hurryUp.running)
            return
        motion.stop()
        if (position < target - 3)
            position = target - 3
        hurryUp.start()
    }

    function toss() {
        if (mode === "landed")
            fling.start()
    }

    function finish() {
        mode = "landed"
        landed(choiceAt(target))
    }

    SequentialAnimation {
        id: motion
        NumberAnimation { id: windUpMove; target: reel; property: "position"; duration: reel.windUp; easing.type: Easing.InOutQuad }
        NumberAnimation { id: run; target: reel; property: "position"; duration: reel.spinTime; easing.type: Easing.OutQuart }
        NumberAnimation { target: reel; property: "position"; to: reel.target; duration: 320; easing.type: Easing.InOutBack }
        ScriptAction { script: reel.finish() }
    }
    SequentialAnimation {
        id: hurryUp
        NumberAnimation { target: reel; property: "position"; to: reel.target; duration: 420; easing.type: Easing.OutBack }
        ScriptAction { script: reel.finish() }
    }

    // While nobody has decided anything, the strip wanders by. It stops with
    // the window in the background, where it would only use power.
    FrameAnimation {
        running: reel.drifting && reel.mode === "idle" && reel.items.length > 1
        onTriggered: reel.position += Math.min(frameTime, .05) * .22
    }

    property real flingProgress: 0
    SequentialAnimation {
        id: fling
        ScriptAction { script: reel.mode = "tossing" }
        NumberAnimation { target: reel; property: "flingProgress"; from: 0; to: 1; duration: 420; easing.type: Easing.InBack }
        ScriptAction { script: { reel.tossed(); reel.flingProgress = 0 } }
    }

    // Everything is decoded once up front, so a card at full speed never
    // comes past blank.
    Repeater {
        model: Math.min(reel.items.length, 150)
        delegate: Image {
            required property int index
            source: reel.items[index] ? reel.items[index].image : ""
            sourceSize.width: 600
            asynchronous: true
            visible: false
        }
    }

    Repeater {
        model: reel.items.length ? reel.slots : 0
        delegate: ChoiceCard {
            id: card
            required property int index
            readonly property int first: Math.floor(reel.position) - Math.floor(reel.slots / 2)
            readonly property int cell: first + reel.mod(index - first, reel.slots)
            readonly property real offset: cell - reel.position
            readonly property real distance: Math.abs(offset)
            readonly property bool chosen: (reel.mode === "landed" || reel.mode === "tossing") && cell === reel.target

            objectName: chosen ? "chosen" : ""
            choice: reel.items.length ? reel.choiceAt(cell) : null
            lit: chosen && reel.mode === "landed"
            width: reel.cardWidth
            height: reel.cardHeight
            // The strip runs left to right in every language, like a reel.
            x: reel.width / 2 + offset * reel.pitch - width / 2
            y: (reel.height - height) / 2 + 10 + (chosen ? reel.flingProgress * reel.height * 1.2 : 0)
            z: 100 - distance
            rotation: chosen ? reel.flingProgress * 38 : 0
            opacity: chosen ? 1 - Math.max(0, reel.flingProgress) * .8
                            : reel.mode === "landed" || reel.mode === "tossing" ? .28 : 1 - Math.min(.75, distance * .2)
            scale: chosen ? 1.06 : 1 - Math.min(.3, distance * .07)
            Behavior on scale { enabled: reel.mode === "landed"; NumberAnimation { duration: 380; easing.type: Easing.OutBack; easing.overshoot: 3 } }
            Behavior on opacity { enabled: reel.mode === "landed"; NumberAnimation { duration: 250 } }

            transform: Rotation {
                origin.x: card.width / 2
                origin.y: card.height / 2
                axis { x: 0; y: 1; z: 0 }
                angle: Math.max(-42, Math.min(42, card.offset * -11))
            }
        }
    }

    // The pointer, knocked aside by every card that goes by.
    onCenterCellChanged: if (mode === "spinning") knock.restart()

    Shape {
        id: pointer
        objectName: "pointer"
        z: 200
        x: (reel.width - width) / 2
        y: (reel.height - reel.cardHeight) / 2 - height * .55
        width: 34
        height: 30
        transformOrigin: Item.Top
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: theme.accent
            strokeColor: theme.background
            strokeWidth: 3
            joinStyle: ShapePath.RoundJoin
            startX: 2; startY: 2
            PathLine { x: 32; y: 2 }
            PathLine { x: 17; y: 28 }
            PathLine { x: 2; y: 2 }
        }
        SequentialAnimation {
            id: knock
            NumberAnimation { target: pointer; property: "rotation"; to: 26; duration: 25 }
            NumberAnimation { target: pointer; property: "rotation"; to: 0; duration: 220; easing.type: Easing.OutBack }
        }
    }
}
