// The shared renderer's atlas install path, lifted out of `WorldRenderStack` so
// a headless check can drive the same code the application runs (#1030). See
// include/AtlasInstall.h for what the two authorities are and why neither
// derives the other.
//
// Nothing in the install below opens a file. The authored render semantics are
// already parsed into the tileset resource the slot names, and the pixels are
// already decoded behind that resource's `ImageSet` dependency, so every
// install is a pairing of two things already in hand (#1140).

#include "AtlasInstall.h"

#include <stdexcept>
#include <string>
#include <utility>

#include <willpower/application/resourcesystem/ImageResource.h>
#include <willpower/application/resourcesystem/ImageSetResource.h>
#include <willpower/application/resourcesystem/Resource.h>
#include <willpower/application/resourcesystem/ResourceManager.h>
#include <willpower/application/resourcesystem/TextFileResource.h>

#include "ObjectTileset.h"
#include "ResourceRefresh.h"
#include "SectorSheetHoldings.h"
#include "SectorTileset.h"
#include "TileArtwork.h"
#include "TilesetResources.h"

namespace pf::render
{
	namespace
	{
		namespace resources = wp::application::resourcesystem;

		// Every installed atlas draws with this handle. The shared renderer
		// only separates "an atlas is installed" from "nothing is".
		constexpr TextureId kInstalledAtlasTexture{ 1 };

		// The pixel regions one atlas's `ImageSet` declares, with the image
		// size they are cut from.
		AtlasPixelRegions atlasPixelRegions(resources::ImageSetResource& set,
			int& imageWidth, int& imageHeight)
		{
			auto image = std::dynamic_pointer_cast<resources::ImageResource>(
				set.getImage());
			if (!image) throw std::runtime_error(set.getName()
				+ " has no Image resource to cut its regions from");
			imageWidth = image->getWidth();
			imageHeight = image->getHeight();
			AtlasPixelRegions regions;
			for (auto const& [name, definition] : set.getImageDefinitions())
				regions.emplace(name, AtlasPixelRegion{ static_cast<int>(definition.x),
					static_cast<int>(definition.y), static_cast<int>(definition.width),
					static_cast<int>(definition.height) });
			return regions;
		}
	}

	// ------------------------------------------------------------------
	// The installed Sector sheets, keyed by atlas name (#1087).
	// ------------------------------------------------------------------

	void SectorSheetRegistry::install(std::string const& name,
		SectorTileset tileset, TextureId texture)
	{
		InstalledSectorSheet sheet;
		sheet.name = name;
		sheet.tileset = std::move(tileset);
		sheet.texture = texture;
		// Replaced whole, never merged into what was there. A region left over
		// from the sheet this one displaces would draw as artwork nobody
		// installed, which is the one thing a keyed install cannot leave
		// behind: the key says which sheet is being drawn, so everything the
		// key resolves to has to have come from this install.
		mSheets[name] = std::move(sheet);
		mDrawingName = name;
	}

	void SectorSheetRegistry::installAlongside(std::string const& name,
		SectorTileset tileset, TextureId texture)
	{
		InstalledSectorSheet sheet;
		sheet.name = name;
		sheet.tileset = std::move(tileset);
		sheet.texture = texture;
		// Replaced whole, exactly as `install()` replaces it. What this one
		// does not do is touch `mDrawingName`: the sheet goes in under its key
		// and stays out of the drawn role it would otherwise take.
		mSheets[name] = std::move(sheet);
	}

	InstalledSectorSheet const* SectorSheetRegistry::find(
		std::string const& name) const
	{
		auto const sheet = mSheets.find(name);
		return sheet == mSheets.end() ? nullptr : &sheet->second;
	}

	InstalledSectorSheet const* SectorSheetRegistry::drawing() const
	{
		return find(mDrawingName);
	}

	void SectorSheetRegistry::clear()
	{
		mSheets.clear();
		mDrawingName.clear();
	}

