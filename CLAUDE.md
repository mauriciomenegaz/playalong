# Play Along

A small Omarchy desktop app (C++ and Qt Quick) that turns a MuseScore or
MusicXML score into play-along MP3s, one per tempo, with only the chosen parts,
and copies them into a folder for the song on an Android phone over USB. It
serves the "dueto" track of the piano practice plan in `../estudo-piano`: the
user mutes the part they play (piano) and practices with the other (clarinet)
from slow to full tempo.

## Where things are

- `src/scorexml.*`: pure MusicXML read and rewrite (drop parts, scale every
  `<sound tempo>` and `<per-minute>`, insert a tempo when there is none, move
  tempo marks out of parts that are dropped, add the click part and the
  count-in bar).
- `src/scoreloader.*`: `.musicxml`/`.xml` read directly; `.mscz`, `.mscx`,
  `.mxl` converted to MusicXML by MuseScore first.
- `src/exporter.*`: per tempo, rewrite, render with MuseScore, save on the PC
  with `QSaveFile`, make the song folder on the phone, copy with gio.
- `src/phones.*`: phones through gvfs-mtp and the `gio` command (mount, list,
  mkdir, copy); follows plugging in with `gio mount -o`.
- `src/backend.*`: the window's state. `src/cli.*`: `playalong parts` and
  `playalong render`, which need no display.
- `src/Main.qml`, `src/PhoneFolderPopup.qml`: the window and the folder chooser.
- `src/portalfilepicker.*`: copied from Omacut, trimmed to opening a score.

## Facts learned the hard way

- MuseScore here is the AppImage in `~/Applications`, not a package. Its CLI
  works headless with `QT_QPA_PLATFORM=offscreen`: `<appimage> -o out.mp3 in`.
  It has no option to mute parts or change tempo, hence the MusicXML rewrite.
- A score with no tempo plays at 120 in MuseScore.
- MuseScore's export has no count-in or metronome. An added unpitched part
  with `midi-unpitched` 77/78 on channel 10 (GM high and low wood block,
  1-based in MusicXML) plays fine. Its level is a dynamic in its first bar
  (`mp`, `<sound dynamics="50">`; the user found `f` at 100 too loud), and
  that dynamic must sit in the count-in bar, or the count-in clicks come out
  at the default level instead.
- The serenade's tempo marks are only in the clarinet part, so dropping the
  clarinet used to drop the tempo (played at 120). Tempo marks of dropped
  parts are now copied into the first kept part.
- Check timing changes on a real render: at 50% the serenade (3/4, 66 BPM)
  clicks every 1.82 s and the count-in adds one bar, 5.45 s. Compare renders
  that differ in one option only (`--click` against `--click --count-in`).
- Going .mscz → MusicXML → MP3 gives the same length as .mscz → MP3 on the
  user's scores, so the round trip loses nothing that matters for playback.
- The phone (motorola edge 50 neo) appears as an MTP volume in `gio mount -li`;
  once mounted the mount is named just "mtp". Its storage is called
  "Armazenamento interno compartilhado". `gio copy` over an existing file on
  the phone replaces it; `gio mkdir` on an existing folder fails with "already
  exists"; `gio remove` on phone files fails with "Operation not supported"
  (deleting through `/run/user/1000/gvfs/mtp:host=…/` works).
- Flux and LocalSend were considered for delivery and rejected: neither lets
  the computer choose the folder on the phone.
- Default phone folder is the storage's `Music`; each song gets its own
  subfolder named after the score's title.
- `omarchy agent look` renders highlighted buttons without a background only
  when no Omarchy theme is present (a temp HOME without `--theme`); with any
  theme they draw fine.

## Working on it

Follow the omarchy-make-app skill. `bin/build`, `bin/test` (offscreen; the
tests fake MuseScore and gio with shell scripts), `qmllint` on changed QML,
`omarchy agent look app -- ./build/playalong <score>` to see the window, and
`cmake --install build --prefix ~/.local` to update the launcher entry.
After changing `share/playalong.svg`, install, then run `omarchy-theme-set-icons`:
it bumps `~/.local/state/omarchy/current/icons.revision`, which makes the shell
reload icons under `~/.local/share/icons` (it otherwise keeps the old image in
memory). Check the SVG with Qt, not only rsvg, since the launcher draws it with
QtSvg.
Translations: `src/i18n/en.json` lists every string; `pt.json` and `da.json`
translate them all.
