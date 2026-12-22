import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Writes a wheel as what it is: a name, and one choice per line.
Popup {
    id: editor
    property string wheelId: ""
    property string original: ""
    readonly property real textWidth: Math.min(640, parent ? parent.width - 96 : 640)
    property bool asking: false
    property bool trashing: false
    readonly property bool dirty: nameField.text !== wheelId || area.text !== original

    function edit(id) {
        wheelId = id
        original = backend.wheelText(id)
        nameField.text = id
        area.text = original
        asking = false
        trashing = false
        open()
        if (id === "") nameField.forceActiveFocus()
        else area.forceActiveFocus()
    }
    function save() {
        if (backend.saveWheel(wheelId, nameField.text, area.text, original))
            close()
    }
    // Escape never throws text away: it asks, and a second one goes back.
    function leave() {
        if (trashing) trashing = false
        else if (asking) asking = false
        else if (dirty) asking = true
        else close()
    }

    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.NoAutoClose
    Overlay.modal: Rectangle { color: "#a0000000" }
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    contentItem: ColumnLayout {
        spacing: 14
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        Keys.onEscapePressed: editor.leave()

        TextField {
            id: nameField
            objectName: "nameField"
            Layout.fillWidth: true
            Layout.preferredWidth: editor.textWidth
            placeholderText: qsTr("What is this wheel for?")
            maximumLength: 40
            onAccepted: area.forceActiveFocus()
        }

        ScrollView {
            Layout.fillWidth: true
            // Its own width would be the longest line's, and a link is long.
            Layout.preferredWidth: editor.textWidth
            Layout.preferredHeight: Math.min(260, editor.Overlay.overlay ? editor.Overlay.overlay.height - 320 : 260)
            TextArea {
                id: area
                objectName: "area"
                placeholderText: qsTr("One choice per line")
                wrapMode: TextEdit.NoWrap
                textFormat: TextEdit.PlainText
                font.pixelSize: 14
                Keys.onPressed: event => {
                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && event.modifiers & Qt.ControlModifier) {
                        editor.save()
                        event.accepted = true
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.preferredWidth: editor.textWidth
            wrapMode: Text.Wrap
            font.pixelSize: 12
            color: theme.foreground
            opacity: .7
            text: qsTr("Start a line with an emoji to put it on the card. Add a link and a picture after bars: %1")
                  .arg("\u2068🍝 Pasta | https://… | ~/pasta.jpg\u2069")
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                Layout.fillWidth: true
                visible: editor.asking || editor.trashing
                text: editor.trashing ? qsTr("Move this wheel to the trash?") : qsTr("Save your changes?")
                font.bold: true
                elide: Text.ElideRight
            }
            KeyButton {
                objectName: "trash"
                visible: !editor.asking && !editor.trashing && editor.wheelId !== ""
                flat: true
                text: qsTr("Delete")
                onClicked: editor.trashing = true
            }
            Item { Layout.fillWidth: true; visible: !editor.asking && !editor.trashing }
            KeyButton {
                visible: !editor.asking && !editor.trashing
                flat: true
                text: qsTr("Cancel")
                key: "Esc"
                onClicked: editor.leave()
            }
            KeyButton {
                visible: editor.asking
                flat: true
                text: qsTr("Discard")
                onClicked: editor.close()
            }
            KeyButton {
                visible: editor.asking || editor.trashing
                flat: true
                text: qsTr("Go back")
                key: "Esc"
                onClicked: editor.leave()
            }
            KeyButton {
                visible: editor.trashing
                highlighted: true
                text: qsTr("Delete")
                onClicked: if (backend.trashWheel(editor.wheelId)) editor.close()
            }
            KeyButton {
                objectName: "save"
                visible: !editor.trashing
                highlighted: true
                text: qsTr("Save")
                key: "Ctrl+↵"
                onClicked: editor.save()
            }
        }
    }
}
