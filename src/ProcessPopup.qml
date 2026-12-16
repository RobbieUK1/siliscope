import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Everything about one process, with the ways to end it. Ending asks first,
// and dismissing the question leaves the process alone.
Popup {
    id: popup
    objectName: "processPopup"

    // The window, for its formatters.
    property var format
    property int pid: 0
    property var info: ({})
    property var sample: ({})
    property bool gone: false
    // "", "stop" or "kill": the question being asked.
    property string asking: ""
    property string error: ""

    function show(number) {
        pid = number
        info = ({})
        gone = false
        asking = ""
        error = ""
        reload()
        open()
    }

    function reload() {
        const now = backend.processDetails(pid)
        // A new process under an old number is not the one that was picked.
        if (!now.pid || (info.started && now.started !== info.started)) {
            gone = true
            asking = ""
            return
        }
        info = now
        sample = backend.process(pid)
    }

    function ask(what) {
        if (!gone && info.own)
            asking = what
    }

    function confirm() {
        if (!asking || gone)
            return
        const result = backend.endProcess(pid, info.started, asking === "kill")
        asking = ""
        error = result === "denied" ? qsTr("You are not allowed to end this process.") : ""
        if (result === "gone")
            gone = true
    }

    function stateName(state) {
        return { R: qsTr("Running"), S: qsTr("Sleeping"), D: qsTr("Waiting on the disk"), T: qsTr("Suspended"),
                 Z: qsTr("Ended, not yet cleared"), I: qsTr("Idle") }[state] || state || "—"
    }

    function time(seconds) {
        if (seconds === undefined)
            return "—"
        if (seconds < 60)
            return qsTr("%1 s").arg(format.number(seconds))
        if (seconds < 3600)
            return qsTr("%1 min %2 s").arg(format.number(Math.floor(seconds / 60))).arg(format.number(Math.floor(seconds % 60)))
        return format.duration(seconds / 3600)
    }

    Connections {
        target: backend
        enabled: popup.opened
        function onDataChanged() { if (!popup.gone) popup.reload() }
    }

    Shortcut { enabled: popup.opened; sequence: "S"; onActivated: popup.ask("stop") }
    Shortcut { enabled: popup.opened; sequence: "K"; onActivated: popup.ask("kill") }
    Shortcut { enabled: popup.opened && popup.asking !== ""; sequence: "Return"; onActivated: popup.confirm() }

    modal: true
    focus: true
    padding: 20
    enter: Transition {}
    exit: Transition {}
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    component Action: Button {
        Material.roundedScale: theme.radius
        focusPolicy: Qt.NoFocus
    }

    ColumnLayout {
        width: popup.availableWidth
        spacing: 6
        LayoutMirroring.enabled: popup.format.rightToLeft
        LayoutMirroring.childrenInherit: true

        Label {
            objectName: "processTitle"
            Layout.fillWidth: true
            text: popup.info.name || qsTr("Process")
            elide: Text.ElideRight
            color: theme.accent
            font.bold: true
            font.pixelSize: 20
        }
        Stat { name: qsTr("Process number"); value: popup.format.number(popup.pid).replace(/\D/g, "") || String(popup.pid) }
        Stat { name: qsTr("Started by"); value: popup.info.parent ? (popup.info.parentName || "") + " (" + popup.info.parent + ")" : "—" }
        Stat { name: qsTr("User"); value: popup.info.user || "—" }
        Stat { name: qsTr("State"); value: popup.gone ? qsTr("Ended") : popup.stateName(popup.info.state) }
        Stat { name: qsTr("Running for"); value: popup.time(popup.info.runningSeconds) }
        Stat { name: qsTr("CPU"); value: popup.format.percent(popup.sample.cpu) }
        Stat { name: qsTr("CPU time used"); value: popup.time(popup.info.cpuSeconds) }
        Stat { name: qsTr("Threads"); value: popup.format.number(popup.info.threads) }
        Stat { name: qsTr("Priority (nice)"); value: popup.format.number(popup.info.nice) }
        Stat { name: qsTr("RAM"); value: popup.format.bytes(popup.info.memory) }
        Stat { name: qsTr("Most RAM used"); value: popup.format.bytes(popup.info.peakMemory) }
        Stat { name: qsTr("Shared RAM"); value: popup.format.bytes(popup.info.shared) }
        Stat { name: qsTr("Swapped out"); value: popup.format.bytes(popup.info.swapped) }
        Stat { name: qsTr("GPU memory"); value: popup.sample.gpuMemory > 0 ? popup.format.bytes(popup.sample.gpuMemory) : "—" }
        Stat { name: qsTr("Read from disk"); value: popup.format.bytes(popup.info.diskRead) }
        Stat { name: qsTr("Written to disk"); value: popup.format.bytes(popup.info.diskWritten) }
        Stat { name: qsTr("Open files"); value: popup.format.number(popup.info.openFiles) }

        Label { text: qsTr("Command"); opacity: 0.7 }
        Label {
            Layout.fillWidth: true
            text: popup.info.command || popup.info.program || "—"
            // Another program wrote this: show it as written, never as markup.
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
            maximumLineCount: 4
            elide: Text.ElideRight
        }

        Label {
            objectName: "processNote"
            Layout.fillWidth: true
            visible: text !== ""
            wrapMode: Text.Wrap
            color: popup.format.hotColor
            text: {
                if (popup.gone)
                    return qsTr("This process has ended.")
                if (popup.error)
                    return popup.error
                if (popup.info.pid && !popup.info.own)
                    return qsTr("It belongs to another user, so it can't be ended from here.")
                if (popup.asking && popup.info.name === "Hyprland")
                    return qsTr("Ending Hyprland closes your desktop session and every app in it.")
                if (popup.asking === "stop")
                    return qsTr("Ask this process to quit? Press Enter to confirm.")
                if (popup.asking === "kill")
                    return qsTr("Force this process to end? Unsaved work in it is lost. Press Enter to confirm.")
                return ""
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 8
            Action {
                objectName: "stop"
                visible: !popup.asking
                enabled: !popup.gone && !!popup.info.own
                text: qsTr("Stop")
                onClicked: popup.ask("stop")
            }
            Action {
                objectName: "kill"
                visible: !popup.asking
                enabled: !popup.gone && !!popup.info.own
                text: qsTr("Kill")
                onClicked: popup.ask("kill")
            }
            Action {
                objectName: "confirm"
                visible: popup.asking !== ""
                text: popup.asking === "kill" ? qsTr("Kill") : qsTr("Stop")
                onClicked: popup.confirm()
            }
            Action {
                text: popup.asking ? qsTr("Cancel") : qsTr("Close")
                onClicked: popup.asking ? popup.asking = "" : popup.close()
            }
        }
    }
}
