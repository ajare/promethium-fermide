#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <willpower/application/resourcesystem/ResourceCallback.h>

#include "DrawTypes.h"
#include "ObjectTileset.h"
#include "SectorTileset.h"
#include "TileArtwork.h"

namespace wp::application::resourcesystem
{
	class Resource;
	class ResourceManager;
}

// The shared renderer's atlas install path (#1014, driven against the shipped
// manifest by #1030).
//
// This is the code `WorldRenderStack` runs to turn the application's registered
// tileset resources into the four viewport tilesets. It is kept out of the
// render stack class for one reason: the stack cannot exist without a live OpenGL
// context, and nothing in the install path needs one. The pairing is pure CPU -
// a decoded `ImageSet` on one side, the authored tileset a resource already
// parsed on the other - so taking it out of the class is what lets a headless
// check drive the very functions the application runs instead of
// re-implementing them beside it.
//
// The install reads no files. Everything it pairs was read on the way in: the
// sheet decoded behind its `Image` resource, the render semantics parsed into
// the tileset resource the manifest named. Since #1140 there is no second
// statement of the atlas-to-tileset pairing left for the install to go and
// consult, and no read counter to notice if one ever comes back.
//
// That distinction is the whole point. Every install assertion written before
// #1030 called `installAtlasTiles()` by hand, which proved the helper while the
// real caller went untested; four defects (#1025, #1026, #1028, #1029) stayed
// green behind it. `WorldRenderStack` now holds a `ViewportAtlasSlots` and
// installs through `AtlasInstaller` exactly as a check does, so there is no
// caller left that can drift away from the path under test.
//
// The two authorities this path keeps apart, in the words of `TileArtwork.h`:
// the pixel region is the `ImageSet`'s, and the render offset and drawn
// size are the authored tileset's. Neither is derived from the other.

namespace pf::render
{
	// A viewport atlas resource as the application's resource manager hands it
	// out. Named here so the install path's signature says what it installs
	// without pulling the Willpower resource headers into every includer.
	using AtlasResource = std::shared_ptr<wp::application::resourcesystem::Resource>;

	// The tileset resource the viewport's Sector slot carries when nothing has
	// selected another, and the name the default Sector sheet installs
	// under (#1087, renamed for the tileset resource in #1133). Named once
	// so the slot's default and the nameless install cannot come to mean two
	// different names, which would leave the draw path looking for a sheet
	// nothing ever installed.
	inline constexpr char const* kDefaultSectorTilesetName{ "SectorAtlasTiles" };

	// The four viewport atlas slots as the shared renderer holds them: which
	// resource each slot is named for, what is loaded behind it, and the
	// diagnostic its last install produced.
	//
	// A slot with an empty diagnostic installed cleanly; a non-empty one holds
	// the reason it did not, which the host reports and the canvas draws as
	// magenta.
	//
	// Since #1134 all four name a tileset resource rather than a pixel sheet.
	// The Sector slot was moved first (#1133) and the three object-shaped
	// slots follow it onto `ObjectTileset`: each names the tileset that says
	// what its tiles mean, and that tileset names the sheet its tiles are cut
	// from as its own `ImageSet` dependency. What a slot carries and what it
	// draws from are two different resources now, and the pairing between
	// them is one the manifest declares rather than one the install hopes at.
	struct ViewportAtlasSlots
	{
		std::string sectorName{ kDefaultSectorTilesetName };
		std::string objectName{ "ObjectAtlasTiles" };
		std::string agentName{ "AgentAtlasTiles" };
		std::string furnitureName{ "FurnitureAtlasTiles" };
		AtlasResource sector;
		AtlasResource objects;
		AtlasResource agent;
		AtlasResource furniture;
		std::string sectorDiagnostic;
		std::string objectDiagnostic;
		std::string agentDiagnostic;
		std::string furnitureDiagnostic;
	};

	// One Sector sheet as the install path holds it: the atlas name it was
	// installed under, the tileset the install paired out of the atlas's
	// `ImageSet` and its authored tileset, and the draw handle its pixels
	// sit behind.
	//
	// The name travels with the sheet rather than living only as the key it
	// was found under. A holder of the sheet can then say which sheet it
	// holds, which is what a later slice needs in order to put an identity
	// on a recorded draw command and resolve that back to the sheet the
	// pixels came from (#1087).
	struct InstalledSectorSheet
	{
		std::string name;
		SectorTileset tileset;
		// The handle the sheet's pixels sit behind. The shared renderer
		// never dereferences it: it only separates "a sheet is installed"
		// from "nothing is", which is what makes a missing atlas draw
		// magenta rather than drawing nothing (#1003).
		TextureId texture{};
		// Whether anything at all sits behind the handle.
		bool installed() const { return bool(texture); }
	};

