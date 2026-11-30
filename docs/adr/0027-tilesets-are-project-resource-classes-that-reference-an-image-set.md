# TileSets are project resource classes that reference an ImageSet

**Status**: accepted

A TileSet was a file the renderer opened by hand. It was not a resource: the
resource manager did not list it, could not reload it, and nothing else could
depend on it, so it had no type either - nothing knew whether what it held was
sector-shaped or object-shaped. The fact that paired a TileSet with its pixel
sheet lived in a separate YAML registry that no code owned, and the fact that
named the PNG to load was written a third time inside the TileSet itself. Three
files, one fact, and nothing checking that they agreed - so the author found out
at runtime, as a magenta panel and a diagnostic line. **We made the TileSet a
resource.** A `SectorTileset` or `ObjectTileset` manifest record names a
`Content` `TextFile` holding the authored YAML and an `ImageSet` holding the
pixels its tiles are cut from. That record *is* the pairing, the resource type
*is* the sector/object distinction, and the install opens no file at all.

This **supersedes two clauses of [ADR 0010](0010-render-world-canvases-with-mpp-and-manage-assets-as-resources.md)**,
both of which are stated in that ADR's introduction as present-tense claims and
both of which stopped being true in this chain (#1132-#1142). ADR 0010's
introduction now points here rather than being quietly rewritten, so a reader of
the old decision is told where it stopped.

## The two clauses this supersedes

- **"there are no project-specific tileset resource classes"** - **superseded.**
  `pf::render::SectorTilesetResource` and `pf::render::ObjectTilesetResource`
  are project-specific tileset resource classes, registered under the manifest
  types `SectorTileset` and `ObjectTileset`. The Considered option ADR 0010
  rejected under the same name - "Introduce project-specific tile-set resource
  classes", rejected because `ImageSet` already provides named atlas rectangles
  and because repetition is a rendering semantic rather than a resource kind -
  is the thing we went on to build. What ADR 0010 got right survives in the
  shape: the new classes hold no pixel region and no UV. `ImageSet` stays the
  runtime pixel-region contract and the only source of a drawn region. The
  tileset resource is a class because the *authored semantics* need a home that
  is typed, listed, reloadable and dependable - not because a rectangle needed a
  new kind.
- **"there are no parallel atlas metadata caches"** - **superseded as a
  description of the arrangement, and answered the same way the concern behind
  it wanted.** The project now does keep atlas metadata in a project-owned
  object that the install reads, rather than deriving everything from the
  `ImageSet` alone. What the clause was guarding against was a *second*
  authority that could diverge from the resource-manager object, and that is
  precisely what was removed: `resources/atlas-sets.yaml`, the authored
  atlas-set registry that stated the atlas-to-tileset pairing beside the
  manifest instead of inside it, is deleted (#1140), along with
  `AtlasSetRegistry`, `AuthoredAtlasSet`, `AtlasAuthoredFormat` and the install
  entry points that went through them. The rejection of parallel authorities
  stands; the claim that there are *no* project-side atlas metadata caches does
  not, and should not be read as still standing.

## What a TileSet resource is

Two types, each composite with exactly two declared dependencies:

| Manifest type | Class | `Content` | `ImageSet` |
| --- | --- | --- | --- |
| `SectorTileset` | `pf::render::SectorTilesetResource` | the authored sector tileset YAML | the sector sheet |
| `ObjectTileset` | `pf::render::ObjectTilesetResource` | the authored object tileset YAML | the object sheet |

Being composite is the whole design. The record names no file of its own; it
names two dependencies. The manager reads the `TextFile`, hands the tileset a
null data stream as composite resources get, and the tileset parses the text its
`Content` dependency is holding. No part of the class touches a filesystem
path. That is what makes a reload of the text a reload of the tileset, and what
makes the pairing a dependency the resource manager enforces rather than a
registry file hoping for the best.

The two dependencies are deliberately asymmetric. `Content` is read at create
time because a tileset cannot exist without parsing something. `ImageSet` is
not: which pixels a tileset is paired with says nothing about whether the
tileset is well formed, and the check that needs both - that the tileset's
regions fit the sheet - belongs to the install, where the sheet is actually in
hand. The class carries the `ImageSet` dependency and reads nothing from it
beyond which resource it resolves to.

Seven tileset resources ship over six text files: `SectorAtlasTiles` and
`StationAtlasTiles` as sector sets; `ObjectAtlasTiles`, `AgentAtlasTiles`,
`FurnitureAtlasTiles`, `DoctorFemale1AtlasTiles` and `StationFurnitureAtlasTiles`
as object sets. `objects.tileset.yaml` backs two of the object sets, and the
manager holds that `TextFile` as one instance shared by both - which is why
`TextFile` resources are named by file (`ObjectsTilesetYaml`) rather than by
consumer: naming it after either atlas would break the sharing.

## Why two types and not a `kind` field

The registry carried the sector/object distinction as a `kind:` string compared
at install time. A string compared too late is a string that can be wrong in
every direction: nothing stopped the Sector slot being handed an object sheet
except a comparison someone had to remember to run, and the Artwork panel, which
ran no such comparison, offered every sheet in every slot. With two types the
mismatch is a failed cast at the install and the panel's list is filtered by
type, so the wrong shape is not in the list to click (#1134, #1138). The
`kind` field is gone; content says what it is by which type the manifest
declares it.

The three object-shaped slots - Objects, Agent and Furniture - share one type
rather than having three, because the renderer asks all three the same question
of their artwork and gets the same answer shape. What distinguishes them is
which sheet each is paired with, which is a fact about the manifest and not
about the class.

`sectorSheetOf()` and `objectSheetOf()` are two functions rather than one that
takes either type on purpose. Handing the Sector slot's sheet to an object
install is exactly the mispairing this design exists to make impossible, and one
function that answered for both types is one function that could.

## Why the classes live in `pf-render`

They are registered through `pf::render::registerTilesetResourceTypes()`,
which the application's existing `registerApplicationResourceTypes()` calls
beside the project's other resource types. The resource class lives with the
code that consumes it. `pf-render` does not link the application's resource
module and must not start to; the render module owns the class, and the
application owns the decision to register it.

## What the install does, and what it no longer does

The install pairs two things already in hand: the pixels decoded behind the
`ImageSet` resource and the render semantics already parsed into the tileset
resource the slot names. It reads no files - not the registry, not the tileset,
not a manifest. That is a property with a check behind it rather than an
assertion: `atlasInstall/theInstallReadsNoFiles` loads every resource the four
slots need, deletes the staged bundle underneath them, and requires the
four-slot install and both slot selections to run again with no diagnostics and
byte-identical installed artwork; the same check then reads the install's own
source and refuses the file-opening tokens - the YAML loader, the stream types,
the C open call - in every install entry point, so a read that no runtime path
reaches still fails it (#1140).

Self-validation stays where it was: the loader refuses an unsupported version, a
bad grid, an out-of-bounds region and a missing surface, and this work changes
nothing of that - the same loader runs, reached now with text from the `Content`
resource rather than a path the renderer opened.
Cross-resource validation stays at the install, where both sides are known. A
bad pairing stays a recoverable slot diagnostic with the magenta fallback rather
than a startup failure, which is the failure behaviour authors already
understand.

Reload is driven by the dependency list rather than by a hand-ordered list of
resource kinds. `pf::render::refreshWithDependencies` walks a resource's
declared dependencies depth-first and post-order, deduplicated by pointer
identity, so a tileset is re-parsed only after its `TextFile` has been re-read,
two sheets cut from one image decode once, and a resource that grows a third
dependency is walked with no change to the walker. The manager's own refresh
deliberately re-reads only the one resource it is handed - a choice made for
every resource type in every application on that SDK - so the cascade lives
project-side rather than in the vendored layer. The one vendored change is a
read-only accessor returning a resource's dependency list, which was private
and reachable only by dependency id. That is lifecycle plumbing on a submodule
this project already owns lifecycle commits against; it is explicitly not the
schema extension ADR 0010 rejected.

## What the author writes

One manifest entry per atlas, naming the tileset, its text file and its sheet.
The author's model goes from "three files that must agree" to "one entry that
says what this is". The `image:` field is gone from the TileSet YAML (#1141):
it existed only to tell the generator where the PNG lives, and the generator
now resolves that from the manifest by following the atlas's `ImageSet` to its
`Image` and reading that image's location - which is strictly better for drift,
because it checks the file the application will actually load rather than the
file the TileSet claims. A TileSet that still carries the field is refused
rather than quietly ignored.

World schema went to 77 for the four persisted slot keys: `sectorTileset`,
`objectTileset`, `agentTileset` and `furnitureTileset`. Documents written
before 77 are read under the old key and the stored name is resolved by one
mechanical rule, `<AtlasName>` to `<AtlasName>Tiles`, which covers every
shipped atlas without a lookup table and keeps a deliberately-chosen custom
theme resolving to its own tileset rather than silently falling back to a
default.

## Considered options

- **Keep the registry and make the tileset a resource beside it.** Rejected:
  that is two statements of the pairing again, one of them authoritative and one
  of them decorative, which is the failure this chain exists to end. The
  registry's whole content is expressible as two dependency ids on the record
  that already names the tileset.
- **One tileset resource type with a `kind` field.** Rejected: the field is the
  old design with a new owner. It cannot filter the Artwork panel's lists, it
  must be compared somewhere that someone has to remember, and a wrong value is
  silent until the comparison runs. Two types make the distinction the type
  system's problem.
- **Put the classes in the application's resource module.** Rejected: the render
  module consumes them and does not link that module. Moving the classes there
  would either add a dependency `pf-render` must not have or split the tileset
  code away from the loader, the install and the draw path that read it.
- **Extend the vendored `ImageSet` schema to carry the render semantics.**
  Rejected for the reasons ADR 0010 #1015 already gives, and unchanged by this
  work: `ImageSet::ImageDefinition` is a fixed pixel region plus derived UVs in
  the vendored SDK, and widening it changes a shared library's resource schema
  inherited by every application on that SDK in order to carry semantics only
  this renderer reads.
- **Give the tileset resource a validity flag and an error-string accessor so
  the install can report parse failures without throwing.** Rejected: creation
  and loading already run inside an acquire, create, load, release-on-throw
  pattern at the point of use, and a throwing parse propagates through it and
  is caught per-slot exactly as a throwing image decode is today. A flag would
  be a second account of whether the resource loaded, next to the one the
  manager already keeps.
- **Leave the `image:` field in the YAML as a convenience for readers.**
  Rejected: it is a third statement of which sheet, and the generator checking
  it verified a claim rather than the thing that gets loaded. Removing it makes
  the check verify the manifest's own chain.

## Consequences

- **The renderer opens no TileSet files.** Every asset the render path uses
  arrives through the resource manager. A TileSet that is not in the manifest
  does not exist as far as the application is concerned, which is the same
  rule every other asset already lived under and is what makes a fresh checkout
  self-describing with no out-of-band registry.
- **A new themed atlas is one manifest entry.** Adding a sheet means writing the
  `Image`, the `ImageSet` and the tileset record. There is no second file to
  remember, and no way to add a pairing that nothing validates.
- **The type boundary is enforced in two places that must agree.** The panel's
  list filters by type so the wrong shape cannot be picked; the install casts
  and refuses so the wrong shape cannot arrive by any other route. A change to
  which type a slot takes has to change both, and the headless checks assert the
  list and the refusal separately.
- **Reload semantics are now graph-shaped rather than list-shaped.** Anything
  added as a dependency of a tileset is reloaded with it automatically. The
  converse is a hazard worth naming: a resource that *should* be reloaded but
  declares no dependency will not be, and nothing will complain - so a new
  dependency edge is a manifest edit that carries reload behaviour with it,
  silently and correctly, and a missing one is a stale resource with no error.
- **The glossary had to move.** CONTEXT.md listed "TileSet" among the terms to
  avoid as a synonym for a Furniture definition. That reading - a ban on the
  word - would have made this design unspeakable. The entry now says the avoid
  is against using TileSet as a synonym for a Furniture definition, which is
  what it always meant and leaves the word free for the thing it names here.
- **ADR 0010 is marked, not rewritten.** Its introduction points here. A reader
  who arrives at the old decision's present-tense claims is told which two of
  them this ADR replaces, so the old text keeps its shape as a record instead of
  being edited into agreement with a design it argued against.