	std::vector<std::string> SectorSheetRegistry::names() const
	{
		std::vector<std::string> names;
		names.reserve(mSheets.size());
		for (auto const& [name, sheet] : mSheets) names.push_back(name);
		return names;
	}

	SectorSheetRegistry& sectorSheetRegistry()
	{
		// Made on first use rather than at static initialisation. Every
		// translation unit that draws a Sector tile reaches this, and a
		// function-local makes what order it is built in a non-question.
		static SectorSheetRegistry registry;
		return registry;
	}

	// ------------------------------------------------------------------
	// The reload: every installed Sector sheet read again from disk (#1093).
	// ------------------------------------------------------------------

	bool SectorSheetReload::clean() const
	{
		for (auto const& sheet : sheets)
			if (!sheet.diagnostic.empty()) return false;
		return true;
	}

	std::string SectorSheetReload::diagnostic() const
	{
		std::string joined;
		for (auto const& sheet : sheets)
		{
			if (sheet.diagnostic.empty()) continue;
			if (!joined.empty()) joined += "\n";
			// The sheet is named on the way out rather than stored named, for
			// the same reason the slot report below names its slot there: what
			// the entry holds is then the same text the viewport slot that
			// carries the sheet holds, and the name is added once by whoever
			// joins. A name stored inside the reason would be read twice by
			// the Artwork panel, which adds the slot's own name over it
			// (#1146).
			joined += sheet.name + ": " + sheet.diagnostic;
		}
		return joined;
	}

	SectorSheetReload::Sheet const* SectorSheetReload::find(
		std::string const& name) const
	{
		for (auto const& sheet : sheets)
			if (sheet.name == name) return &sheet;
		return nullptr;
	}

	SectorSheetReload reloadSectorSheets(resources::ResourceManager& manager,
		AtlasInstaller& installer, std::set<resources::Resource*>& refreshed,
		resources::ResourceCallback const& observer)
	{
		SectorSheetReload result;
		auto& registry = sectorSheetRegistry();
		// The names are snapshotted before anything is written. The walk
		// replaces the entry it is working on, and walking the live map
		// while doing that is how an iterator-invalidation story starts.
		auto const names = registry.names();
		// Read before the walk, not per sheet: which sheet draws is a fact
		// about the registry as it was when the reload started, and the walk
		// is about to write to that registry.
		auto const drawn = registry.drawingName();
		// Two sheets cut from one `Image` are common enough - and a second
		// decode of the same file for the same reload buys nothing - so each
		// image is refreshed once. The pointer identifies the resource; the
		// manager holds one instance per name, so it is a stable identity.
		// The record is the caller's, so a caller reloading more than one
		// group of resources can make the once-per-group sharing into
		// once-per-reload (#1137).

		for (auto const& name : names)
		{
			resources::ResourcePtr resource;
			std::string failure;
			try
			{
				resource = manager.getResource(name);
				// The key names a tileset resource now, and the sheet is the
				// resource that tileset is paired with (#1133). A key that
				// resolves to anything else - or to nothing - has no sheet behind
				// it for this walk to re-read, which is a reportable failure and
				// not a reason to go looking for one somewhere else.
				auto const tileset = std::dynamic_pointer_cast<
					SectorTilesetResource>(resource);
				if (!tileset)
					throw std::runtime_error(name + " is not a `SectorTileset` "
						"resource, so the sheet installed under it has no artwork to "
						"re-read");
				auto const sheet = sectorSheetOf(resource);
				if (!sheet)
					throw std::runtime_error(name + " declares no `ImageSet` "
						"dependency, so the sheet installed under it has no pixels to "
						"re-read");
				// The chain itself is the dependency-driven walk of #1136,
				// not a walk that knows what a tileset is made of (#1137). The
				// order it produces - the decoded image, then the set that
				// points at it, then the authored text, then the tileset that
				// parses it - is not stated here any more; it comes from the
				// dependency list the resource carries, which is the only
				// place that list is known and cannot therefore be out of date
				// here. The checks above it are this walk's own: they name the
				// sheet the registry key failed on rather than the resource,
				// which is what the caller's report needs.
				refreshWithDependencies(manager, resource, refreshed, observer);
			}
			catch (std::exception const& error)
			{
				// The reason is stored bare. The sheet's name is what the
				// joined report adds, not what the reason carries: the slot
				// that carries this sheet shows the same string under its own
				// label, and a name written in here would be read twice
				// (#1146). The walk still carries on to the next sheet.
				failure = error.what();
			}

			if (failure.empty())
			{
				// Re-pair the sheet from what was just re-read and put it back
				// under the same key. The sheet the registry was drawing goes
				// back through the write that draws; every other sheet goes
				// back in alongside it, so the reload changes no sheet's place
				// on screen (#1091).
				//
				// The reload shape of the write, not the install shape. The
				// refresh above can succeed and the pairing still be refused -
				// the authored tileset drifted and the `ImageSet` did not - and
				// a refused pairing here leaves the sheet exactly as it stood
				// rather than replacing it with the empty sheet a refused
				// *selection* stores (#1095).
				std::string diagnostic;
				auto const written = name == drawn
					? installer.reloadSectorSlot(name, resource, diagnostic)
					: installer.reloadSectorSheet(name, resource, diagnostic);
				if (!written && diagnostic.empty())
					diagnostic = "the sheet was not re-installed";
				// Bare, for the same reason as the catch above: the name is
				// the join's, not the reason's (#1146).
				failure = diagnostic;
			}
			result.sheets.push_back({ name, failure });
		}
		return result;
	}

