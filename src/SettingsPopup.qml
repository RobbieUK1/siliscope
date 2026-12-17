import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The warnings, the bar widget and the app's icon. Every change takes effect at once.
FitPopup {
    id: popup
    objectName: "settings"
    property bool rightToLeft: false

    onAboutToShow: desktop.readBarFigures()

    component Limit: RowLayout {
        id: limit
        property alias name: label.text
        property alias box: spin
        property alias from: spin.from
        property alias to: spin.to
        property int current
        signal chosen(int value)

        spacing: 12
        Label {
            id: label
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
        SpinBox {
            id: spin
            Layout.preferredWidth: 140
            editable: true
            value: limit.current
            onValueModified: limit.chosen(value)
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 8
        LayoutMirroring.enabled: popup.rightToLeft
        LayoutMirroring.childrenInherit: true

        Label {
            text: qsTr("Settings")
            color: theme.accent
            font.bold: true
            font.pixelSize: 20
        }
        Label { text: qsTr("Warnings"); font.bold: true }
        CheckBox {
            objectName: "warnings"
            text: qsTr("Notify me when a limit is crossed")
            checked: prefs.warnings
            onToggled: prefs.warnings = checked
        }
        CheckBox {
            objectName: "background"
            enabled: prefs.warnings
            text: qsTr("Keep watching when Siliscope is closed")
            checked: prefs.background
            onToggled: {
                prefs.background = checked
                desktop.setBackground(checked)
            }
        }
        Limit {
            name: qsTr("Memory pressure above (%)")
            from: 1
            to: 90
            current: prefs.pressureLimit
            onChosen: value => prefs.pressureLimit = value
        }
        Limit {
            name: qsTr("Chip temperature above (°C)")
            from: 60
            to: 110
            current: prefs.temperatureLimit
            onChosen: value => prefs.temperatureLimit = value
        }
        Limit {
            name: qsTr("Free disk space below (GiB)")
            from: 1
            to: 500
            current: prefs.diskLimit
            onChosen: value => prefs.diskLimit = value
        }

        Label { text: qsTr("Bar widget"); font.bold: true; Layout.topMargin: 8 }
        Label {
            Layout.fillWidth: true
            visible: !desktop.barInstalled
            wrapMode: Text.Wrap
            text: qsTr("The bar widget is not installed.")
        }
        CheckBox {
            objectName: "onBar"
            enabled: desktop.barInstalled
            text: qsTr("Show in the top bar")
            checked: desktop.onBar
            onToggled: desktop.setOnBar(checked)
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 12
            rowSpacing: 0
            Repeater {
                model: [
                    { id: "cpu", name: qsTr("CPU load") },
                    { id: "temperature", name: qsTr("CPU temperature") },
                    { id: "gpu", name: qsTr("GPU load") },
                    { id: "memory", name: qsTr("Memory in use") },
                    { id: "power", name: qsTr("System watts") },
                    { id: "netDown", name: qsTr("Download") },
                    { id: "netUp", name: qsTr("Upload") },
                    { id: "diskRead", name: qsTr("SSD read") },
                    { id: "diskWrite", name: qsTr("SSD write") }
                ]
                delegate: CheckBox {
                    required property var modelData
                    readonly property bool shown: desktop.barFigures.indexOf(modelData.id) >= 0
                    objectName: "bar-" + modelData.id
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    // The last one stays, or there would be nothing on the bar.
                    enabled: desktop.barInstalled && !(shown && desktop.barFigures.length === 1)
                    text: modelData.name
                    checked: shown
                    onClicked: {
                        desktop.showInBar(modelData.id, checked)
                        checked = Qt.binding(() => shown)
                    }
                }
            }
        }
        CheckBox {
            objectName: "together"
            enabled: desktop.barInstalled && desktop.barFigures.indexOf("netDown") >= 0 && desktop.barFigures.indexOf("netUp") >= 0
            text: qsTr("Keep download and upload together")
            checked: desktop.together
            onToggled: {
                desktop.together = checked
                checked = Qt.binding(() => desktop.together)
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            opacity: 0.55
            font.pixelSize: 12
            text: qsTr("Tick as many as you like. They appear in the order you tick them.")
        }

        Label { text: qsTr("App icon"); font.bold: true; Layout.topMargin: 8 }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Repeater {
                model: [
                    { id: "siliscope", name: qsTr("Dark") },
                    { id: "siliscope-light", name: qsTr("Light") },
                    { id: "siliscope-3d", name: qsTr("3D") }
                ]
                delegate: AbstractButton {
                    id: choice
                    required property var modelData
                    readonly property bool chosen: prefs.icon === modelData.id
                    objectName: "icon-" + modelData.id
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    padding: 8
                    text: modelData.name
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: text
                    Accessible.checked: chosen
                    onClicked: {
                        prefs.icon = modelData.id
                        desktop.setIcon(modelData.id)
                    }
                    background: Rectangle {
                        radius: theme.radius
                        color: choice.hovered || choice.visualFocus ? Qt.alpha(theme.accent, 0.12) : "transparent"
                        border.width: choice.chosen ? 2 : 1
                        border.color: choice.chosen ? theme.accent : Qt.alpha(theme.foreground, 0.2)
                    }
                    contentItem: ColumnLayout {
                        spacing: 4
                        Image {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredWidth: 64
                            Layout.preferredHeight: 64
                            source: "qrc:/icons/" + choice.modelData.id
                            sourceSize: Qt.size(192, 192)
                            mipmap: true
                        }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: choice.text
                            font.bold: choice.chosen
                        }
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            opacity: 0.55
            font.pixelSize: 12
            text: qsTr("Used in the app launcher and the dock.")
        }
        Button {
            Layout.alignment: Qt.AlignRight
            Material.roundedScale: theme.radius
            focusPolicy: Qt.NoFocus
            text: qsTr("Close")
            onClicked: popup.close()
        }
    }
}
