import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Picks a folder on a connected phone: the phones first, then their storage
// and folders, one level at a time.
Popup {
    id: popup

    property bool rightToLeft: false
    property color secondary: theme.foreground
    property color errorColor: "red"
    readonly property bool typing: nameField.activeFocus
    readonly property bool atPhones: backend.browseLocation === ""
    // A phone's own top level holds only its storage, where no files can go.
    readonly property bool canUse: !atPhones && !backend.browsing && backend.browseError === ""
        && backend.browseLocation.split("/").filter(function(piece) { return piece !== "" }).length > 2

    anchors.centerIn: Overlay.overlay
    width: Math.min(560, Overlay.overlay ? Overlay.overlay.width - 48 : 560)
    height: Math.min(520, Overlay.overlay ? Overlay.overlay.height - 48 : 520)
    modal: true
    focus: true
    padding: 20
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    // It opens where the chosen folder is, or on the phone list.
    onOpened: {
        backend.browse(backend.phoneConnected ? backend.phoneFolder : "")
        list.forceActiveFocus()
    }

    function openCurrent() {
        if (list.currentIndex < 0 || list.count === 0)
            return
        backend.browseInto(popup.atPhones ? backend.phones[list.currentIndex].uri : backend.browseFolders[list.currentIndex])
    }

    function use() {
        if (!popup.canUse)
            return
        backend.useBrowsedFolder()
        popup.close()
    }

    function create() {
        if (nameField.text.trim() === "")
            return
        backend.makeFolder(nameField.text)
        nameField.text = ""
        list.forceActiveFocus()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12
        LayoutMirroring.enabled: popup.rightToLeft
        LayoutMirroring.childrenInherit: true

        Label {
            text: qsTr("Choose a folder on the phone")
            font.pixelSize: 18
            font.bold: true
        }
        Label {
            objectName: "browseLabel"
            Layout.fillWidth: true
            text: popup.atPhones ? qsTr("Phones") : backend.browseLabel
            color: popup.secondary
            elide: Text.ElideLeft
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: theme.colors.lighter_background || theme.colors.selection
            radius: Math.min(4, theme.radius)

            ListView {
                id: list
                objectName: "folderList"
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                focus: true
                spacing: 2
                model: popup.atPhones ? backend.phones : backend.browseFolders
                // A new listing starts at its top.
                onModelChanged: currentIndex = count > 0 ? 0 : -1
                Keys.onReturnPressed: popup.openCurrent()
                Keys.onEnterPressed: popup.openCurrent()
                Keys.onRightPressed: popup.openCurrent()
                Keys.onLeftPressed: backend.browseUp()
                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_Backspace) {
                        backend.browseUp()
                        event.accepted = true
                    } else if (event.key === Qt.Key_U && event.modifiers === Qt.NoModifier) {
                        popup.use()
                        event.accepted = true
                    } else if (event.key === Qt.Key_N && event.modifiers === Qt.NoModifier && !popup.atPhones) {
                        nameField.forceActiveFocus()
                        event.accepted = true
                    }
                }

                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: 36
                    radius: Math.min(4, theme.radius)
                    color: ListView.isCurrentItem ? theme.colors.selection : "transparent"

                    Label {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        verticalAlignment: Text.AlignVCenter
                        text: popup.atPhones ? modelData.name : modelData
                        elide: Text.ElideRight
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { list.currentIndex = index; list.forceActiveFocus() }
                        onDoubleClicked: popup.openCurrent()
                    }
                }
            }

            BusyIndicator {
                anchors.centerIn: parent
                running: backend.browsing
                visible: running
            }

            // An empty pane always says why.
            Label {
                anchors.fill: parent
                anchors.margins: 16
                visible: !backend.browsing && list.count === 0
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                color: backend.browseError !== "" ? popup.errorColor : popup.secondary
                text: backend.browseError !== "" ? qsTr("The phone did not answer: %1\nUnlock it, and allow access to its files if it asks.").arg(backend.browseError)
                    : popup.atPhones ? qsTr("No phone found. Connect it by USB, unlock it, and pick File transfer.")
                    : qsTr("No folders here.")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            visible: !popup.atPhones

            TextField {
                id: nameField
                objectName: "newFolderField"
                Layout.fillWidth: true
                placeholderText: qsTr("New folder")
                Material.roundedScale: theme.radius
                Keys.onReturnPressed: popup.create()
                Keys.onEnterPressed: popup.create()
                Keys.onEscapePressed: { text = ""; list.forceActiveFocus() }
            }
            Button {
                text: qsTr("Create")
                enabled: nameField.text.trim() !== "" && !backend.browsing
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: popup.create()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Button {
                text: qsTr("Up")
                enabled: !popup.atPhones
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: backend.browseUp()
            }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Cancel")
                flat: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: popup.close()
            }
            Button {
                id: useButton
                objectName: "useButton"
                text: qsTr("Use this folder")
                highlighted: true
                enabled: popup.canUse
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: popup.use()
                contentItem: Label {
                    text: useButton.text
                    font: useButton.font
                    color: useButton.enabled ? theme.accentForeground : popup.secondary
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: popup.secondary
            font.pixelSize: 12
            text: qsTr("Return opens a folder, Backspace goes up, N makes a new one, U uses this one, Escape cancels.")
        }
    }
}