	// The installed Sector sheets, keyed by atlas name (#1087).
	//
	// More than one sheet is held at a time; one is drawn. The drawn sheet is
	// the last one installed, which is what keeps the World's selected Sector
	// sheet the only one on screen: the selection installs it, and the draw
	// path reaches nothing else until something further is installed. A later
	// slice resolves a sheet per draw rather than by install order; what this
	// type owns is that the sheets are keyed by name, that they are held
	// where no graphics context is needed to read them back, and that
	// installing one makes it the sheet that draws.
	//
	// A refused sheet is held too, empty. The refusal itself lives in the
	// diagnostic the install left behind; the empty entry is what makes the
	// canvas draw magenta for that sheet rather than draw nothing, and it is
	// what makes re-selecting the same bad name replace the entry rather
	// than leave the good one standing under it.
	//
	// A pointer this returns is not a handle. It stays address-valid until the
	// registry is cleared - re-installing a name replaces the sheet behind
	// that key in place rather than moving it - so a caller that wants to
	// hold one sheet across an install copies it instead of holding the
	// pointer.
	class SectorSheetRegistry
	{
	public:
		// Installs `tileset` under `name`, replacing whatever sheet was held
		// under that name, and makes it the sheet the draw path draws.
		void install(std::string const& name, SectorTileset tileset,
			TextureId texture);

		// Installs `tileset` under `name` and leaves the drawn sheet where it
		// already is.
		//
		// This is the keyed write that does not move what is on screen, and
		// the artwork reload is what needs it (#1091, ADR 0026). A reload
		// re-reads every installed sheet, and only the sheet already drawn
		// may go back in through the drawn role; putting the others in
		// through `install()` would move what the author is looking at as a
		// side effect of refreshing it. A refused sheet is held empty here
		// exactly as `install()` holds it: the reason is the caller's
		// diagnostic, and the empty sheet is what a draw against that name
		// paints magenta for.
		void installAlongside(std::string const& name, SectorTileset tileset,
			TextureId texture);

		// The sheet installed under `name`, or nullptr when none is. This is
		// the lookup a caller asks without a render context: the answer is
		// the sheet the install put there, with the name it put it under.
		InstalledSectorSheet const* find(std::string const& name) const;

		// The sheet the draw path draws, or nullptr when nothing is
		// installed.
		InstalledSectorSheet const* drawing() const;

		// The name of the sheet the draw path draws; empty when nothing is
		// installed.
		std::string const& drawingName() const { return mDrawingName; }

		// How many sheets the registry holds.
		std::size_t size() const { return mSheets.size(); }

		// Every name the registry holds a sheet under, in key order.
		//
		// This is the list a reload walks (#1093). The registry is the
		// authority on which Sector sheets are installed - the World's own
		// sheet and any sheet a recorded batch bound itself to both arrive
		// here - so anything that means to refresh *every* installed
		// sheet has to ask the registry rather than some caller's own list of
		// what it happened to take up.
		std::vector<std::string> names() const;

		// Drops every sheet, and the drawn selection with it.
		void clear();

	private:
		std::map<std::string, InstalledSectorSheet> mSheets;
		std::string mDrawingName;
	};

	// The process-wide registry the install path writes and the draw path
	// reads.
	//
	// This is the GPU-free half of the renderer's Sector artwork. A sheet
	// installed here, and the name it was installed under, are resolvable
	// with no render stack, no OpenGL context and no MPP resource in the
	// process, which is what lets a headless check drive the real install
	// path and then ask which Sector sheets are installed, which one each
	// name resolves to, and which one the draw path would draw.
	SectorSheetRegistry& sectorSheetRegistry();