	bool ArtworkReload::clean() const
	{
		if (!sector.clean()) return false;
		for (auto const& slot : slots)
			if (!slot.diagnostic.empty()) return false;
		return true;
	}

	std::string ArtworkReload::diagnostic() const
	{
		auto joined = sector.diagnostic();
		for (auto const& slot : slots)
		{
			if (slot.diagnostic.empty()) continue;
			if (!joined.empty()) joined += "\n";
			// The slot is named on the way out rather than stored named, so
			// what the entry holds is the same text the slot itself holds and a
			// caller reading either gets the same report.
			joined += slot.name + ": " + slot.diagnostic;
		}
		return joined;
	}

	// The Reload Artwork pass, in the shape the button drives it (#1137).
	//
	// This moved out of `WorldRenderStack::reloadImageSets()` for the reason
	// everything else in this file moved out: the stack cannot exist without
	// a live OpenGL context and nothing in a reload needs one. Until it did,
	// the four-slot pass - the only reload the application has - was the one
	// part of reload no check could reach, and the two Sector walks above it
	// were being asserted while the three slots beside them were not.
	//
	// What the move is for, though, is not reach alone. It is the one
	// `refreshed` set. The Sector sheets share one walk and the three object
	// slots share another, and a reload that gave them separate sets would
	// decode a picture twice the moment a sheet and a slot were cut from it.
	// One set across the whole pass is what makes "decoded once per reload"
	// mean once for everything the reload touches, not once per group.
	ArtworkReload reloadViewportArtwork(resources::ResourceManager& manager,
		AtlasInstaller& installer, ViewportAtlasSlots& slots,
		resources::ResourceCallback const& observer)
	{
		ArtworkReload result;
		// One record for the whole pass, and it goes into the Sector walk as
		// well as into the three slot refreshes below. That is the whole of
		// why this function exists rather than being two calls a caller makes
		// in order: with separate records, a picture two of these were cut
		// from would be decoded once per group, and nothing would say so.
		std::set<resources::Resource*> refreshed;
		// A Sector slot that came up empty - a start-up that could not take
		// the set up - has no resource behind the name the walk is about to
		// re-read. Take it up here the way a start-up would, so a reload can
		// fix what the start-up could not.
		if (!slots.sector)
		{
			slots.sectorDiagnostic.clear();
			try
			{
				slots.sector = loadSectorTileset(manager, slots.sectorName);
			}
			catch (std::exception const& error)
			{
				slots.sectorDiagnostic = error.what();
			}
		}
		// Every installed Sector sheet, keyed name by keyed name. The walk
		// re-reads each sheet's own dependency chain, so every install below -
		// these sheets here and the three object-shaped slots after them -
		// pairs what was just read rather than what this installer last put on
		// screen (#1093).
		result.sector = reloadSectorSheets(manager, installer, refreshed,
			observer);
		// The slot's own diagnostic follows the sheet the slot carries, so
		// the Artwork panel keeps reporting it and the slot keeps painting
		// magenta if that is the sheet that failed. What it takes is the
		// sheet's bare reason, not the sheet-named line the joined report
		// makes: the panel adds the slot's own label, and a sheet name
		// already inside the reason would be read twice (#1146). A sheet the
		// walk never reached is a sheet nothing was changed for, and there
		// is nothing here to write over the slot's record of it.
		if (auto const* sheet = result.sector.find(slots.sectorName))
			slots.sectorDiagnostic = sheet->diagnostic;
		// The three object-shaped slots. They are not Sector sheets and so
		// are not in that registry: each is one tileset, held by the slot
		// that draws it. Each is refreshed the same way a Sector sheet is -
		// through its own dependency chain, deepest first - because the
		// resource holding the decoded PNG is not the one the slot carries:
		// it sits behind the tileset's `ImageSet` dependency, two steps down
		// from what the slot names.
		//
		// The three are one table rather than three blocks of code because
		// they differ in exactly two things - which install they write and
		// whether the Objects contract is asked of them - and three copies of
		// the surrounding try/refresh/install/report is three chances for one
		// of them to drift.
		struct ReloadableSlot
		{
			char const* label;
			std::string* name;
			AtlasResource* resource;
			std::string* diagnostic;
			void (*installTiles)(ObjectTileset, TextureId);
			bool enforceObjectContract;
		};
		std::vector<ReloadableSlot> const reloadable{
			{ "Objects", &slots.objectName, &slots.objects,
				&slots.objectDiagnostic, setObjectTileset, true },
			{ "Agent", &slots.agentName, &slots.agent,
				&slots.agentDiagnostic, setAgentTileset, false },
			{ "Furniture", &slots.furnitureName, &slots.furniture,
				&slots.furnitureDiagnostic, setFurnitureTileset, false } };

		for (auto const& slot : reloadable)
		{
			slot.diagnostic->clear();
			try
			{
				if (!*slot.resource)
				{
					// Nothing there to refresh; take it up the way a
					// start-up would.
					*slot.resource = loadObjectTileset(manager, *slot.name);
				}
				else
				{
					refreshWithDependencies(manager, *slot.resource, refreshed,
						observer);
				}
			}
			catch (std::exception const& error)
			{
				// Recorded on the slot before the install is attempted, so it
				// is the reason the slot reports when the install has nothing
				// to add and is not overwritten by one when it does: what
				// could not be re-read is the more useful half of the report.
				*slot.diagnostic = error.what();
			}
			// The reload shape of the write, not the install shape (#1144).
			// The install always writes what it built - including the empty set
			// a refused *selection* stores, because a selection asked for that
			// answer. A reload asked nothing, and the refresh above can leave
			// this slot's resource holding nothing at all: a tileset whose own
			// `create()` throws is destroyed first and never re-created, so it
			// comes back empty and uncreated. Writing that would take every Door,
			// Window, Lift, Shuttle and Agent sprite magenta for the rest of the
			// session. So the tileset is built first and the slot is written only
			// once the build has come back whole, and the refusal is what the
			// report carries.
			//
			// A throw further down the chain still re-pairs the slot from the
			// tileset it still holds, unchanged from today: the walk died in the
			// TextFile, the Image or the `ImageSet`, this resource was never
			// destroyed, and what it holds is still good artwork. The build
			// succeeds, the write goes in, and the refresh failure is still
			// reported above.
			installer.reloadObjectSlot(*slot.name, *slot.resource,
				slot.installTiles, *slot.diagnostic, slot.enforceObjectContract);
			result.slots.push_back({ slot.label, *slot.diagnostic });
		}
		return result;
	}

