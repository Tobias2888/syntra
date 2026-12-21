# File formats and their versions

SYNTRA writes two kinds of files that people keep and share:

| File | Root element | Version property | Format |
|---|---|---|---|
| `.snt` (song) | `PROJECT` | `schemaVersion` | `getProjectFormat()` in `src/model/Migrations.cpp` |
| `.sntpack` (sound pack, a ZIP with `pack.xml`) | `PACK` | `formatVersion` | `getPackFormat()` in `src/content/SoundPack.cpp` |

Both also store `savedWith`, the SYNTRA version that wrote them.

- Older files always open: every newer version class upgrades them, one after the other.
- Newer files are refused without being touched, with a message that asks to update SYNTRA.

## The rule
Every change to what a file contains gets a new version: new, renamed or removed properties and elements, another meaning
of a value, and also changes to the saved state of a built-in instrument or effect. Adding something optional counts too,
because an older SYNTRA would drop it when it saves the song.

Changes that were not released yet may share one version. A version that was released is never changed again.

## Adding a version
1. Before the change, save a song with the current version as `tests/fixtures/formats/song-version<N>.xml`.
   "Songs of every earlier version still open" fails while it is missing.
2. Add `src/model/versions/ProjectVersion<N+1>.h` with a class derived from `FileVersion`. `getNumber()` returns N+1 and
   `upgrade()` turns a file of version N into one of version N+1. If nothing has to be converted it only returns `ok()`.
   Do not use constants or helpers that may change later: the class has to do the same in ten years.
3. Add it to the list in `getProjectFormat()` and raise `kSchemaVersion`.
4. Leave all older version classes as they are.

For packs do the same with `getPackFormat()` (classes in `src/content/versions/`). A new file format gets its own
`FileFormat` from the beginning.

## Versions of songs
- 1: up to SYNTRA 0.1.
- 2 (SYNTRA 0.2): `savedWith`; ready-made instruments can play the sounds of a pack (`keySoundsName`, `playsToEnd`,
  `key0` to `key11` in the instrument's state).
- 3 (SYNTRA 0.2): solo belongs to a pattern (`solo` on `NOTELIST`). Before, it muted the other channels everywhere and kept
  their old mutes in `UI_STATE` (`channelSolo`, `channelSoloMuted`); the upgrade brings those mutes back.
- 4 (after SYNTRA 0.2): patterns written as sheet music (`editor="sheet"` on `PATTERN`), with `voice`, `staff` and `accidental`
  on `NOTE` and the clef `grand`. Older patterns stay in the piano roll. Pack instruments keep their key (`transposition` in the
  instrument's state, in semitones from the written to the sounding note).

## Versions of packs
- 1 (SYNTRA 0.2): `id`, `name`, `author`, `SOUND` and `INSTRUMENT` with `KEY`s.
- 2 (after SYNTRA 0.2): `transposition` on `INSTRUMENT`, the key the instrument is in. Older instruments are in C.