	// The install path, one per render stack (#1035).
	//
	// The installer exposes each viewport slot as its own install entry point,
	// so a selection change installs the slot that changed instead of walking
	// all four. It holds no cache of anything read from disk, because it reads
	// nothing from disk: every install pairs a decoded `ImageSet` with the
	// authored tileset the resource manager had already parsed into the
	// resource the slot names (#1140).
	class AtlasInstaller
	{
	public:
		// Installs one object-shaped atlas - the Objects slot, or the Agent or
		// Furniture slot, which share the object-shaped tileset type but not
		// the object geometry - into the tileset `install` writes.
		//
		// `tileset` is the `ObjectTileset` the slot names. The pixel sheet is
		// not an argument: it comes out of that resource's `ImageSet`
		// dependency, which is the pairing the manifest declares, exactly as
		// it is for the Sector slot (#1133, #1134). The install pairs the
		// tileset's render semantics against the sheet's regions.
		//
		// Anything that is not an `ObjectTileset` - a bare `ImageSet`, or a
		// `SectorTileset` - is refused as the bad pairing it is, by the cast,
		// not by a comparison of names or of kinds. There is nothing to
		// compare: a sector tileset carries surfaces, overlays and boundary
		// strips and no drawn sizes at all, so there is no field on it that
		// could be asked whether it is an object set.
		//
		// `enforceObjectContract` asks the Objects contract of the set first:
		// a set that declares render semantics must be able to carry the
		// Door, Window, Lift and Shuttle geometry the object renderer draws
		// from it (#1022). A set that cannot is not installed at all, because
		// installing it and reporting afterwards would still draw a Door's
		// artwork outside the Door's collision. `mandatory` decides whether
		// the failure also throws.
		void installObjectSlot(std::string const& slotName,
			AtlasResource const& tileset, void (*install)(ObjectTileset, TextureId),
			std::string& diagnostic, bool mandatory, bool enforceObjectContract);

		// Installs the Sector slot from a tileset resource (#1133).
		//
		// `tileset` is the `SectorTileset` the slot names. The pixel sheet is
		// not an argument: it comes out of that resource's `ImageSet`
		// dependency, which is the pairing the manifest declares. The install
		// pairs the tileset's render semantics against the sheet's regions and
		// splits the `boundary-` prefixed names out into the tileset's own
		// boundary map the way the install convention says they are kept.
		//
		// Anything that is not a `SectorTileset`, a tileset that declares no
		// `ImageSet`, and a pairing the sheet refuses are all the same shape
		// here: an empty sheet installed under the name and the reason left in
		// `diagnostic`, which paints magenta and can be fixed. There is no
		// fallback lookup behind any of them.
		void installSectorSlot(std::string const& slotName,
			AtlasResource const& tileset, std::string& diagnostic);

		// Installs one sector-shaped tileset under `slotName` without taking
		// the drawn sheet from whoever holds it.
		//
		// The same pairing `installSectorSlot` does, from the same resource
		// and the same `ImageSet` dependency - the only difference is which
		// half of the registry it writes. The sheet goes in resolvable by name
		// without becoming the drawn one, which is the shape a reload of a
		// sheet that is not on screen writes through (#1091, ADR 0026).
		void installSectorSheet(std::string const& slotName,
			AtlasResource const& tileset, std::string& diagnostic);

		// Installs an empty Sector sheet under `setName`, beside the sheet the
		// draw path draws (#1096).
		//
		// This is what a sheet that never reached a pairing leaves behind. The
		// name resolved to no resource at all, or to one that is not an Image
		// set, so there was nothing to pair and no install ran. With nothing
		// under that name a lookup falls through to the sheet the World is
		// drawing, which makes a broken name look exactly like a name nobody
		// installed - and a broken name is something somebody can go and fix,
		// so it has to be visible. Putting the empty sheet under the name
		// stops the lookup there: every cell drawn from that sheet asks for a
		// tile it does not carry and paints the missing-art magenta, which is
		// the same picture the other failure shape - a sheet whose tileset
		// cannot be paired - already gives.
		//
		// The drawn sheet is untouched. This is the alongside write, so
		// nothing on screen changes picture.
		void installEmptySectorSheet(std::string const& setName);

