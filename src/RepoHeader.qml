import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The selected repo's name, where it lives, and the two ways into it.
ColumnLayout {
    id: header

    property string name
    property string path
    property string branch
    property string url
    signal terminal
    signal web

    spacing: 2

    Label {
        Layout.fillWidth: true
        text: header.name
        font.pixelSize: 24
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }
    Label {
        Layout.fillWidth: true
        text: header.branch !== "" ? qsTr("%1 on %2").arg(header.path).arg(header.branch) : header.path
        color: theme.colors.muted
        font.pixelSize: 13
        elide: Text.ElideMiddle
    }
    RowLayout {
        Layout.topMargin: 6
        spacing: 8

        Button {
            id: terminalButton
            objectName: "terminalButton"
            text: qsTr("Open in terminal")
            highlighted: true
            focusPolicy: Qt.NoFocus
            Material.roundedScale: theme.radius
            onClicked: header.terminal()
            // A highlighted button colors its caption by Material's own rule,
            // which can't be read on every accent.
            contentItem: Label {
                text: terminalButton.text
                font: terminalButton.font
                color: theme.accentForeground
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
        Button {
            text: qsTr("Open web page")
            flat: true
            visible: header.url !== ""
            focusPolicy: Qt.NoFocus
            Material.roundedScale: theme.radius
            onClicked: header.web()
        }
    }
}
