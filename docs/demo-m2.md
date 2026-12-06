# M2 editing demo

Open `testdata/m1-demo.md` in Deltio MD, or start typing in a blank window. Click inside a formatted word and type. The formatted view keeps Markdown delimiters hidden while you edit. **Source** edits the same document with every marker visible. The **Width** menu works in either view.

Drag or use Shift with the movement keys to select text. Double-click selects a word and triple-click selects a visual line. Use the platform's standard shortcuts for Select All, Cut, Copy, Paste, Undo, and Redo. Clipboard text contains the selected Markdown. Consecutive typing groups into one undo step until you pause or move the caret. IME composition appears inline and enters the undo history when committed.

**Save a Copy…** writes the current text to the chosen destination. An unchanged document saves its original bytes. Edited copies keep the original UTF-8 BOM and use the file's first line-ending style. The copy reflects the current trailing newline. Opening another file or closing the window prompts for confirmation while there are unsaved edits.

The Qt tests cover source and display positions, hidden delimiters, mouse and keyboard input, clipboard text, undo grouping, IME events, and saving edited copies. The upstream examples continue to render in both views and round-trip byte-for-byte before edits.
