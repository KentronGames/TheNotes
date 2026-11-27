# The Notes

An Unreal Editor plugin for leaving developer notes in the level itself. A note is a marker standing where
the problem is, carrying a title and a body; you read it by putting the cursor on it in the viewport, and
you never enter Play Mode to do it.

It is a way to talk about a place in the world while looking at that place — and, from the content
browser, about an asset while looking at the asset. It ships no content, and nothing it does is written
into your maps or into the assets you comment on.

## What it does

**A note stands in the scene.** Right-click anywhere in the level viewport and pick **Create DEV Note
Here**, or press **Shift+N** to put one wherever the cursor is pointing. The note appears already
selected, so the title goes straight into the details panel — and if exactly one actor was selected when
you made it, that actor's name is already in the title, because a coordinate says where a problem is and
not what it is attached to.

**Hover to read it.** Put the cursor on a note and its panel opens next to it: the title in orange, the
text in white, the author signed along the bottom. The panel is sized to what it holds rather than to a
fixed rectangle, so a one-line note does not cover the viewport. It hangs off the note, not off the cursor
— it labels the thing, not the screen.

**Shift+P pins it open**, so the note can be read while the thing it is about is being fixed. **Show All
DEV Notes** puts every note's title on screen at once — titles only, because a dozen full panels is a wall
of text with a level somewhere behind it.

**A comment stands on an asset.** Right-click any asset in the content browser and pick **Add Comment**:
one box, one thought, and the asset's own name becomes the title. Several assets selected get the same
comment each, because that is what saying one thing about a batch means. A comment has no marker and no
coordinate — it is about a thing, not about a place — so it is written to disk the moment the box closes
rather than waiting for a level to be saved.

**Every note in one list.** The **DEV Notes** tab (Window → Tools) lists notes from every level and every
comment on every asset, not only the open map: author, collection, title, where it belongs, and when it
was written and last changed. Every column sorts. The filter box takes words to look for anywhere, or
`author:`, `level:`, `asset:` and `collection:` to name a field — every term has to match. A **This level**
box narrows the list to the map that is open. Double-click a row and the viewport flies to that note, or
the content browser jumps to that asset; **Delete** removes the selected one.

**A note points at things.** **Links** in the details panel take an actor, picked with the eyedropper,
or another note. The text names each one as `[[Label]]`, so a sentence can say "pulling [[Lever]] lights
[[Lamp]]" and a reader knows exactly which two objects are meant. A note that is open or selected draws a
line to everything it links to, with the label at the far end. A link whose object is gone is shown as
MISSING next to the note. The file keeps each target's path, its editor identity and where it stood, so a
reader with no editor open still knows what and where it is.

**A note can carry a conversation.** **Thread** holds messages under the note, each signed and stamped:
a question, an answer, a remark. Two people, or a person and an agent, can talk about a place in the place.

**A note can be a path.** A path note is an arrow standing in the scene: a solid red band half a metre wide
through its corners with a wide head at the end, dashed for another way the walk may go, drawn in front of
the world so nothing hides it. Select it and every corner has its own handle: drag either end, or any corner,
with the gizmo, up and down too; dragging the arrow itself moves it whole; Alt-drag a spline point to add a
corner. A corner stays exactly where it is put - the arrow knows nothing of floors. A corner's **Label** says
what the walk does from there to the next corner, and is drawn over that stretch.

