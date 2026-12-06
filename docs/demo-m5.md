# M5 app features

Open `testdata/m4-demo.md` in Deltio MD and use **File → Save As** to work on a copy.

- Use **File → New**, **Open**, **Open Recent**, **Save**, and **Save As** to manage files. Opening another document, reloading, or closing with edits offers Save, Discard, and Cancel.
- Edit the saved Markdown file in another application. The editor shows a notice with **Reload from Disk** and **Save As**. Save checks for a disk change before writing. Use Save As to preserve your edited buffer in another file if the disk version has changed.
- Press **Ctrl+F** on Windows or **Command+F** on macOS, or use **Edit → Find**. Search matches literal Markdown text and wraps at the start and end. **Edit → Replace** offers case matching and Replace All, which is one Undo step.
- Use **Dark Mode** next to **Width** to switch between Dark and Light. **Edit → Settings** also offers System appearance, page width, and Source mode. These settings and the recent file list persist across launches.
- Paste formatted text into the editor to convert its HTML to Markdown. Source mode and **Edit → Paste as Plain Text** use the clipboard's plain text. Select Markdown and use **Edit → Copy as HTML** to place rendered HTML and the Markdown source on the clipboard.
- Use **File → Print** to open the system print dialog or **File → Export PDF** to save a paginated copy. Both use the current buffer, including unsaved edits, and resolve local image paths from the open file.
- The editor exposes an editable, multiline Markdown text field to assistive technology. Its text interface supports reading, navigation, selection, and editing.