		// Re-pairs one Sector sheet and writes it into the registry only when
		// the pairing came back (#1095).
		//
		// The reload shape of the write, as distinct from the install shape.
		// `installSectorSlot` deliberately stores an empty sheet when the
		// pairing is refused, because that refusal answers a question somebody
		// just asked - "draw this sheet" - and the answer an operator needs is
		// magenta rather than the art the previous selection left behind
		// (#1087). A reload asks nothing. The sheet it is re-reading is the
		// one already on screen, and when the authored tileset behind it no
		// longer pairs, replacing it with nothing turns a reportable failure
		// into a blanked canvas. So the tileset is built first here and the
		// registry is written only once it has come back whole: a sheet whose
		// reload was refused keeps every surface it had and keeps the drawn
		// role it had, and the refusal is what the caller reports.
		//
		// Returns whether the sheet was written. The refusal text is left in
		// `diagnostic` either way, so the caller reports the same reason it
		// would have reported had the write gone in.
		bool reloadSectorSlot(std::string const& slotName,
			AtlasResource const& tileset, std::string& diagnostic);

		// The reload shape of `installSectorSheet`: builds first, writes the
		// sheet alongside the drawn one only when the pairing came back, and
		// leaves the sheet already held under that name untouched when it did
		// not (#1095).
		bool reloadSectorSheet(std::string const& slotName,
			AtlasResource const& tileset, std::string& diagnostic);

		// The reload shape of `installObjectSlot`, for the Objects, Agent and
		// Furniture slots: builds the object tileset - and asks the Objects
		// contract of it, when that slot is the one being reloaded - before
		// anything is written, and writes only when all of that came back
		// (#1144).
		//
		// The reason is the Sector reason stated again. `installObjectSlot`
		// always writes, because it answers a selection: the operator asked
		// for a set, and the answer to a set that cannot be paired is the
		// empty one that paints magenta. A reload answers nothing. The slot it
		// is re-reading is one already drawing, and the case this is built for
		// is the commonest one Reload Artwork exists to pick up - the
		// tileset's own `create()` throwing, which leaves the resource
		// holding an *empty* tileset rather than the one it had. Writing that
		// emptiness takes every Door, Window, Lift, Shuttle and Agent sprite off
		// the screen for the rest of the session. So nothing is written until
		// the build has come back whole, and the refusal is what the caller
		// reports.
		//
		// Returns whether the slot was written. The refusal text is left in
		// `diagnostic` either way, so the caller reports the same reason it
		// would have reported had the write gone in.
		bool reloadObjectSlot(std::string const& slotName,
			AtlasResource const& tileset, void (*install)(ObjectTileset, TextureId),
			std::string& diagnostic, bool enforceObjectContract);

		// Installs the four viewport atlases as the tilesets the producers
		// read, which is what a stack does at start-up. A selection change is
		// not this: it installs one slot.
		//
		// A missing atlas installs an empty tileset: every lookup then misses
		// and the draw helpers paint the cell opaque magenta, so a broken
		// install is visible rather than blank.
		//
		// `objectsAreMandatory` decides whether the Objects slot's failure
		// throws as well as being reported. At stack construction it throws:
		// a World cannot be drawn without an Objects atlas that can carry its
		// geometry, and starting up without one would be a half-drawn canvas.
		// At a live selection it does not, because the editor treats a bad
		// artwork choice as recoverable and reports it through the diagnostic
		// instead of throwing through the UI.
		void installAll(ViewportAtlasSlots& slots, bool objectsAreMandatory);

	private:
		// The sector-shaped half of the install, shared by the two ways a
		// Sector sheet goes into the registry (#1091, ADR 0026, retyped onto
		// the tileset resource in #1133).
		//
		// Building it apart from installing it is the point: every Sector
		// sheet must be paired from the artwork the same way, or the same
		// atlas would look different depending on which path put it on
		// screen. Only the registry write differs.
		//
		// Reads no files. The authored semantics are already parsed and held
		// by the resource, and the pixels are already decoded behind the
		// `ImageSet` dependency, so the pairing is made from what is in hand.
		//
		// Throws whatever a broken pairing throws; the callers catch it into
		// their diagnostic.
		SectorTileset buildSectorTileset(std::string const& slotName,
			AtlasResource const& tileset);

		// The object-shaped half of the install, built the same way and read
		// from the same kind of thing: authored semantics already parsed in
		// the resource, pixels already decoded behind the `ImageSet`
		// dependency, and no file opened (#1134).
		//
		// Throws when the resource is not an `ObjectTileset`, when it declares
		// no `ImageSet`, or when the sheet and the authored tiles cannot be
		// paired.
		ObjectTileset buildObjectTileset(std::string const& slotName,
			AtlasResource const& tileset);
	};