	// ------------------------------------------------------------------
	// The install path: one entry point per viewport slot, and no file read
	// in any of them (#1035, #1140).
	// ------------------------------------------------------------------

	void AtlasInstaller::installObjectSlot(std::string const& slotName,
		AtlasResource const& tileset, void (*install)(ObjectTileset, TextureId),
		std::string& diagnostic, bool mandatory, bool enforceObjectContract)
	{
		ObjectTileset tiles;
		std::string error;
		try { tiles = buildObjectTileset(slotName, tileset); }
		catch (std::exception const& exception) { error = exception.what(); }
		if (enforceObjectContract && tiles.declaresRenderSemantics && error.empty())
			// The contract asks two questions of one map: whether the
			// atlas actually carries each required tile, which is a fact
			// about the pairing and not about the tileset - a tile the
			// `ImageSet` never declared is not installed, however loudly
			// the tileset authored it - and whether the drawn size and
			// render offset that pairing carries are the ones the object
			// renderer draws at, which come from the tileset unchanged
			// (#1022, #1128). Both questions are still asked, and still
			// answered from the installed artwork, after the move onto the
			// tileset resource: what changed is where the semantics came
			// from, not what they are checked against.
			error = checkObjectAtlasContract(slotName, tiles.sprites);
		// A set that cannot carry the object geometry is not installed at
		// all. Installing it and reporting the problem afterwards would
		// still draw a Door's artwork outside the Door's collision, which
		// is the exact failure this check exists to prevent; the slot goes
		// empty and draws magenta instead.
		if (!error.empty() && enforceObjectContract) tiles = {};
		install(std::move(tiles), kInstalledAtlasTexture);
		if (!error.empty() && (mandatory || diagnostic.empty())) diagnostic = error;
		if (mandatory && !error.empty()) throw std::runtime_error(error);
	}

