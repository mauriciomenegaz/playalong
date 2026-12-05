# Play Along

![Play Along with a clarinet and piano duet loaded](docs/screenshot.png)

Turns a MuseScore or MusicXML score into play-along MP3s: you pick the parts to
hear, and it makes one MP3 per tempo (50% to 100% of the score's tempo by
default), saves them on this computer, and copies them into a folder for the
song on an Android phone connected by USB.

Made for practicing duets: take your own part out, start at half speed, and
work up to tempo while the phone plays the other part.

## Needs

- **MuseScore 4**, which renders the audio: the `musescore` package, or
  MuseScore's AppImage in `~/Applications`, `~/.local/bin` or `~/Downloads`.
  `PLAYALONG_MUSESCORE` picks a binary explicitly.
- **gvfs-mtp**, which reaches the phone. Plug the phone in, unlock it, and pick
  *File transfer* in its USB notification.
- Qt 6 (base, declarative, svg, wayland) and CMake to build.

## Use

1. **Open score** (`O`): `.mscz`, `.mscx`, `.musicxml`, `.mxl` or `.xml`.
2. Untick the parts you'll play yourself (`1`–`9`).
3. Edit the tempos if you want others (`T`): percentages, separated by commas.
4. The phone's `Music` folder is the default; **Choose folder** (`F`) picks
   another. Each song gets its own folder inside it, named after the score's
   title (`N` to rename it).
5. **Create MP3s** (`Space`).

Files are named `<song> - 050%.mp3`, zero-padded so they sort by tempo. When
only some parts are in, their names are in the file name too
(`<song> (Clarinet in B♭) - 050%.mp3`), so a second mix doesn't overwrite the
first. A copy of every MP3 stays in `~/Music/Play Along/<song>/`.

| Key | Action |
| --- | --- |
| `O` | Open a score |
| `1`–`9` | Put a part in or out of the MP3 |
| `T` | Edit the tempos |
| `F` | Choose the folder on the phone |
| `N` | Name the song's folder |
| `Space` | Create the MP3s, or stop |
| `?` | Show or hide the shortcuts |
| `Q` | Quit |

In the folder chooser: `Return` opens a folder, `Backspace` goes up, `N` makes
a new folder, `U` uses the current one, `Escape` cancels.

## Command line

```bash
playalong parts score.mscz --json
playalong render score.mscz --parts "Clarinet in Bb" --tempos 50,75,100 \
  --phone "mtp://<phone>/<storage>/Music/" --json
```

`playalong --help` lists every option. `gio mount -li` shows a connected
phone's `mtp://` address.

## How it works

MuseScore converts the score to MusicXML. For each tempo, Play Along removes
the parts you left out, multiplies every tempo marking (`<sound tempo>` and the
metronome mark) by the percentage, and has MuseScore render that to MP3, so a
slow version is played slowly rather than stretched. gio copies the files over
MTP, which has no write-then-rename, so files are saved whole on the PC first.

## Build

```bash
bin/build
bin/test
cmake --install build --prefix ~/.local
```
