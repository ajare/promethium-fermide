# The Layer Image set is removed; the sheet machinery stays

**Status**: accepted

A Layer could bind its own Sector Image set, so one Layer's Sectors drew their
surfaces from a different sheet than the World's (#1085-#1098). No author used
it: no shipped World binds a Layer, and no authored content anywhere depends on
one. **We removed the capability rather than leaving it unloved - every Layer
draws its Sectors' surfaces from the World's sector Image set, with nothing to
bind and no per-Layer resolution to disagree with what was installed.** What
was left behind is deliberate too: the general Sector sheet machinery stays
exactly as it was, because it was never specific to the feature that prompted it.

The cost of keeping the feature was paid by the author every time the Layers
table was opened. A Layer row carried an Image set combo whose leading entry
read "Inherit (SectorAtlas)", and once any Layer was bound the Artwork panel
had to add a sentence explaining that the Sector combo above it no longer
answered "what does this World's Sector look like". The author was being asked
to decide something they had no opinion about and then told why the answer they
had read elsewhere stopped being the whole answer. Worse, the feature came with
a whole failure taxonomy - a binding that resolves to nothing, a binding that
names something that is not an Image set, a binding whose sheet pairs badly, a
binding to the very sheet the World already selects - existing only to explain
a decision nobody wants to make. Removing it takes the question, the caveat and
the taxonomy out together: the Sector selection answers for every Layer in the
World, and one answer is the whole answer.

The removal was safe because of what the glossary entry had always claimed about
the feature: **artwork only, changing no traversal, capacity, pathing or
simulation state**. Nothing in the simulation read a Layer's sheet, so nothing
in the simulation changes when it goes. A document written while the binding
existed still loads: the reader neither asks for the per-Layer sheet field nor
carries it, so the field is dropped silently, every Layer draws the World's
sheet, and nothing is refused. The World schema went to 76 for it, with the
version note carrying the explanation the load itself does not give - a
pre-76 document that bound a Layer and one that never bound one now look the
same once read, and the version is what says which the file was.

## Considered options

- **Keep the binding and hide the column.** Rejected: the field, the authoring
  seam, the runtime read and the per-Layer draw resolution would all still
  exist and still be reachable by any caller that assumed the feature was live.
  Hiding the entry point leaves the capability - and the possibility that a
  Layer's sheet disagrees with what was installed - with only the editor's
  layout standing between it and someone using it.
- **Replace it with a Layer artwork scheme: themes, skins, a per-Layer palette.**
  Rejected: nothing asked for one. The removal is a removal, not a
  substitution, and inventing a replacement to justify deleting the old shape
  is how the next unloved feature gets built.
- **Remove the whole sheet chain with it - the keyed registry, the holdings, the
  triangle identity, the batch binding.** Rejected: that chain is general
  machinery that outlived the feature which prompted it. It is what the install,
  the artwork reload and the batch allocator run on, and removing it would be a
  much larger change with its own case to make. It gets removed on its own merits
  someday, or stays because those merits keep paying; a per-Layer binding being
  taken out is no argument about either.

## What stays standing, and why

Five pieces of machinery were built during the feature chain and are kept
untouched. Each answers a question the renderer asks whether or not any Layer
can bind a sheet - which is why removing the feature is no argument about them.