	// The object-shaped half of the install, the sibling of
	// `buildSectorTileset` and built off the same two things that are
	// already in hand: the authored semantics the resource parsed at create
	// time, and the decoded pixels sitting behind its `ImageSet` dependency
	// (#1134).
	//
	// No file is opened, and nothing is looked up in any side table. Before
	// this step the object slots read their authored tileset off disk at
	// install time; now the manifest says which tileset
	// the slot uses and the tileset says which sheet it belongs to, and both
	// of those are facts the resource manager already holds.
	ObjectTileset AtlasInstaller::buildObjectTileset(std::string const& slotName,
		AtlasResource const& tileset)
	{
		// The cast is the type check, and it is the only one. A `SectorTileset`
		// handed here fails it, and so does a bare `ImageSet`; neither is
		// refused by comparing a name, a kind, or a shape, because none of
		// those say what a resource is. A sector set has surfaces, overlays
		// and boundary strips and no drawn sizes or render offsets at all,
		// which is why there is nothing on it that could be asked whether it
		// is an object set (#1134).
		auto const resource = std::dynamic_pointer_cast<ObjectTilesetResource>(
			tileset);
		if (!resource)
		{
			// Named on both sides: what the slot wanted, and what the slot was
			// given. A sector tileset looks like an object tileset from the
			// outside - same composite shape, same dependency ids - so a
			// refusal that named only the wanted type would leave someone
			// comparing fields that do not decide the question (#1134).
			std::string message = slotName
				+ " is not an `ObjectTileset` resource, so the object slot has no "
				"authored render semantics to install";
			if (tileset)
				message += " ('" + tileset->getName() + "' is a `"
					+ tileset->getType() + "`; the two tileset types are not "
					"interchangeable)";
			throw std::runtime_error(message);
		}
		// The sheet is the resource the tileset's own manifest pairs it with.
		// It is not inferred from the tileset's name, and a tileset wired to
		// nothing has no sheet to fall back to and says so.
		auto const sheet = objectSheetOf(tileset);
		if (!sheet)
			throw std::runtime_error(slotName
				+ " declares no `ImageSet` dependency, so its tiles have no pixels "
				"to be cut from");
		int width{}, height{};
		auto const regions = atlasPixelRegions(*sheet, width, height);
		auto const& authored = resource->tileset();
		// The same pairing helper the sector slot goes through, with the
		// authored side already parsed. The name handed to it is the sheet's,
		// because both refusals it makes are about the sheet: it is the sheet
		// that declares a region the tileset never authored, and the sheet
		// whose image a region escapes. The slot name is what the caller
		// prefixes.
		ObjectTileset tiles;
		tiles.width = width;
		tiles.height = height;
		tiles.sprites = installAtlasTiles(authored.sprites, regions, width, height,
			sheet->getQualifiedName());
		// The variant counts travel with the artwork because a derived `-Vn`
		// sprite says nothing about the base that declared it (#1053), and the
		// declaration of whether the set states its own render semantics
		// travels because it is the thing that makes the Objects contract
		// askable at all (#1022).
		tiles.variantCounts = authored.variantCounts;
		tiles.declaresRenderSemantics = authored.declaresRenderSemantics;
		return tiles;
	}

