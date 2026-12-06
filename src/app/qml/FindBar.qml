pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MdEdit

ToolBar {
    id: bar
    required property MarkdownEditor surface
    property bool replacing: false
    property string status
    visible: false

    function showEditor(showReplacement: bool): void {
        replacing = showReplacement
        visible = true
        const selected = surface.selectionText()
        if (selected && !selected.includes("\n"))
            query.text = selected
        query.forceActiveFocus()
        query.selectAll()
    }

    function closeBar(): void {
        visible = false
        surface.forceActiveFocus()
    }

    function find(backwards: bool): void {
        if (!query.text) {
            showEditor(false)
            return
        }
        bar.status = surface.findText(query.text, matchCase.checked, backwards)
                   ? "" : qsTr("No matches")
    }

    contentItem: GridLayout {
        columns: 4
        columnSpacing: 4
        rowSpacing: 4
        Keys.onEscapePressed: bar.closeBar()

        TextField {
            id: query
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            placeholderText: qsTr("Find in Markdown")
            Accessible.name: placeholderText
            onTextChanged: bar.status = ""
            onAccepted: bar.find(false)
        }

        ToolButton {
            text: "↑"
            Accessible.name: qsTr("Previous match")
            enabled: query.text.length > 0
            onClicked: bar.find(true)
        }

        ToolButton {
            text: "↓"
            Accessible.name: qsTr("Next match")
            enabled: query.text.length > 0
            onClicked: bar.find(false)
        }

        ToolButton {
            text: "×"
            Accessible.name: qsTr("Close find")
            onClicked: bar.closeBar()
        }

        TextField {
            id: replacement
            visible: bar.replacing
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            placeholderText: qsTr("Replace with")
            Accessible.name: placeholderText
        }

        Button {
            text: qsTr("Replace")
            visible: bar.replacing
            enabled: query.text.length > 0
            onClicked: {
                bar.surface.replaceText(query.text, replacement.text, matchCase.checked)
                bar.find(false)
            }
        }

        Button {
            text: qsTr("Replace All")
            visible: bar.replacing
            enabled: query.text.length > 0
            Layout.columnSpan: 2
            onClicked: {
                const count = bar.surface.replaceAll(query.text, replacement.text, matchCase.checked)
                bar.status = count ? qsTr("Replaced %n match(es)", "", count) : qsTr("No matches")
            }
        }

        RowLayout {
            Layout.columnSpan: 4
            Layout.fillWidth: true

            CheckBox {
                id: matchCase
                text: qsTr("Match case")
                onToggled: bar.status = ""
            }

            Label {
                Layout.fillWidth: true
                text: bar.status
                elide: Text.ElideRight
            }
        }
    }
}
