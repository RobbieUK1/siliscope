import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The warnings and the bar widget. Every change takes effect at once.
Popup {
    id: popup
    objectName: "settings"
    property bool rightToLeft: false

    modal: true
    focus: true
    padding: 20
    enter: Transition {}
    exit: Transition {}
    onAboutToShow: desktop.readBarFigure()
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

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
        width: popup.availableWidth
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
        Repeater {
            model: [
                { id: "cpu", name: qsTr("Show CPU load") },
                { id: "memory", name: qsTr("Show memory in use") },
                { id: "power", name: qsTr("Show system watts") }
            ]
            delegate: RadioButton {
                required property var modelData
                objectName: "bar-" + modelData.id
                enabled: desktop.barInstalled
                text: modelData.name
                checked: desktop.barFigure === modelData.id
                onClicked: desktop.setBarFigure(modelData.id)
            }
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