	// The sector-shaped half of the install, shared by the two ways a Sector
	// sheet goes into the registry (#1091, ADR 0026, put onto the tileset
	// resource in #1133).
	//
	// Building it apart from installing it is the point: every Sector sheet
	// must be paired from the artwork the same way, or the same atlas would
	// look different depending on which path put it on screen. Only the
	// registry write differs.
	//
	// Nothing here reads a file. The authored semantics arrive already parsed
	// inside the resource, and the pixels arrive already decoded behind its
	// `ImageSet` dependency, so the pairing is made out of two things that
	// are both in hand. That is what took the out-of-band pairing lookup out
	// of the Sector install: the manifest said which tileset goes with which
	// sheet, and now the tileset says it itself.
	SectorTileset AtlasInstaller::buildSectorTileset(std::string const& slotName,
		AtlasResource const& tileset)
	{
		auto const resource = std::dynamic_pointer_cast<SectorTilesetResource>(
			tileset);
		if (!resource)
		{
			// The refusal names both what was wanted and what arrived, because
			// the two tileset types look alike from outside - same composite
			// shape, same dependency ids - and a message that only said "wrong
			// type" would leave someone hunting for which resource was wired
			// where (#1134).
			std::string message = slotName
				+ " is not a `SectorTileset` resource, so the Sector slot has no "
				"authored render semantics to install";
			if (tileset)
				message += " ('" + tileset->getName() + "' is a `"
					+ tileset->getType() + "`; the two tileset types are not "
					"interchangeable)";
			throw std::runtime_error(message);
		}
		// The sheet is not inferred from the tileset's name, and no side table
		// is consulted to find one. It is the resource the tileset's own
		// manifest pairs it with, which means a tileset wired to nothing has no
		// sheet to fall back to and says so.
		auto const sheet = sectorSheetOf(tileset);
		if (!sheet)
			throw std::runtime_error(slotName
				+ " declares no `ImageSet` dependency, so its tiles have no pixels "
				"to be cut from");
		int width{}, height{};
		auto const regions = atlasPixelRegions(*sheet, width, height);
		auto const& authored = resource->tileset();
		// The same pairing helper the object slots go through, with the
		// authored side already parsed rather than freshly read. It is the
		// same refusal for the same reason: a region the sheet declares that
		// the tileset never authored, or that lies outside the sheet's image,
		// is refused here and lands in the caller's diagnostic as an empty
		// sheet, which is recoverable and paints magenta.
		//
		// The name handed to the pairing is the sheet's, because the two
		// refusals it makes are both about the sheet: it is the sheet that
		// declares a region the tileset never authored, and the sheet whose
		// image a region escapes. The slot name is what the caller prefixes.
		auto installed = installAtlasTiles(authored.tiles, regions, width,
			height, sheet->getQualifiedName());
		SectorTileset tiles;
		tiles.width = width;
		tiles.height = height;
		// The family travels with the artwork, because the Shuttle and the
		// Staircase choose their surface from it and from nothing else (#1027).
		tiles.family = authored.family;
		// So do the variant counts, because the per-type count is a fact
		// about the authored set and not something the installed region map
		// can be asked (#1038).
		tiles.variantCounts = authored.variantCounts;
		for (auto const& [name, artwork] : installed)
		{
			// The manifest carries a sector atlas's boundary tiles under a
			// `boundary-` prefix; the tileset keeps them in its own map under
			// the bare name.
			if (name.rfind("boundary-", 0) == 0)
				tiles.boundaries.emplace(name.substr(9), artwork.region);
			// A doorframe is a tile of this atlas but not a Sector surface,
			// and the query that answers "is this a Sector surface" is asked
			// about every name this loop could put anywhere. The authored file
			// said which names are frames; routing them apart is the whole of
			// what that statement was for (#1054).
			else if (authored.overlayNames.count(name) > 0)
				tiles.overlays.emplace(name, artwork.region);
			else tiles.surfaces.emplace(name, artwork.region);
		}
		// The full pairing travels with the routed regions. The three maps
		// above keep only the rectangle, because that is all the draw path
		// asks for; the render offset and drawn size each tile was paired
		// with are carried here under the name the manifest declares - a
		// boundary keeps its `boundary-` prefix, which is the name the
		// pairing was made against - so a caller on the far side of the
		// install can ask what the install actually paired, rather than
		// only what it drew (#1139).
		tiles.tiles = std::move(installed);
		return tiles;
	}

