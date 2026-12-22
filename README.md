# MD Quill

A fast, good-looking Markdown reader for [Omarchy](https://omarchy.org).

![MD Quill showing a document with its table of contents](docs/screenshot.png)

MD Quill opens a Markdown file and shows it as a clean, readable page. It follows the Omarchy
theme and language live, and it stays light: only the part of the document on screen exists in
memory, so resizing the window only re-wraps the text, and the memory goes back down afterwards.

## What it does

- **GitHub-flavored Markdown**: headings, lists (nested, numbered, task lists), quotes, tables,
  strikethrough, autolinks and rules, in a column that follows the window's width.
- **Colored code** for hundreds of languages, in the colors of the current Omarchy theme.
- **Mermaid diagrams**, drawn in the theme's colors and cached, so the second look is instant.
- **Pictures**: local files, SVG and embedded `data:` images show right away. Pictures from the
  internet load only when you click them (up to 20 MB each), so opening a file never reaches out
  to the network on its own.
- **Safe by design**: HTML inside the Markdown is shown as text and never run. Web links open in
  your browser, links to other Markdown files open in the same window, and `#anchor` links jump
  to their heading.
- **Follows the file**: when the file changes on disk, MD Quill reloads it and keeps your place,
  also for editors that save by replacing the file.
- **Opens big files without freezing**: parsing and coloring run in the background. A 5 MB
  document loads in about a tenth of a second.
- **Scrolls smoothly**: the wheel answers at once and every notch counts, the page follows your
  fingers on a touchpad, and a held key moves it evenly. A new window width keeps your place.
- **Table of contents and search**: `T` shows the headings beside the text and marks the one
  you are reading; `/` finds text in the whole document, in the background, ignoring case.
- **Text size** follows Omarchy's `omarchy display text size`, plus its own zoom.

## Install

The package is for [Omarchy](https://omarchy.org) and Arch Linux on x86_64, with a current Qt 6.
It is built against the Qt in Omarchy's stable channel, so bring the system up to date first.

Download `md-quill-<version>-1-x86_64.pkg.tar.zst` and its `.sha256` file from the
[latest release](https://github.com/DimpiM/md-quill/releases/latest), then, in that folder:

```bash
sha256sum -c md-quill-*.pkg.tar.zst.sha256
sudo pacman -U md-quill-*.pkg.tar.zst
```

`pacman` brings in everything else MD Quill needs, and `sudo pacman -R md-quill` removes it again.
A new version is installed the same way; it does not arrive with system updates.

Or build the same package yourself, tests included:

```bash
git clone https://github.com/DimpiM/md-quill.git
cd md-quill/packaging
makepkg -si
```

Mermaid diagrams also need `mmdc`, which is optional: see [Mermaid diagrams](#mermaid-diagrams).

**An older copy in `~/.local` hides the package.** If you once installed MD Quill with
`cmake --install build --prefix ~/.local`, the launcher and the terminal keep starting that copy.
Remove it:

```bash
rm -f ~/.local/bin/md-quill ~/.local/share/applications/md-quill.desktop \
  ~/.local/share/icons/hicolor/scalable/apps/md-quill.svg
rm -rf ~/.local/share/licenses/md-quill
```

To make MD Quill the default app for Markdown files:

```bash
xdg-mime default md-quill.desktop text/markdown
```

## Keyboard

| Key | Action |
| --- | --- |
| `?` | Show all shortcuts |
| `Q` | Quit |
| `J` / `↓` | Scroll down |
| `K` / `↑` | Scroll up |
| `Space` / `Page Down` | Next page |
| `Shift+Space` / `Page Up` | Previous page |
| `H` / `L`, `Shift`+wheel | Move wide code, a table or a diagram sideways |
| `G` / `Home` | Go to the top |
| `Shift+G` / `End` | Go to the end |
| `T` | Show or hide the table of contents |
| `/` / `Ctrl+F` | Find in the document |
| `N` / `Enter` | Next match |
| `Shift+N` / `Shift+Enter` | Previous match |
| `Esc` | Close the search or the table of contents |
| `R` | Reload the file |
| `Ctrl+O` | Open a file |
| `Ctrl++` / `Ctrl+=` | Zoom in |
| `Ctrl+-` | Zoom out |
| `Ctrl+0` | Reset the zoom |

## Dependencies

The package pulls these in; [`packaging/PKGBUILD`](packaging/PKGBUILD) is the full list.

- Qt 6: `qt6-base`, `qt6-declarative`, `qt6-svg` and `qt6-imageformats` (for WebP and TIFF pictures).
- [md4c](https://github.com/mity/md4c), the Markdown parser: `md4c` on Arch.
- [KSyntaxHighlighting](https://invent.kde.org/frameworks/syntax-highlighting), for colored code:
  `syntax-highlighting` on Arch.
- `xdg-desktop-portal`, for the file dialog.
- Optional, for Mermaid diagrams: the Mermaid CLI `mmdc` and Chromium. Without them a diagram is
  shown as its source, with a note saying what is missing.

### Mermaid diagrams

`mmdc` comes from npm. Its own browser download is skipped, because MD Quill points it at the
system's Chromium:

```bash
omarchy-pkg-add npm chromium
PUPPETEER_SKIP_DOWNLOAD=1 npm install -g --prefix ~/.local @mermaid-js/mermaid-cli
```

MD Quill looks for `mmdc` in `PATH` and in `~/.local/bin`, and for Chromium (or Google Chrome) in
`PATH`. It hands `mmdc` the browser itself, so nothing needs configuring. To try `mmdc` by hand,
give it the same browser in a Puppeteer config:

```bash
mkdir -p ~/.config/md-quill
echo '{"executablePath": "/usr/bin/chromium"}' > ~/.config/md-quill/puppeteer.json
printf 'flowchart LR\n  A --> B\n' | mmdc -i - -o /tmp/test.svg -t default -p ~/.config/md-quill/puppeteer.json
```

Diagrams are cached in `~/.cache/md-quill/mermaid/`, pictures from the internet in
`~/.cache/md-quill/images/`. At each start, files unused for 30 days (diagrams) or 90 days
(pictures) are removed, and the least recently used ones once a folder grows past 50 MB or
200 MB.

Whether the table of contents is open is remembered in `~/.config/md-quill/md-quill.conf`.

## Develop

```bash
bin/build          # configures and builds into build/
bin/test           # builds, then runs every test offscreen
```

To try a build in the app launcher (`Super + Space`) without packaging it, install it for your user
only, and remove it again before you use the package:

```bash
cmake --install build --prefix ~/.local
xargs rm < build/install_manifest.txt
```

The tests drive the real window offscreen and fail on any QML warning. Among them,
`memory_tests` resizes and scrolls a large document hundreds of times and reloads it 50 times,
and checks that the memory stays flat; `performance_tests` loads a 5 MB document and checks that
it is quick and never blocks the window.

To release a version, set `pkgver` in `packaging/PKGBUILD`, commit, and push the tag `v<pkgver>`.
GitHub then tests, builds and tries the package, and publishes it as a release.

## License

MIT, see [LICENSE](LICENSE). `src/portalfilepicker.{h,cpp}` comes from
[Omacut](https://github.com/omacom/omacut).
