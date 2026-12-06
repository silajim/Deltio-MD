# M1 read-only Markdown preview

Run the `deltio-md` target in Qt Creator. Choose **Open…** and select `testdata/m1-demo.md` or another local Markdown file. Scroll with the mouse wheel, the scrollbar, or the arrow and page keys. Use **Source** to switch between the formatted view and the original Markdown text. The **Width** menu reflows either view at 560, 760, or 960 px, or fills the available pane with **Full Width**. **Save a Copy…** writes the original file bytes to the chosen destination.

The preview draws headings, paragraphs, emphasis, strong text, strikethrough, inline code, links, nested quotes and lists, code blocks, and thematic breaks. Tasks use read-only checkmarks. Table blocks display their source and images display their alt text. Source mode decodes UTF-8 for display, and saving preserves the original bytes, including BOMs and mixed line endings.

The parser keeps validated source spans in the syntax map and uses cmark-gfm literals for decoded text and spans with ambiguous coordinates. The display mapper builds the text for each view. The editor uses viewport-sized painting and retains text layouts for visible blocks. The scrollbar starts with estimated heights and refines them as blocks come into view.

The tests open, paint in both modes, and save byte-for-byte copies of 1,354 examples from CommonMark 0.31.2, GFM 0.29, and the bundled GFM extension fixtures. Separate tests check representative formatting, source offsets, file errors, and scrolling. [CommonMark spec](https://spec.commonmark.org/0.31.2/) · [GFM spec](https://github.github.com/gfm/)