	void AtlasInstaller::installSectorSlot(std::string const& slotName,
		AtlasResource const& tileset, std::string& diagnostic)
	{
		SectorTileset tiles;
		std::string error;
		try { tiles = buildSectorTileset(slotName, tileset); }
		catch (std::exception const& exception) { error = exception.what(); }
		// The sheet goes into the keyed registry under the name the slot names
		// the tileset by, and becomes the sheet the draw path draws. A refused
		// install gets stored the same way, empty: the reason is the
		// diagnostic below, and the empty sheet is what the canvas then
		// paints magenta for (#1087).
		sectorSheetRegistry().install(slotName, std::move(tiles),
			kInstalledAtlasTexture);
		if (!error.empty() && diagnostic.empty()) diagnostic = error;
	}

	void AtlasInstaller::installSectorSheet(std::string const& slotName,
		AtlasResource const& tileset, std::string& diagnostic)
	{
		SectorTileset tiles;
		std::string error;
		try { tiles = buildSectorTileset(slotName, tileset); }
		catch (std::exception const& exception) { error = exception.what(); }
		// Same keyed write, without the drawn role. The sheet resolves under
		// this name and the sheet on screen stays exactly where the World's
		// selection put it (#1091, ADR 0026).
		sectorSheetRegistry().installAlongside(slotName, std::move(tiles),
			kInstalledAtlasTexture);
		if (!error.empty() && diagnostic.empty()) diagnostic = error;
	}

	void AtlasInstaller::installEmptySectorSheet(std::string const& setName)
	{
		// The same keyed write `installSectorSheet` makes when its pairing is
		// refused, made directly for the caller that never got as far as a
		// pairing. The handle is the placeholder every install passes: the
		// sheet says something is installed here and it has no tiles, which is
		// what makes the draw helpers paint the missing-art magenta for every
		// cell rather than draw nothing at all (#1087).
		sectorSheetRegistry().installAlongside(setName, SectorTileset{},
			kInstalledAtlasTexture);
	}

