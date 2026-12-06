pragma ComponentBehavior: Bound

import QtQml.Models
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MdEdit

ToolBar {
    id: toolbar
    required property MarkdownEditor surface

    function apply(command: int, level: int): void {
        surface.applyFormat(command, level)
        surface.forceActiveFocus()
    }

    function requestLink(image: bool): void {
        if (image ? surface.image : surface.linked) {
            surface.editLink(image, "", "")
            surface.forceActiveFocus()
        } else {
            linkDialog.insertImage = image
            linkDialog.open()
        }
    }

    component FormatButton: ToolButton {
        id: button
        Accessible.name: action ? action.text : text
        ToolTip.visible: hovered
        ToolTip.text: button.Accessible.name
    }

    Action {
        id: boldAction
        text: qsTr("Bold")
        shortcut: StandardKey.Bold
        enabled: !linkDialog.visible
        checkable: true
        checked: toolbar.surface.bold
        onTriggered: toolbar.apply(MarkdownEditor.Bold, 0)
    }

    Action {
        id: italicAction
        text: qsTr("Italic")
        shortcut: StandardKey.Italic
        enabled: !linkDialog.visible
        checkable: true
        checked: toolbar.surface.italic
        onTriggered: toolbar.apply(MarkdownEditor.Italic, 0)
    }

    Action {
        id: strikeAction
        text: qsTr("Strikethrough")
        shortcut: "Ctrl+Shift+X"
        enabled: !linkDialog.visible
        checkable: true
        checked: toolbar.surface.strike
        onTriggered: toolbar.apply(MarkdownEditor.Strike, 0)
    }

    Action {
        id: inlineCodeAction
        text: qsTr("Inline code")
        shortcut: "Ctrl+E"
        enabled: !linkDialog.visible
        checkable: true
        checked: toolbar.surface.inlineCode
        onTriggered: toolbar.apply(MarkdownEditor.InlineCode, 0)
    }

    Action {
        id: bulletsAction
        text: qsTr("Bulleted list")
        shortcut: "Ctrl+Shift+8"
        enabled: !linkDialog.visible
        checkable: true
        checked: toolbar.surface.listType === MarkdownEditor.BulletList
        onTriggered: toolbar.apply(MarkdownEditor.Bullets, 0)
    }

    Action {
        id: numberedAction
        text: qsTr("Numbered list")
        shortcut: "Ctrl+Shift+7"
        enabled: !linkDialog.visible
        checkable: true
        checked: toolbar.surface.listType === MarkdownEditor.OrderedList
        onTriggered: toolbar.apply(MarkdownEditor.Numbered, 0)
    }

    Action {
        id: tasksAction
        text: qsTr("Task list")
        shortcut: "Ctrl+Shift+9"
        enabled: !linkDialog.visible
        checkable: true
        checked: toolbar.surface.listType === MarkdownEditor.TaskList
        onTriggered: toolbar.apply(MarkdownEditor.Tasks, 0)
    }

    Action {
        id: quoteAction
        text: qsTr("Block quote")
        shortcut: "Ctrl+Shift+Q"
        enabled: !linkDialog.visible
        checkable: true
        checked: toolbar.surface.quoted
        onTriggered: toolbar.apply(MarkdownEditor.Quote, 0)
    }

    Action {
        id: codeBlockAction
        text: qsTr("Code block")
        shortcut: "Ctrl+Shift+E"
        enabled: !linkDialog.visible
        checkable: true
        checked: toolbar.surface.codeBlock
        onTriggered: toolbar.apply(MarkdownEditor.CodeBlock, 0)
    }

    Action {
        id: ruleAction
        text: qsTr("Horizontal rule")
        shortcut: "Ctrl+Shift+H"
        enabled: !linkDialog.visible
        onTriggered: toolbar.apply(MarkdownEditor.Rule, 0)
    }

    Action {
        id: linkAction
        text: qsTr("Link")
        shortcut: "Ctrl+K"
        enabled: !linkDialog.visible
        onTriggered: toolbar.requestLink(false)
    }

    Action {
        id: imageAction
        text: qsTr("Image")
        shortcut: "Ctrl+Shift+K"
        enabled: !linkDialog.visible
        onTriggered: toolbar.requestLink(true)
    }

    Instantiator {
        model: 7
        delegate: Shortcut {
            required property int index
            sequence: "Ctrl+Alt+" + index
            enabled: !linkDialog.visible
            onActivated: toolbar.apply(MarkdownEditor.Heading, index)
        }
    }

    contentItem: Flow {
        spacing: 2

        FormatButton {
            text: qsTr("Undo")
            enabled: toolbar.surface.canUndo
            onClicked: {
                toolbar.surface.undo()
                toolbar.surface.forceActiveFocus()
            }
        }
        FormatButton {
            text: qsTr("Redo")
            enabled: toolbar.surface.canRedo
            onClicked: {
                toolbar.surface.redo()
                toolbar.surface.forceActiveFocus()
            }
        }
        ComboBox {
            Accessible.name: qsTr("Paragraph style")
            model: [qsTr("Paragraph"), qsTr("Heading 1"), qsTr("Heading 2"), qsTr("Heading 3"),
                    qsTr("Heading 4"), qsTr("Heading 5"), qsTr("Heading 6")]
            currentIndex: toolbar.surface.headingLevel
            onActivated: function(index) { toolbar.apply(MarkdownEditor.Heading, index) }
        }
        FormatButton {
            action: boldAction
            text: "B"
            font.bold: true
        }
        FormatButton {
            action: italicAction
            text: "I"
            font.italic: true
        }
        FormatButton {
            action: strikeAction
            text: "S"
            font.strikeout: true
        }
        FormatButton {
            action: inlineCodeAction
            text: qsTr("Code")
        }
        ToolButton {
            id: listButton
            text: {
                switch (toolbar.surface.listType) {
                case MarkdownEditor.BulletList: return qsTr("Bullets")
                case MarkdownEditor.OrderedList: return qsTr("Numbered")
                case MarkdownEditor.TaskList: return qsTr("Tasks")
                default: return qsTr("List")
                }
            }
            onClicked: listMenu.open()

            Menu {
                id: listMenu
                y: listButton.height
                MenuItem { action: bulletsAction }
                MenuItem { action: numberedAction }
                MenuItem { action: tasksAction }
            }
        }
        FormatButton {
            action: quoteAction
            text: qsTr("Quote")
        }
        FormatButton {
            action: linkAction
            down: pressed || toolbar.surface.linked
        }
        FormatButton {
            action: imageAction
            down: pressed || toolbar.surface.image
        }
        FormatButton { action: codeBlockAction }
        FormatButton {
            action: ruleAction
            text: qsTr("Rule")
        }
    }

    Dialog {
        id: linkDialog
        property bool insertImage: false

        anchors.centerIn: Overlay.overlay
        title: insertImage ? qsTr("Insert image") : qsTr("Insert link")
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            labelField.text = toolbar.surface.selectionText()
            destination.clear()
            toolbar.standardButtonEnabled()
            destination.forceActiveFocus()
        }
        onAccepted: toolbar.surface.editLink(insertImage, labelField.text, destination.text)
        onClosed: toolbar.surface.forceActiveFocus()

        ColumnLayout {
            Label { text: linkDialog.insertImage ? qsTr("Alt text") : qsTr("Link text") }
            TextField {
                id: labelField
                Accessible.name: linkDialog.insertImage ? qsTr("Alt text") : qsTr("Link text")
                Layout.fillWidth: true
            }
            Label { text: linkDialog.insertImage ? qsTr("Image path or URL") : qsTr("URL") }
            TextField {
                id: destination
                Accessible.name: linkDialog.insertImage ? qsTr("Image path or URL") : qsTr("URL")
                Layout.minimumWidth: 250
                Layout.fillWidth: true
                onTextChanged: toolbar.standardButtonEnabled()
                onAccepted: {
                    if (text.trim().length > 0)
                        linkDialog.accept()
                }
            }
        }
    }

    function standardButtonEnabled(): void {
        const button = linkDialog.standardButton(Dialog.Ok)
        if (button)
            button.enabled = destination.text.trim().length > 0
    }
}
