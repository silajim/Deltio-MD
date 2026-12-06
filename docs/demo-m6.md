# M6 polish and packages

Open [the Markdown demo](../testdata/m4-demo.md) and click a table cell. The grid
and its formatting stay visible while you edit the cell. Tab selects the
next cell and Shift+Tab selects the previous one, wrapping at the ends of the
table. Pasting into a cell escapes pipes and joins lines with spaces. Use
**Source** to edit the table delimiters and alignment row.

## Large documents

The editor reuses the display projection during caret movement and lays out
only the blocks within the viewport, including individual table rows. Ordinary
text edits within an existing paragraph or heading can update the source
positions without a full parse. Edits that can change Markdown structure still
use a full parse.

Windows MSVC with Qt 6.9.3, using the offscreen software renderer and a 5,000,040
byte fixture with headings, inline styles, tasks, quotes, code, and tables.

| Action | Before | After |
| --- | ---: | ---: |
| Open the document | 951 ms | 781 ms |
| Move the caret 20 times | 2,965 ms | 17 ms |
| Insert a letter and move the caret | 804 ms | 25 ms |
| Jump to 20 scroll positions | 13 ms | 13 ms |

Set `MDEDIT_BENCHMARK=1` and run the `largeDocument` test in `tst_editor` to
repeat the benchmark. In three separate launches with a 40,020-byte Markdown
fixture and a local image, the Windows app's highest observed peak working set
was 63.1 MB. This measurement used the offscreen software renderer.

## Packaging

Run `git submodule update --init --recursive` from the repository root before
configuring a local package build.

Use a Release configuration with `-DMDEDIT_BUNDLE_HIGHLIGHTER=ON` to build
with the pinned syntax highlighting dependency. The
[Build release packages workflow](../.github/workflows/package.yml) builds
the four formats on their respective platforms and saves build artifacts.
The Windows installer, macOS DMG, and AppImage builds use Qt 6.12.1.

- On Windows, use an MSVC Qt kit and run CPack with the NSIS generator and an
  installed `makensis`.
- On macOS, run CPack with the DragNDrop generator on a macOS host. The
  release workflow can build and verify the disk image on a macOS runner.
- On Linux, run `bash packaging/appimage.sh ../deltio-md-build ../deltio-md-artifacts` with the
  linuxdeploy and linuxdeploy-plugin-qt AppImages available on PATH.
- To build the Flatpak, use the KDE 6.10 SDK and the
  [Flatpak manifest](../packaging/org.mdedit.mdedit.yml) with `flatpak-builder`.

In the original M6 builds, all five test suites passed with Windows MSVC and
Linux Qt 6.8. The extracted Windows installer payload and the Linux AppImage
passed startup smoke tests. The local Flatpak preview exported from the
tested Linux build and installed with the KDE 6.10 runtime. The host blocked
its sandboxed launch. The macOS disk image still needs a macOS build.

The project is MIT-licensed. Qt remains dynamically linked under its own LGPL
terms. Packages include the app license and dependency notices. Public
distribution of a package that bundles Qt also requires making its complete
corresponding Qt source available under the applicable license terms.
