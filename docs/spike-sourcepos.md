# M0 source-position spike

The probe used [cmark-gfm 0.29.0.gfm.13](https://github.com/github/cmark-gfm/releases/tag/0.29.0.gfm.13) with `CMARK_OPT_SOURCEPOS`, `CMARK_OPT_FOOTNOTES`, and the bundled GFM extensions. The Qt Test suite reproduces the source slices from the parser's AST.

## Converting positions

`SourcePositionMap` converts 1-based lines and UTF-8 byte columns to half-open UTF-16 ranges in the original `QString`. The starting column identifies the first byte. The inclusive end column equals the number of bytes through the last character, so it already gives the boundary after that character. An end column of zero marks the boundary at the start of the end line.

The map uses byte widths of one for tabs and four for supplementary characters such as `🙂`, which take two UTF-16 units. It treats CRLF as a single line ending while preserving both UTF-16 units in subsequent offsets. Bare CR and LF also start a new line. A leading BOM occupies three bytes in cmark-gfm's reported columns when it is present in the parser input.

## Observations

| Case | Observed coordinates |
| --- | --- |
| Headings and lists | An ATX heading starts at the opening `#`. The end can omit closing hashes and whitespace. Setext headings can end at column zero of the following line. The emphasis in `-\t*é*` starts at byte column 3, with the tab counted as one byte. |
| Indented code | In `\tcode\r\n\r\n`, the block starts after the tab and ends at column zero of the next line. |
| Emphasis, strong, and strikethrough | The simple single-line examples include both delimiters. |
| Code spans and explicit links | Code spans exclude backticks and can include source padding that the literal drops. An explicit link covers the label and destination. |
| Table cells and footnotes | A table cell range can include padding. A footnote definition can start after its label and colon. |
| Breaks | Soft and hard break nodes can report zero coordinates. In one probe a backslash hard break also shifted the following text node onto the preceding line. |
| Inline nodes on continuation lines | Container prefix handling can shift coordinates. In `> *abc\né*`, cmark-gfm reports an emphasis end at line 2, column 5, beyond the three bytes on that line. |
| GFM bare autolinks | In `é www.example.com or https://example.com now`, the first link's range includes the space before `www` and overlaps its preceding text node. |

The mapper rejects missing coordinates, out-of-line positions, endpoints inside UTF-8 characters, and reversed ranges. An in-bounds range can still identify the wrong source slice. For rendering, validate each delimiter or literal against its surrounding source before hiding text. Use the AST for node types and the original block source to locate markers when coordinates are incomplete or shifted.

## M0 demo

Configure with CMake 3.24 or newer and a shared desktop Qt kit. The build workflows use Qt 6.12.1, and CMake accepts Qt 6.8 and newer. Qt Creator can open the top-level `CMakeLists.txt` and run the `deltio-md` target. From a shell with the matching compiler available, set `CMAKE_PREFIX_PATH` to the Qt kit and run:

```sh
git submodule update --init --recursive
cmake -S . -B ../deltio-md-build -DCMAKE_BUILD_TYPE=Release
cmake --build ../deltio-md-build --config Release
ctest --test-dir ../deltio-md-build -C Release --output-on-failure
```

The app opens a QML window with the custom painted editor surface. The `app_smoke` test paints its first frame offscreen, and `sourcepositionmap` tests byte-to-UTF-16 conversion and the pinned parser's reported ranges.
