import QtQuick
import QtQuick.Effects

// One choice on the reel: its cover art, or a tinted card with its emoji.
Item {
    id: card
    property var choice: null
    property bool lit: false

    readonly property var tints: [theme.colors.red, theme.colors.orange, theme.colors.yellow, theme.colors.green,
                                  theme.colors.cyan, theme.colors.blue, theme.colors.magenta]
    readonly property color tint: tints[choice ? choice.tint : 0] || theme.accent
    // Qt.darker keeps the hue, so white reads on the card in every theme.
    readonly property color deep: Qt.hsla(tint.hslHue < 0 ? 0 : tint.hslHue, Math.min(tint.hslSaturation, .55), .22, 1)
    readonly property color soft: Qt.hsla(tint.hslHue < 0 ? 0 : tint.hslHue, Math.min(tint.hslSaturation, .6), .42, 1)

    Item {
        id: face
        anchors.fill: parent
        // Rounded windows get rounded cards; an Image has no radius of its own.
        layer.enabled: theme.radius > 0
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: mask
            maskThresholdMin: .5
            maskSpreadAtMin: 1
        }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: card.soft }
                GradientStop { position: 1; color: card.deep }
            }
        }

        Column {
            anchors.centerIn: parent
            width: parent.width - 24
            spacing: card.height * .05
            visible: art.status !== Image.Ready

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: card.choice ? card.choice.emoji || card.choice.name.charAt(0).toUpperCase() : ""
                color: "white"
                font.pixelSize: Math.max(12, Math.round(card.height * .27))
                font.bold: true
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                text: card.choice ? card.choice.name : ""
                color: "white"
                font.pixelSize: Math.max(10, Math.round(card.height * .06))
                font.bold: true
            }
        }

        Image {
            id: art
            objectName: "art"
            anchors.fill: parent
            source: card.choice ? card.choice.image : ""
            sourceSize.width: 600
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
        }
    }

    Rectangle {
        id: mask
        anchors.fill: parent
        radius: theme.radius
        visible: false
        layer.enabled: theme.radius > 0
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: -border.width
        color: "transparent"
        radius: theme.radius > 0 ? theme.radius + border.width : 0
        border.width: 4
        border.color: theme.accent
        opacity: card.lit ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 200 } }
    }
}
