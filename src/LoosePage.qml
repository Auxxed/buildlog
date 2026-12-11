import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Work that exists only in this machine's folders: the repos it's in, most
// first, and everything left hanging in the selected one.
Item {
    id: page

    // Qt.locale() follows the Omarchy language, but only a binding that
    // reads translator.language knows when to ask again.
    readonly property var loc: localeFor(translator.language)

    function localeFor(language) {
        return Qt.locale();
    }
    readonly property var repos: backend.looseEnds
    readonly property var repo: list.currentIndex >= 0 && list.currentIndex < repos.length ? repos[list.currentIndex] : null
    readonly property int repoCount: backend.week.repoCount || 0
    readonly property color pane: Qt.tint(theme.background, Qt.rgba(theme.foreground.r, theme.foreground.g,
                                                                     theme.foreground.b, 0.035))
    readonly property color line: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.1)
    property string kept: ""

    function move(step) {
        if (repos.length === 0)
            return;
        list.currentIndex = Math.max(0, Math.min(repos.length - 1, list.currentIndex + step));
        kept = repos[list.currentIndex].path;
    }
    function scroll(pages) {
        rows.contentY = Math.max(rows.originY, Math.min(rows.originY + rows.contentHeight - rows.height,
                                                        rows.contentY + pages * rows.height * 0.9));
    }
    function restore() {
        const i = repos.findIndex(r => r.path === kept);
        list.currentIndex = i >= 0 ? i : (repos.length > 0 ? 0 : -1);
    }
    // What's loose in a repo, in a few words, for the list.
    function summary(r) {
        const parts = [];
        if (r.noCommits)
            parts.push(qsTr("nothing committed"));
        else if (r.noRemote)
            parts.push(qsTr("no remote"));
        if (r.changed > 0)
            parts.push(qsTr("%Ln changed", "", r.changed));
        if (r.unpushed > 0)
            parts.push(qsTr("%Ln not pushed", "", r.unpushed));
        if (r.branches > 0)
            parts.push(qsTr("%Ln unmerged branches", "", r.branches));
        if (r.worktreeChanges > 0)
            parts.push(qsTr("%Ln in worktrees", "", r.worktreeChanges));
        if (r.stashes > 0)
            parts.push(qsTr("%Ln stashed", "", r.stashes));
        return parts.join(" · ");
    }
    // Red for work that isn't backed up anywhere, yellow for the rest.
    function risk(r) {
        return r.noRemote || r.noCommits || r.unpushed > 0 ? theme.colors.red : theme.colors.yellow;
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Label {
            objectName: "looseSummary"
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 18
            Layout.bottomMargin: 16
            wrapMode: Text.Wrap
            visible: page.repos.length > 0
            text: qsTr("%Ln of %1 repos have something not committed, pushed or merged.", "", page.repos.length)
                  .arg(page.repoCount.toLocaleString(page.loc, 'f', 0))
            font.pixelSize: 15
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            visible: page.repos.length > 0
            color: page.line
        }

        // Nothing loose anywhere.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.repos.length === 0

            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 460)
                spacing: 8

                Label {
                    objectName: "looseEmpty"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Nothing left hanging")
                    font.pixelSize: 20
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Every change in your %Ln repos is committed, pushed and merged.", "", page.repoCount)
                    color: theme.colors.muted
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.repos.length > 0
            spacing: 0

            Rectangle {
                Layout.preferredWidth: Math.min(320, Math.max(220, page.width * 0.34))
                Layout.fillHeight: true
                color: page.pane

                ListView {
                    id: list
                    objectName: "looseList"
                    anchors.fill: parent
                    anchors.margins: 8
                    clip: true
                    spacing: 2
                    model: page.repos
                    boundsBehavior: Flickable.StopAtBounds
                    onCountChanged: Qt.callLater(page.restore)
                    onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        id: item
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

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 10

                            // A true circle keeps its round shape on every theme.
                            Rectangle {
                                Layout.preferredWidth: 8
                                Layout.preferredHeight: 8
                                radius: 4
                                color: page.risk(item.modelData)
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: item.modelData.name
                                    elide: Text.ElideRight
                                    font.weight: item.current ? Font.DemiBold : Font.Normal
                                    color: item.current ? (theme.colors.selection_foreground || theme.foreground)
                                                        : theme.foreground
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: page.summary(item.modelData)
                                    color: theme.colors.muted
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                list.currentIndex = item.index;
                                page.kept = item.modelData.path;
                            }
                            onDoubleClicked: backend.openTerminal(item.modelData.path)
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 24
                    anchors.bottomMargin: 0
                    spacing: 4
                    visible: page.repo !== null

                    RepoHeader {
                        Layout.fillWidth: true
                        name: page.repo ? page.repo.name : ""
                        path: page.repo ? page.repo.displayPath : ""
                        branch: page.repo ? page.repo.branch : ""
                        url: page.repo ? page.repo.url : ""
                        onTerminal: backend.openTerminal(page.repo.path)
                        onWeb: backend.openWeb(page.repo.url)
                    }

                    ListView {
                        id: rows
                        objectName: "looseRows"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: page.repo ? page.repo.rows : []
                        boundsBehavior: Flickable.StopAtBounds
                        onModelChanged: positionViewAtBeginning()
                        ScrollBar.vertical: ScrollBar {}
                        delegate: LooseRow {}
                    }
                }
            }
        }
    }
}
