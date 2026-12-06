# Deltio MD

Deltio MD is a desktop Markdown editor for Windows, macOS, and Linux. Edit a
local `.md` file in a live formatted view or use **Source** to edit the same
document with its Markdown syntax visible.

## Features

- Click task checkboxes and edit GitHub Flavored Markdown tables directly in
  the formatted view.
- Preview local images and read code blocks with syntax highlighting. Click a
  footnote reference to jump to its definition.
- Find and replace Markdown text, reopen recent files, and reload files changed
  on disk.
- Paste rich text as Markdown, copy selections as HTML, and print or export the
  current document to PDF.

To try the editor, open the [demo document](testdata/m4-demo.md) from your local
checkout. Click a checkbox or table cell, then toggle **Source** to see the
Markdown behind it.

## Build from source

Install CMake 3.24 or newer, Git, a C++20 toolchain, and a shared Qt 6.8 or newer
kit with Qt Quick, Qt Quick Controls 2, Print Support, and Qt Test. On Windows,
use an MSVC-compatible toolchain with a matching Qt kit.

Git submodules pin cmark-gfm, the CommonMark test fixtures, and the bundled KDE
Syntax Highlighting dependencies. CMake uses an installed KF6 Syntax
Highlighting package (6.14 or newer) when available. Building the bundled
version requires Perl. On Windows, CMake can use the Perl bundled with Git for
Windows.

From the repository root, run the following commands. If CMake cannot find Qt,
add `-DCMAKE_PREFIX_PATH=/path/to/qt/kit` to the configure command.

```sh
git submodule update --init --recursive
cmake -S . -B ../deltio-md-build -DCMAKE_BUILD_TYPE=Release
cmake --build ../deltio-md-build --config Release --parallel
ctest --test-dir ../deltio-md-build -C Release --output-on-failure
```

In Qt Creator, open `CMakeLists.txt`, select a compatible desktop kit, and run
the `deltio-md` target.

## Packages

The [Build release packages workflow](.github/workflows/package.yml) runs on
demand and produces a Windows installer, a macOS DMG, and Linux AppImage and
Flatpak bundles as GitHub Actions artifacts. For local packaging instructions,
see the [packaging notes](docs/demo-m6.md#packaging).

## License

Deltio MD is released under the [MIT License](LICENSE).