**Kinds.** A project can name kinds of note besides the ordinary one (Project Settings → #Notes → **Kinds**):
a name, a mark (disc, diamond or arrow), a colour, and an optional **Shared Directory**. Notes of a shared
kind are the team's: every author's notes of that kind in one level are kept in one file under that
directory, and each note still records who wrote it. This is how a team marks a level with something that
is not one developer's passing thought, such as the points of a scenario or the route of a walk. The plugin
creates notes of a kind through `UTheNotesEditorSubsystem::CreateNoteOfKind` and `CreatePath`, and leaves the
menus that offer them to the project.

**A note stands in an outliner folder.** A note can be filed into a folder in the outliner like any actor.
Renaming the folder there carries the note along, and the file records the folder. A note is only ever put
into a folder that already exists, so a note never makes a folder of its own for someone to save.

**Notes are closed by deleting them.** There is no "resolved" flag on purpose: the store is plain text, so
a repository that commits it already remembers every note that ever stood in a level, and what it said.
Deleting is how a thought stops taking up space in a scene without stopping being recoverable.

**Notes never touch the map.** The actors are spawned transient, so a note can never appear in a level
designer's diff. The note itself lives as plain text outside the content tree: text a human reads in a
review, not an asset that has to be opened to be understood.

**One file per author, per level.** Two people writing notes in the same level write different files, so
their work merges with no conflict, and a file's path says which author and which level without anything
having to parse it. Opening a level reads only the files that level needs.

**Identity survives editing.** A note keeps its id when it is moved, retitled or rewritten, and the
"changed at" stamp moves only when a human actually changed something — dragging one marker does not
restamp every note in the file.

**Notes arriving from source control appear on their own.** The notes directory is watched, so a pull
that brings in a colleague's notes puts them in the level and in the list without reopening the map.
Where the platform cannot watch a directory — a network share, most often — the **Reload** button on
the DEV Notes tab and the `TheNotes.Reload` console command do the same thing by hand.

## Installing

1. Copy `TheNotes` into your project's `Plugins/` folder.
2. Restart the editor and enable **The Notes**.
3. Set your name in Project Settings → Plugins → **The Notes (this developer)**. Empty means the account
   the editor runs under, which is usually right and occasionally is not.
4. Decide whether note files are committed. They are text and they diff cleanly, so committing them is the
   point of the one-file-per-author layout — but nothing forces it.

Requires Unreal Engine 5.8.

## Where notes are kept

```text
<YourProject>/DevNotes/<Author>/<Level>.json
<YourProject>/DevNotes/<Author>/Assets.json
<YourProject>/DevNotes/<Shared Directory>/<Level>.json    notes of a shared kind
```

`/Game/Maps/L_Main` becomes `Game.Maps.L_Main.json`, so the path is readable and the file name cannot
collide with another level's — or with the assets file, because a level's flattened name always carries
its mount point. Comments on assets share one file per author rather than taking one each: an asset is
commented once or twice in its life, and the point of the file is that a reader opens ONE path to see
everything this author has said about the content. A file that will not parse is reported and skipped —
never silently treated as a level with no notes.

## Settings

Two objects, split by who owns the answer:

- **The Notes** (Project Settings → Plugins) — what a team shares: the notes directory, the sprite a note
  shows in the world and the colour it is drawn in, and the actor class a note is spawned from. Saved to
  `DefaultGame.ini`, which is the file you commit. All of them ship at their defaults, so the plugin works
  before anyone configures it — and the icon's default colour is the amber the mark already is, so setting
  nothing changes nothing. The tint recolours the built-in mark; a project naming its own **Note Sprite**
  colours that texture when it makes it.
- **The Notes (this developer)** (same place) — the name new notes are signed with. Saved per user, because
  one shared author name would sign everybody's notes with whoever set the project up first.
- **The Notes (View)** (same place) — how the hover panel looks: spacing, the width the text wraps at, the
  five colours, the three font sizes, and whether the title and signature are drawn in capitals. Saved per
  user as well: the contrast that reads over a bright blockout is not the one that reads over a night
  scene, and a preference like that must never dirty a file the team shares.

A note's mark takes the narrowest colour that applies to it: its own, if the note overrides one in the
details panel; otherwise the colour its collection is given in **Collection Icon Tints**; otherwise the
general **Note Icon Tint**. Turning a note's override off hands it back to its collection.

Pointing **Note Actor Class** at your own subclass is how a project with its own interaction or selection
system gets its components onto a note; the plugin never names another module's types.

## What it does not do

- **Notes do not appear in a packaged game.** A note carries a "show in game" flag and the store keeps it,
  but nothing reads it at runtime yet — the flag is reserved, not wired. Files outside `Content` are not
  staged into a build by any packaging setting either, so this is two problems and not one.
- **No history.** A note is its current text. What it said last week is whatever your version control says
  it said.

## What it does not depend on

Engine modules only — no third-party libraries, no other plugins, no content packs. The note sprite is read
from the plugin's own `Resources` folder rather than shipped as an asset, so a project gets a note that
looks like a note without importing anything. Uninstalling leaves your project as it was, minus a folder of
text files you can read without the editor.

## Licence

MIT — © 2026 Kentron Cowboys. The full text is in [`LICENSE`](LICENSE).