	// What one pass over the installed Sector sheets came back with (#1093).
	//
	// Every sheet the walk reached gets an entry under the name the registry
	// keys it by, whether it came back or not. The names are the point: a
	// person who just repainted one sheet has to be told which sheet the
	// reload could not read, and a failure that names nothing cannot be
	// told apart from a reload that never looked.
	struct SectorSheetReload
	{
		struct Sheet
		{
			std::string name;
			// Empty means the sheet was re-read and re-installed. Anything
			// else is the reason it was not, stated bare: the sheet's name is
			// what `diagnostic()` below adds, not what the reason carries.
			// The viewport slot that carries this sheet holds this same string
			// and the Artwork panel puts the slot's own label in front of it,
			// so a name stored in here would be read twice (#1146).
			std::string diagnostic;
		};

		std::vector<Sheet> sheets;

		// True when every sheet the walk reached came back.
		bool clean() const;

		// Every failure, one per line, in the order the sheets were walked.
		// Each line leads with the sheet's name, which is what makes a
		// multi-sheet failure still say which sheet each line is about.
		std::string diagnostic() const;

		// The entry recorded for one sheet, or nullptr when the walk never
		// reached that name. A caller that did not reach a sheet changed
		// nothing about it, and reads nothing back here to change its own
		// record by.
		Sheet const* find(std::string const& name) const;
	};

	// Re-reads every Sector sheet the keyed registry holds, off disk, and
	// puts each one back through the install path under the name it is
	// keyed by (#1093).
	//
	// The registry is walked rather than any caller's own list of sheets,
	// because the registry is what says which sheets are installed. The
	// World's own sheet and any sheet a recorded Sector batch bound itself
	// to are both in it; a reload that refreshed only the sheet the Sector
	// slot happens to carry would leave every other one serving the pixels
	// it was first read with.
	//
	// Each sheet goes back through the resource manager's refresh - unload,
	// destroy, create, load - and the destroy is the step everything turns on:
	// a
	// create on a resource still flagged as created returns early, so
	// without it `parseData` never runs again and the texture is rebuilt
	// from the pixels decoded at startup. The sheet's `Image` is refreshed
	// with its `ImageSet` and before it, because the `Image` is the
	// resource that holds the decoded file; refreshing only the set would
	// re-read the definitions and leave the pixels exactly as they were.
	//
	// The drawn sheet keeps the drawn role. The sheet the registry was
	// drawing goes back in through the install that draws and every other
	// sheet goes back in alongside it: a reload changes what each sheet is
	// made of, not which sheet is on screen.
	//
	// One sheet's failure is that sheet's own. It is caught, recorded against
	// the sheet, and the walk goes on to the next sheet. What is recorded is
	// the reason alone; the name is added once, by the joined report, so the
	// string a viewport slot shows under its own label and the string the
	// report shows are the same string said once each (#1146).
	//
	// A sheet that failed is left exactly as it stood, and that is a promise
	// made to each of the two shapes a failure here can take (#1095). The
	// refresh can fail - the file no longer decodes, the `Image` is gone -
	// and no install is attempted, so nothing of the sheet is touched. The
	// refresh can succeed and the pairing of the re-read `ImageSet` with the
	// authored tileset can then be refused, and the tileset that was built is
	// thrown away rather than written: the sheet keeps every surface it had
	// and keeps the drawn role it had, and the refusal is what the result
	// reports. A reload never stores the empty sheet a refused *selection*
	// stores. That empty sheet is the answer to "the operator picked a sheet
	// we cannot read", and a reload picks nothing - there is no choice to
	// paint magenta for, only a sheet that was drawing and could not be read
	// again (#1087).
	//
	// The refresh itself is the dependency-driven walk of #1136 rather than a
	// walk that knows a tileset declares a text file and a sheet and an image
	// (#1137). What that buys is that a tileset growing a third dependency is
	// reloaded without anything here being edited, because nothing here names
	// a resource kind.
	//
	// `observer`, when given, is handed to every refresh the walk makes and
	// so sees which resources the pass actually re-created, and in what
	// order. It is the manager's own observation seam rather than a new one,
	// and it is what lets a caller check the walk instead of taking its word
	// for it - which is the only way to tell "decoded once" from "decoded
	// twice and reported once".
	//
	// `refreshed` is the caller's record of what the pass has refreshed, and
	// is threaded through from `reloadViewportArtwork` below so that one
	// reload of sheets and slots shares one record instead of taking one per
	// group.
	SectorSheetReload reloadSectorSheets(
		wp::application::resourcesystem::ResourceManager& manager,
		AtlasInstaller& installer,
		std::set<wp::application::resourcesystem::Resource*>& refreshed,
		wp::application::resourcesystem::ResourceCallback const& observer = nullptr);

