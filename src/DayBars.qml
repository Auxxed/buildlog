import QtQuick
import QtQuick.Controls

// The week's seven days as bars, Monday first: commits per day, today in the
// accent, the days still to come faded.
Row {
    id: bars

    property var days: []
    // Qt.locale() follows the Omarchy language, but only a binding that
    // reads translator.language knows when to ask again.
    readonly property var loc: localeFor(translator.language)

    function localeFor(language) {
        return Qt.locale();
    }
    readonly property int most: Math.max(1, ...days.map(day => day.commits))
    readonly property date today: {
        const now = new Date();
        return new Date(now.getFullYear(), now.getMonth(), now.getDate());
    }

    spacing: 6

    Repeater {
        model: bars.days
        delegate: Column {
            id: day
            required property var modelData
            readonly property bool isToday: modelData.date.getTime() === bars.today.getTime()

            width: 38
            spacing: 4
            opacity: modelData.date > bars.today ? 0.35 : 1

            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                height: 16
                text: day.modelData.commits > 0 ? day.modelData.commits.toLocaleString(bars.loc, 'f', 0) : ""
                color: theme.colors.muted
                font.pixelSize: 11
            }
            Item {
                width: parent.width
                height: 56

                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 22
                    height: Math.max(3, parent.height * day.modelData.commits / bars.most)
                    radius: Math.min(4, theme.radius)
                    color: day.modelData.commits > 0 ? theme.accent : theme.colors.selection
                }
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: day.modelData.date.toLocaleDateString(bars.loc, "ddd")
                color: day.isToday ? theme.accent : theme.colors.muted
                font.pixelSize: 11
                font.weight: day.isToday ? Font.DemiBold : Font.Normal
            }
        }
    }
}
