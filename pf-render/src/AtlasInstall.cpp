// The shared renderer's atlas install path, lifted out of `WorldRenderStack` so
// a headless check can drive the same code the application runs (#1030). See
// include/AtlasInstall.h for what the two authorities are and why neither
// derives the other.
//
// The registry read is parsed once per installer and every slot install goes
// through the parsed value (#1035); the read counts on the installer are what
// lets a check pin that, rather than leaving it to be read off this file.

#include "AtlasInstall.h"

#include <stdexcept>
#include <string>
#include <utility>

#include <willpower/application/resourcesystem/ImageResource.h>
#include <willpower/application/resourcesystem/ImageSetResource.h>
#include <willpower/application/resourcesystem/Resource.h>
#include <willpower/application/resourcesystem/ResourceManager.h>
#include <willpower/application/resourcesystem/TextFileResource.h>
#include <yaml-cpp/yaml.h>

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

		// The registry file that governs a resource: the `atlas-sets.yaml`
		// beside the manifest that declared it.
		//
		// The manifest cannot say which tileset an atlas is installed from
		// itself: the vendored Willpower `ImageSet` schema fixes the Options
		// an `ImageSet` is allowed to carry, and extending the vendored SDK
		// was rejected as a much wider blast radius than the atlas work. The
		// tileset stays the single authority for what a tile means; the
		// registry only says which tileset is asked about, and in which
		// authored format it is written.
		std::filesystem::path registryPathFor(resources::Resource const& resource)
		{
			return std::filesystem::path(resource.getDefinitionFile())
				.parent_path() / "atlas-sets.yaml";
		}

		char const* authoredFormatName(AtlasAuthoredFormat format)
		{
			return format == AtlasAuthoredFormat::SectorTiles ? "sector tiles"
				: "object tiles";
		}

		// The authored render semantics behind one atlas. The object-shaped
		// atlases and the sector atlas are different authored formats, so the
		// registry declares which loader applies; both produce the same map
		// the install pairs against. The declared format is checked against
		// the slot being installed, so a mismatch is reported rather than
		// silently loading the wrong shape.
		struct AuthoredAtlasTiles
		{
			AuthoredTileMap tiles;
			bool declaresRenderSemantics{ false };
			// The family the sector loader read out of the file's `version`.
			// Only the sector format has one that means anything; the object
			// branch leaves it at the Old family because nothing downstream
			// asks an object atlas which family it is (#1027).
			SectorTilesetFamily family{ SectorTilesetFamily::Old };
			// The variant counts the loader read off its base sprites (#1038,
			// and off the object format's base sprites since #1053). A set that
			// declares no families holds an empty map, which is the honest
			// answer rather than a missing one.
			std::map<std::string, int> variantCounts;
			// The names the sector file authored under `overlays` rather than
			// `sprites` (#1054). They travel as names, not as regions, because
			// the install already pairs the regions through `tiles`; all the
			// Sector slot needs is to know which names to route into its
			// `overlays` map instead of its `surfaces` one.
			std::set<std::string> overlayNames;
		};

		// Reads one atlas's authored tiles out of the tileset file its
		// registry entry names, counting the read against `reads` on the way
		// in. This is the only place the install path opens an authored tileset,
		// so the per-atlas count is the whole story (#1035).
		AuthoredAtlasTiles authoredTiles(resources::Resource const& resource,
			AtlasAuthoredFormat format, AtlasSetRegistry const& registry,
			AtlasInstallReads& reads)
		{
			auto const authored = registry.require(resource.getName());
			if (authored.format != format)
				throw std::runtime_error(resource.getName() + " is installed as "
					+ authoredFormatName(format) + " but the atlas-set registry says "
					+ authoredFormatName(authored.format) + " ('"
					+ authored.path.string() + "')");
			++reads.tilesetLoads;
			++reads.tilesetLoadsByAtlas[resource.getName()];
			if (format == AtlasAuthoredFormat::SectorTiles)
			{
				// The family has to come out with the tiles. The renderer
				// cannot recover it later: by then all it holds is a map of
				// regions, and a `shuttle` region says nothing about whether
				// the family it came from ever meant to draw it (#1027). The
				// variant counts travel for the same reason - a derived
				// `corridor-V2` region does not say that `corridor` declared
				// three of them, and the editor sizes its swatch strip from
				// that number rather than from a constant (#1038).
				auto set = AuthoredSectorTileset::load(authored.path);
				// Which names are overlays comes straight out of the authored
				// set as names: the install pairs the regions through `tiles`,
				// and all the Sector slot has to decide is which side of the
				// `surfaces` line each name falls on (#1054, #1128).
				return { std::move(set.tiles), false, set.family,
					std::move(set.variantCounts), std::move(set.overlayNames) };
			}
			auto set = AuthoredObjectTileset::load(authored.path);
			AuthoredAtlasTiles result;
			result.tiles = std::move(set.sprites);
			result.declaresRenderSemantics = set.declaresRenderSemantics;
			// The variant counts travel back the same way they do for the
			// sector format. A derived `door-V2` region does not say that
			// `door` declared two of them, and the count is the author's
			// statement rather than something the installed region map can be
			// asked (#1053). A set that derives no families answers empty, which
			// is the honest answer rather than a missing one.
			result.variantCounts = std::move(set.variantCounts);
			return result;
		}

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
	// The atlas-set registry, parsed once (#1035).
	// ------------------------------------------------------------------

	AtlasSetRegistry AtlasSetRegistry::load(std::filesystem::path const& path)
	{
		AtlasSetRegistry registry;
		registry.mPath = path;
		YAML::Node root;
		try { root = YAML::LoadFile(path.string()); }
		catch (std::exception const& error)
		{
			throw std::runtime_error("Could not read the authored atlas-set registry '"
				+ path.string() + "': " + error.what());
		}
		// A node the file never wrote is an invalid node, and asking it
		// anything throws. Every read below is guarded on the node first, so
		// an entry that says nothing refuses as "it says nothing" rather than
		// as a conversion error nobody can act on. Reading through a const
		// handle is what keeps a missing key a missing key rather than an
		// inserted one.
		YAML::Node const& document = root;
		auto const sets = document["sets"];
		if (!document.IsMap() || !sets || !sets.IsMap())
			throw std::runtime_error("The authored atlas-set registry '" + path.string()
				+ "' has no `sets` map of atlas name to authored tileset");
		for (auto const& entry : sets)
		{
			// A key that is not a scalar cannot name an atlas, and throwing over
			// one would take every slot down with it. Skipping it leaves that
			// atlas unnamed, which is the refusal the install already reports.
			if (!entry.first.IsScalar()) continue;
			auto const name = entry.first.as<std::string>();
			// Something that is not a map is no entry: the install reads a
			// missing entry and a malformed one the same way, as a refusal to
			// name a tileset for that atlas.
			if (!entry.second.IsMap()) continue;
			auto const kind = entry.second["kind"];
			auto const tileset = entry.second["tileset"];
			Entry written;
			if (kind && kind.IsScalar()) written.kind = kind.as<std::string>();
			if (tileset && tileset.IsScalar())
				written.tileset = tileset.as<std::string>();
			registry.mEntries.emplace(name, std::move(written));
		}
		return registry;
	}

	AtlasSetRegistry::Entry const* AtlasSetRegistry::find(
		std::string const& atlasName) const
	{
		auto const entry = mEntries.find(atlasName);
		return entry == mEntries.end() ? nullptr : &entry->second;
	}

	AuthoredAtlasSet AtlasSetRegistry::require(std::string const& atlasName) const
	{
		auto const uncovered = [&atlasName, this](std::string const& why)
		{
			return std::runtime_error(atlasName + " has no authored tileset: "
				+ why + " ('" + mPath.string() + "')");
		};
		auto const entry = find(atlasName);
		if (!entry) throw uncovered("no map entry names it");
		if (entry->tileset.empty()) throw uncovered("its tileset is empty");
		if (entry->kind == "sector") return { AtlasAuthoredFormat::SectorTiles,
			mPath.parent_path() / entry->tileset };
		if (entry->kind == "object") return { AtlasAuthoredFormat::ObjectTiles,
			mPath.parent_path() / entry->tileset };
		throw uncovered("its kind '" + entry->kind + "' is neither 'sector' nor 'object'");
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
			joined += sheet.diagnostic;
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
		// The atlas-set registry goes first. Every install below asks it
		// which authored tileset to pair with the sheet, and a cached answer
		// is exactly what a reload is not supposed to give (#1093).
		installer.forgetRegistry();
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
				// Named with the sheet, so the caller's report says which one
				// and the walk carries on to the next.
				failure = name + ": " + error.what();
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
				if (!diagnostic.empty())
					failure = name + ": " + diagnostic;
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
		// re-parses the atlas-set registry on its way in, so every install
		// below - these sheets here and the three object-shaped slots after
		// them - reads that registry off disk rather than the copy this
		// installer has been installing from. The walk drops that cached copy
		// on its way in, which is why this pass does not do it a second time
		// (#1093).
		result.sector = reloadSectorSheets(manager, installer, refreshed,
			observer);
		// The slot's own diagnostic follows the sheet the slot carries, so
		// the Artwork panel keeps reporting it and the slot keeps painting
		// magenta if that is the sheet that failed. A sheet the walk never
		// reached is a sheet nothing was changed for, and there is nothing
		// here to write over the slot's record of it.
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
			// The install goes in whether or not the refresh came back, the
			// way a selection installs what it has: the slot is re-paired from
			// whatever its resource is holding, so a slot whose refresh was
			// refused re-installs the artwork it already had rather than being
			// left holding nothing.
			installer.installObjectSlot(*slot.name, *slot.resource,
				slot.installTiles, *slot.diagnostic, /*mandatory=*/ false,
				slot.enforceObjectContract);
			result.slots.push_back({ slot.label, *slot.diagnostic });
		}
		return result;
	}

	// ------------------------------------------------------------------
	// The install path, with its registry cached (#1035).
	// ------------------------------------------------------------------

	AtlasSetRegistry const& AtlasInstaller::registryFor(
		resources::Resource const& resource)
	{
		if (!mRegistry)
		{
			++mReads.registryParses;
			mRegistry = std::make_shared<AtlasSetRegistry const>(
				AtlasSetRegistry::load(registryPathFor(resource)));
		}
		return *mRegistry;
	}

	InstalledAtlas AtlasInstaller::installAtlasArtwork(std::string const& setName,
		AtlasResource const& set, AtlasAuthoredFormat format)
	{
		auto const imageSet = std::dynamic_pointer_cast<
			resources::ImageSetResource>(set);
		if (!imageSet)
			throw std::runtime_error(setName
				+ " is not an installed ImageSet resource, so its atlas has no "
				"pixel regions to install");
		int width{}, height{};
		auto const regions = atlasPixelRegions(*imageSet, width, height);
		auto const authored = authoredTiles(*imageSet, format,
			registryFor(*imageSet), mReads);
		return InstalledAtlas{ width, height,
			installAtlasTiles(authored.tiles, regions, width, height, setName),
			authored.declaresRenderSemantics, authored.family,
			std::move(authored.variantCounts), std::move(authored.overlayNames) };
	}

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
	// No file is opened and no registry is consulted. Before this step the
	// object slots read their authored tileset off disk through
	// `atlas-sets.yaml` at install time; now the manifest says which tileset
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
	// are both in hand. That is what took the atlas-set registry out of the
	// Sector install: the manifest said which tileset goes with which sheet,
	// and now the tileset says it itself.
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
		// The sheet is not inferred from the tileset's name, and no registry is
		// consulted to find one. It is the resource the tileset's own manifest
		// pairs it with, which means a tileset wired to nothing has no sheet to
		// fall back to and says so.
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
