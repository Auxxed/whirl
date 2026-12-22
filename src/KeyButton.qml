import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A button that says which key does the same.
Button {
    id: button
    property string key: ""
    Material.roundedScale: theme.radius
    focusPolicy: Qt.NoFocus
    leftPadding: 18
    rightPadding: 18
    // Material ignores its foreground on a highlighted button, so the caption
    // is drawn here, in a color that reads on the accent.
    contentItem: Row {
        spacing: 10
        opacity: button.enabled ? 1 : .4
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: button.text
            font.pixelSize: 14
            font.bold: true
            color: button.highlighted ? theme.accentForeground : theme.foreground
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            visible: button.key !== ""
            text: button.key
            font.pixelSize: 12
            opacity: .6
            color: button.highlighted ? theme.accentForeground : theme.foreground
        }
    }
}
