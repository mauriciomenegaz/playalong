import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 760
    height: 840
    minimumWidth: 600
    minimumHeight: 700
    visible: true
    title: "Play Along"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color secondary: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.65)
    readonly property color errorColor: theme.colors.red || "#f7768e"
    // Single-key shortcuts are off while a text field has the keyboard, so
    // typing a tempo or a folder name doesn't open dialogs.
    readonly property bool typing: tempoField.activeFocus || songField.activeFocus || folderPopup.typing
    readonly property bool dialogOpen: folderPopup.opened || help.opened

    // Every tempo as beats per minute, for the hint under the field.
    function bpmList() {
        let list = []
        for (let i = 0; i < backend.tempos.length; ++i)
            list.push(Math.round(backend.scoreTempo * backend.tempos[i] / 100).toLocaleString(Qt.locale(), 'f', 0))
        return list.join(" · ")
    }

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    // Closing the window rather than quitting outright lets MP3s being made
    // finish first.
    Shortcut { sequence: "Q"; enabled: !win.typing && !win.dialogOpen; onActivated: win.close() }
    Shortcut { sequence: "O"; enabled: !win.typing && !win.dialogOpen && !backend.running; onActivated: backend.openScore() }
    Shortcut { sequence: "F"; enabled: !win.typing && !win.dialogOpen && !backend.running && backend.gioFound; onActivated: folderPopup.open() }
    Shortcut { sequence: "T"; enabled: !win.typing && !win.dialogOpen && !backend.running; onActivated: tempoField.forceActiveFocus() }
    Shortcut { sequence: "N"; enabled: !win.typing && !win.dialogOpen && !backend.running && songField.visible; onActivated: songField.forceActiveFocus() }
    Shortcut { sequence: "C"; enabled: !win.typing && !win.dialogOpen && !backend.running; onActivated: backend.countIn = !backend.countIn }
    Shortcut { sequence: "M"; enabled: !win.typing && !win.dialogOpen && !backend.running; onActivated: backend.click = !backend.click }
    Shortcut { sequence: "Space"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.running ? backend.cancel() : backend.start() }
    Shortcut { sequence: "1"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.togglePart(0) }
    Shortcut { sequence: "2"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.togglePart(1) }
    Shortcut { sequence: "3"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.togglePart(2) }
    Shortcut { sequence: "4"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.togglePart(3) }
    Shortcut { sequence: "5"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.togglePart(4) }
    Shortcut { sequence: "6"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.togglePart(5) }
    Shortcut { sequence: "7"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.togglePart(6) }
    Shortcut { sequence: "8"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.togglePart(7) }
    Shortcut { sequence: "9"; enabled: !win.typing && !win.dialogOpen; onActivated: backend.togglePart(8) }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 24
            spacing: 20

            // What is missing comes first: without MuseScore nothing works.
            Label {
                objectName: "museScoreMissing"
                Layout.fillWidth: true
                visible: !backend.museScoreFound
                wrapMode: Text.Wrap
                color: win.errorColor
                text: qsTr("MuseScore is not installed. Install it (pacman -S musescore), or put its AppImage in ~/Applications, and open Play Along again.")
            }

            // The score.
            RowLayout {
                Layout.fillWidth: true
                spacing: 16

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Label {
                        text: qsTr("Score")
                        color: win.secondary
                        font.pixelSize: 13
                    }
                    Label {
                        objectName: "scoreTitle"
                        Layout.fillWidth: true
                        text: backend.loading ? qsTr("Reading the score…")
                            : backend.scorePath === "" ? qsTr("No score yet")
                            : backend.scoreTitle
                        font.pixelSize: 22
                        font.bold: backend.scorePath !== ""
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: backend.scorePath === "" ? qsTr("Open a MuseScore (.mscz) or MusicXML file.")
                            : qsTr("%1 · %2 BPM").arg(backend.scoreFile).arg(Math.round(backend.scoreTempo).toLocaleString(Qt.locale(), 'f', 0))
                        color: win.secondary
                        elide: Text.ElideMiddle
                    }
                }

                Button {
                    objectName: "openButton"
                    text: qsTr("Open score…")
                    enabled: !backend.running
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: backend.openScore()
                }
            }

            // The parts.
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                visible: backend.parts.length > 0

                Label {
                    text: qsTr("Parts in the MP3")
                    color: win.secondary
                    font.pixelSize: 13
                }
                Repeater {
                    model: backend.parts
                    delegate: CheckBox {
                        required property var modelData
                        required property int index
                        objectName: "part" + index
                        Layout.fillWidth: true
                        text: index < 9 ? qsTr("%1  %2").arg(index + 1).arg(modelData.name) : modelData.name
                        checked: modelData.selected
                        enabled: !backend.running
                        focusPolicy: Qt.NoFocus
                        onToggled: backend.setPartSelected(index, checked)
                    }
                }
                Label {
                    visible: !backend.parts.some(function(part) { return part.selected })
                    text: qsTr("Pick at least one part.")
                    color: win.errorColor
                }
            }

            // The tempos.
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                TextField {
                    id: tempoField
                    objectName: "tempoField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Tempos, in % of the score's tempo")
                    text: backend.temposText
                    enabled: !backend.running
                    Material.roundedScale: theme.radius
                    onTextEdited: backend.setTempos(text)
                    // Return and Escape hand the keyboard back to the window.
                    Keys.onReturnPressed: win.contentItem.forceActiveFocus()
                    Keys.onEscapePressed: win.contentItem.forceActiveFocus()
                }
                Label {
                    objectName: "tempoHint"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: backend.temposValid ? win.secondary : win.errorColor
                    text: !backend.temposValid ? qsTr("Write percentages from 10 to 200, separated by commas.")
                        : backend.scorePath === "" ? qsTr("%Ln MP3s, one per tempo.", "", backend.tempos.length)
                        : qsTr("%Ln MP3s, at %1 BPM.", "", backend.tempos.length).arg(win.bpmList())
                }
                // Clicks, as a part of their own that MuseScore plays along.
                Flow {
                    Layout.fillWidth: true
                    spacing: 16
                    CheckBox {
                        objectName: "countIn"
                        text: qsTr("Count-in bar")
                        checked: backend.countIn
                        enabled: !backend.running
                        focusPolicy: Qt.NoFocus
                        onToggled: backend.countIn = checked
                    }
                    CheckBox {
                        objectName: "click"
                        text: qsTr("Click on every beat")
                        checked: backend.click
                        enabled: !backend.running
                        focusPolicy: Qt.NoFocus
                        onToggled: backend.click = checked
                    }
                }
            }

            // Where the MP3s go: a folder for the song, inside a folder on the phone.
            RowLayout {
                Layout.fillWidth: true
                spacing: 16

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Label {
                        text: qsTr("Folder on the phone")
                        color: win.secondary
                        font.pixelSize: 13
                    }
                    Label {
                        objectName: "phoneFolder"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: backend.phoneFolder === "" ? qsTr("No folder chosen yet")
                            : backend.phoneFolderLabel
                        color: backend.phoneConnected || backend.phoneFolder === "" ? theme.foreground : win.secondary
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        visible: !backend.phoneConnected
                        color: win.secondary
                        text: !backend.gioFound ? qsTr("gio is missing, so phones can't be reached. Install gvfs-mtp.")
                            : backend.phones.length === 0 ? qsTr("Connect the phone by USB, unlock it, and pick File transfer.")
                            : backend.phoneFolder === "" ? qsTr("Choose where the MP3s go.")
                            : qsTr("That phone isn't connected.")
                    }
                }

                Button {
                    objectName: "folderButton"
                    text: qsTr("Choose folder…")
                    enabled: !backend.running && backend.gioFound
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: folderPopup.open()
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                visible: backend.scorePath !== ""

                TextField {
                    id: songField
                    objectName: "songField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Folder for this song")
                    text: backend.songFolder
                    enabled: !backend.running
                    Material.roundedScale: theme.radius
                    onTextEdited: backend.setSongFolder(text)
                    Keys.onReturnPressed: win.contentItem.forceActiveFocus()
                    Keys.onEscapePressed: win.contentItem.forceActiveFocus()
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: backend.songFolder === "" ? win.errorColor : win.secondary
                    text: backend.songFolder === "" ? qsTr("Name the song's folder.")
                        : backend.phoneFolder === "" ? qsTr("The MP3s go in a folder called %1.").arg(backend.songFolder)
                        : qsTr("The MP3s go to %1.").arg(backend.phoneFolderLabel + " › " + backend.songFolder)
                }
            }

            // The main action.
            Button {
                id: startButton
                objectName: "startButton"
                Layout.fillWidth: true
                text: backend.running ? qsTr("Stop")
                    : qsTr("Create %Ln MP3s", "", backend.tempos.length)
                highlighted: true
                enabled: backend.running || backend.canStart
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: backend.running ? backend.cancel() : backend.start()
                // A highlighted button colors its caption by Material's own
                // rule, not Material.foreground, so it can't read on every accent.
                contentItem: Label {
                    text: startButton.text
                    font: startButton.font
                    color: startButton.enabled ? theme.accentForeground : win.secondary
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Label {
                objectName: "message"
                Layout.fillWidth: true
                visible: text !== ""
                wrapMode: Text.Wrap
                text: backend.message
                color: backend.messageIsError ? win.errorColor : theme.foreground
            }

            // One line per MP3, as it is made.
            ListView {
                id: steps
                objectName: "steps"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: backend.steps
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width
                    height: 30
                    spacing: 12

                    Label {
                        Layout.preferredWidth: 56
                        text: qsTr("%1%").arg(modelData.tempo.toLocaleString(Qt.locale(), 'f', 0))
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.file
                        elide: Text.ElideMiddle
                        color: win.secondary
                    }
                    Label {
                        // Exporter::State: waiting, rendering, copying, done, failed.
                        text: [qsTr("Waiting"), qsTr("Rendering…"), qsTr("Copying…"), qsTr("Done"), qsTr("Failed")][modelData.state]
                        color: modelData.state === 4 ? win.errorColor
                             : modelData.state === 3 ? (theme.colors.green || theme.foreground)
                             : modelData.state === 0 ? win.secondary : theme.accent
                    }
                }

                Label {
                    anchors.fill: parent
                    visible: steps.count === 0
                    wrapMode: Text.Wrap
                    verticalAlignment: Text.AlignTop
                    color: win.secondary
                    text: qsTr("The MP3s are also kept on this computer, in %1.").arg(backend.pcFolder)
                }
            }
        }
    }

    PhoneFolderPopup {
        id: folderPopup
        objectName: "folderPopup"
        rightToLeft: win.rightToLeft
        secondary: win.secondary
        errorColor: win.errorColor
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "O", action: qsTr("Open a score") },
                    { keys: "1–9", action: qsTr("Put a part in or out of the MP3") },
                    { keys: "T", action: qsTr("Edit the tempos") },
                    { keys: "C", action: qsTr("Start with a bar of clicks, or not") },
                    { keys: "M", action: qsTr("Click on every beat, or not") },
                    { keys: "F", action: qsTr("Choose the folder on the phone") },
                    { keys: "N", action: qsTr("Name the song's folder") },
                    { keys: "Space", action: qsTr("Create the MP3s, or stop") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 64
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
