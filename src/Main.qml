import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1080
    height: 720
    minimumWidth: 680
    minimumHeight: 480
    visible: true
    title: "Build Log"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // Qt.locale() follows the Omarchy language, but only a binding that
    // reads translator.language knows when to ask again.
    readonly property var loc: localeFor(translator.language)

    function localeFor(language) {
        return Qt.locale();
    }
    // 0 shows the week, 1 the loose ends.
    property int mode: 0
    readonly property var page: mode === 0 ? weekPage : loosePage
    readonly property var selected: mode === 0 ? weekPage.project : loosePage.repo
    // A message from the backend, shown in the footer for a few seconds.
    property string notice: ""

    function weekTitle() {
        const offset = backend.weekOffset;
        if (offset === 0)
            return qsTr("This week");
        if (offset === -1)
            return qsTr("Last week");
        return qsTr("%Ln weeks ago", "", -offset);
    }
    function weekDates() {
        const start = backend.weekStart;
        const end = new Date(start.getFullYear(), start.getMonth(), start.getDate() + 6);
        return qsTr("%1 – %2").arg(start.toLocaleDateString(win.loc, qsTr("MMM d")))
                                   .arg(end.toLocaleDateString(win.loc, qsTr("MMM d")));
    }
    function openSelected() {
        if (win.selected)
            backend.openTerminal(win.selected.path);
    }
    function openSelectedWeb() {
        if (win.selected && win.selected.url)
            backend.openWeb(win.selected.url);
    }
    // Left goes back in time, so in a right-to-left language it is Right.
    function stepWeek(towardsLeft) {
        if (win.mode !== 0)
            return;
        if (towardsLeft !== win.rightToLeft)
            backend.previousWeek();
        else
            backend.nextWeek();
    }

    Component.onCompleted: backend.refresh()
    // Coming back to the window shows what changed while it was away.
    onActiveChanged: if (active) backend.refreshIfStale()

    Connections {
        target: backend
        function onNotice(code) {
            win.notice = code;
            noticeTimer.restart();
        }
    }
    Timer {
        id: noticeTimer
        interval: 5000
        onTriggered: win.notice = ""
    }

    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Tab"; onActivated: win.mode = 1 - win.mode }
    Shortcut { sequence: "1"; onActivated: win.mode = 0 }
    Shortcut { sequence: "2"; onActivated: win.mode = 1 }
    Shortcut { sequence: "Down"; onActivated: win.page.move(1) }
    Shortcut { sequence: "J"; onActivated: win.page.move(1) }
    Shortcut { sequence: "Up"; onActivated: win.page.move(-1) }
    Shortcut { sequence: "K"; onActivated: win.page.move(-1) }
    Shortcut { sequence: "Home"; onActivated: win.page.move(-100000) }
    Shortcut { sequence: "End"; onActivated: win.page.move(100000) }
    Shortcut { sequence: "PgDown"; onActivated: win.page.scroll(1) }
    Shortcut { sequence: "PgUp"; onActivated: win.page.scroll(-1) }
    Shortcut { sequence: "Left"; onActivated: win.stepWeek(true) }
    Shortcut { sequence: "Right"; onActivated: win.stepWeek(false) }
    Shortcut { sequence: "T"; onActivated: backend.thisWeek() }
    Shortcut { sequence: "Space"; onActivated: win.openSelected() }
    Shortcut { sequence: "Return"; onActivated: win.openSelected() }
    Shortcut { sequence: "Enter"; onActivated: win.openSelected() }
    Shortcut { sequence: "O"; onActivated: win.openSelectedWeb() }
    Shortcut { sequence: "R"; onActivated: backend.refresh() }
    Shortcut { sequence: "F5"; onActivated: backend.refresh() }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // The two views, and which week the first one shows.
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 16
                spacing: 4

                ModeTab {
                    objectName: "weekTab"
                    text: qsTr("Week")
                    active: win.mode === 0
                    onClicked: win.mode = 0
                }
                ModeTab {
                    objectName: "looseTab"
                    text: qsTr("Loose ends")
                    badge: backend.looseEnds.length
                    active: win.mode === 1
                    onClicked: win.mode = 1
                }
                Item {
                    Layout.fillWidth: true
                }
                BusyIndicator {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    running: backend.scanning
                    visible: running
                }
                RowLayout {
                    visible: win.mode === 0
                    spacing: 2

                    ToolButton {
                        text: win.rightToLeft ? "›" : "‹"
                        font.pixelSize: 22
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.previousWeek()
                    }
                    ColumnLayout {
                        spacing: 0
                        Label {
                            objectName: "weekTitle"
                            Layout.alignment: Qt.AlignHCenter
                            text: win.weekTitle()
                            font.weight: Font.DemiBold
                        }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: win.weekDates()
                            color: theme.colors.muted
                            font.pixelSize: 12
                        }
                    }
                    ToolButton {
                        text: win.rightToLeft ? "‹" : "›"
                        font.pixelSize: 22
                        enabled: backend.weekOffset < 0
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.nextWeek()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.1)
            }

            // The view, or why there is nothing to show.
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: !backend.ready ? 2 : backend.problem === "git-missing" || backend.week.repoCount === 0 ? 3
                              : win.mode

                WeekPage {
                    id: weekPage
                }
                LoosePage {
                    id: loosePage
                }
                Item {
                    Label {
                        anchors.centerIn: parent
                        text: qsTr("Reading your repos…")
                        color: theme.colors.muted
                    }
                }
                Item {
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 48, 520)
                        spacing: 8

                        Label {
                            objectName: "problemTitle"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            font.pixelSize: 20
                            text: backend.problem === "git-missing" ? qsTr("Build Log needs git")
                                                                    : qsTr("No git repos found")
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            color: theme.colors.muted
                            text: backend.problem === "git-missing"
                                  ? qsTr("Install it with omarchy-pkg-add git, then press R.")
                                  : backend.roots.length > 0
                                    ? qsTr("Build Log looks two folders deep in %1. List other folders under \"roots\" in %2.")
                                      .arg(backend.roots.join(", ")).arg(backend.configFile)
                                    : qsTr("None of the folders it looks in exist. List yours under \"roots\" in %1.")
                                      .arg(backend.configFile)
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.1)
            }

            // What was scanned, or a message; the way to the shortcuts.
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                spacing: 16

                Label {
                    objectName: "status"
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    font.pixelSize: 12
                    color: win.notice !== "" || backend.problem === "bad-config" ? theme.colors.red : theme.colors.muted
                    text: win.notice === "no-terminal" ? qsTr("Couldn't open a terminal: xdg-terminal-exec isn't installed.")
                          : win.notice === "no-browser" ? qsTr("Couldn't open the web page.")
                          : backend.problem === "bad-config" ? qsTr("%1 isn't valid JSON, so the defaults are in use.").arg(backend.configFile)
                          : backend.scanning ? qsTr("Scanning…")
                          : backend.scannedAt.getTime() > 0
                            ? qsTr("%Ln repos read at %1", "", backend.week.repoCount || 0)
                              .arg(backend.scannedAt.toLocaleTimeString(win.loc, Locale.ShortFormat))
                            : ""
                }
                Label {
                    text: qsTr("Press ? for shortcuts")
                    font.pixelSize: 12
                    color: theme.colors.muted
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Tab", action: qsTr("Switch between the week and the loose ends") },
                    { keys: "↑ ↓", action: qsTr("Pick a project") },
                    { keys: "← →", action: qsTr("Earlier or later week") },
                    { keys: "T", action: qsTr("Back to this week") },
                    { keys: "Enter", action: qsTr("Open a terminal in the project") },
                    { keys: "O", action: qsTr("Open the project's web page") },
                    { keys: "PgUp PgDn", action: qsTr("Scroll the details") },
                    { keys: "R", action: qsTr("Read every repo again") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 96
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label {
                        text: modelData.action
                    }
                }
            }
        }
    }
}