	// The same walk with a record of its own, for a caller reloading nothing
	// alongside it and so having nothing to share a record with.
	inline SectorSheetReload reloadSectorSheets(
		wp::application::resourcesystem::ResourceManager& manager,
		AtlasInstaller& installer,
		wp::application::resourcesystem::ResourceCallback const& observer = nullptr)
	{
		std::set<wp::application::resourcesystem::Resource*> refreshed;
		return reloadSectorSheets(manager, installer, refreshed, observer);
	}

	// One object-shaped viewport slot as the reload pass reported it.
	//
	// Same shape as one Sector sheet's entry, and deliberately so: the pass
	// asks each thing it reloaded the same question - did it come back, and
	// if not why - and which kind of resource it asked is not part of the
	// answer.
	struct ReloadedSlot
	{
		std::string name;
		// Empty means the slot was re-read and re-installed. Anything else is
		// the reason it was not.
		std::string diagnostic;
	};

	// What one Reload Artwork pass over the four viewport slots came back
	// with (#1137).
	//
	// The Sector sheets and the three object-shaped slots are reported apart
	// because they are walked apart - the sheets off the keyed registry, the
	// slots off the slot struct - and a caller that wants to say which of
	// the two a failure came from needs that distinction. What is joined is
	// the diagnostic, because the person who clicked Reload Artwork wants
	// one list of what went wrong and not two.
	struct ArtworkReload
	{
		SectorSheetReload sector;
		// The Objects, Agent and Furniture slots, in the order the pass
		// walked them.
		std::vector<ReloadedSlot> slots;

		// True when every sheet and every slot came back.
		bool clean() const;

		// Every failure, one per line: the Sector sheets first, in registry
		// order, then the slots in the order they were walked. Empty means
		// the whole pass came back.
		std::string diagnostic() const;
	};

	// Reloads everything the four viewport slots draw from, in one pass,
	// off disk (#1137). This is the whole of what the editor's Reload
	// Artwork button does; the button is one call to this and one report.
	//
	// The pass is the Sector walk of #1093 plus the three object-shaped
	// slots, and the reason it is one function rather than two calls a
	// caller makes in order is the `refreshed` set. Every resource the pass
	// refreshes goes into one set that spans the sheets and the slots, so a
	// decode two of these share is one decode for the whole reload however
	// the sharing happens to fall. A caller that made the two calls itself
	// would get two sets and could not tell anyone that it had decoded the
	// same picture twice.
	//
	// Each slot goes back through the dependency-driven refresh of #1136 -
	// the walk down the resource's own declared dependency list, deepest
	// first - and not through a list of the kinds a tileset is made of.
	// Which is what makes one Reload Artwork pick up an edited PNG and an
	// edited TileSet file together: both are behind the tileset the slot
	// names, and the walk reaches both without knowing which is which.
	//
	// The two guarantees the pass is built to keep are the two the reload has
	// always kept. Nothing here changes which sheet draws: the sheet that was
	// drawing goes back through the write that draws and every other sheet
	// goes back in alongside it. And nothing here replaces a sheet that
	// could not be re-read with the empty sheet a refused *selection*
	// stores - a reload picks nothing, so there is no refused choice to
	// paint magenta for (#1095).
	//
	// That second one is now kept by the three object-shaped slots as well as
	// by the Sector sheets. It was not: the Sector half built before it wrote
	// and the object half wrote whatever it had, including nothing at all,
	// which is what a slot whose tileset `create()` threw was left holding
	// (#1144). All four now go through the reload shape of the write.
	//
	// One slot's failure is that slot's own. It is caught, named with the
	// slot, and the pass carries on to the next one.
	//
	// `observer`, when given, sees every refresh the pass makes across all
	// four slots, which is what lets a caller pin that a shared image was
	// decoded once by the reload rather than once per slot.
	ArtworkReload reloadViewportArtwork(
		wp::application::resourcesystem::ResourceManager& manager,
		AtlasInstaller& installer, ViewportAtlasSlots& slots,
		wp::application::resourcesystem::ResourceCallback const& observer = nullptr);

}
