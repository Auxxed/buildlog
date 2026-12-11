import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The week: its numbers and days at the top, then the projects worked on,
// and the selected one's commits.
Item {
    id: page

    // Qt.locale() follows the Omarchy language, but only a binding that
    // reads translator.language knows when to ask again.
    readonly property var loc: localeFor(translator.language)

    function localeFor(language) {
        return Qt.locale();
    }
    readonly property var week: backend.week
    readonly property var projects: week.projects || []
    readonly property var project: list.currentIndex >= 0 && list.currentIndex < projects.length
                                   ? projects[list.currentIndex] : null
    readonly property color pane: Qt.tint(theme.background, Qt.rgba(theme.foreground.r, theme.foreground.g,
                                                                     theme.foreground.b, 0.035))
    readonly property color line: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.1)
    // The project the user picked, kept across rescans and week changes.
    property string kept: ""

    function number(n) {
        return Number(n || 0).toLocaleString(page.loc, 'f', 0);
    }
    function move(step) {
        if (projects.length === 0)
            return;
        list.currentIndex = Math.max(0, Math.min(projects.length - 1, list.currentIndex + step));
        kept = projects[list.currentIndex].path;
    }
    function scroll(pages) {
        commits.contentY = Math.max(commits.originY, Math.min(commits.originY + commits.contentHeight - commits.height,
                                                              commits.contentY + pages * commits.height * 0.9));
    }
    function restore() {
        const i = projects.findIndex(p => p.path === kept);
        list.currentIndex = i >= 0 ? i : (projects.length > 0 ? 0 : -1);
    }
    function comparison() {
        const now = week.commits || 0, before = week.previous || 0;
        if (now > before)
            return qsTr("%Ln more than the week before", "", now - before);
        if (now < before)
            return qsTr("%Ln fewer than the week before", "", before - now);
        return qsTr("as many as the week before");
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // The week at a glance.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 18
            Layout.bottomMargin: 16
            spacing: 24

            Flow {
                Layout.fillWidth: true
                spacing: 36

                StatTile {
                    objectName: "commitTile"
                    value: page.number(page.week.commits)
                    label: qsTr("commits", "", page.week.commits || 0)
                    note: page.comparison()
                }
                StatTile {
                    value: "<font color='%1'>+%2</font> <font color='%3'>−%4</font>"
                        .arg(theme.colors.green).arg(page.number(page.week.adds))
                        .arg(theme.colors.red).arg(page.number(page.week.dels))
                    label: qsTr("lines added and removed")
                }
                StatTile {
                    value: page.number(page.week.projectCount)
                    label: qsTr("projects", "", page.week.projectCount || 0)
                }
                StatTile {
                    value: page.number(page.week.versions)
                    label: qsTr("versions shipped", "", page.week.versions || 0)
                }
            }

            DayBars {
                Layout.alignment: Qt.AlignTop
                days: page.week.days || []
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: page.line
        }

        // Nothing committed: a message instead of two empty panes.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.projects.length === 0

            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 460)
                spacing: 8

                Label {
                    objectName: "weekEmpty"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: backend.weekOffset === 0 ? qsTr("Nothing committed yet this week")
                                                   : qsTr("Nothing committed that week")
                    font.pixelSize: 20
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: (page.week.previous || 0) > 0
                    text: qsTr("The week before had %Ln commits. Press Left to look back.", "", page.week.previous || 0)
                    color: theme.colors.muted
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.projects.length > 0
            spacing: 0

            // The projects worked on, busiest first.
            Rectangle {
                Layout.preferredWidth: Math.min(320, Math.max(220, page.width * 0.34))
                Layout.fillHeight: true
                color: page.pane

                ListView {
                    id: list
                    objectName: "projectList"
                    anchors.fill: parent
                    anchors.margins: 8
                    clip: true
                    spacing: 2
                    model: page.projects
                    boundsBehavior: Flickable.StopAtBounds
                    onCountChanged: Qt.callLater(page.restore)
                    onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        id: row
                        required property int index
                        required property var modelData
                        readonly property bool current: ListView.isCurrentItem

                        width: ListView.view.width
                        height: 56
                        radius: Math.min(4, theme.radius)
                        color: current ? theme.colors.selection : hover.hovered ? page.line : "transparent"

                        HoverHandler {
                            id: hover
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            anchors.topMargin: 8
                            anchors.bottomMargin: 8
                            spacing: 2

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    Layout.fillWidth: true
                                    text: row.modelData.name
                                    elide: Text.ElideRight
                                    font.weight: row.current ? Font.DemiBold : Font.Normal
                                    color: row.current ? (theme.colors.selection_foreground || theme.foreground)
                                                       : theme.foreground
                                }
                                Label {
                                    text: page.number(row.modelData.commits)
                                    color: theme.colors.muted
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    text: "+" + page.number(row.modelData.adds)
                                    color: theme.colors.green
                                    font.pixelSize: 12
                                }
                                Label {
                                    text: "−" + page.number(row.modelData.dels)
                                    color: theme.colors.red
                                    font.pixelSize: 12
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: row.modelData.versions.map(v => v.version).join("  ")
                                    color: theme.accent
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                list.currentIndex = row.index;
                                page.kept = row.modelData.path;
                            }
                            onDoubleClicked: backend.openTerminal(row.modelData.path)
                        }
                    }
                }
            }

            // The selected project's week, newest commit first.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 24
                    anchors.bottomMargin: 0
                    spacing: 10
                    visible: page.project !== null

                    RepoHeader {
                        Layout.fillWidth: true
                        name: page.project ? page.project.name : ""
                        path: page.project ? page.project.displayPath : ""
                        branch: page.project ? page.project.branch : ""
                        url: page.project ? page.project.url : ""
                        onTerminal: backend.openTerminal(page.project.path)
                        onWeb: backend.openWeb(page.project.url)
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: theme.colors.muted
                        text: page.project ? [qsTr("%Ln commits", "", page.project.commits),
                                              qsTr("on %Ln days", "", page.project.days),
                                              page.project.versions.length > 0
                                              ? qsTr("shipped %1").arg(page.project.versions.map(v => v.version).join(", "))
                                              : ""].filter(s => s !== "").join(" · ") : ""
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: page.line
                    }

                    ListView {
                        id: commits
                        objectName: "commitList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: page.project ? page.project.log : []
                        boundsBehavior: Flickable.StopAtBounds
                        onModelChanged: positionViewAtBeginning()
                        ScrollBar.vertical: ScrollBar {}

                        delegate: RowLayout {
                            id: commit
                            required property var modelData
                            width: ListView.view.width - 12
                            height: 34
                            spacing: 12

                            Label {
                                Layout.preferredWidth: 112
                                text: commit.modelData.when.toLocaleString(page.loc, "ddd ")
                                      + commit.modelData.when.toLocaleTimeString(page.loc, Locale.ShortFormat)
                                color: theme.colors.muted
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: commit.modelData.subject
                                elide: Text.ElideRight
                            }
                            Label {
                                visible: !commit.modelData.pushed && page.project !== null && page.project.remote
                                text: qsTr("not pushed")
                                color: theme.colors.yellow
                                font.pixelSize: 12
                            }
                            Label {
                                text: "+" + page.number(commit.modelData.adds)
                                color: theme.colors.green
                                font.pixelSize: 12
                            }
                            Label {
                                text: "−" + page.number(commit.modelData.dels)
                                color: theme.colors.red
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }
        }
    }
}