- **The keyed Sector sheet registry** (`SectorSheetRegistry`, #1087). Installed
  Sector sheets held by atlas name, resolvable with no render stack, no OpenGL
  context and no MPP resource. This is the GPU-free half of the renderer's
  Sector artwork: it is what lets the install say what is installed, what a
  name resolves to and which sheet draws - and what lets a headless check drive
  the real install path instead of a stand-in beside it.
- **The alongside-install path** (`installAlongside` / `installSectorSheet`,
  #1091). A keyed write that leaves the drawn sheet where it is. The artwork
  reload needs it: a reload re-reads every installed sheet, and only the sheet
  already drawn may go back in through the drawn role. Putting the others in
  through `install()` would move what is on screen as a side effect of
  refreshing it, which is the one thing a reload must never do.
- **The sheet holdings** (`SectorSheetHoldings`, #1097). What one render stack
  has taken up and the only thing that lets it go. A recorded Sector batch owns
  the texture its pixels sit behind, so an acquisition cannot be dropped while
  anything still draws with it and must not be held forever either. The
  question-and-release split - `unbound()` answers what may go and changes
  nothing, so the caller can put GPU bindings down first - is what keeps that
  ordering honest.
- **The triangle sheet identity** (#1089). A recorded Sector triangle carries
  its Sector family and, beside it, the atlas name the install keyed its sheet
  under. The family says which pipeline draws it; the sheet says which pixels.
  A triangle recorded without its sheet binds whatever texture its batch
  happened to be created against, which is the mistake the identity exists to
  prevent.
- **The batch binding** (#1089). The segment builder treats the sheet as part
  of what ends a run and keys a retained batch by pipeline *and* texture, so
  two sheets in one frame are two batches each bound to its own sheet, and a
  batch belongs to the sheet it binds rather than to where that sheet appeared
  in the stream.

### The placeholder second sheet is deleted, superseding #1118 D5

Spec #1118 decided that `SectorAtlasLayer1` stayed shipped as an ordinary
alternate sheet and that renaming it was deliberately deferred rather than
bundled with the removal. **That decision is superseded: the placeholder is
deleted.** What #1118 asked for was a second installed Sector sheet for the
checks to drive. What shipped was a byte copy of `SectorAtlas` with a
hand-copied region list, carrying a comment that admitted the copy does not
follow the original - when `SectorAtlas` gains a tile the copy has to gain
it too, or a World drawing it shows magenta. Shipped artwork whose only
consumer is a test fixture, rotting in step with the sheet it copies, is not
an asset worth its bytes.

The checks that needed a second installed sheet now drive `StationAtlas`,
which ships as a real `kind: sector` sheet with its own artwork and its own
tileset. Nothing about those checks had to change in kind: none of them needed
the second sheet to resemble the first.

Four checks went with the placeholder rather than being re-factored, because
what they drove cannot be reached by any sequence of author actions:

- **`atlasInstall/twoSheetsInOneStreamBecomeTwoBatches`** and
  **`atlasInstall/eachSheetKeepsItsOwnBatchWhenTheOrderMoves`** put two
  sheets into one recorded stream. Since #1122 every Sector draws the drawn
  sheet, so no frame the application produces holds two sheets at once. The
  two also needed the sheets to be tile-identical - the whole force of the
  check is that the split is blamed on nothing but the sheet - and that is
  what made a byte copy the only fixture that could drive them.
- **`artworkReload/everyFailedSheetIsNamedAndTheOthersKeepServing`** and
  **`artworkReload/aRefusedTilesetPairingLeavesTheDrawnSheetServing`**
  needed **three** installed sheets: one drawn, one broken, and one reached
  after the failures to prove the walk carried on. Only two Sector sheets
  ship, so the registry cannot hold three however many times an author
  changes the selection.

The reload path keeps its coverage where it is reachable: `aChangedSecondSheetIsPickedUp`
drives a changed second sheet over a two-sheet registry, which is exactly
what a World that has had its Sector selection changed once actually has.

What is lost is a guard on the sheet-keyed batch rule in the segment builder.
The rule stays in the code - a run still ends at a sheet change, and a
retained batch is still keyed by pipeline *and* texture - and nothing now
drives two sheets through it. The honest follow-up is whether that rule
should come out too; it is a larger call than deleting a placeholder, and it
is not made here.

## Consequences

- **Rebuilding this needs a decision, not an implementation.** The seam is gone
  from the authoring side, the runtime read is gone from the read surface, and
  the draw path resolves nothing of its own - so a per-Layer sheet cannot be
  reinstated by accident or by a caller who assumed it still worked. Anyone
  tempted to put it back should read this ADR first: the feature was tried,
  shipped, and taken out on purpose because its cost landed on the author.
- **The draw path has one authority.** Every Sector surface, Doorframe and
  Windowframe asks the registry's drawn sheet, and the World's selection is
  what installs and draws that sheet. There is no second source - the World's
  name, a Layer's binding - that can disagree with what was actually installed.
- **Some kept machinery now has no production caller on one of its two
  paths.** `installSectorSheet` and `installEmptySectorSheet` are driven by
  checks and by the reload rather than by any editor action. They stay under
  their existing checks; whether a query with no production caller should be
  kept is a separate call from whether the capability it served should come
  back.
- **The vocabulary is gone, not renamed.** CONTEXT.md no longer defines a Layer
  Image set, the Sector artwork documentation describes one drawn sheet, and
  no shipped asset, check name or comment still says a Layer owns a sheet. A
  reader who finds the old feature tickets in a search should stop here: the
  chain #1085-#1098 was removed, its per-Layer half entirely, and its kept half
  is described above rather than by the feature that first asked for it.
- **Floor depth and Sector surface variants are untouched.** They are the
  artwork-only features authors do use, and ADR 0023 - which cited the Layer
  Image set binding as precedent for render-only attribute storage - now rests
  that argument on the variants and the per-Sector floor depth, which carry it
  on their own.
