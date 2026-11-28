import QtQuick
import QtQuick.Controls

Rectangle {
    id: actionsOverlay
    required property var themePalette
    visible: controller.actionsOpen
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    anchors.rightMargin: 12
    anchors.bottomMargin: 46
    width: 276
    height: Math.min(Math.max(80, parent.height - 54), Math.min(260, actionsList.contentHeight + 16))
    radius: 11
    color: themePalette.elevatedBg
    border.width: 1
    border.color: themePalette.rowSelectedBorder
    z: 50

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    ListView {
        id: actionsList
        anchors.fill: parent
        anchors.margins: 8
        clip: true
        spacing: 2
        model: controller.actionsModel
        currentIndex: controller.actionSelectedIndex

        delegate: Rectangle {
            id: actRow
            width: actionsList.width
            height: 34
            radius: 7
            readonly property bool isSel: index === controller.actionSelectedIndex
            color: isSel ? themePalette.rowSelectedBg : (actHover.containsMouse ? themePalette.rowHoverBg : "transparent")
            border.width: isSel ? 1 : 0
            border.color: themePalette.rowSelectedBorder

            Row {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 9

                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    source: "image://appicon/" + encodeURIComponent(model.iconId)
                    sourceSize.width: 32
                    sourceSize.height: 32
                    smooth: true
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 75
                    text: model.label
                    color: model.destructive ? "#f87171" : (actRow.isSel ? themePalette.textPrimary : themePalette.textSecondary)
                    font.family: "Inter"
                    font.pixelSize: 13
                    font.weight: actRow.isSel ? Font.DemiBold : Font.Medium
                    elide: Text.ElideRight
                }

                Rectangle {
                    visible: model.shortcut !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(24, kLabel.implicitWidth + 10)
                    height: 20
                    radius: 5
                    color: themePalette.keycapBg
                    border.width: 1
                    border.color: themePalette.keycapBorder
                    Text {
                        id: kLabel
                        anchors.centerIn: parent
                        text: model.shortcut
                        color: themePalette.keycapText
                        font.family: "JetBrains Mono"
                        font.pixelSize: 10
                    }
                }
            }

            MouseArea {
                id: actHover
                anchors.fill: parent
                hoverEnabled: true
                onPositionChanged: controller.setActionSelectedIndex(index)
                onClicked: controller.executeActionIndex(index)
            }
        }
    }
}
