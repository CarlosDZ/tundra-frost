# tundra-frost

Terminal of Tundra OS. Its design is in ADR-042 of
[Tundra-OS](https://github.com/CarlosDZ/Tundra-OS).

## Usage

```
frost [--app-id name] [program [argument...]]
frost --version
```

Each terminal runs in its own process, `frost-term`, installed in
`/usr/libexec`; frost starts it. They share the screen through a memfd and talk
over a socket. A terminal also listens in `$XDG_RUNTIME_DIR/frost/<number>`,
for its user only: a window attaches to it there, and it goes on without one
when its window detaches or falls. Once its program runs, frost-term locks
itself in seccomp: its pty, its sockets, its shared memory and the hang-up of
its program are all it keeps.

## Keys and the pointer

Keys reach a program as xterm sends them, or with the keyboard protocol of
kitty when it asks for it.

| What | Does |
|------|------|
| Ctrl + Shift + C, V | Copy the selection, paste the clipboard. A paste loses its control characters, and goes bracketed when the program asks |
| Ctrl + Shift + Space | Opens and closes the frost line |
| Click and drag | One click selects letters, two words, three lines. The selection is the primary one, and the middle button pastes it. With a program that takes the pointer, Shift gives it back to frost |
| Ctrl + click | Opens the link under the pointer, of OSC 8 or written, if it is http, https, ftp, file or mailto, with `$BROWSER` or else `caribou` |

The pointer is the text cursor over the text, a hand over a link with Ctrl,
and the arrow while a program takes it. frost asks the compositor for each by
name (`cursor-shape-v1`), and draws them from the cursor theme only where the
compositor cannot.
| Wheel or touchpad | Goes back in the history. In the alternate screen, the arrows, when the program asks |

## The frost line

The last row shows the tabs with their number and name, the current one, and a
`!` on those with a bell or a notice. It is there with two tabs or more, and
while it is open.

| Order | Does |
|-------|------|
| `N`, `goto N` | Shows tab N |
| `new` | Opens a tab in the directory of the one shown (OSC 7) |
| `ls` | Lists the terminals of the user, with or without a window |
| `detach [name]` | Leaves the terminal running without a window, with that name |
| `attach N`, `attach name` | Brings a terminal into a new tab |
| `size N` | Changes the size of the letters of the window |

## Notices

The notices of programs (OSC 9, OSC 777 `notify`, OSC 99) go to flare by
D-Bus as `frost · tab N`, at most one a second for each pane; the bell too,
when its tab is not in view. OSC 99 with `u=2` goes as critical with the least
weight and the color `accent`: it is shown high because something waits for an
answer, not because something went wrong. `o=unfocused` and `o=invisible` keep
a notice for when the window has no focus or the tab is not in view.

## Pointer

A program sets the shape of the pointer over its pane with OSC 22 and a name of
cursor-shape-v1 (`crosshair`, `move`, `zoom-in`, with `-` or `_`), or a list
of them, the first one known winning, as kitty does. An empty name, a `<` or a
reset give the pointer back to frost: an I-beam, an arrow when the program
reads the mouse, and a hand over a link.

## tmux adapter

Inside frost, `TMUX` and `TMUX_PANE` are set and `tmux` is the adapter of frost,
`/usr/libexec/frost/bin/tmux`, first in `PATH`: programs like Claude Code open
their panes as a mosaic in the tab. It answers `display-message`,
`list-panes`, `split-window`, `kill-pane`, `select-pane`, `select-layout`
(`main-vertical`, `tiled`, `even-horizontal`, `even-vertical`),
`resize-pane -x`, `respawn-pane`, `set-option` and `show-options`, and the
rest fails with a message. Each pane has a thin round frame, `frost.pane` or
`border`, and the one with the keyboard `frost.pane.focus` or `color4`. A pane
takes the keyboard with a click. A tmux on another machine, over ssh, is not
touched.

## Configuration

`/etc/tundra/frost`, then `~/.config/tundra/frost` (`$XDG_CONFIG_HOME/tundra/frost`
if it is set), each key over the one before. A file with an error is ignored,
and frost says so.

| Key | Values | Default |
|-----|--------|---------|
| `size` | Size of the letters, 6 to 128 | `24` |
| `history` | MB of history of each terminal, 1 to 1024 | `32` |
| `cursor` | `line`, `block` or `underline`, while the program asks for no other | `line` |
| `blink` | `yes` or `no`, for that cursor | `yes` |
| `shell` | The program of each new tab and pane, as an absolute path; `$SHELL` is left as it is | `$SHELL` |

The colours come from the theme, `frost.` keys before the common ones, and the
letters from the `mono` fonts, both through tundra-libdraw. frost draws the
block elements itself, from U+2580 to U+259F but the shades, so that they fill
the cell exactly with any font. The grid keeps two thirds of the width of a cell
from each edge of the window, and the frost line goes from edge to edge at the
bottom. The cursor takes `frost.cursor`, or else `color12`. `size N` in the
frost line changes the size of a window while it is open.

## Layers

A program draws shapes with the theme's colours in layers below or above the
text. Each layer is anchored at the cell of the cursor when it arrives and
moves with that line, into the history too. It goes when that cell is erased
(`clear`, or the `ESC[J` a shell redraws its line with), when the history is
cleared, on a resize or on a reset. Programs detect it by `TERM=frost`; other
terminals ignore it.

```
ESC _ frost layer 1 below; rect 0 0.5 20 6 radius 0.5 fill surface line border 1; rect 0.5 2 19 1 radius 0.25 fill color4 ESC \
ESC _ frost layer 2 above; text 19.5 6.3 3%2F12 size 0.6 color dim align right valign top ESC \
ESC _ frost delete 1 ESC \
ESC _ frost clear ESC \
```

| Shape | Arguments | Options |
|-------|-----------|---------|
| `rect` | x, y, width, height | `radius R`, `fill COLOUR`, `line COLOUR PIXELS`, `edge smooth\|pixel` |
| `text` | x, y, text with `%XX` for spaces, `;` and `%` | `size S`, `color COLOUR`, `align left\|center\|right`, `valign top\|middle\|bottom` |
| `draw` | image number, x, y, width, height | `anim NAME`, `scale S`, `at X Y`, `alpha A` |

Positions and sizes are in cells from the anchor, with decimals; `radius` is
in cell widths and `size` in cell heights. `edge pixel` paints a rectangle
without smoothing, its round corners in steps of whole pixels. A colour is `#rrggbb`, `#rrggbbaa`,
`color0` to `color15`, or `background`, `surface`, `text`, `dim`, `border`,
`focus`, `accent`, `alert`, `warn` and `ok`, with `frost.` keys first. The same
number replaces a layer. Each screen holds up to 64 layers and 1024 shapes, and
the history as many, dropping its oldest; a command that would pass them, or has
anything wrong, is ignored whole.

### Drawings and images

A program uploads a `.toa` drawing, a PNG or a JPEG once under a number from 1
to 65535, in base64, and then places it in any layer with `draw`:

```
ESC _ frost image 7 part BASE64 ESC \
ESC _ frost image 7 data BASE64 ESC \
ESC _ frost layer 3 above; draw 7 0 0 8 4 anim walk ESC \
ESC _ frost image 7 drop ESC \
```

`part` adds a piece of the file and `data` adds the last one; each piece is
base64 on its own, and a sequence holds up to 128 KB. frost-term decodes the
file in its sandbox. `draw` fits it whole, centred, in the cells given: a
drawing at the largest whole scale that fits, with the colours of the theme and
of the terminal; an image scaled smoothly. `anim` plays an animation of the
drawing, from its first frame, while it is in view; placing it again with
another name changes it, and without one it shows its base.

`scale S` draws each pixel as S×S pixels of the screen instead, a whole number
from 1 to 255, or a fraction under 1 to shrink it. It starts at the corner of
its cells, or `at X Y` cells from it, also negative, and what falls outside
its cells is cut. `alpha A` draws it with an opacity from 0 to 255.

Numbers belong to each pane. The same number replaces the image, and `drop`
lets it go. A pane holds up to 64 images and 64 MB of decoded pixels; past
that, a new one lets go the oldest no layer uses, then the oldest out of view,
and is refused if what is in view leaves it no room. `toa show` of
tundra-libtoa sends a file this way.

### Canvases

A canvas is a picture a program paints in place:

```
ESC _ frost image 9 canvas 64 32 ESC \
ESC _ frost image 9 colors 1 #ff0000 color4#0000ff accent#00ff0080 ESC \
ESC _ frost image 9 zone 2 3 2 2 AQIBAg== ESC \
ESC _ frost layer 4 below; draw 9 0 0 32 8 scale 4 at -2 0 ESC \
```

`canvas W H` makes an empty one up to 2048×2048, its 256 colours transparent.
`colors E` sets the colours from entry E on: `#rrggbb[aa]`, a terminal colour
as `colorN#rrggbb[aa]`, or a theme colour as `NAME#rrggbb[aa]`, with the hex as
its fallback and its opacity. `zone X Y W H` writes W×H entries in base64, row
after row, inside the canvas; a larger change goes in several zones. frost-term
sends the window only the zones and colours that changed, together with the
next screen.

## Terminal type and ssh

frost says `TERM=frost`, with its terminfo in `/usr/share/terminfo`. Over ssh,
the machines marked with `Tag tundra` in `~/.ssh/config` get `frost` and the
rest `xterm-256color`: `/etc/ssh/ssh_config.d/frost.conf` says so, and only when
the local `TERM` is `frost`. ssh takes the first `SetEnv` that applies, so a
host with a `SetEnv` of its own needs `TERM=xterm-256color` in it.

## Requirements

- libseccomp.
- wayland-client, wayland-cursor and xkbcommon, and to build, wayland-scanner and
  wayland-protocols. Dead keys take the compose table of the locale, from the
  X11 locale data.
- tic, of ncurses, to build the terminfo.
- tundra-libconf, which reads the configuration.
- tundra-libdraw, which paints the screen and reads the fonts and the theme,
  and tundra-libtoa: frost-term decodes drawings and images with them.
  Built checkouts of tundra-libconf, tundra-libtoa and tundra-libdraw next to
  this one, or where `CONF_DEV`, `TOA_DEV` and `DRAW_DEV` say, are used
  instead of the installed ones.

## Exit status

`0` the program ended well, `1` it failed or frost could not start, `2` invalid
usage.

## Tests

`make check-unit` builds and runs the unit tests with ASan and UBSan.
`make check` adds the tests of the built programs: `tests/tools/client` plays
the window for a `frost-term` built with the sanitizers, and a built
tundra-borealis next to this one (`BOREALIS_DEV`), without a screen, takes the
window. `tests/ref/window.txt` is a screen and `window.png` how it is painted,
reviewed once by eye; the window has to show the same. `make bench` times a
`cat` of 100 MB of short lines and of long ones in frost, in foot if it is
installed, and in `script`, which only reads the pty: what the kernel takes.
It also gives the latency from a key to the frame with its letter, median and
worst of 50, as the test socket of borealis measures it.

`tests/rec` holds what real programs wrote to a terminal (nvim, less, man,
htop, git, ls) and the screen each one leaves, reviewed once by eye; a unit test
replays them. `make tools` builds `replay`, which prints the screen a recording
leaves, and `bench-vt` and `bench-screen`, which measure the parser and the
screen. `tests/tools/gen-width.py` writes `src/width-table.h` from the Unicode
16 database of Python.
