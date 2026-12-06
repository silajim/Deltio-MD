# M4 rich blocks

Run the `deltio-md` target and open `testdata/m4-demo.md`. Click a task checkbox to edit its `[ ]` or `[x]` marker and use Undo to reverse the change. Click a table cell to edit it in the grid. Column alignment follows the table's delimiter row.

Code fences with a recognized language use KSyntaxHighlighting. Multiline highlighting stays active while editing the code. Footnote references appear as superscript numbers, and clicking one jumps to its numbered definition at its source location. Autolinks use ordinary link styling and raw HTML displays as literal text.

Image previews load asynchronously from local files, with relative paths resolved from the open Markdown file's folder. They scale down to the available text width and preserve the aspect ratio. An image in the middle of a paragraph gets its own row. Missing or remote images use their alt text. Source mode shows the Markdown for every rich block.

The build uses an installed KF6 Syntax Highlighting package when available. Otherwise CMake builds the pinned KDE submodules and generates the bundled definitions. That build uses Perl, with Git for Windows' bundled Perl supported on Windows.
