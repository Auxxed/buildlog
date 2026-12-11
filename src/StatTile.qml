import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One of the week's numbers: big, with what it counts under it.
ColumnLayout {
    property alias value: number.text
    property alias label: caption.text
    property alias note: aside.text

    spacing: 0

    Label {
        id: number
        // Lines added and removed come in two colors.
        textFormat: Text.StyledText
        font.pixelSize: 30
        font.weight: Font.DemiBold
    }
    Label {
        id: caption
        color: theme.colors.muted
        font.pixelSize: 13
    }
    Label {
        id: aside
        visible: text !== ""
        color: theme.colors.muted
        font.pixelSize: 12
    }
}
