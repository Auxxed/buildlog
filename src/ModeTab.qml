import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One of the window's two views in the header, with an optional count.
Item {
    id: tab

    property alias text: label.text
    property int badge: 0
    property bool active: false
    // Qt.locale() follows the Omarchy language, but only a binding that
    // reads translator.language knows when to ask again.
    readonly property var loc: localeFor(translator.language)

    function localeFor(language) {
        return Qt.locale();
    }
    signal clicked

    implicitWidth: row.implicitWidth + 24
    implicitHeight: 52

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 8

        Label {
            id: label
            font.pixelSize: 15
            font.weight: tab.active ? Font.DemiBold : Font.Normal
            color: tab.active ? theme.foreground : theme.colors.muted
        }
        Rectangle {
            visible: tab.badge > 0
            implicitWidth: Math.max(20, count.implicitWidth + 10)
            implicitHeight: 20
            radius: Math.min(4, theme.radius)
            color: tab.active ? theme.accent : theme.colors.selection

            Label {
                id: count
                anchors.centerIn: parent
                text: tab.badge.toLocaleString(tab.loc, 'f', 0)
                color: tab.active ? theme.accentForeground : theme.foreground
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        height: 2
        color: theme.accent
        visible: tab.active
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: tab.clicked()
    }
}
