import QtQuick
import QtQuick.Controls

Rectangle {
    id: settingsSheet
    required property var themePalette
    visible: controller.settingsOpen
    anchors.fill: parent
    anchors.bottomMargin: 38
    color: themePalette.cardBg
    topLeftRadius: 14
    topRightRadius: 14
    bottomLeftRadius: 0
    bottomRightRadius: 0
    z: 60

    property string initialTheme: "dark"
    property string draftTheme: "dark"
    property string draftHotkey: "Alt+Space"
    property string draftPaths: ""
    property bool draftAuto: true

    function syncFromSettings() {
        initialTheme = settings.theme
        draftTheme = settings.theme
        draftHotkey = settings.hotkey
        draftPaths = settings.searchPathsCsv()
        draftAuto = settings.autostart
        hkInput.text = draftHotkey
        pathInput.text = draftPaths
    }

    function cancelAndClose() {
        settings.theme = initialTheme
        controller.setSettingsOpen(false)
    }

    Component.onCompleted: syncFromSettings()

    onVisibleChanged: {
        if (visible) {
            syncFromSettings()
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    Column {
        anchors.fill: parent
        anchors.margins: 22
        spacing: 16

        Row {
            width: parent.width
            spacing: 10
            Text {
                text: "Prism Preferences"
                color: themePalette.textPrimary
                font.family: "Inter"
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            Item { width: parent.width - 236; height: 1 }
            Rectangle {
                width: 72; height: 28; radius: 7
                color: cancelMa.containsMouse ? themePalette.rowHoverBg : themePalette.keycapBg
                border.width: 1; border.color: themePalette.keycapBorder
                Text {
                    anchors.centerIn: parent
                    text: "Cancel"
                    color: themePalette.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                }
                MouseArea {
                    id: cancelMa
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: settingsSheet.cancelAndClose()
                }
            }
        }

        Rectangle { width: parent.width; height: 1; color: themePalette.dividerColor }

        // Theme selector
        Column {
            width: parent.width
            spacing: 8
            Text {
                text: "Appearance Theme"
                color: themePalette.textSecondary
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.Medium
            }
            Row {
                spacing: 10
                Repeater {
                    model: [
                        { id: "dark", label: "Raycast Dark" },
                        { id: "amethyst", label: "Raycast Amethyst" },
                        { id: "light", label: "Raycast Light" }
                    ]
                    delegate: Rectangle {
                        width: 145; height: 36; radius: 8
                        readonly property bool active: settingsSheet.draftTheme === modelData.id
                        color: active ? themePalette.accentSoft : themePalette.elevatedBg
                        border.width: 1
                        border.color: active ? themePalette.accent : themePalette.borderColor
                        Text {
                            anchors.centerIn: parent
                            text: modelData.label
                            color: active ? themePalette.textPrimary : themePalette.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 13
                            font.weight: active ? Font.DemiBold : Font.Normal
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                settingsSheet.draftTheme = modelData.id
                                settings.theme = modelData.id
                            }
                        }
                    }
                }
            }
        }

        // Global Hotkey
        Column {
            width: parent.width
            spacing: 6
            Text {
                text: "Global Hotkey (e.g. Alt+Space, Ctrl+Alt+Space, Super+Space)"
                color: themePalette.textSecondary
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.Medium
            }
            Rectangle {
                width: parent.width; height: 38; radius: 8
                color: themePalette.elevatedBg
                border.width: 1; border.color: hkInput.activeFocus ? themePalette.accent : themePalette.borderColor
                TextInput {
                    id: hkInput
                    anchors.fill: parent
                    anchors.leftMargin: 12; anchors.rightMargin: 12
                    verticalAlignment: TextInput.AlignVCenter
                    onTextEdited: settingsSheet.draftHotkey = text
                    color: themePalette.textPrimary
                    selectionColor: themePalette.accentSoft
                    selectedTextColor: themePalette.textPrimary
                    font.family: "JetBrains Mono"
                    font.pixelSize: 13
                    selectByMouse: true
                    Keys.onEscapePressed: settingsSheet.cancelAndClose()
                }
            }
            Rectangle {
                visible: controller.hotkeyWarning !== ""
                width: parent.width
                height: hkWarnText.implicitHeight + 12
                radius: 6
                color: themePalette.accentSoft
                border.width: 1
                border.color: themePalette.accent
                Text {
                    id: hkWarnText
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    anchors.topMargin: 6
                    anchors.bottomMargin: 6
                    text: controller.hotkeyWarning
                    color: themePalette.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                }
            }
        }

        // Project Search Directories
        Column {
            width: parent.width
            spacing: 6
            Text {
                text: "Project & Workspace Search Directories (comma-separated)"
                color: themePalette.textSecondary
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.Medium
            }
            Rectangle {
                width: parent.width; height: 38; radius: 8
                color: themePalette.elevatedBg
                border.width: 1; border.color: pathInput.activeFocus ? themePalette.accent : themePalette.borderColor
                TextInput {
                    id: pathInput
                    anchors.fill: parent
                    anchors.leftMargin: 12; anchors.rightMargin: 12
                    verticalAlignment: TextInput.AlignVCenter
                    onTextEdited: settingsSheet.draftPaths = text
                    color: themePalette.textPrimary
                    selectionColor: themePalette.accentSoft
                    selectedTextColor: themePalette.textPrimary
                    font.family: "JetBrains Mono"
                    font.pixelSize: 12
                    selectByMouse: true
                    Keys.onEscapePressed: settingsSheet.cancelAndClose()
                }
            }
        }

        // Autostart toggle + Save
        Row {
            width: parent.width
            spacing: 12
            Rectangle {
                width: 224; height: 36; radius: 8
                color: themePalette.elevatedBg
                border.width: 1; border.color: settingsSheet.draftAuto ? themePalette.accent : themePalette.borderColor
                Row {
                    anchors.centerIn: parent
                    spacing: 8
                    Rectangle {
                        width: 14; height: 14; radius: 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: settingsSheet.draftAuto ? themePalette.accent : "transparent"
                        border.width: 1.5; border.color: settingsSheet.draftAuto ? themePalette.accent : themePalette.textMuted
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Launch at login (autostart)"
                        color: themePalette.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: settingsSheet.draftAuto = !settingsSheet.draftAuto
                }
            }

            Item { width: parent.width - 354; height: 1 }

            Rectangle {
                width: 118; height: 36; radius: 8
                color: themePalette.accent
                Text {
                    anchors.centerIn: parent
                    text: "Save & Apply"
                    color: "#ffffff"
                    font.family: "Inter"
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        settings.saveFromUi(settingsSheet.draftTheme, hkInput.text, pathInput.text, settingsSheet.draftAuto)
                        controller.setSettingsOpen(false)
                    }
                }
            }
        }
    }
}