	bool AtlasInstaller::reloadSectorSlot(std::string const& slotName,
		AtlasResource const& tileset, std::string& diagnostic)
	{
		try
		{
			// Built before it is written. The build is the argument, so a build
			// that throws never reaches the registry write at all: the sheet the
			// key already holds stays where it is, drawn role and all (#1095).
			sectorSheetRegistry().install(slotName,
				buildSectorTileset(slotName, tileset), kInstalledAtlasTexture);
			return true;
		}
		catch (std::exception const& exception)
		{
			if (diagnostic.empty()) diagnostic = exception.what();
			// A refusal that said nothing is still a refusal. Guarding the
			// return value rather than the text is what keeps "nothing was
			// written" from ever reading as a clean reload.
			if (diagnostic.empty()) diagnostic = "the sheet could not be rebuilt";
			return false;
		}
	}

	bool AtlasInstaller::reloadSectorSheet(std::string const& slotName,
		AtlasResource const& tileset, std::string& diagnostic)
	{
		try
		{
			sectorSheetRegistry().installAlongside(slotName,
				buildSectorTileset(slotName, tileset), kInstalledAtlasTexture);
			return true;
		}
		catch (std::exception const& exception)
		{
			if (diagnostic.empty()) diagnostic = exception.what();
			if (diagnostic.empty()) diagnostic = "the sheet could not be rebuilt";
			return false;
		}
	}

	bool AtlasInstaller::reloadObjectSlot(std::string const& slotName,
		AtlasResource const& tileset, void (*install)(ObjectTileset, TextureId),
		std::string& diagnostic, bool enforceObjectContract)
	{
		try
		{
			// Built, and asked the contract of the build, before anything is
			// written. The write is the last statement, so a refusal at any
			// earlier step - the resource is not an `ObjectTileset`, it
			// declares no sheet, the sheet and the authored tiles will not
			// pair, the Objects contract is not carried - leaves the slot
			// drawing exactly what it was drawing before the reload was asked
			// (#1144).
			//
			// The case this exists for is the one the install shape could not
			// avoid: a tileset whose own `create()` threw has been destroyed
			// and not re-created, so it holds an empty set, and installing what
			// it holds is installing nothing. The build refuses that emptiness
			// against the sheet it is cut from, and nothing goes in.
			auto tiles = buildObjectTileset(slotName, tileset);
			if (enforceObjectContract && tiles.declaresRenderSemantics)
			{
				// The same two questions `installObjectSlot` asks, of the same
				// installed map (#1022, #1128). Asked before the write rather
				// than answered after it, because a reload that reported a
				// contract failure while putting the failing set on screen would
				// still be drawing a Door's artwork outside the Door's
				// collision - and a reload has no selection to blame for that,
				// only a slot that was drawing fine a moment ago.
				auto const refusal = checkObjectAtlasContract(slotName,
					tiles.sprites);
				if (!refusal.empty()) throw std::runtime_error(refusal);
			}
			install(std::move(tiles), kInstalledAtlasTexture);
			return true;
		}
		catch (std::exception const& exception)
		{
			if (diagnostic.empty()) diagnostic = exception.what();
			// Guarding the return value rather than the text is what keeps
			// "nothing was written" from ever reading as a clean reload.
			if (diagnostic.empty()) diagnostic = "the slot could not be rebuilt";
			return false;
		}
	}

	void AtlasInstaller::installAll(ViewportAtlasSlots& slots,
		bool objectsAreMandatory)
	{
		installSectorSlot(slots.sectorName, slots.sector, slots.sectorDiagnostic);
		installObjectSlot(slots.objectName, slots.objects, setObjectTileset,
			slots.objectDiagnostic, objectsAreMandatory,
			/*enforceObjectContract=*/ true);
		installObjectSlot(slots.agentName, slots.agent, setAgentTileset,
			slots.agentDiagnostic, /*mandatory=*/ false,
			/*enforceObjectContract=*/ false);
		installObjectSlot(slots.furnitureName, slots.furniture,
			setFurnitureTileset, slots.furnitureDiagnostic, /*mandatory=*/ false,
			/*enforceObjectContract=*/ false);
	}
}
