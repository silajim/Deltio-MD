# M3 formatting and smart lists

Run the `deltio-md` target and open `testdata/m1-demo.md`. Select text and use the formatting toolbar, or place the caret in formatted text to toggle that formatting. Turn on an inline style with an empty selection and the next text you type takes that style; no markers appear until you type. The heading menu changes selected lines between Paragraph and Heading 1–6. The List menu switches between bullets, numbers, and tasks. Link and Image open an insertion dialog with the selected caption. Trigger either command inside an existing link or image to unwrap it. Images display their alt text until the rich blocks milestone.

Each command produces a single undo step. The same toolbar works in Preview and Source, and its state follows the caret or selection. The toolbar wraps in narrow windows.

| Command | Shortcut on Windows and Linux |
| --- | --- |
| Bold / Italic | Ctrl+B / Ctrl+I |
| Strikethrough / Inline code | Ctrl+Shift+X / Ctrl+E |
| Paragraph / Heading 1–6 | Ctrl+Alt+0 / Ctrl+Alt+1–6 |
| Numbered / Bulleted / Task list | Ctrl+Shift+7 / Ctrl+Shift+8 / Ctrl+Shift+9 |
| Quote / Code block / Horizontal rule | Ctrl+Shift+Q / Ctrl+Shift+E / Ctrl+Shift+H |
| Link / Image | Ctrl+K / Ctrl+Shift+K |
| Undo / Redo | Platform-standard shortcuts |

On macOS, use Command in place of Ctrl and Option in place of Alt. Enter starts a new line, which stays on its own line in the formatted view. Press it twice for a new paragraph. Enter continues a list marker and increments ordered markers. New tasks are unchecked. Enter on an empty item ends the list, or moves a nested item out one level. Backspace at the marker removes it. Tab nests a list item and its descendants under a preceding sibling, and Shift+Tab outdents them one level. A newly nested numbered list starts at 1 so Markdown recognizes it inside the parent item. Select several items to indent or outdent them together.
