import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One line of a repo's loose ends: a section heading, a file, a commit, a
// branch, a worktree, or a note about the whole repo.
Item {
    id: entry

    required property var modelData
    readonly property var row: modelData
    // An empty family isn't "the usual one": Qt picks a fallback font for it,
    // so the rows that aren't monospace ask a plain Label for its family.
    readonly property string bodyFamily: plain.font.family
    // Qt.locale() follows the Omarchy language, but only a binding that
    // reads translator.language knows when to ask again.
    readonly property var loc: localeFor(translator.language)

    function localeFor(language) {
        return Qt.locale();
    }

    function number(n) {
        return Number(n || 0).toLocaleString(entry.loc, 'f', 0);
    }
    function sectionTitle(key) {
        switch (key) {
        case "changes": return qsTr("Not committed");
        case "unpushed": return qsTr("Not pushed");
        case "branches": return qsTr("Branches not merged");
        case "worktrees": return qsTr("Other worktrees with changes");
        case "stashes": return qsTr("Stashed");
        }
        return "";
    }
    function changeWord(code) {
        switch (code) {
        case "untracked": return qsTr("new");
        case "added": return qsTr("added");
        case "deleted": return qsTr("deleted");
        case "renamed": return qsTr("renamed");
        case "conflict": return qsTr("conflict");
        }
        return qsTr("changed");
    }
    function changeColor(code) {
        switch (code) {
        case "untracked":
        case "added": return theme.colors.green;
        case "deleted":
        case "conflict": return theme.colors.red;
        }
        return theme.colors.yellow;
    }

    Label {
        id: plain
        visible: false
    }

    width: ListView.view ? ListView.view.width - 12 : 0
    implicitHeight: row.type === "section" ? 44 : row.type === "note" ? note.implicitHeight + 24 : 28
    height: implicitHeight

    // A heading with its count.
    RowLayout {
        visible: entry.row.type === "section"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        spacing: 8

        Label {
            text: entry.sectionTitle(entry.row.key)
            font.weight: Font.DemiBold
            font.pixelSize: 15
        }
        Label {
            Layout.fillWidth: true
            text: entry.number(entry.row.count)
            color: theme.colors.muted
        }
    }

    // A whole-repo warning: no remote, or nothing committed.
    Rectangle {
        visible: entry.row.type === "note"
        anchors.fill: parent
        anchors.topMargin: 8
        radius: Math.min(4, theme.radius)
        color: Qt.rgba(theme.colors.red.r, theme.colors.red.g, theme.colors.red.b, 0.12)

        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 3
            color: theme.colors.red
        }
        Label {
            id: note
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            wrapMode: Text.Wrap
            text: entry.row.key === "noRemote"
                  ? qsTr("No remote, so none of this is backed up. Its %Ln commits exist only on this machine.", "",
                         entry.row.count)
                  : qsTr("Nothing is committed yet. Every file here exists only in this folder.")
        }
    }

    // A file, commit, branch, worktree, or how many more there are.
    RowLayout {
        visible: entry.row.type !== "section" && entry.row.type !== "note"
        anchors.fill: parent
        spacing: 12

        Label {
            Layout.preferredWidth: 76
            visible: entry.row.type === "file" || entry.row.type === "commit"
            text: entry.row.type === "file" ? entry.changeWord(entry.row.key) : (entry.row.sha || "")
            color: entry.row.type === "file" ? entry.changeColor(entry.row.key) : theme.colors.muted
            font.family: entry.row.type === "commit" ? "monospace" : entry.bodyFamily
            font.pixelSize: 13
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            text: entry.row.type === "more" ? qsTr("and %Ln more", "", entry.row.count) : (entry.row.text || "")
            color: entry.row.type === "more" ? theme.colors.muted : theme.foreground
            font.family: entry.row.type === "file" || entry.row.type === "branch" || entry.row.type === "worktree"
                         ? "monospace" : entry.bodyFamily
            font.pixelSize: entry.row.type === "commit" || entry.row.type === "more" ? 14 : 13
            elide: entry.row.type === "file" || entry.row.type === "worktree" ? Text.ElideMiddle : Text.ElideRight
        }
        Label {
            visible: entry.row.type === "commit"
            text: entry.row.type === "commit" ? entry.row.when.toLocaleDateString(entry.loc, qsTr("MMM d")) : ""
            color: theme.colors.muted
            font.pixelSize: 12
        }
        Label {
            visible: entry.row.type === "worktree" && (entry.row.branch || "") !== ""
            text: entry.row.branch || ""
            color: theme.colors.muted
            font.pixelSize: 12
        }
        Label {
            visible: entry.row.type === "worktree"
            text: entry.row.type === "worktree" ? qsTr("%Ln changed", "", entry.row.count) : ""
            color: theme.colors.yellow
            font.pixelSize: 12
        }
        Label {
            visible: entry.row.type === "branch"
            text: entry.row.type === "branch" ? qsTr("%Ln not merged", "", entry.row.unmerged) : ""
            color: theme.colors.yellow
            font.pixelSize: 12
        }
        Label {
            visible: entry.row.type === "branch" && entry.row.remote === true
            text: entry.row.type !== "branch" ? ""
                  : entry.row.unpushed > 0 ? qsTr("%Ln not pushed", "", entry.row.unpushed) : qsTr("pushed")
            color: entry.row.unpushed > 0 ? theme.colors.red : theme.colors.muted
            font.pixelSize: 12
        }
    }
}
