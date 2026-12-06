pragma ComponentBehavior: Bound

import QtCore as Core
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as NativeDialogs
import QtQuick.Layouts
import MdEdit

ApplicationWindow {
    id: window
    width: 900
    height: 640
    minimumWidth: 360
    minimumHeight: 240
    visible: true
    title: (editor.hasChanges ? "* " : "") + qsTr("%1 — Deltio MD").arg(editor.fileName)

    property var pendingAction: null
    property bool closeApproved: false
    readonly property bool forcedTheme: preferences.theme !== 0
    readonly property bool darkTheme: preferences.theme === 2
    readonly property color paperColor: !forcedTheme ? systemPalette.base : darkTheme ? "#21252b" : "#ffffff"
    readonly property color chromeColor: !forcedTheme ? systemPalette.window : darkTheme ? "#282d35" : "#f2f3f5"
    readonly property color foregroundColor: !forcedTheme ? systemPalette.text : darkTheme ? "#edf0f5" : "#20242a"
    readonly property color mutedColor: !forcedTheme ? systemPalette.placeholderText : darkTheme ? "#a5aebb" : "#626a76"

    SystemPalette { id: systemPalette }

    palette.base: paperColor
    palette.window: chromeColor
    palette.button: !forcedTheme ? systemPalette.button : darkTheme ? "#353c46" : "#f2f3f5"
    palette.text: foregroundColor
    palette.windowText: !forcedTheme ? systemPalette.windowText : foregroundColor
    palette.buttonText: !forcedTheme ? systemPalette.buttonText : foregroundColor
    palette.placeholderText: mutedColor
    palette.alternateBase: !forcedTheme ? systemPalette.alternateBase : chromeColor
    palette.highlight: !forcedTheme ? systemPalette.highlight : darkTheme ? "#3d6598" : "#2860a2"
    palette.highlightedText: !forcedTheme ? systemPalette.highlightedText : "#ffffff"
    palette.link: paperColor.hslLightness < 0.5 ? "#a3caff" : "#1d5494"
    palette.mid: !forcedTheme ? systemPalette.mid : darkTheme ? "#565e6a" : "#bac0c8"
    palette.dark: !forcedTheme ? systemPalette.dark : darkTheme ? "#181b20" : "#9299a3"
    palette.light: !forcedTheme ? systemPalette.light : darkTheme ? "#434c59" : "#ffffff"
    palette.disabled.text: mutedColor
    palette.disabled.buttonText: mutedColor
    palette.disabled.windowText: mutedColor

    Core.Settings {
        id: preferences
        objectName: "preferences"
        property int theme: 0
        property int pageWidth: 760
        property bool sourceMode: false
        property list<string> recentFiles: []
    }

    function showFileError(message: string): void {
        if (message) {
            fileError.text = message
            fileError.open()
        }
    }

    function requestDocumentChange(callback: var): void {
        if (editor.hasChanges) {
            pendingAction = callback
            discardDialog.open()
        } else {
            callback()
        }
    }

    function openRequested(url: url): void {
        requestDocumentChange(() => {
            showFileError(editor.openFile(url))
            editor.forceActiveFocus()
        })
    }

    function save(asNewFile: bool, resume: var): void {
        if (asNewFile || !editor.fileUrl.toString()) {
            saveDialog.resume = resume
            saveDialog.selectedFile = editor.fileUrl
            saveDialog.open()
        } else {
            finishedSaving(editor.saveFile(), resume)
        }
    }

    function finishedSaving(error: string, resume: var): void {
        if (error) {
            showFileError(error)
        } else if (resume) {
            resume()
        } else {
            editor.forceActiveFocus()
        }
    }

    function rememberFile(url: url): void {
        const path = url.toString()
        if (path && preferences.recentFiles[0] !== path) {
            const recent = preferences.recentFiles.filter(entry => entry !== path)
            preferences.recentFiles = [path, ...recent.slice(0, 7)]
        }
    }

    onClosing: function(event) {
        if (editor.hasChanges && !closeApproved) {
            event.accepted = false
            requestDocumentChange(() => {
                closeApproved = true
                close()
            })
        }
    }

    component WidthPreset: MenuItem {
        required property int maximumWidth

        checkable: true
        checked: preferences.pageWidth === maximumWidth
        ButtonGroup.group: widthOptions
        onTriggered: preferences.pageWidth = maximumWidth
    }

    ButtonGroup { id: widthOptions }

    Action {
        id: newAction
        text: qsTr("New")
        shortcut: StandardKey.New
        onTriggered: window.requestDocumentChange(() => {
            editor.newFile()
            editor.forceActiveFocus()
        })
    }

    Action {
        id: openAction
        text: qsTr("Open…")
        shortcut: StandardKey.Open
        onTriggered: openDialog.open()
    }

    Action {
        id: saveAction
        text: qsTr("Save")
        shortcut: StandardKey.Save
        onTriggered: window.save(false, null)
    }

    Action {
        id: saveAsAction
        text: qsTr("Save As…")
        shortcut: StandardKey.SaveAs
        onTriggered: window.save(true, null)
    }

    Action {
        id: reloadAction
        text: qsTr("Reload from Disk")
        enabled: !!editor.fileUrl.toString()
        onTriggered: window.openRequested(editor.fileUrl)
    }

    Action {
        id: findAction
        text: qsTr("Find…")
        shortcut: StandardKey.Find
        onTriggered: findBar.showEditor(false)
    }

    menuBar: MenuBar {
        Menu {
            title: qsTr("&File")
            MenuItem { action: newAction }
            MenuItem { action: openAction }
            Menu {
                id: recentMenu
                title: qsTr("Open Recent")
                enabled: preferences.recentFiles.length > 0
                Instantiator {
                    model: preferences.recentFiles
                    delegate: MenuItem {
                        id: recentItem
                        required property string modelData
                        text: editor.localFilePath(modelData).replace(/&/g, "&&")
                        onTriggered: window.openRequested(recentItem.modelData)
                    }
                    onObjectAdded: (index, object) => recentMenu.insertItem(index, object as MenuItem)
                    onObjectRemoved: (index, object) => recentMenu.removeItem(object as MenuItem)
                }
                MenuSeparator {}
                MenuItem {
                    text: qsTr("Clear Recent Files")
                    onTriggered: preferences.recentFiles = []
                }
            }
            MenuItem { action: reloadAction }
            MenuSeparator {}
            MenuItem { action: saveAction }
            MenuItem { action: saveAsAction }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Print…")
                    shortcut: StandardKey.Print
                    onTriggered: window.showFileError(editor.printFile())
                }
            }
            MenuItem {
                text: qsTr("Export PDF…")
                onTriggered: pdfDialog.open()
            }
        }

        Menu {
            title: qsTr("&Edit")
            MenuItem { action: findAction }
            MenuItem {
                action: Action {
                    text: qsTr("Find Next")
                    shortcut: StandardKey.FindNext
                    onTriggered: findBar.find(false)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Find Previous")
                    shortcut: StandardKey.FindPrevious
                    onTriggered: findBar.find(true)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Replace…")
                    shortcut: StandardKey.Replace
                    onTriggered: findBar.showEditor(true)
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Copy as HTML")
                    shortcut: "Ctrl+Shift+C"
                    enabled: editor.hasSelection
                    onTriggered: editor.copyAsHtml()
                }
            }
            MenuItem {
                text: qsTr("Paste as Plain Text")
                onTriggered: {
                    editor.paste(true)
                    editor.forceActiveFocus()
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Settings…")
                    shortcut: StandardKey.Preferences
                    onTriggered: settingsDialog.open()
                }
            }
        }
    }

    NativeDialogs.FileDialog {
        id: openDialog
        title: qsTr("Open Markdown file")
        nameFilters: [qsTr("Markdown files (*.md *.markdown *.mdown *.mkd *.txt)"), qsTr("All files (*)")]
        onAccepted: window.openRequested(selectedFile)
    }

    NativeDialogs.FileDialog {
        id: saveDialog
        property var resume: null
        title: qsTr("Save Markdown file")
        fileMode: NativeDialogs.FileDialog.SaveFile
        defaultSuffix: "md"
        nameFilters: openDialog.nameFilters
        onAccepted: {
            const callback = resume
            resume = null
            window.finishedSaving(editor.saveFileAs(selectedFile), callback)
        }
        onRejected: resume = null
    }

    NativeDialogs.FileDialog {
        id: pdfDialog
        title: qsTr("Export PDF")
        fileMode: NativeDialogs.FileDialog.SaveFile
        defaultSuffix: "pdf"
        nameFilters: [qsTr("PDF files (*.pdf)")]
        onAccepted: window.showFileError(editor.exportPdf(selectedFile))
    }

    NativeDialogs.MessageDialog {
        id: fileError
        title: qsTr("File error")
        buttons: NativeDialogs.MessageDialog.Ok
    }

    Dialog {
        id: discardDialog
        objectName: "unsavedChanges"
        anchors.centerIn: Overlay.overlay
        width: Math.min(window.width - 32, 430)
        title: qsTr("Unsaved changes")
        modal: true
        standardButtons: Dialog.Save | Dialog.Discard | Dialog.Cancel

        contentItem: Label {
            text: qsTr("Save changes to %1?").arg(editor.fileName)
            wrapMode: Text.Wrap
        }

        onAccepted: {
            const callback = window.pendingAction
            window.pendingAction = null
            window.save(false, callback)
        }
        onDiscarded: {
            const callback = window.pendingAction
            window.pendingAction = null
            if (callback)
                callback()
        }
        onRejected: window.pendingAction = null
    }

    Dialog {
        id: settingsDialog
        anchors.centerIn: Overlay.overlay
        width: Math.min(window.width - 32, 430)
        title: qsTr("Settings")
        modal: true
        standardButtons: Dialog.Close

        contentItem: ColumnLayout {
            Label { text: qsTr("Appearance") }
            ComboBox {
                Layout.fillWidth: true
                Accessible.name: qsTr("Appearance")
                model: [qsTr("System"), qsTr("Light"), qsTr("Dark")]
                currentIndex: preferences.theme
                onActivated: index => preferences.theme = index
            }
            Label { text: qsTr("Page width") }
            ComboBox {
                Layout.fillWidth: true
                Accessible.name: qsTr("Page width")
                readonly property list<int> widths: [560, 760, 960, 0]
                model: [
                    qsTr("Narrow (560 px)"), qsTr("Standard (760 px)"),
                    qsTr("Wide (960 px)"), qsTr("Full Width")
                ]
                currentIndex: widths.indexOf(preferences.pageWidth)
                onActivated: index => preferences.pageWidth = widths[index]
            }
            CheckBox {
                text: qsTr("Source mode")
                checked: preferences.sourceMode
                onToggled: preferences.sourceMode = checked
            }
        }
    }

    header: ColumnLayout {
        spacing: 0

        ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                ToolButton { action: openAction }
                ToolButton { action: saveAction }
                ToolButton { action: findAction }
                Item { Layout.fillWidth: true }
                ToolButton {
                    objectName: "darkModeButton"
                    text: qsTr("Dark Mode")
                    checkable: true
                    checked: window.paperColor.hslLightness < 0.5
                    onClicked: {
                        preferences.theme = checked ? 2 : 1
                        editor.forceActiveFocus()
                    }
                }
                ToolButton {
                    id: widthButton
                    text: qsTr("Width")
                    onClicked: widthMenu.open()

                    Menu {
                        id: widthMenu
                        y: widthButton.height

                        WidthPreset {
                            text: qsTr("Narrow (560 px)")
                            maximumWidth: 560
                        }
                        WidthPreset {
                            text: qsTr("Standard (760 px)")
                            maximumWidth: 760
                        }
                        WidthPreset {
                            text: qsTr("Wide (960 px)")
                            maximumWidth: 960
                        }
                        WidthPreset {
                            text: qsTr("Full Width")
                            maximumWidth: 0
                        }
                    }
                }
                ToolButton {
                    text: qsTr("Source")
                    checkable: true
                    checked: preferences.sourceMode
                    onClicked: {
                        preferences.sourceMode = checked
                        editor.forceActiveFocus()
                    }
                }
            }
        }

        FormattingToolbar {
            Layout.fillWidth: true
            surface: editor
        }

        FindBar {
            id: findBar
            Layout.fillWidth: true
            surface: editor
        }

        ToolBar {
            Layout.fillWidth: true
            visible: editor.changedOnDisk
            contentItem: RowLayout {
                Label {
                    Layout.fillWidth: true
                    text: qsTr("The file changed on disk.")
                    wrapMode: Text.Wrap
                }
                ToolButton { action: reloadAction }
                ToolButton { action: saveAsAction }
            }
        }
    }

    MarkdownEditor {
        id: editor
        Accessible.role: Accessible.EditableText
        Accessible.name: qsTr("Markdown editor")
        anchors.fill: parent
        anchors.rightMargin: scrollBar.width
        focus: true
        editorColors: ({
            base: window.palette.base,
            text: window.palette.text,
            link: window.palette.link,
            highlight: window.palette.highlight,
            highlightedText: window.palette.highlightedText,
            placeholderText: window.palette.placeholderText
        })
        maximumPageWidth: preferences.pageWidth
        sourceMode: preferences.sourceMode
        onDocumentChanged: window.rememberFile(fileUrl)
    }

    ScrollBar {
        id: scrollBar
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        orientation: Qt.Vertical
        policy: ScrollBar.AlwaysOn
        visible: editor.contentHeight > editor.height
        size: editor.contentHeight > 0 ? Math.min(1, editor.height / editor.contentHeight) : 1
        minimumSize: 0.05
        onPositionChanged: {
            if (pressed)
                editor.contentY = position * editor.contentHeight
        }

        Binding on position {
            when: !scrollBar.pressed
            value: editor.contentHeight > 0 ? editor.contentY / editor.contentHeight : 0
        }
    }
}
