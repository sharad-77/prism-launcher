import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt5Compat.GraphicalEffects

Window {
    id: rootWindow
    width: 808
    height: Math.min(620, cardFrame.height + 48)
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.Tool | Qt.WindowStaysOnTopHint

    ThemePalette {
        id: themePalette
        themeName: settings.theme
    }

    onVisibleChanged: {
        if (visible && !controller.settingsOpen) {
            searchInput.forceActiveFocus()
            searchInput.selectAll()
        }
    }

    Timer {
        id: focusHideTimer
        interval: 90
        onTriggered: {
            if (!rootWindow.active && controller.windowVisible && !controller.settingsOpen &&
                x11Helper.shouldHideOnFocusLoss()) {
                controller.hideLauncher()
            }
        }
    }

    onActiveChanged: {
        if (!active && controller.windowVisible && !controller.settingsOpen) {
            if (x11Helper.shouldHideOnFocusLoss()) {
                focusHideTimer.restart()
            }
        } else if (active && !controller.settingsOpen) {
            focusHideTimer.stop()
            searchInput.forceActiveFocus()
        }
    }

    // Offscreen source rectangle for crisp GPU rounded DropShadow without blurring text inside cardFrame
    Rectangle {
        id: shadowSource
        x: 24
        y: 24
        width: 760
        height: cardFrame.height
        radius: 14
        color: themePalette.cardBg
        visible: false
    }

    DropShadow {
        anchors.fill: shadowSource
        source: shadowSource
        horizontalOffset: 0
        verticalOffset: 10
        radius: 26
        samples: 33
        color: themePalette.shadowColor
        transparentBorder: true
        cached: false
    }

    Rectangle {
        id: cardFrame
        x: 24
        y: 24
        width: 760
        height: mainCol.implicitHeight
        radius: 14
        color: themePalette.cardBg

        // Crisp 1px rounded frame drawn above header/footer/settings fills
        Rectangle {
            anchors.fill: parent
            radius: 14
            color: "transparent"
            border.width: 1
            border.color: themePalette.borderColor
            z: 100
        }

        function handleKeyPress(event) {
            if (event.key === Qt.Key_Escape) {
                if (controller.actionsOpen) {
                    controller.setActionsOpen(false)
                } else if (controller.settingsOpen) {
                    settingsView.cancelAndClose()
                    searchInput.forceActiveFocus()
                } else if (controller.mode !== "root" && controller.query === "") {
                    controller.exitMode()
                } else {
                    controller.hideLauncher()
                }
                event.accepted = true
                return true
            }
            if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_K) {
                controller.openActionsForSelected()
                event.accepted = true
                return true
            }
            if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_P) {
                controller.setPreviewVisible(!controller.previewVisible)
                event.accepted = true
                return true
            }
            if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Comma) {
                controller.setSettingsOpen(!controller.settingsOpen)
                event.accepted = true
                return true
            }
            if (!controller.settingsOpen) {
                if (event.key === Qt.Key_Down || (event.key === Qt.Key_Tab && !(event.modifiers & Qt.ShiftModifier))) {
                    controller.moveSelection(1)
                    event.accepted = true
                    return true
                } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Backtab) {
                    controller.moveSelection(-1)
                    event.accepted = true
                    return true
                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    controller.activateCurrent()
                    event.accepted = true
                    return true
                } else if ((event.modifiers & Qt.AltModifier) && event.key >= Qt.Key_1 && event.key <= Qt.Key_9) {
                    controller.activateIndex(event.key - Qt.Key_1)
                    event.accepted = true
                    return true
                } else if (event.key === Qt.Key_Backspace && searchInput.text === "" && controller.mode !== "root") {
                    controller.exitMode()
                    event.accepted = true
                    return true
                }
            }
            return false
        }

        Keys.onPressed: function(event) {
            handleKeyPress(event)
        }

        Column {
            id: mainCol
            width: parent.width

            // 1. Search Header Bar (56px)
            Item {
                visible: !controller.settingsOpen
                width: parent.width
                height: visible ? 56 : 0

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 14
                    spacing: 10

                    Image {
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: 18
                        Layout.preferredHeight: 18
                        fillMode: Image.PreserveAspectFit
                        source: "qrc:/icons/search.svg"
                        sourceSize.width: 36
                        sourceSize.height: 36
                    }

                    // Active Scoped Mode Pill
                    Rectangle {
                        visible: controller.mode !== "root"
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredHeight: 26
                        Layout.preferredWidth: modeRow.implicitWidth + 16
                        radius: 7
                        color: themePalette.accentSoft
                        border.width: 1
                        border.color: themePalette.accent

                        Row {
                            id: modeRow
                            anchors.centerIn: parent
                            spacing: 6
                            Text {
                                text: controller.modeLabel
                                color: themePalette.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: "×"
                                color: themePalette.accent
                                font.family: "Inter"
                                font.pixelSize: 13
                                font.weight: Font.Bold
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: controller.exitMode()
                        }
                    }

                    // Main Search Input
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            visible: searchInput.text === ""
                            text: controller.mode === "root"
                                  ? "Search apps, commands, windows (w ), clipboard (cb ), code, or math..."
                                  : ("Filter " + controller.modeLabel + "...")
                            color: themePalette.textMuted
                            font.family: "Inter"
                            font.pixelSize: 16
                            elide: Text.ElideRight
                        }

                        TextInput {
                            id: searchInput
                            anchors.fill: parent
                            verticalAlignment: TextInput.AlignVCenter
                            Keys.onPressed: function(event) {
                                cardFrame.handleKeyPress(event)
                            }
                            onTextEdited: {
                                if (controller.query !== text) {
                                    controller.query = text
                                }
                            }
                            Component.onCompleted: text = controller.query
                            color: themePalette.textPrimary
                            selectionColor: themePalette.accentSoft
                            selectedTextColor: themePalette.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 17
                            font.weight: Font.Normal
                            selectByMouse: true
                            clip: true

                            Connections {
                                target: controller
                                function onQueryChanged() {
                                    if (searchInput.text !== controller.query) {
                                        searchInput.text = controller.query
                                    }
                                }
                            }

                            cursorDelegate: Rectangle {
                                visible: searchInput.cursorVisible && searchInput.activeFocus
                                width: 2
                                height: 22
                                radius: 1
                                color: themePalette.accent
                                SequentialAnimation on opacity {
                                    loops: Animation.Infinite
                                    running: searchInput.activeFocus
                                    NumberAnimation { to: 0.15; duration: 480 }
                                    NumberAnimation { to: 1.0; duration: 480 }
                                }
                            }
                        }
                    }

                    // Split preview toggle button
                    Rectangle {
                        Layout.alignment: Qt.AlignVCenter
                        width: 28; height: 28; radius: 7
                        color: (controller.previewVisible || splitMa.containsMouse) ? themePalette.rowSelectedBg : "transparent"
                        border.width: controller.previewVisible ? 1 : 0
                        border.color: themePalette.rowSelectedBorder
                        Image {
                            anchors.centerIn: parent
                            width: 15; height: 15
                            source: "qrc:/icons/split.svg"
                            opacity: controller.previewVisible ? 1.0 : 0.65
                        }
                        MouseArea {
                            id: splitMa
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: controller.setPreviewVisible(!controller.previewVisible)
                        }
                    }

                    // Settings gear button
                    Rectangle {
                        Layout.alignment: Qt.AlignVCenter
                        width: 28; height: 28; radius: 7
                        color: gearMa.containsMouse ? themePalette.rowSelectedBg : "transparent"
                        Image {
                            anchors.centerIn: parent
                            width: 15; height: 15
                            source: "qrc:/icons/gear.svg"
                            opacity: gearMa.containsMouse ? 1.0 : 0.65
                        }
                        MouseArea {
                            id: gearMa
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: controller.setSettingsOpen(!controller.settingsOpen)
                        }
                    }
                }
            }

            Rectangle {
                visible: !controller.settingsOpen
                width: parent.width
                height: 1
                color: themePalette.dividerColor
            }

            // 2. Raycast Inline Calculator Hero Card
            Item {
                visible: !controller.settingsOpen && controller.calcVisible
                width: parent.width
                height: visible ? 92 : 0

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 10
                    anchors.bottomMargin: 4
                    radius: 10
                    color: themePalette.elevatedBg
                    border.width: 1
                    border.color: themePalette.rowSelectedBorder

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 18
                        anchors.rightMargin: 18
                        spacing: 14

                        Column {
                            Layout.fillWidth: true
                            spacing: 4
                            Rectangle {
                                height: 20
                                width: calcCatTxt.implicitWidth + 14
                                radius: 5
                                color: themePalette.accentSoft
                                Text {
                                    id: calcCatTxt
                                    anchors.centerIn: parent
                                    text: controller.calcCategory
                                    color: themePalette.accent
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                            }
                            Text {
                                width: parent.width
                                text: controller.calcExpression
                                color: themePalette.textSecondary
                                font.family: "JetBrains Mono"
                                font.pixelSize: 14
                                elide: Text.ElideRight
                            }
                        }

                        Text {
                            text: "→"
                            color: themePalette.textMuted
                            font.family: "Inter"
                            font.pixelSize: 20
                        }

                        Column {
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                            spacing: 2
                            Text {
                                anchors.right: parent.right
                                text: controller.calcResult
                                color: themePalette.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 24
                                font.weight: Font.Bold
                            }
                            Text {
                                anchors.right: parent.right
                                text: "Press Enter to Copy"
                                color: themePalette.textMuted
                                font.family: "Inter"
                                font.pixelSize: 11
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: controller.copyCalculatorResult()
                    }
                }
            }

            // 3. Results List + Split Preview Pane
            Row {
                width: parent.width
                height: visible ? Math.min(controller.calcVisible ? 320 : 380, Math.max(120, resultsView.contentHeight + 16)) : 0
                visible: !controller.settingsOpen && (resultsView.count > 0 || controller.mode !== "root")

                // Left list pane
                ListView {
                    id: resultsView
                    width: controller.previewVisible ? (parent.width - 300) : parent.width
                    height: parent.height
                    topMargin: 6
                    bottomMargin: 8
                    clip: true
                    spacing: 2
                    boundsBehavior: Flickable.StopAtBounds
                    model: controller.resultsModel
                    currentIndex: controller.selectedIndex

                    onCurrentIndexChanged: {
                        if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
                    }

                    delegate: Column {
                        id: resultDelegate
                        width: resultsView.width
                        readonly property bool isSel: index === controller.selectedIndex

                        // Section Header
                        Item {
                            visible: model.showSection
                            width: parent.width
                            height: visible ? (index > 0 ? 28 : 24) : 0
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 18
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.verticalCenterOffset: index > 0 ? 2 : 0
                                text: model.section
                                color: themePalette.textMuted
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                        }

                        // Result Pill Row
                        Rectangle {
                            id: rowPill
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width - 16
                            height: 44
                            radius: 9
                            color: resultDelegate.isSel ? themePalette.rowSelectedBg : (rowMa.containsMouse ? themePalette.rowHoverBg : "transparent")
                            border.width: 1
                            border.color: resultDelegate.isSel ? themePalette.rowSelectedBorder : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 11

                                Image {
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    fillMode: Image.PreserveAspectFit
                                    source: "image://appicon/" + encodeURIComponent(model.iconId)
                                    sourceSize.width: 44
                                    sourceSize.height: 44
                                    smooth: true
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    spacing: 8

                                    Text {
                                        text: model.title
                                        color: resultDelegate.isSel ? themePalette.textPrimary : themePalette.textSecondary
                                        font.family: "Inter"
                                        font.pixelSize: 14
                                        font.weight: resultDelegate.isSel ? Font.DemiBold : Font.Medium
                                        elide: Text.ElideRight
                                        Layout.fillWidth: model.subtitle === ""
                                        Layout.maximumWidth: model.subtitle === "" ? 420 : (controller.previewVisible ? 200 : 320)
                                    }

                                    Text {
                                        visible: model.subtitle !== ""
                                        Layout.fillWidth: true
                                        text: model.subtitle
                                        color: themePalette.textMuted
                                        font.family: "Inter"
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }
                                }

                                // Subtle category tag
                                Text {
                                    visible: !controller.previewVisible && model.badge !== ""
                                    Layout.alignment: Qt.AlignVCenter
                                    text: model.badge
                                    color: themePalette.textMuted
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                }

                                // Shortcut keycap
                                Rectangle {
                                    visible: model.shortcutBadge !== ""
                                    Layout.alignment: Qt.AlignVCenter
                                    width: scText.implicitWidth + 12
                                    height: 22
                                    radius: 6
                                    color: themePalette.keycapBg
                                    border.width: 1
                                    border.color: themePalette.keycapBorder

                                    Text {
                                        id: scText
                                        anchors.centerIn: parent
                                        text: model.shortcutBadge
                                        color: resultDelegate.isSel ? themePalette.textPrimary : themePalette.keycapText
                                        font.family: "JetBrains Mono"
                                        font.pixelSize: 10
                                        font.weight: Font.Medium
                                    }
                                }
                            }

                            MouseArea {
                                id: rowMa
                                anchors.fill: parent
                                hoverEnabled: true
                                onPositionChanged: controller.setSelectedIndex(index)
                                onClicked: controller.activateIndex(index)
                            }
                        }
                    }
                }

                // Right Split Preview Pane (Raycast Style)
                Rectangle {
                    visible: controller.previewVisible
                    width: 300
                    height: parent.height
                    color: themePalette.footerBg

                    Rectangle {
                        width: 1
                        height: parent.height
                        anchors.left: parent.left
                        color: themePalette.dividerColor
                    }

                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 14
                        contentHeight: prevCol.implicitHeight
                        clip: true

                        Column {
                            id: prevCol
                            width: parent.width
                            spacing: 12

                            Text {
                                width: parent.width
                                text: controller.currentPreviewTitle
                                color: themePalette.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                                wrapMode: Text.WordWrap
                            }

                            Rectangle {
                                visible: controller.currentPreviewBody !== ""
                                width: parent.width
                                height: Math.min(200, Math.max(48, bodyText.implicitHeight + 20))
                                radius: 8
                                color: themePalette.elevatedBg
                                border.width: 1
                                border.color: themePalette.borderColor

                                Flickable {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    contentHeight: bodyText.implicitHeight
                                    clip: true
                                    Text {
                                        id: bodyText
                                        width: parent.width
                                        text: controller.currentPreviewBody
                                        color: themePalette.textSecondary
                                        font.family: controller.mode === "clipboard" ? "JetBrains Mono" : "Inter"
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }

                            Column {
                                width: parent.width
                                spacing: 7
                                Repeater {
                                    model: controller.currentPreviewMeta
                                    delegate: Row {
                                        width: parent.width
                                        spacing: 8
                                        Text {
                                            width: 82
                                            text: modelData.label
                                            color: themePalette.textMuted
                                            font.family: "Inter"
                                            font.pixelSize: 11
                                        }
                                        Text {
                                            width: parent.width - 90
                                            text: modelData.value
                                            color: themePalette.textSecondary
                                            font.family: "Inter"
                                            font.pixelSize: 11
                                            elide: Text.ElideMiddle
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Settings layout spacer
            Item {
                visible: controller.settingsOpen
                width: parent.width
                height: visible ? (controller.hotkeyWarning !== "" ? 454 : 402) : 0
            }

            // Empty state for scoped modes
            Item {
                visible: !controller.settingsOpen && resultsView.count === 0 && controller.mode !== "root"
                width: parent.width
                height: 0
            }

            // 4. Bottom Raycast Action Footer Bar (38px)
            Rectangle {
                width: parent.width
                height: 38
                color: themePalette.footerBg
                topLeftRadius: 0
                topRightRadius: 0
                bottomLeftRadius: 14
                bottomRightRadius: 14

                Rectangle {
                    width: parent.width
                    height: 1
                    anchors.top: parent.top
                    color: themePalette.dividerColor
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 12
                    spacing: 10

                    Image {
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: 16
                        Layout.preferredHeight: 16
                        fillMode: Image.PreserveAspectFit
                        source: "qrc:/icons/prism-launcher.svg"
                        sourceSize.width: 32
                        sourceSize.height: 32
                    }

                    Text {
                        Layout.fillWidth: true
                        text: controller.footerStatus
                        color: themePalette.textMuted
                        font.family: "Inter"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }

                    // Primary Action Pill (`Open ↵`)
                    Rectangle {
                        Layout.alignment: Qt.AlignVCenter
                        height: 24
                        width: openActRow.implicitWidth + 14
                        radius: 6
                        color: openFootMa.containsMouse ? themePalette.rowSelectedBg : "transparent"

                        Row {
                            id: openActRow
                            anchors.centerIn: parent
                            spacing: 6
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: controller.primaryActionLabel
                                color: themePalette.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                            }
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 20; height: 18; radius: 4
                                color: themePalette.keycapBg
                                border.width: 1; border.color: themePalette.keycapBorder
                                Text {
                                    anchors.centerIn: parent
                                    text: "↵"
                                    color: themePalette.keycapText
                                    font.pixelSize: 11
                                }
                            }
                        }

                        MouseArea {
                            id: openFootMa
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: controller.activateCurrent()
                        }
                    }

                    Rectangle { width: 1; height: 14; color: themePalette.dividerColor }

                    // Actions Drawer Toggle (`Actions Ctrl+K`)
                    Rectangle {
                        Layout.alignment: Qt.AlignVCenter
                        height: 24
                        width: actFootRow.implicitWidth + 14
                        radius: 6
                        color: (controller.actionsOpen || actFootMa.containsMouse) ? themePalette.rowSelectedBg : "transparent"

                        Row {
                            id: actFootRow
                            anchors.centerIn: parent
                            spacing: 6
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "Actions"
                                color: themePalette.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 12
                            }
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 42; height: 18; radius: 4
                                color: themePalette.keycapBg
                                border.width: 1; border.color: themePalette.keycapBorder
                                Text {
                                    anchors.centerIn: parent
                                    text: "Ctrl+K"
                                    color: themePalette.keycapText
                                    font.family: "JetBrains Mono"
                                    font.pixelSize: 10
                                }
                            }
                        }

                        MouseArea {
                            id: actFootMa
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: controller.openActionsForSelected()
                        }
                    }
                }
            }
        }

        ActionsModal {
            themePalette: themePalette
        }

        SettingsView {
            id: settingsView
            themePalette: themePalette
        }
    }
}
