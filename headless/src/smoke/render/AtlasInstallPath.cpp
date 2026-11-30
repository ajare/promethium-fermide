// AtlasInstallPath drives the shared renderer's atlas install path - the
// `AtlasInstaller::installAll()` pass the application runs at start-up and
// the per-slot `installSectorSlot()` / `installObjectSlot()` install every
// atlas selection runs (#1035) - against the manifest the application
// actually ships.
//
// Which slot an atlas goes into is not something this file decides: the
// pairing the manifest declares says it, by naming a
// `SectorTileset` or an `ObjectTileset` resource for the sheet, and that
// resource's `Content` `TextFile` says which authored file carries the
// render semantics (#1139).
//
// Until #1030 every install assertion in this suite called `installAtlasTiles()`
// by hand. That proved the helper and left its caller untested, which is the
// systemic reason four separate defects stayed green: #1025 installed the
// tileset's own regions instead of the `ImageSet`'s, #1026 never selected the
// Objects atlas in the shipped game, #1028 shipped an Android type naming a
// tile the new Agent sheet never carried, and #1029 shipped Furniture
// catalogues that did the same against the new Furniture sheet. A hand-built
// tileset cannot see any of those, because the thing that was wrong is what
// sits between the manifest and the helper.
//
// So nothing below builds a tileset by hand. Each check stages a real
// `wp::application::resourcesystem::ResourceManager` over a real
// `Resources.yaml`, loads real `ImageSetResource`s through it, and asks the
// install path what it installed. The only thing missing is the render system,
// which the install path never asks for - that is why the install path lives
// outside `WorldRenderStack` rather than inside it.
//
// Assertions are on the installed value itself: the pixel region per tile,
// the render offset and the drawn size, and - for the four live
// viewport slots - what the renderer's own read surface reports back after the
// install has run.

#include "Checks.h"
#include "AuthoredGridRegions.h"

#include "AtlasInstall.h"
#include "ArtworkSlots.h"
#include "DrawTypes.h"
#include "LocationPlan.h"
#include "ObjectTileset.h"
#include "Render.h"
#include "SectorDrawSheet.h"
#include "SectorOwnClip.h"
#include "SectorSheetHoldings.h"
#include "SectorTileset.h"
#include "TileArtwork.h"
#include "TilesetPairingForTest.h"
#include "TilesetResources.h"
#include "UISettings.h"
#include "WorldDrawSegments.h"
#include "WorldRenderSlotAllocator.h"

#include "core/Agent.h"
#include "core/Defines.h"
#include "core/Door.h"
#include "core/DoorSectorObject.h"
#include "core/Furniture.h"
#include "core/Sector.h"
#include "core/SectorObjectType.h"
#include "core/Window.h"
#include "core/WindowSectorObject.h"
#include "core/World.h"
#include "WorldDrawList.h"

#include <mpp/Logger.h>
#include <mpp/ResourceManager.h>
#include <willpower/application/resourcesystem/DirectoryResourceLocation.h>
#include <willpower/application/resourcesystem/ImageResource.h>
#include <willpower/application/resourcesystem/ImageSetResource.h>
#include <willpower/application/resourcesystem/TextFileResource.h>
#include <willpower/application/resourcesystem/ResourceManager.h>
#include <willpower/common/Logger.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

extern UISettings gUISettings;

namespace
{
	using smoke::require;
	namespace resources = wp::application::resourcesystem;

	// A `SectorTileset` the staging writes with its `Content` text and no
	// `ImageSet` - a pairing broken on purpose, so a check can install it
	// and read the refusal rather than trusting the message text (#1133).
	// Nothing names it in a slot, so it stays inert until asked for.
	inline constexpr char const* kUnpairedSectorTiles{ "UnpairedSectorTiles" };

	// The same broken pairing for the object kind (#1134). An object slot
	// pointed at this has authored render semantics and no pixels to cut
	// them from, which is a different refusal from having no tileset at all.
	inline constexpr char const* kUnpairedObjectTiles{ "UnpairedObjectTiles" };

	std::string readFile(std::filesystem::path const& path)
	{
		std::ifstream file(path, std::ios::binary);
		require(bool(file), "Could not open " + path.string());
		return { std::istreambuf_iterator<char>(file),
			std::istreambuf_iterator<char>() };
	}

	// The PNG's own dimensions, read from its IHDR chunk. The install cuts its
	// regions against the decoded image, so the committed file has to agree
	// with whatever the tileset and manifest claim about its size.
	std::pair<int, int> pngSize(std::filesystem::path const& path)
	{
		std::ifstream file(path, std::ios::binary);
		require(bool(file), "Could not open the atlas image: " + path.string());
		unsigned char header[24]{};
		file.read(reinterpret_cast<char*>(header), sizeof(header));
		require(file.gcount() == static_cast<std::streamsize>(sizeof(header)),
			"The atlas image is too short to carry its header: " + path.string());
		auto const be = [&](std::size_t offset) -> unsigned {
			return (unsigned(header[offset]) << 24) | (unsigned(header[offset + 1]) << 16)
				| (unsigned(header[offset + 2]) << 8) | unsigned(header[offset + 3]);
		};
		require(be(0) == 0x89504e47u && be(12) == 0x49484452u,
			"The atlas image is not a PNG: " + path.string());
		return { int(be(16)), int(be(20)) };
	}

	// ------------------------------------------------------------------
	// The shipped manifest, and the pairing it declares.
	// ------------------------------------------------------------------

	struct ManifestEntry
	{
		std::string name;
		std::string type;
		// The image an `Image` resource points at, relative to the manifest's
		// own directory. Empty for anything that is not an `Image`.
		std::string location;
		// For an `ImageSet`, the `Image` resource it cuts its regions from.
		std::string imageReference;
		// Every dependency the record declares, as (id, ref) pairs in the
		// order written. A `SectorTileset` declares two of these - `Content`
		// and `ImageSet` - and both are needed to find the tileset that goes
		// with an atlas (#1133).
		std::vector<std::pair<std::string, std::string>> dependencies;
		AtlasPixelRegions regions;
	};

	// The `DependentResource` entries one record declares, as (id, ref)
	// pairs. The manifest writes a single dependency as a bare map and
	// several as a sequence, and yaml-cpp reads those two spellings as two
	// different node shapes, so both are read here rather than one being
	// quietly dropped - a tileset staged with only half its dependencies is
	// a tileset that resolves to no sheet.
	std::vector<std::pair<std::string, std::string>> dependenciesOf(
		YAML::Node const& resource)
	{
		std::vector<std::pair<std::string, std::string>> out;
		if (!resource["DependentResources"]) return out;
		auto const dependency = resource["DependentResources"]["DependentResource"];
		if (dependency.IsMap())
		{
			if (dependency["id"] && dependency["ref"])
				out.emplace_back(dependency["id"].as<std::string>(),
					dependency["ref"].as<std::string>());
		}
		else if (dependency.IsSequence())
		{
			for (auto const& entry : dependency)
				if (entry.IsMap() && entry["id"] && entry["ref"])
					out.emplace_back(entry["id"].as<std::string>(),
						entry["ref"].as<std::string>());
		}
		return out;
	}

	// The ref a record declares under one dependency id, or the empty string
	// when it declares none under that id.
	std::string dependencyRef(
		std::vector<std::pair<std::string, std::string>> const& dependencies,
		std::string const& id)
	{
		for (auto const& [depId, ref] : dependencies)
			if (depId == id) return ref;
		return {};
	}

	// Every resource the application asset manifest registers, keyed by name.
	// Each field is guarded on its own because a yaml-cpp node that was never
	// written is a zombie, and subscripting one throws rather than reading as
	// absent.
	std::map<std::string, ManifestEntry> manifestEntries(
		YAML::Node const& manifest)
	{
		std::map<std::string, ManifestEntry> entries;
		for (auto const& resource : manifest["Resources"]["Resource"])
		{
			if (!resource.IsMap()) continue;
			ManifestEntry entry;
			entry.name = resource["name"].as<std::string>();
			entry.type = resource["type"].as<std::string>();
			if (resource["location"])
				entry.location = resource["location"].as<std::string>();
			entry.dependencies = dependenciesOf(resource);
			entry.imageReference = dependencyRef(entry.dependencies, "Image");
			if (auto const definitions = resource["Definitions"])
				if (auto const definition = definitions["Definition"])
					if (auto const images = definition["Images"])
						for (auto const& image : images["Image"])
							entry.regions.emplace(image["name"].as<std::string>(),
								AtlasPixelRegion{ image["x"].as<int>(),
									image["y"].as<int>(), image["width"].as<int>(),
									image["height"].as<int>() });
			entries.emplace(entry.name, std::move(entry));
		}
		return entries;
	}

	// The atlas-to-tileset pairing, read out of the shipped manifest, which
	// is the only statement of it (#1139, #1140). The walk is the one
	// the resource manager itself resolves: the sheet to the `SectorTileset`
	// or `ObjectTileset` resource paired to it, to that resource's
	// `Content` `TextFile`, to that record's `location`. The resource type
	// is the sector/object distinction from here on - there is no `kind`
	// field to read, and nothing here compares one.
	using tileset_pairing::AtlasPairing;

	// Every authored render semantics one atlas's tileset declares, in the
	// same map shape the install pairs against - cell and content, and no
	// drawn rectangle (#1128). Read through the path-taking loader at the
	// resolved location, which is a fresh parse of the bytes on disk: a
	// check that compared the installed artwork against the tileset object
	// the install itself parsed would be comparing a thing with itself.
	AuthoredTileMap authoredTilesetTiles(smoke::Context const& context,
		AtlasPairing const& pairing)
	{
		return tileset_pairing::loadAuthoredTiles(context, pairing);
	}

	// The sheet's authored tile size, which is what turns a cell and a
	// cell-relative content rect into pixels. A set that authors no grid - a
	// version 1 file - has none, and answers nothing.
	std::optional<std::pair<int, int>> authoredTileSize(
		smoke::Context const& context, AtlasPairing const& pairing)
	{
		auto const size = tileset_pairing::loadAuthoredYaml(context, pairing)
			["tile_size"];
		if (!size.IsSequence() || size.size() != 2) return std::nullopt;
		return std::make_pair(size[0].as<int>(), size[1].as<int>());
	}

	// Every `ImageSet` the shipped manifest registers, in name order.
	std::vector<std::string> registeredImageSets(
		std::map<std::string, ManifestEntry> const& entries)
	{
		std::vector<std::string> names;
		for (auto const& [name, entry] : entries)
			if (entry.type == "ImageSet") names.push_back(name);
		return names;
	}

	// The rectangle the authored grid *would* have implied for a tile: the
	// cell it stands on, with its content rect measured inside it in tiles
	// and scaled to pixels. #1128 took this arithmetic out of the loader,
	// because the install discarded the answer. It survives here for one
	// purpose: to show that the pixels the install chose are not these.
	AtlasPixelRegion impliedByGrid(std::pair<int, int> const& tileSize,
		AuthoredTile const& tile)
	{
		return authored_grid::region(tile, tileSize.first, tileSize.second);
	}

	// ------------------------------------------------------------------
	// A real resource manager over a real resource directory.
	// ------------------------------------------------------------------

	// The application's own resource manager, over `directory`, built the way
	// the application builds its own: the `Resources.yaml` location added, then
	// a scan. An atlas loaded through `load()` is created and loaded for real,
	// which decodes its image and resolves its `Image` dependency exactly as
	// the editor's start-up does.
	//
	// Two things are deliberately absent, and neither is anything the install
	// path asks for. The render system is one: the install pairs a decoded
	// `ImageSet` with an authored tileset file, and no GPU is involved in that.
	// The application-level resource registrations are the other - the
	// manifest declares `World`, `AgentType` and `FurnitureCatalogue` records
	// as well, but the install only ever resolves `ImageSet` and `Image`, and
	// the Willpower resource manager registers both of those itself. A record
	// whose type has no factory is refused at acquire time, not at scan time,
	// so leaving the application tier off this manager costs nothing here.
	class ResourceManagerOver
	{
	public:
		explicit ResourceManagerOver(std::filesystem::path directory)
			: mDirectory(std::move(directory))
			, mRenderResources(nullptr, &mRenderLogger)
			, mManager(std::make_unique<resources::ResourceManager>(nullptr,
				&mRenderResources, nullptr, &mLogger))
		{
			mManager->addResourceLocationFactory("Directory",
				[logger = &mLogger](std::string const& location,
					std::string const& definition) -> resources::ResourceLocation*
				{
					return new resources::DirectoryResourceLocation(logger,
						location, definition);
				});
			mManager->addResourceLocation("Directory", mDirectory.string(),
				"Resources.yaml");
			// The tileset resource type is the application's, not the vendored
			// manager's, so a manager that is to hand out a `SectorTileset` has
			// to be told about it the same way the application's own
			// `registerApplicationResourceTypes()` does (#1132).
			pf::render::registerTilesetResourceTypes(*mManager);
			mManager->scanLocations();
		}

		ResourceManagerOver(ResourceManagerOver const&) = delete;
		ResourceManagerOver& operator=(ResourceManagerOver const&) = delete;

		// Creates and loads one registered atlas, the way the render stack's
		// own `requireImageSet` does.
		resources::ResourcePtr load(std::string const& name)
		{
			auto resource = mManager->acquireResource(name);
			require(resource != nullptr,
				"The resource manager acquired no '" + name + "' resource");
			mAcquired.push_back(resource);
			try
			{
				mManager->createResource(resource);
				mManager->loadResource(resource);
			}
			catch (std::exception const& error)
			{
				throw std::runtime_error("Could not load the atlas '" + name
					+ "': " + error.what());
			}
			require(std::dynamic_pointer_cast<resources::ImageSetResource>(resource)
				!= nullptr, "'" + name + "' did not load as an ImageSet resource");
			return resource;
		}

		// Creates and loads one registered tileset of either kind, the way
		// the render stack's own `requireSectorTileset` and
		// `requireObjectTileset` do (#1133, #1134). The sheet it is paired
		// with comes along with it: the manager creates and loads a composite
		// resource's dependencies, so a tileset loaded here has its
		// `ImageSet` - and that set's decoded `Image` - behind it.
		//
		// Both kinds are accepted here because this is staging, not a slot.
		// Which kind a given slot requires is enforced by the install, and a
		// check that wants to see that enforcement has to be able to load the
		// wrong kind in the first place.
		resources::ResourcePtr loadTileset(std::string const& name)
		{
			auto resource = mManager->acquireResource(name);
			require(resource != nullptr,
				"The resource manager acquired no '" + name + "' resource");
			mAcquired.push_back(resource);
			try
			{
				mManager->createResource(resource);
				mManager->loadResource(resource);
			}
			catch (std::exception const& error)
			{
				throw std::runtime_error("Could not load the tileset '" + name
					+ "': " + error.what());
			}
			require(std::dynamic_pointer_cast<pf::render::SectorTilesetResource>(
				resource) != nullptr
				|| std::dynamic_pointer_cast<pf::render::ObjectTilesetResource>(
					resource) != nullptr,
				"'" + name + "' did not load as a tileset resource");
			return resource;
		}

		// The manager itself, for the checks that drive the resource manager
		// rather than only what it hands out: a reload is a refresh, and the
		// seam under test takes the manager and the installer, not a resource
		// the check happens to be holding (#1093).
		resources::ResourceManager& manager() const { return *mManager; }

		// The staged directory, so a check can change a staged file the way
		// an artist repainting a sheet changes the file the manifest names.
		std::filesystem::path const& directory() const { return mDirectory; }

		~ResourceManagerOver()
		{
			// A check that threw part-way through still has to hand back what
			// it acquired, and a destructor that throws on the way out would
			// turn one failure into an abort.
			try
			{
				for (auto& resource : mAcquired) mManager->releaseResource(resource);
			}
			catch (std::exception const&) {}
		}

	private:
		std::filesystem::path mDirectory;
		mpp::Logger mRenderLogger;
		mpp::ResourceManager mRenderResources;
		wp::Logger mLogger;
		std::unique_ptr<resources::ResourceManager> mManager;
		std::vector<resources::ResourcePtr> mAcquired;
	};

	// The four viewport tilesets are process-global state, and every check
	// here installs into them. Each one hands them back empty on the way out,
	// so a later check can never pass on artwork it never asked for.
	struct ClearInstalledTilesets
	{
		~ClearInstalledTilesets()
		{
			clearSectorTileset();
			clearObjectTileset();
			clearAgentTileset();
			clearFurnitureTileset();
		}
	};

	// Copies one shipped `resources/` file into a staging directory at the
	// same relative path it holds in the bundle.
	void copyShipped(smoke::Context const& context,
		std::filesystem::path const& directory, std::string const& relative)
	{
		auto const destination = directory / relative;
		std::filesystem::create_directories(destination.parent_path());
		std::filesystem::copy_file(context.fixture("resources/" + relative),
			destination, std::filesystem::copy_options::overwrite_existing);
	}

	// ------------------------------------------------------------------
	// The shipped atlas records, staged for a real resource manager.
	// ------------------------------------------------------------------

	// A throwaway resource directory built out of the shipped manifest.
	//
	// The install path pairs two things and reads nothing: the `ImageSet`'s
	// pixel regions and the authored tileset already parsed into the tileset
	// resource the slot names. Every file behind both is staged here as a
	// byte-for-byte copy of the shipped file, and the
	// staged `Resources.yaml` is the shipped manifest's own `Image` and
	// `ImageSet` records cloned out of it rather than rewritten by hand.
	//
	// What is left out is every record that is not an atlas - the shipped
	// `World`, `AgentType`, `AgentTagRegistry`, `AgentBehaviourRegistry`,
	// `FurnitureCatalogue` and `LuaScript` records. `scanLocations`
	// instantiates every record it reads, and the factories for those types
	// are compiled into the application tier, which this module deliberately
	// does not link: the headless tier's include roots stop at pf-render and
	// pf-agent-resources on purpose, and the shipped game's library has no
	// business standing behind a CPU-only atlas check. The install path
	// resolves none of them. Every sweep below insists each registered atlas
	// is present in the staged directory, so the filter cannot quietly drop
	// one.
	//
	// `driftAtlas`, when named, has its region list edited by
	// `mutateRegions` on the way in. The drift is made by moving a real
	// shipped entry by one field rather than by writing a fake one, so what
	// gets refused is the shipped atlas with one number changed.
	// `mutateRegions` is handed the region sequence by value because a
	// `YAML::Node` is a handle over shared node data: copying it is how
	// yaml-cpp spells "the same node".
	//
	// `mutateRecord` runs over every record of the shipped manifest before
	// any reference in it is read, so a check that repoints a dependency
	// stages the graph as it now reads rather than as it was shipped
	// (#1137). That order is the whole point: the picture a record was
	// repointed away from then never gets staged at all, which is what makes
	// "decoded once" mean once rather than "once, with a second picture
	// sitting unused beside it where nobody would notice".
	class StagedAtlasDirectory
	{
	public:
		StagedAtlasDirectory(smoke::Context const& context,
			std::string const& tag, std::vector<std::string> const& atlases,
			std::string const& driftAtlas = {},
			std::function<void(YAML::Node)> const& mutateRegions = {},
			std::function<void(YAML::Node&)> const& mutateRecord = {})
			: mDirectory(context.temporaryRoot() / tag)
		{
			auto shipped = YAML::LoadFile(
				context.fixture("resources/Resources.yaml").string());
			if (mutateRecord)
				for (auto record : shipped["Resources"]["Resource"])
					if (record.IsMap()) mutateRecord(record);
			auto const entries = manifestEntries(shipped);
			auto const pairings = tileset_pairing::shippedPairings(context);
			std::set<std::string> wanted(atlases.begin(), atlases.end());
			require(!wanted.empty(), "An atlas directory was staged with no atlases "
				"in it");
			require(driftAtlas.empty() || wanted.count(driftAtlas), "The drifted "
				"atlas '" + driftAtlas + "' was not among the atlases being staged, "
				"so the drift would have had nothing to edit");

			// Two passes, because the manifest declares each `Image` before
			// the `ImageSet` that points at it: the references have to be
			// collected before the records that satisfy them can be kept.
			std::set<std::string> imagesNeeded;
			for (auto const& name : wanted)
			{
				auto const atlas = entries.find(name);
				require(atlas != entries.end(), "The shipped manifest registers no "
					+ name + " resource");
				require(atlas->second.type == "ImageSet", "The shipped manifest's "
					+ name + " is a '" + atlas->second.type + "', not an `ImageSet`");
				require(pairings.count(name), "The shipped manifest declares no "
					"`SectorTileset` or `ObjectTileset` resource paired to the '" + name
					+ "' `ImageSet`, so the staged manifest has no pairing to carry");
				require(!atlas->second.imageReference.empty(), "The shipped " + name
					+ " `ImageSet` references no `Image` resource");
				imagesNeeded.insert(atlas->second.imageReference);
			}

			// Every viewport slot names a tileset resource, not the sheet, so a
			// staged atlas has to bring its tileset along (#1133 for the Sector
			// slot, #1134 for the three object-shaped ones).
			//
			// The pairing is the shipped manifest's own, read through the same
			// walk the resource manager resolves: the sheet to the tileset
			// resource paired to it, to that resource's `Content` `TextFile`, to
			// that record's `location`. Both records are cloned as they stand, so
			// the staged manifest declares the pairing the shipped one declares
			// rather than one this file wrote (#1139). A sheet the manifest pairs
			// with nothing is refused here rather than staged behind a synthesized
			// stand-in: a stand-in would let a slot go out with no shipped pairing
			// and still look paired to every check below.
			//
			// The tileset's resource type is carried through unchanged, and that
			// type is the whole sector/object distinction from here on - which is
			// what makes a sheet put in the wrong slot a refusal by type rather
			// than a comparison of fields that happen to agree.
			//
			// Keyed by atlas name, because that is the name every caller here
			// passes; the tileset's own name is what staging worked out.
			struct TilesetPair
			{
				std::string tileset;
				std::string content;
				std::string type;
				// The authored file the `Content` record names, relative to
				// `resources/`, so staging copies the right bytes.
				std::string location;
			};
			std::map<std::string, TilesetPair> tilesets;
			std::set<std::string> tilesetsToClone;
			std::set<std::string> tilesetTextsToClone;
			for (auto const& name : wanted)
			{
				auto const& pairing = pairings.at(name);
				TilesetPair pair;
				pair.type = pairing.tilesetType;
				pair.tileset = pairing.tileset;
				pair.content = pairing.content;
				pair.location = pairing.location;
				tilesetsToClone.insert(pair.tileset);
				tilesetTextsToClone.insert(pair.content);
				mTilesets.emplace(name, pair.tileset);
				tilesets.emplace(name, std::move(pair));
			}

			auto staged = YAML::Node(YAML::NodeType::Map);
			auto records = YAML::Node(YAML::NodeType::Sequence);
			std::set<std::string> stagedAtlases;
			for (std::size_t index = 0; index < shipped["Resources"]["Resource"].size();
				++index)
			{
				auto const resource = shipped["Resources"]["Resource"][index];
				if (!resource.IsMap()) continue;
				auto const name = resource["name"].as<std::string>();
				auto const type = resource["type"].as<std::string>();
				if (type == "ImageSet" && wanted.count(name))
				{
					auto copy = YAML::Clone(resource);
					if (name == driftAtlas)
						mutateRegions(copy["Definitions"]["Definition"]["Images"]["Image"]);
					records.push_back(copy);
					stagedAtlases.insert(name);
				}
				else if (type == "Image" && imagesNeeded.count(name))
					records.push_back(YAML::Clone(resource));
				else if (tilesetsToClone.count(name))
					records.push_back(YAML::Clone(resource));
				else if (type == "TextFile" && tilesetTextsToClone.count(name))
					records.push_back(YAML::Clone(resource));
			}
			require(stagedAtlases == wanted, "Staging dropped an atlas: asked for "
				+ std::to_string(wanted.size()) + ", staged "
				+ std::to_string(stagedAtlases.size()));
			require(tilesetsToClone.size() == tilesets.size(), "Staging dropped a "
				"tileset: " + std::to_string(tilesets.size()) + " atlases were asked "
				"for and " + std::to_string(tilesetsToClone.size()) + " shipped "
				"tileset records came back, so a viewport slot would be staged with "
				"nothing named for it");

			// The deliberately broken pairings, each written against an authored
			// file of its own kind so it parses, and each left with no `ImageSet`
			// to cut from (#1133, #1134). A kind nothing staged here has no
			// authored file to borrow and writes no record: a check that asks
			// for that kind's unpaired tileset is told by the load, and a check
			// that never asks is not made to stage atlases it does not want.
			for (auto const& broken : std::vector<std::pair<std::string, std::string>>{
				{ pf::render::kSectorTilesetType, kUnpairedSectorTiles },
				{ pf::render::kObjectTilesetType, kUnpairedObjectTiles }})
			{
				auto const& borrowedType = broken.first;
				auto const& brokenName = broken.second;
				std::string borrowedAtlas;
				for (auto const& [name, pair] : tilesets)
				{
					if (pair.type == borrowedType) { borrowedAtlas = name; break; }
				}
				if (borrowedAtlas.empty()) continue;
				auto text = YAML::Node(YAML::NodeType::Map);
				text["type"] = "TextFile";
				text["name"] = brokenName + "Yaml";
				text["location"] = pairings.at(borrowedAtlas).location;
				records.push_back(text);
				auto tileset = YAML::Node(YAML::NodeType::Map);
				tileset["type"] = borrowedType;
				tileset["name"] = brokenName;
				auto dependencies = YAML::Node(YAML::NodeType::Sequence);
				auto content = YAML::Node(YAML::NodeType::Map);
				content["id"] = pf::render::kTilesetContentDependency;
				content["ref"] = brokenName + "Yaml";
				dependencies.push_back(content);
				tileset["DependentResources"]["DependentResource"] = dependencies;
				records.push_back(tileset);
			}
			staged["Resources"]["Resource"] = records;

			std::filesystem::create_directories(mDirectory);
			{
				std::ofstream out(mDirectory / "Resources.yaml");
				require(bool(out), "Could not write the staged manifest into "
					+ mDirectory.string());
				out << YAML::Dump(staged);
			}

			// The tilesets and the images the staged manifest names, copied at
			// the same relative paths so every lookup the install makes resolves
			// against the shipped bytes.
			for (auto const& name : wanted)
				copyShipped(context, mDirectory, pairings.at(name).location);
			for (auto const& name : imagesNeeded)
				copyShipped(context, mDirectory, entries.at(name).location);

			mResources = std::make_unique<ResourceManagerOver>(mDirectory);
		}

		resources::ResourcePtr load(std::string const& name) const
		{
			return mResources->load(name);
		}

		// The `SectorTileset` resource staged for one sector atlas, which is
		// what the Sector slot names (#1133). `atlas` is the sheet's name -
		// the name every other call here uses - and the tileset beside it is
		// resolved from what staging worked out, so a check never has to
		// know the tileset's name in order to ask for it.
		resources::ResourcePtr loadSector(std::string const& atlas) const
		{
			return mResources->loadTileset(slotName(atlas));
		}

		// The `ObjectTileset` resource staged for one object-kind atlas,
		// which is what each of the three object-shaped slots names (#1134).
		resources::ResourcePtr loadObject(std::string const& atlas) const
		{
			return mResources->loadTileset(slotName(atlas));
		}

		// The name a viewport slot keys the sheet for `atlas` by: the
		// tileset resource's own name (#1133, #1134).
		std::string slotName(std::string const& atlas) const
		{
			auto const found = mTilesets.find(atlas);
			require(found != mTilesets.end(), "No tileset was staged "
				"for '" + atlas + "', so the viewport slot has no name to key it "
				"under");
			return found->second;
		}

		resources::ResourceManager& manager() const { return mResources->manager(); }

		// The staged `SectorTileset` that declares no `ImageSet`: pixels no
		// install can reach (#1133).
		resources::ResourcePtr loadUnpairedSector() const
		{
			return mResources->loadTileset(kUnpairedSectorTiles);
		}

		// The staged `ObjectTileset` that declares no `ImageSet`: authored
		// object render semantics with no pixels behind them (#1134).
		resources::ResourcePtr loadUnpairedObject() const
		{
			return mResources->loadTileset(kUnpairedObjectTiles);
		}

		// The staged directory. A reload check has to reach into it and change
		// a staged image file, because the thing being proven is that the
		// file on disk is what the next reload reads (#1093).
		std::filesystem::path const& directory() const { return mDirectory; }

	private:
		std::filesystem::path mDirectory;
		// Kept from the constructor so `loadSector`, `loadObject` and
		// `slotName` can answer which tileset resource stands for which sheet.
		std::map<std::string, std::string> mTilesets;
		mutable std::unique_ptr<ResourceManagerOver> mResources;
	};

	std::string regionsText(SectorTileRegion const& region)
	{
		return std::to_string(region.x) + "," + std::to_string(region.y) + " "
			+ std::to_string(region.width) + "x" + std::to_string(region.height);
	}

	std::string regionsText(AtlasPixelRegion const& region)
	{
		return std::to_string(region.x) + "," + std::to_string(region.y) + " "
			+ std::to_string(region.width) + "x" + std::to_string(region.height);
	}

	// ------------------------------------------------------------------
	// AC: every registered `ImageSet` installs through the real path, and
	// what it installs is the manifest's pixels under the tileset's
	// semantics.
	// ------------------------------------------------------------------
	// The object tiles the last `installObjectSlot` put through the capture
	// seam. `installObjectSlot` takes a plain function pointer where the
	// application passes `setObjectTileset`, so the installed map comes back
	// through a file-scope holding rather than a return value. Each check
	// reads it immediately after its own install, and nothing else in this
	// file installs through this seam.
	ObjectTileset gInstalledObjectTiles{};

	void captureInstalledObjectTiles(ObjectTileset tileset, TextureId)
	{
		gInstalledObjectTiles = std::move(tileset);
	}

	// What one slot install produced: the installed tile artwork and the
	// sheet dimensions the install took from the committed image, or the
	// refusal it got instead.
	struct SlotInstallResult
	{
		TileArtworkMap tiles;
		int width{}, height{};
		std::string refusal;
	};

	// Installs one staged atlas through the live slot its own resource type
	// selects: `installSectorSlot` for a `SectorTileset`, `installObjectSlot`
	// for an `ObjectTileset`. This is the seam the application runs at
	// start-up and on every atlas selection, so every assertion made against
	// the result is made against the install the game performs. The pairing
	// decides both the slot and the authored file, and it comes from the
	// manifest (#1139); there is no side table beside the manifest for a
	// check to consult instead, and none for the install to read (#1140).
	SlotInstallResult installThroughSlot(
		StagedAtlasDirectory const& staged,
		pf::render::AtlasInstaller& installer,
		std::string const& name,
		tileset_pairing::AtlasPairing const& pairing)
	{
		SlotInstallResult result;
		std::string diagnostic;
		try
		{
			if (pairing.sector())
			{
				installer.installSectorSlot(name, staged.loadSector(name), diagnostic);
			}
			else
			{
				gInstalledObjectTiles = ObjectTileset{};
				installer.installObjectSlot(name, staged.loadObject(name),
					&captureInstalledObjectTiles, diagnostic, false, false);
			}
		}
		catch (std::exception const& error)
		{
			result.refusal = error.what();
			return result;
		}
		if (!diagnostic.empty()) { result.refusal = diagnostic; return result; }
		if (pairing.sector())
		{
			auto const* sheet = pf::render::sectorSheetRegistry().find(name);
			require(sheet != nullptr, "The '" + name + "' Sector install reported no "
				"refusal but keyed no sheet under that name, so the install "
				"installed nothing and said nothing");
			result.tiles = sheet->tileset.tiles;
			result.width = sheet->tileset.width;
			result.height = sheet->tileset.height;
		}
		else
		{
			result.tiles = gInstalledObjectTiles.sprites;
			result.width = gInstalledObjectTiles.width;
			result.height = gInstalledObjectTiles.height;
		}
		return result;
	}

	void everyRegisteredImageSetInstallsFromTheShippedManifest(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		auto const manifest = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		auto const entries = manifestEntries(manifest);
		auto const pairings = tileset_pairing::shippedPairings(context);
		auto const atlases = registeredImageSets(entries);

		// AC: all seven registered `ImageSet`s - the four viewport atlases
		// and the three themed sheets. The count is asserted rather than
		// assumed so an eighth atlas is noticed the day it is registered and
		// paired here, and so a sheet dropping out of the manifest fails here
		// rather than going untested.
		require(atlases.size() == 7, "The shipped manifest registers "
			+ std::to_string(atlases.size()) + " `ImageSet`s; the install path is "
			"being asserted against " + std::to_string(atlases.size())
			+ ", and every atlas outside this set installs untested. The bundle "
			"ships the four viewport atlases and the three themed sheets.");
		// AC: every registered atlas is paired with a tileset resource by the
		// shipped manifest itself, which is the only place that pairing is
		// written down.
		for (auto const& name : atlases)
			require(pairings.count(name), "The shipped manifest registers the "
				+ name + " `ImageSet` but pairs no `SectorTileset` or "
				"`ObjectTileset` resource with it, so the install has no render "
				"semantics to pair its pixels with");

		StagedAtlasDirectory staged{ context, "shipped-atlases", atlases };
		pf::render::AtlasInstaller installer;
		std::size_t tilesChecked{};
		for (auto const& name : atlases)
		{
			auto const pairing = pairings.at(name);
			auto const installed = installThroughSlot(staged, installer, name, pairing);
			require(installed.refusal.empty(), "Installing the shipped " + name
				+ " atlas through the render stack's own slot install path was "
				"refused: " + installed.refusal);

			auto const authored = authoredTilesetTiles(context, pairing);
			auto const [imageWidth, imageHeight] = pngSize(
				context.fixture("resources/"
					+ entries.at(entries.at(name).imageReference).location));
			require(installed.width == imageWidth && installed.height == imageHeight,
				name + " installed as " + std::to_string(installed.width) + "x"
				+ std::to_string(installed.height) + " but its committed image is "
				+ std::to_string(imageWidth) + "x" + std::to_string(imageHeight));

			// The installed tile set is exactly the `ImageSet`'s region set:
			// nothing dropped, nothing invented.
			require(installed.tiles.size() == entries.at(name).regions.size(),
				name + " installed " + std::to_string(installed.tiles.size())
				+ " tiles but its `ImageSet` declares "
				+ std::to_string(entries.at(name).regions.size()) + " regions");

			for (auto const& [tile, artwork] : installed.tiles)
			{
				auto const who = "The " + name + " atlas tile '" + tile + "' ";
				auto const declared = entries.at(name).regions.find(tile);
				require(declared != entries.at(name).regions.end(), who
					+ "was installed without a region in the manifest, so the "
					"install invented a pixel region");
				// AC: the installed region is the `ImageSet` region.
				require(artwork.region.x == declared->second.x
					&& artwork.region.y == declared->second.y
					&& artwork.region.width == declared->second.width
					&& artwork.region.height == declared->second.height, who
					+ "installed as " + regionsText(artwork.region) + " but the "
					"manifest's `ImageSet` declares " + regionsText(declared->second)
					+ ", so the install is not taking its pixels from the "
					"`ImageSet`");
				auto const author = authored.find(tile);
				require(author != authored.end(), who + "has no entry in its "
					"authored tileset " + pairing.location + ", so its render "
					"semantics came from nowhere");
				// AC: the installed render semantics are the authored ones.
				require(artwork.offset.x == author->second.offset.x
					&& artwork.offset.y == author->second.offset.y, who
					+ "installed at render offset " + std::to_string(artwork.offset.x)
					+ "," + std::to_string(artwork.offset.y) + " but "
					+ pairing.location + " authors "
					+ std::to_string(author->second.offset.x) + ","
					+ std::to_string(author->second.offset.y));
				require(artwork.drawnSize.x == author->second.drawnSize.x
					&& artwork.drawnSize.y == author->second.drawnSize.y, who
					+ "installed with drawn size "
					+ std::to_string(artwork.drawnSize.x) + "x"
					+ std::to_string(artwork.drawnSize.y) + " but " + pairing.location
					+ " authors " + std::to_string(author->second.drawnSize.x) + "x"
					+ std::to_string(author->second.drawnSize.y));
				++tilesChecked;
			}
		}
		require(tilesChecked > 100, "Only " + std::to_string(tilesChecked)
			+ " tiles were paired across the registered atlases; the "
			"bundle declares far more, so the sweep is stopping short");
	}

	// ------------------------------------------------------------------
	// AC (#1025): the installed region is the `ImageSet`'s, not the
	// rectangle the authored tileset's grid implies. Three shipped atlases
	// make the two disagree, so they are the only ones that can tell the two
	// authorities apart.
	//
	// Since #1128 the loader resolves nothing, so the grid's rectangle
	// exists only where this check computes it - which is the point of the
	// check now: it says the discarded answer and the chosen answer are
	// genuinely different pictures, so an install that went back to
	// resolving cells would be caught here rather than shipping a themed
	// sheet drawn at the wrong pixels.
	// ------------------------------------------------------------------
	void theInstalledRegionIsTheImageSetsNotTheTilesets(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		auto const manifest = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		auto const entries = manifestEntries(manifest);
		auto const pairings = tileset_pairing::shippedPairings(context);
		StagedAtlasDirectory staged{ context, "pixel-authority",
			registeredImageSets(entries) };

		pf::render::AtlasInstaller installer;
		std::size_t disagreements{};
		std::vector<std::string> checkedAtlases;
		for (auto const& name : registeredImageSets(entries))
		{
			auto const pairing = pairings.at(name);
			auto const authored = authoredTilesetTiles(context, pairing);
			auto const tileSize = authoredTileSize(context, pairing);
			if (!tileSize) continue;  // A set with no grid implies no rectangle.
			auto const installed = installThroughSlot(staged, installer, name, pairing);
			require(installed.refusal.empty(), "Installing the shipped " + name
				+ " atlas through its own slot was refused: " + installed.refusal);
			for (auto const& [tile, artwork] : installed.tiles)
			{
				auto const author = authored.find(tile);
				if (author == authored.end()) continue;
				auto const implied = impliedByGrid(*tileSize, author->second);
				if (implied.x == artwork.region.x && implied.y == artwork.region.y
					&& implied.width == artwork.region.width
					&& implied.height == artwork.region.height)
					continue;
				// The two authorities disagree. The `ImageSet` has to have won.
				auto const declared = entries.at(name).regions.at(tile);
				require(artwork.region.x == declared.x
					&& artwork.region.y == declared.y
					&& artwork.region.width == declared.width
					&& artwork.region.height == declared.height, "The " + name
					+ " tile '" + tile + "' disagrees between its `ImageSet` ("
					+ regionsText(declared) + ") and the rectangle its authored "
					"grid implies (" + regionsText(implied) + "), and the installed "
					"region is neither, so the install is not honouring the "
					"`ImageSet` as the pixel authority");
				++disagreements;
				if (std::find(checkedAtlases.begin(), checkedAtlases.end(), name)
					== checkedAtlases.end()) checkedAtlases.push_back(name);
			}
		}
		// The discriminator has to actually fire. If every atlas agreed, this
		// check would be indistinguishable from the one above and #1025 could
		// come back unnoticed.
		require(disagreements >= 3, "Only " + std::to_string(disagreements)
			+ " shipped tiles disagree between their `ImageSet` region and their "
			"authored tileset's own region. The themed sheets are what make the "
			"two authorities distinguishable; with nothing disagreeing, an install "
			"that took the tileset's regions would pass every check here.");
		require(checkedAtlases.size() >= 2, "Only " + std::to_string(
			checkedAtlases.size()) + " atlases disagree at all; the disagreement "
			"is supposed to be spread across the themed sheets, not concentrated");
	}

	// ------------------------------------------------------------------
	// AC: a deliberately drifted `ImageSet` region escaping the image is
	// refused rather than rendered.
	//
	// The Willpower `ImageSet` validates every region against the image it
	// was cut from, so a region pushed off the sheet stops the atlas from
	// becoming a loadable resource at all - nothing downstream can draw it.
	// The install keeps its own bounds check behind this one as defence in
	// depth against a region that reaches it some other way; that check is
	// asserted at the helper by `walkwayArtwork/installSeparatesPixelsFromSemantics`.
	// What this check owns is the shipped path: the drift is made in a copy
	// of the real manifest, and the pipeline refuses it before the install
	// is ever asked.
	// ------------------------------------------------------------------
	void aRegionEscapingTheAtlasImageIsNeverLoadable(smoke::Context const& context)
	{
		auto const manifest = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		auto const entries = manifestEntries(manifest);
		auto const image = entries.at(entries.at("SectorAtlas").imageReference);
		auto const [imageWidth, imageHeight] = pngSize(
			context.fixture("resources/" + image.location));

		// The `room` tile, pushed one whole image height down. It is still a
		// real, authored, positively-sized tile; the only thing wrong with it
		// is that it no longer lies on the sheet.
		StagedAtlasDirectory offImage{ context, "off-image-drift",
			{ "SectorAtlas" }, "SectorAtlas", [&](YAML::Node regions)
			{
				require(regions.IsSequence() && regions.size() > 0,
					"SectorAtlas declares no regions to drift");
				for (std::size_t index = 0; index < regions.size(); ++index)
				{
					auto region = regions[index];
					if (region["name"].as<std::string>() != "room") continue;
					region["y"] = std::to_string(imageHeight);
				}
			} };
		std::string loadRefusal;
		try { offImage.load("SectorAtlas"); }
		catch (std::exception const& error) { loadRefusal = error.what(); }
		require(!loadRefusal.empty(), "A `room` region pushed off the bottom of "
			"the atlas image loaded cleanly, so an escaping region reached the "
			"install path instead of being stopped at the resource");
		require(loadRefusal.find("room") != std::string::npos, "The refusal does "
			"not name the tile that escaped: " + loadRefusal);
	}

	// ------------------------------------------------------------------
	// AC: a manifest that names a tile its authored tileset never defines
	// is refused rather than installed.
	// ------------------------------------------------------------------
	void aManifestTileTheAuthoredTilesetNeverDefinesIsRefused(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "undefined-tile-drift",
			{ "SectorAtlas" }, "SectorAtlas", [](YAML::Node regions)
			{
				auto added = YAML::Node(YAML::NodeType::Map);
				added["name"] = "tile-nobody-authored";
				added["x"] = "0";
				added["y"] = "0";
				added["width"] = "16";
				added["height"] = "16";
				regions.push_back(added);
			} };
		auto const set = staged.loadSector("SectorAtlas");

		pf::render::AtlasInstaller installer;
		// Driven through the slot install the application runs, not through
		// the generic artwork install: since #1133 the Sector pairing happens
		// in `buildSectorTileset`, and a refusal that only the generic path
		// can produce would be reporting on a path nothing takes.
		std::string refusal;
		installer.installSectorSlot(staged.slotName("SectorAtlas"), set,
			refusal);
		require(!refusal.empty(), "The manifest gained a tile its authored "
			"tileset never defines and the install accepted it, so a tile with no "
			"declared visual extent would have been installed");
		require(refusal.find("tile-nobody-authored") != std::string::npos,
			"The refusal does not name the undefined tile: " + refusal);
		require(refusal.find("never defines") != std::string::npos, "The refusal "
			"does not say the authored tileset never defines it: " + refusal);

		// And the refusal reaches the slot the application would have drawn,
		// rather than only being visible to whoever called the helper. A
		// refusal nobody reports is a refusal that still renders.
		pf::render::ViewportAtlasSlots slots;
		slots.sectorName = staged.slotName("SectorAtlas");
		slots.sector = set;
		pf::render::AtlasInstaller{}.installAll(slots,
			/*objectsAreMandatory=*/ false);
		require(!slots.sectorDiagnostic.empty(), "installAll left the "
			"Sector slot's diagnostic empty over an atlas the install refused, so "
			"the application would draw the bad atlas and report nothing");
		require(slots.sectorDiagnostic.find("tile-nobody-authored")
			!= std::string::npos, "The Sector diagnostic does not carry the "
			"refusal: " + slots.sectorDiagnostic);
		require(!hasSectorTileSurface(drawingSectorSheet(), "room"), "The refused Sector atlas still "
			"installed its other surfaces, so the refusal did not stop the install");
	}

	// The four viewport atlases a new World defaults to, named once so every
	// check that installs the quadruple installs the same four. Since the
	// #1013 terminus dropped the `New` suffix these are the canonical names,
	// and they are the sheets sized for the 128x320 World cell.
	std::vector<std::string> const kViewportAtlases{ "SectorAtlas",
		"ObjectAtlas", "AgentAtlas", "FurnitureAtlas" };

	// ------------------------------------------------------------------
	// AC: the other direction of the same drift. The four viewport atlases
	// are generated from their tilesets, so their region lists and their
	// tilesets' tile lists are supposed to be the same list. A tileset that
	// grows a tile the manifest never got is an authored tile nothing
	// draws, and an atlas the manifest trimmed is a tile the renderer will
	// look up and not find.
	// ------------------------------------------------------------------
	void everyViewportAtlasMatchesItsTilesetNameForName(
		smoke::Context const& context)
	{
		auto const manifest = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		auto const entries = manifestEntries(manifest);
		auto const pairings = tileset_pairing::shippedPairings(context);

		std::vector<std::string> atlases;
		for (auto const& name : kViewportAtlases)
			if (pairings.count(name)) atlases.push_back(name);
		require(atlases.size() >= 4, "The shipped manifest pairs only "
			+ std::to_string(atlases.size()) + " of the four viewport atlases with "
			"a tileset resource; the bundle ships four, so there is too little "
			"here to pair");

		for (auto const& name : atlases)
		{
			require(entries.count(name), "The manifest pairs " + name
				+ " with a tileset but registers no such `ImageSet`, so "
				"nothing will ever load the pixels this pairing points at");
			auto const authored = authoredTilesetTiles(context, pairings.at(name));
			auto const& declared = entries.at(name).regions;
			// The example tile is read out of the vector before `require` is
			// called, not inside its argument list: building the message
			// inline would evaluate `front()` on an empty vector on the
			// passing path, which is a crash rather than a pass.
			std::vector<std::string> onlyAuthored;
			for (auto const& [tile, artwork] : authored)
				if (!declared.count(tile)) onlyAuthored.push_back(tile);
			std::string authoredExample;
			if (!onlyAuthored.empty())
				authoredExample = " - starting with '" + onlyAuthored.front() + "'";
			require(onlyAuthored.empty(), name + "'s authored tileset authors "
				+ std::to_string(onlyAuthored.size()) + " tile(s) the manifest's "
				"`ImageSet` never declares" + authoredExample
				+ ". The generated manifest is behind the tileset: regenerate it, "
				"or the tile is artwork nothing will ever draw.");
			std::vector<std::string> onlyDeclared;
			for (auto const& [tile, region] : declared)
				if (!authored.count(tile)) onlyDeclared.push_back(tile);
			std::string declaredExample;
			if (!onlyDeclared.empty())
				declaredExample = " - starting with '" + onlyDeclared.front() + "'";
			require(onlyDeclared.empty(), name + "'s `ImageSet` declares "
				+ std::to_string(onlyDeclared.size()) + " tile(s) its authored "
				"tileset never defines" + declaredExample
				+ "'. The install refuses this outright; regenerate the manifest "
				"from the tileset.");
		}
	}

	// Loads the four viewport atlases into the slots each is named for, without
	// installing anything. A check that wants to drive the install itself -
	// and read the installer's counts afterwards - starts here (#1035).
	//
	// Every slot is loaded as the tileset resource it names, not as the sheet
	// the tileset is cut from (#1133, #1134). That is the shape the install
	// asks for, and it is the shape the application's own take-up produces,
	// so a check that handed in a bare `ImageSet` here would be installing
	// something no real World ever installs.
	pf::render::ViewportAtlasSlots loadViewportAtlasQuadruple(
		StagedAtlasDirectory& staged)
	{
		pf::render::ViewportAtlasSlots slots;
		slots.sectorName = staged.slotName("SectorAtlas");
		slots.sector = staged.loadSector("SectorAtlas");
		slots.objectName = staged.slotName("ObjectAtlas");
		slots.objects = staged.loadObject("ObjectAtlas");
		slots.agentName = staged.slotName("AgentAtlas");
		slots.agent = staged.loadObject("AgentAtlas");
		slots.furnitureName = staged.slotName("FurnitureAtlas");
		slots.furniture = staged.loadObject("FurnitureAtlas");
		return slots;
	}

	// Installs the four viewport atlases through the render stack's own pass and
	// hands back the slots so a check can read what landed.
	pf::render::ViewportAtlasSlots installViewportAtlasQuadruple(
		StagedAtlasDirectory& staged)
	{
		auto slots = loadViewportAtlasQuadruple(staged);
		pf::render::AtlasInstaller{}.installAll(slots,
			/*objectsAreMandatory=*/ true);
		return slots;
	}

	// ------------------------------------------------------------------
	// AC (#1026, #1022): the four slots - the Objects slot included - are
	// filled by the one pass the application runs, and what lands in each
	// is the atlas that slot was named for.
	// ------------------------------------------------------------------
	void theFourSlotsInstallThroughTheRenderStacksPass(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		auto const manifest = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		auto const entries = manifestEntries(manifest);
		StagedAtlasDirectory staged{ context, "new-quadruple", kViewportAtlases };
		auto const slots = installViewportAtlasQuadruple(staged);

		require(slots.sectorDiagnostic.empty(), "The Sector slot refused its "
			"shipped atlas: " + slots.sectorDiagnostic);
		require(slots.objectDiagnostic.empty(), "The Objects slot refused its "
			"shipped atlas: " + slots.objectDiagnostic);
		require(slots.agentDiagnostic.empty(), "The Agent slot refused its "
			"shipped atlas: " + slots.agentDiagnostic);
		require(slots.furnitureDiagnostic.empty(), "The Furniture slot refused "
			"its shipped atlas: " + slots.furnitureDiagnostic);

		// The Sector slot: the family came through with the artwork, and every
		// surface the new sheet authors resolves.
		require(sectorTilesetIsNewFamily(drawingSectorSheet()), "The installed Sector atlas did not "
			"come up as the New family, so the Shuttle and Staircase would fall "
			"back to borrowed art (#1027)");
		// Every tile the SectorAtlas manifest declares is installed, and each
		// lands on the side of the renderer's split the authored file put it
		// on. A doorframe is a tile of this atlas but not a Sector surface,
		// and the query that answers "is this a Sector surface" is asked
		// about every name this loop could reach - so a frame that arrived in
		// the surfaces map would answer it wrongly, and the borrow rule and
		// the swatch strip would start treating a frame as a wall (#1054).
		auto const authoredSector = AuthoredSectorTileset::load(
			context.fixture("resources/textures/sectors-new.tileset.yaml"));
		std::size_t framesInstalled{};
		for (auto const& [tile, region] : entries.at("SectorAtlas").regions)
		{
			if (authoredSector.overlayNames.count(tile) == 0)
			{
				require(hasSectorTileSurface(drawingSectorSheet(), tile), "The installed Sector atlas "
					"has no '" + tile + "' surface, though SectorAtlas declares "
					"it at " + regionsText(region));
				continue;
			}
			require(hasSectorTileOverlay(drawingSectorSheet(), tile), "The installed Sector atlas has "
				"no '" + tile + "' doorframe, though SectorAtlas declares it at "
				+ regionsText(region));
			require(!hasSectorTileSurface(drawingSectorSheet(), tile), "The installed Sector atlas "
				"answers 'is this a Sector surface' yes for the doorframe tile "
				+ tile + "; a frame is not a surface a Sector is authored with");
			++framesInstalled;
		}
		require(framesInstalled == authoredSector.overlayNames.size(),
			std::to_string(framesInstalled) + " doorframes were installed from a "
			"manifest that declares none of them, while the authored set holds "
			+ std::to_string(authoredSector.overlayNames.size()));

		// The Objects slot, read back through the renderer's own surface: the
		// installed artwork per tile is the manifest's region under the
		// authored semantics. This is the slot #1026 left unselected, so it is
		// the one whose wiring matters most here.
		auto const authoredObjects = authoredTilesetTiles(context,
			tileset_pairing::requirePairing(context, "ObjectAtlas"));
		std::size_t objectsReadBack{};
		for (auto const& [tile, region] : entries.at("ObjectAtlas").regions)
		{
			auto const artwork = objectTileArtwork(tile);
			require(artwork.has_value(), "The Objects slot holds no artwork for '"
				+ tile + "', which ObjectAtlas declares, so the Objects slot is "
				"not being filled by the install pass");
			require(artwork->region.x == region.x && artwork->region.y == region.y
				&& artwork->region.width == region.width
				&& artwork->region.height == region.height, "The Objects slot "
				"holds '" + tile + "' at " + regionsText(artwork->region)
				+ " but ObjectAtlas declares " + regionsText(region));
			auto const author = authoredObjects.at(tile);
			require(artwork->offset.x == author.offset.x
				&& artwork->offset.y == author.offset.y
				&& artwork->drawnSize.x == author.drawnSize.x
				&& artwork->drawnSize.y == author.drawnSize.y, "The Objects slot "
				"holds '" + tile + "' with render semantics that are not the "
				"ones objects-new.tileset.yaml authors");
			++objectsReadBack;
		}
		// The read-back covers the whole authored set rather than merely
		// some of it: a slot filled with part of the sheet draws part of the
		// World and magenta for the rest. Counted against the tileset rather
		// than a remembered number, so the bound follows the sheet instead
		// of being left behind when one tile is dropped from it (#1031).
		require(objectsReadBack == authoredObjects.size(),
			std::to_string(objectsReadBack) + " Objects tiles were read back "
			"through the renderer's surface, but objects-new.tileset.yaml authors "
			+ std::to_string(authoredObjects.size()));

		// The Agent and Furniture slots, read back the same way.
		for (auto const& [tile, region] : entries.at("AgentAtlas").regions)
		{
			auto const size = agentSpriteSize(tile.c_str());
			require(size.has_value(), "The Agent slot resolves no '" + tile
				+ "' that AgentAtlas declares");
			require(int(size->x) == region.width && int(size->y) == region.height,
				"The Agent slot resolves '" + tile + "' to " + std::to_string(
					int(size->x)) + "x" + std::to_string(int(size->y))
				+ " but AgentAtlas declares " + regionsText(region));
		}
		for (auto const& [tile, region] : entries.at("FurnitureAtlas").regions)
		{
			auto const size = furnitureSpriteSize(tile.c_str());
			require(size.has_value(), "The Furniture slot resolves no '" + tile
				+ "' that FurnitureAtlas declares");
			require(int(size->x) == region.width && int(size->y) == region.height,
				"The Furniture slot resolves '" + tile + "' to " + std::to_string(
					int(size->x)) + "x" + std::to_string(int(size->y))
				+ " but FurnitureAtlas declares " + regionsText(region));
		}
	}

	// ------------------------------------------------------------------
	// A slot with nothing behind it is reported and left empty, not left
	// holding whatever was installed before it.
	// ------------------------------------------------------------------
	void aMissingAtlasLeavesItsSlotEmptyAndReported(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "empty-slots",
			{ "ObjectAtlas" } };
		pf::render::ViewportAtlasSlots slots;
		slots.objectName = staged.slotName("ObjectAtlas");
		slots.objects = staged.loadObject("ObjectAtlas");
		// The other three slots name tilesets but carry no loaded resource,
		// which is what a failed `requireObjectTileset` or
		// `requireSectorTileset` leaves behind.
		slots.sectorName = "SectorAtlasTiles";
		slots.agentName = "AgentAtlasTiles";
		slots.furnitureName = "FurnitureAtlasTiles";
		pf::render::AtlasInstaller{}.installAll(slots,
			/*objectsAreMandatory=*/ false);

		// All four slots report the same way now that all four name a tileset:
		// the slot says what it was holding was not the tileset it needed, and
		// draws nothing (#1133, #1134). Before the three object-shaped slots
		// moved, only the Sector slot had this shape and the other three said
		// "not an installed ImageSet", which was true of a state no World
		// reaches any more.
		require(slots.sectorDiagnostic.find("not a `SectorTileset` resource")
			!= std::string::npos, "An empty Sector slot reported: '"
			+ slots.sectorDiagnostic + "'");
		require(slots.agentDiagnostic.find("not an `ObjectTileset` resource")
			!= std::string::npos, "An empty Agent slot reported: '"
			+ slots.agentDiagnostic + "'");
		require(slots.furnitureDiagnostic.find("not an `ObjectTileset` resource")
			!= std::string::npos, "An empty Furniture slot reported: '"
			+ slots.furnitureDiagnostic + "'");
		require(!hasSectorTileSurface(drawingSectorSheet(), "room"), "An empty Sector slot still "
			"resolves a surface, so a failed load would draw stale art");
		require(!agentSpriteSize("human-standing").has_value(), "An empty Agent "
			"slot still resolves a sprite");
		require(!furnitureSpriteSize("chair-L0").has_value(), "An empty Furniture "
			"slot still resolves a sprite");
		// The slot that did load is unaffected by its three empty neighbours.
		require(objectTileArtwork("door-L0").has_value(), "The Objects slot lost its "
			"artwork because a neighbouring slot was empty");
	}

	// ------------------------------------------------------------------
	// A mandatory Objects install refuses outright. The Objects slot is the
	// one whose failure cannot be drawn past, because the object renderer
	// draws Doors, Windows, Lifts and Shuttles at the extents the atlas
	// declares (#1022).
	// ------------------------------------------------------------------
	void aBadObjectsAtlasRefusesAMandatoryInstall(smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "mandatory-objects-drift",
			{ "ObjectAtlas" }, "ObjectAtlas", [](YAML::Node regions)
			{
				// The Door tile taken out of the manifest entirely. The Objects
				// slot draws its Doors, Windows, Lifts and Shuttles at the
				// extents the atlas declares, so a set missing the Door cannot
				// carry the geometry and a mandatory install has to refuse.
				for (std::size_t index = 0; index < regions.size(); ++index)
				{
					if (regions[index]["name"].as<std::string>() != "door-L0") continue;
					regions.remove(index);
					break;
				}
			} };

		pf::render::ViewportAtlasSlots slots;
		slots.objectName = staged.slotName("ObjectAtlas");
		slots.objects = staged.loadObject("ObjectAtlas");
		bool threw{ false };
		std::string message;
		try
		{
			pf::render::AtlasInstaller{}.installAll(slots,
				/*objectsAreMandatory=*/ true);
		}
		catch (std::exception const& error) { threw = true; message = error.what(); }
		require(threw, "A mandatory Objects install accepted an atlas that cannot "
			"carry the object geometry, so start-up would draw a Door's artwork "
			"outside the Door's collision");
		require(message.find("door-L0") != std::string::npos, "The mandatory refusal "
			"does not name the missing Door leaf tile: " + message);
		require(!slots.objectDiagnostic.empty(), "The mandatory refusal left the "
			"Objects diagnostic empty");
		require(!objectTileArtwork("door-L0").has_value(), "The refused Objects "
			"atlas was installed anyway, so the contract reported without "
			"stopping the draw");
	}

	// ------------------------------------------------------------------
	// One snapshot of everything the four viewport slots hold, as lines.
	//
	// The four installed tilesets are process globals with per-tile read
	// surfaces and no accessor that hands the whole set back, so the
	// snapshot is taken through the same surfaces the renderer draws with:
	// `objectTileArtwork` for the Objects slot, the sprite-size lookups for
	// the Agent and Furniture slots, and the drawn Sector sheet's own maps.
	// Two snapshots that agree line for line had the same artwork installed;
	// two that differ had different artwork, and the first line that differs
	// says where.
	// ------------------------------------------------------------------
	std::vector<std::string> captureInstalledQuadruple(
		std::map<std::string, ManifestEntry> const& entries)
	{
		std::vector<std::string> lines;
		auto const writeArtwork = [&lines](std::string const& key,
			TileArtwork const& artwork)
		{
			lines.push_back(key + " " + regionsText(artwork.region)
				+ " offset " + std::to_string(artwork.offset.x) + ","
				+ std::to_string(artwork.offset.y) + " drawn "
				+ std::to_string(artwork.drawnSize.x) + ","
				+ std::to_string(artwork.drawnSize.y));
		};
		for (auto const& entry : entries.at("ObjectAtlas").regions)
		{
			auto const artwork = objectTileArtwork(entry.first);
			if (artwork) writeArtwork("objects/" + entry.first, *artwork);
			else lines.push_back("objects/" + entry.first + " <absent>");
		}
		for (auto const& entry : entries.at("AgentAtlas").regions)
		{
			auto const size = agentSpriteSize(entry.first.c_str());
			lines.push_back("agent/" + entry.first + " " + (size
				? std::to_string(int(size->x)) + "x"
					+ std::to_string(int(size->y))
				: std::string{ "<absent>" }));
		}
		for (auto const& entry : entries.at("FurnitureAtlas").regions)
		{
			auto const size = furnitureSpriteSize(entry.first.c_str());
			lines.push_back("furniture/" + entry.first + " " + (size
				? std::to_string(int(size->x)) + "x"
					+ std::to_string(int(size->y))
				: std::string{ "<absent>" }));
		}
		auto const* sheet = drawingSectorSheet();
		if (sheet == nullptr)
		{
			lines.push_back("sector <absent>");
			return lines;
		}
		lines.push_back("sector size " + std::to_string(sheet->tileset.width)
			+ "x" + std::to_string(sheet->tileset.height));
		for (auto const& [name, region] : sheet->tileset.surfaces)
			lines.push_back("sector/surface/" + name + " " + regionsText(region));
		for (auto const& [name, region] : sheet->tileset.boundaries)
			lines.push_back("sector/boundary/" + name + " " + regionsText(region));
		for (auto const& [name, region] : sheet->tileset.overlays)
			lines.push_back("sector/overlay/" + name + " " + regionsText(region));
		for (auto const& [name, count] : sheet->tileset.variantCounts)
			lines.push_back("sector/variants/" + name + " " + std::to_string(count));
		for (auto const& [name, artwork] : sheet->tileset.tiles)
			writeArtwork("sector/tile/" + name, artwork);
		return lines;
	}

	// The first snapshot line that reports a hole, for the message that has
	// to say which tile was missing rather than that one was.
	std::string firstAbsentLine(std::vector<std::string> const& lines)
	{
		for (auto const& line : lines)
			if (line.find("<absent>") != std::string::npos) return line;
		return {};
	}

	// Defined further down with the other source-reading helpers (#1137).
	std::string functionBody(std::string const& source,
		std::string const& signature);

	// ------------------------------------------------------------------
	// AC (#1140): the install performs no file reads.
	//
	// Three checks used to count the install's reads - side-table parses and
	// authored tileset loads - and a count only ever says as much as the
	// things it counts. #1140 deletes the atlas pairing table and the read
	// counters with it, and what is left to pin is the claim those counters
	// were circling: the install opens no file at all. That is a stronger
	// thing to say, and it is said here twice over, because each half on its
	// own leaves a gap the other one closes.
	//
	// The outside half is a deletion. Every resource the four slots need is
	// loaded while the staged bundle is still on disk - the `Image` decoded
	// into pixels, the tileset's `Content` `TextFile` read into its parsed
	// tileset, both held in memory by the resource manager. Then the staged
	// directory is removed from underneath those loaded resources and the
	// whole install runs again: the four-slot pass, then one selection into
	// each of the two slot shapes. If any of those installs opened a file it
	// would now be opening a file that is not there, and it would throw or
	// refuse. It does neither, and what it puts up is what the first pass put
	// up. An install that reads nothing cannot tell a bundle present from a
	// bundle gone, and that is exactly the property worth having.
	//
	// The inside half reads the install's own source. The deletion half
	// proves the paths it walked; it says nothing about a path it did not
	// walk, and a `LoadFile()` sitting unreachable in some corner of the
	// install would stay invisible to every runtime assertion ever written.
	// So each install entry point is read for the tokens that open a file -
	// the YAML loader, the stream types, the C open call - and none of them
	// may appear. Together the two halves say what neither says alone:
	// nothing in the install opens a file, and there was nothing there for it
	// to open anyway.
	// ------------------------------------------------------------------
	void theInstallReadsNoFiles(smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		// The four viewport sheets, plus the two themed sheets the selections
		// below switch to. They are different files, so a read of a sheet that
		// was not selected cannot hide behind a read of one that was.
		StagedAtlasDirectory staged{ context, "no-file-reads",
			{ "SectorAtlas", "ObjectAtlas", "AgentAtlas", "FurnitureAtlas",
				"StationAtlas", "StationFurnitureAtlas" } };
		auto const entries = manifestEntries(YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string()));

		// The two themed tilesets are grabbed before the deletion. A selection
		// in the running game hands the installer resources the manager has
		// already created and loaded, and that is the shape kept here: holding
		// the pointers is what lets the same selection be made after the
		// bundle is gone without asking the manager to read anything again.
		auto const stationFurniture = staged.loadObject("StationFurnitureAtlas");
		auto const stationSector = staged.loadSector("StationAtlas");

		auto slots = loadViewportAtlasQuadruple(staged);
		pf::render::AtlasInstaller installer;
		installer.installAll(slots, /*objectsAreMandatory=*/ true);
		require(slots.sectorDiagnostic.empty() && slots.objectDiagnostic.empty()
			&& slots.agentDiagnostic.empty() && slots.furnitureDiagnostic.empty(),
			"The starting four-slot install refused a shipped atlas: "
			+ slots.sectorDiagnostic + " / " + slots.objectDiagnostic + " / "
			+ slots.agentDiagnostic + " / " + slots.furnitureDiagnostic);

		// What the first pass put up, read back before anything is deleted so
		// the passes after it have something exact to be compared against.
		auto const baseline = captureInstalledQuadruple(entries);
		require(firstAbsentLine(baseline).empty(), "The starting install left a "
			"hole in the quadruple, so the comparison after the deletion would "
			"be comparing a hole with a hole: " + firstAbsentLine(baseline));

		// One selection into each of the two slot shapes, made while the
		// bundle is still there.
		std::string agentDiagnostic;
		installer.installObjectSlot(staged.slotName("StationFurnitureAtlas"),
			stationFurniture, setAgentTileset, agentDiagnostic,
			/*mandatory=*/ false, /*enforceObjectContract=*/ false);
		require(agentDiagnostic.empty(), "Switching the Agent slot to the themed "
			"StationFurnitureAtlas was refused: " + agentDiagnostic);
		std::string sectorDiagnostic;
		installer.installSectorSlot(staged.slotName("StationAtlas"),
			stationSector, sectorDiagnostic);
		require(sectorDiagnostic.empty(), "Switching the Sector slot to the "
			"themed StationAtlas was refused: " + sectorDiagnostic);
		auto const selected = captureInstalledQuadruple(entries);
		require(selected != baseline, "The two selections left the installed "
			"quadruple exactly as it was, so the comparison after the deletion "
			"would be proving that nothing changed when nothing had changed");

		// The bundle goes away. The resources stay loaded - that is the whole
		// point. The install is handed what the manager already read, and has
		// no reason left to go back to disk for anything.
		std::error_code ec;
		auto const removed = std::filesystem::remove_all(staged.directory(), ec);
		require(!ec, "Could not delete the staged bundle at "
			+ staged.directory().string() + ": " + ec.message());
		require(removed > 0, "Deleting the staged bundle at "
			+ staged.directory().string() + " removed nothing, so there was no "
			"bundle to delete and the install below had files to read");
		require(!std::filesystem::exists(staged.directory()), "The staged bundle "
			"is still on disk after the delete, so the install below still had "
			"files to read and this check proved nothing");

		// The four-slot pass again, over a bundle that no longer exists.
		installer.installAll(slots, /*objectsAreMandatory=*/ true);
		require(slots.sectorDiagnostic.empty() && slots.objectDiagnostic.empty()
			&& slots.agentDiagnostic.empty() && slots.furnitureDiagnostic.empty(),
			"Re-running the four-slot install with the staged bundle deleted "
			"refused: " + slots.sectorDiagnostic + " / " + slots.objectDiagnostic
			+ " / " + slots.agentDiagnostic + " / " + slots.furnitureDiagnostic
			+ ". An install that reads no file could not have told the bundle "
			"was gone.");
		require(captureInstalledQuadruple(entries) == baseline,
			"The four-slot install over a deleted bundle put up different "
			"artwork than the same install over the bundle that was still there, "
			"so it went and read something the second time instead of pairing "
			"what it was handed.");

		// And both selections again, same shape, same result.
		installer.installObjectSlot(staged.slotName("StationFurnitureAtlas"),
			stationFurniture, setAgentTileset, agentDiagnostic,
			/*mandatory=*/ false, /*enforceObjectContract=*/ false);
		require(agentDiagnostic.empty(), "Re-selecting the Agent slot with the "
			"bundle deleted was refused: " + agentDiagnostic);
		installer.installSectorSlot(staged.slotName("StationAtlas"),
			stationSector, sectorDiagnostic);
		require(sectorDiagnostic.empty(), "Re-selecting the Sector slot with the "
			"bundle deleted was refused: " + sectorDiagnostic);
		require(captureInstalledQuadruple(entries) == selected,
			"Re-running both selections over a deleted bundle changed the "
			"installed artwork, so a selection reads from disk rather than from "
			"the resources it was handed.");

		// The inside half: the install's own source, read for the tokens that
		// open a file. The deletion half proved the paths this check walked;
		// this proves there is no other path that opens something.
		std::ifstream input(context.fixture("pf-render/src/AtlasInstall.cpp"));
		require(bool(input), "Could not read the install path's source");
		auto const source = std::string { std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>() };
		require(source.find("#include <yaml-cpp/yaml.h>") == std::string::npos,
			"pf-render/src/AtlasInstall.cpp still includes the YAML loader, so "
			"there is a file it can open from somewhere in here (#1140).");
		for (auto const& entry : std::vector<std::string>{
			"void AtlasInstaller::installAll(",
			"void AtlasInstaller::installObjectSlot(",
			"void AtlasInstaller::installSectorSlot(",
			"void AtlasInstaller::installSectorSheet(",
			"void AtlasInstaller::installEmptySectorSheet(",
			"ObjectTileset AtlasInstaller::buildObjectTileset(",
			"SectorTileset AtlasInstaller::buildSectorTileset(" })
		{
			auto const body = functionBody(source, entry);
			for (auto const* token : { "LoadFile", "ifstream", "ofstream",
				"fstream", "fopen", "istreambuf_iterator", "YAML::" })
				require(body.find(token) == std::string::npos, "The install entry "
					"point `" + std::string{ entry } + ")` contains `" + token
					+ "`, which opens a file. The install reads nothing from "
					"disk: every authored tileset it pairs was read on the way "
					"in, into the resource the slot names (#1140). Body: "
					+ body);
		}
	}

	// ------------------------------------------------------------------
	// The shipped bundle, paired through the install path.
	// ------------------------------------------------------------------

	std::filesystem::path bundledResourceDirectory(
		smoke::Context const& context)
	{
		return context.fixture("resources/test-worlds/human.agent.lua").parent_path();
	}

	std::string declaredTypeId(std::string const& source,
		std::filesystem::path const& path)
	{
		auto const key = std::string{ "type_id" };
		auto const at = source.find(key);
		require(at != std::string::npos, "The bundled Agent type "
			+ path.filename().string() + " declares no type_id");
		auto const first = source.find('"', at + key.size());
		auto const last = first == std::string::npos
			? std::string::npos : source.find('"', first + 1);
		require(first != std::string::npos && last != std::string::npos,
			"The bundled Agent type " + path.filename().string()
			+ " has an unterminated type_id");
		return source.substr(first + 1, last - first - 1);
	}

	// Attaches one shipped Agent type, or accepts the registration the World
	// already carries - the bundled Human is registered by every World's own
	// constructor from the embed generated from that same resource. Accepting
	// an existing registration is only honest when it names the bundled file,
	// which the second half of this insists on.
	void attachShippedType(core::World& world, std::string const& resourceName,
		std::string const& typeId, std::string const& source)
	{
		if (world.hasAgentType(typeId))
		{
			auto const registered = world.agentTypeResourceName(typeId);
			require(registered == resourceName, "The World already registers the "
				"shipped " + typeId + " Agent type under '" + registered
				+ "' rather than the bundled '" + resourceName + "', so the "
				"pairing would be asserted against a different source");
			return;
		}
		std::string diagnostic;
		bool const attached = world.attachAgentType(resourceName, source,
			&diagnostic);
		require(attached, "Could not attach the shipped " + typeId
			+ " Agent type: " + diagnostic);
	}

	// ------------------------------------------------------------------
	// AC (#1028): every shipped Agent type's declared Pose tiles resolve in
	// the installed viewport Agent atlas. The tiles come off the shipped
	// types' own frozen baselines, and the atlas they resolve against is the
	// one the install path put in the Agent slot - not a tileset loaded
	// beside it.
	// ------------------------------------------------------------------
	void everyShippedAgentPoseTileResolvesInTheInstalledAgentAtlas(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "shipped-agent-tiles", kViewportAtlases };
		installViewportAtlasQuadruple(staged);
		require(agentSpriteSize("android-standing").has_value(), "The installed "
			"Agent atlas resolves no `android-standing`, so the pairing below "
			"would be asserting against an empty slot");

		auto world = std::make_shared<core::World>("Shipped Agent tiles", 8, 2);
		world->addRoom("Room", 0, 0, 0, 8, 1);
		world->finishBuild();
		world->pauseSimulation();

		auto const suffix = std::string{ ".agent.lua" };
		std::size_t types{};
		std::size_t tiles{};
		for (auto const& entry : std::filesystem::directory_iterator(
				bundledResourceDirectory(context)))
		{
			if (!entry.is_regular_file()) continue;
			auto const resourceName = entry.path().filename().string();
			if (resourceName.size() <= suffix.size()
				|| resourceName.compare(resourceName.size() - suffix.size(),
					suffix.size(), suffix) != 0)
				continue;
			auto const source = readFile(entry.path());
			auto const typeId = declaredTypeId(source, entry.path());
			attachShippedType(*world, resourceName, typeId, source);
			auto const baseline = world->registeredAgentTypeBaseline(typeId,
				world->agentTypeResourceName(typeId));
			require(baseline.has_value(), "The shipped " + typeId
				+ " Agent type has no registered physical baseline, so its Pose "
				"tiles cannot be read off it");
			require(!baseline->poses.empty(), "The shipped " + typeId
				+ " Agent type declares no Poses, so it can never be drawn");
			for (auto const& [pose, definition] : baseline->poses)
			{
				auto const who = "The shipped " + typeId + " Agent type's "
					+ std::string{ core::poseName(pose) } + " Pose names '";
				require(!definition.imageTile.empty(), who + "' declares no image "
					"tile, which no atlas can resolve");
				require(agentSpriteSize(definition.imageTile.c_str()).has_value(), who
					+ definition.imageTile + "', which the installed Agent atlas "
					"does not carry, so every Agent of that type draws the "
					"missing-tile magenta. Repoint the Pose onto a tile the "
					"installed atlas authors.");
				++tiles;
			}
			++types;
		}
		require(types >= 4, "Only " + std::to_string(types) + " bundled "
			"`.agent.lua` Agent types were found in "
			+ bundledResourceDirectory(context).string() + "; the bundle ships "
			"Human, Android, Cleaning Bot and Remote operator, so the pairing is "
			"being asserted against less than the whole bundle");
		require(tiles >= 12, "Only " + std::to_string(tiles) + " shipped Pose "
			"tiles were paired against the installed Agent atlas; the four "
			"shipped Agent types declare twelve between them, so the sweep is "
			"stopping short of the bundle");
	}

	// Which shipped Furniture footprints the Furniture sheet holds back, and why.
	// A gap nobody has to justify is where a magenta rectangle goes to stay
	// unnoticed, so the reason is part of the record rather than a bare name.
	// The same record the Furniture role-vocabulary checks read; honouring it
	// here is what keeps this sweep honest about the one piece the sheet
	// cannot serve (#1029).
	std::map<std::string, std::string> uncoveredFurnitureFootprints(
		smoke::Context const& context)
	{
		auto const pairing = tileset_pairing::requirePairing(context, "FurnitureAtlas");
		auto const root = YAML::LoadFile(
			context.fixture(pairing.fixture()).string());
		std::map<std::string, std::string> uncovered;
		auto const node = root["uncovered_footprints"];
		if (!node) return uncovered;
		require(node.IsMap(), "`uncovered_footprints` in " + pairing.location
			+ " must be a map of `<catalogue>:<piece>` to the reason this sheet "
			"cannot carry it");
		for (auto const& entry : node)
		{
			auto const key = entry.first.as<std::string>();
			auto const reason = entry.second.IsScalar()
				? entry.second.as<std::string>() : std::string{};
			require(!reason.empty(), "`uncovered_footprints` records '" + key
				+ "' with no reason; every recorded gap has to say why the sheet "
				"cannot carry the piece");
			uncovered.emplace(key, reason);
		}
		return uncovered;
	}

	// ------------------------------------------------------------------
	// AC (#1029): every shipped Furniture catalogue's tile images resolve
	// in the installed Furniture atlas.
	// ------------------------------------------------------------------
	void everyShippedFurnitureTileResolvesInTheInstalledFurnitureAtlas(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "shipped-furniture-tiles",
			kViewportAtlases };
		installViewportAtlasQuadruple(staged);
		require(furnitureSpriteSize("chair-L0").has_value(), "The installed "
			"Furniture atlas resolves no `chair-L0`, so the pairing below would "
			"be asserting against an empty slot");

		auto const directory = context.fixture(
			"resources/test-worlds/furniture.furniture.lua").parent_path();
		auto const suffix = std::string{ ".furniture.lua" };
		auto const uncovered = uncoveredFurnitureFootprints(context);
		std::size_t catalogues{};
		std::size_t tiles{};
		std::size_t gaps{};
		for (auto const& entry : std::filesystem::directory_iterator(directory))
		{
			if (!entry.is_regular_file()) continue;
			auto const resourceName = entry.path().filename().string();
			if (resourceName.size() <= suffix.size()
				|| resourceName.compare(resourceName.size() - suffix.size(),
					suffix.size(), suffix) != 0)
				continue;
			auto const catalogue = core::FurnitureCatalogue::readFile(entry.path());
			require(catalogue != nullptr, "Could not read the shipped Furniture "
				"catalogue " + resourceName);
			std::size_t inThisOne{};
			for (auto const& [key, definition] : catalogue->definitions())
			{
				auto const footprint = resourceName + ":" + key;
				if (uncovered.count(footprint))
				{
					++gaps;
					continue;
				}
				for (auto const& tile : definition.tiles)
				{
					require(furnitureSpriteSize(tile.image.c_str()).has_value(), "The "
						"shipped catalogue '" + resourceName + "' names tile '"
						+ tile.image + "' at " + std::to_string(tile.x) + ","
						+ std::to_string(tile.y) + " of its '" + key
						+ "' piece, which the installed Furniture atlas does not "
						"carry, so every placed " + key
						+ " draws the missing-tile magenta.");
					++inThisOne;
				}
			}
			require(inThisOne > 0, "The shipped catalogue '" + resourceName
				+ "' names no tile images at all, so it was skipped");
			catalogues += 1;
			tiles += inThisOne;
		}
		require(catalogues >= 7, "Only " + std::to_string(catalogues)
			+ " bundled `.furniture.lua` catalogues were found in "
			+ directory.string() + "; the bundle ships seven, so the pairing is "
			"being asserted against less than the whole bundle");
		require(tiles >= 10, "Only " + std::to_string(tiles) + " shipped "
			"Furniture tile images were paired against the installed atlas");
		// The recorded gaps are a stated limit, not a silent one: a gap that
		// stops being recorded while the sheet still cannot serve it fails the
		// loop above, and a gap recorded for a piece the sheet now covers is a
		// stale claim this catches.
		require(gaps == uncovered.size(), std::to_string(uncovered.size())
			+ " footprint(s) are recorded as uncovered in the Furniture "
			"tileset but only " + std::to_string(gaps)
			+ " of them are shipped pieces, so a record has gone stale");
	}

	// The middle of the part of a sheet a recorded draw samples, in that
	// sheet's own pixels: the recorded uv multiplied back by the sheet's
	// width and height. In pixels rather than as a fraction, so a check can
	// name the region it expected instead of restating the renderer's
	// half-texel inset against a sheet size it does not own.
	std::pair<float, float> sampledCentre(WorldDrawList const& commands,
		pf::render::InstalledSectorSheet const& sheet)
	{
		float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f;
		int triangles = 0;
		for (auto const& command : commands.commands())
		{
			auto const* triangle = std::get_if<WorldDrawList::Triangle>(&command);
			if (triangle == nullptr
				|| triangle->texture != WorldDrawList::Texture::SectorAtlas)
				continue;
			++triangles;
			for (int corner = 0; corner < 3; ++corner)
			{
				left = std::min(left, triangle->texcoords[corner].x
					* float(sheet.tileset.width));
				right = std::max(right, triangle->texcoords[corner].x
					* float(sheet.tileset.width));
				top = std::min(top, triangle->texcoords[corner].y
					* float(sheet.tileset.height));
				bottom = std::max(bottom, triangle->texcoords[corner].y
					* float(sheet.tileset.height));
			}
		}
		require(triangles == 2, "One World cell drew " + std::to_string(triangles)
			+ " SectorAtlas triangles where the two one framed tile makes, so what "
			"was sampled back is not one tile's");
		return { (left + right) / 2.0f, (top + bottom) / 2.0f };
	}

	// ------------------------------------------------------------------
	// AC (#1087): installed Sector sheets are held keyed by atlas name, on
	// the install side of the renderer, and resolve there with no render
	// context.
	//
	// Two Sector sheets are installed through the same install the
	// application runs, and both stay held afterwards. They are chosen
	// because they disagree about the one fact the renderer reads off a
	// sheet before it draws anything - which artwork family it is - and
	// about where the same tile name sits on the sheet. A registry that kept
	// one installed sheet could answer one of the two names wrongly; only
	// resolving by name gets both right.
	//
	// Nothing below makes a render stack, an OpenGL context or an MPP
	// resource. The install runs against a real resource manager over the
	// shipped manifest, and the registry is read back through the same
	// header the draw path reads it through.
	// ------------------------------------------------------------------
	void installedSectorSheetsAreKeyedByAtlasName(smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		// The default Sector sheet, a version 2 authored set in the New
		// family, and the Station theme, a version 1 set in the Old family.
		// Both ship, both install, and neither is a copy of the other.
		StagedAtlasDirectory staged{ context, "keyed-sector-sheets",
			{ "SectorAtlas", "StationAtlas" } };
		pf::render::AtlasInstaller installer;
		std::string sectorDiagnostic;
		installer.installSectorSlot("SectorAtlasTiles", staged.loadSector("SectorAtlas"),
			sectorDiagnostic);
		require(sectorDiagnostic.empty(), "Installing the shipped SectorAtlas "
			"into the keyed registry was refused: " + sectorDiagnostic);
		std::string stationDiagnostic;
		installer.installSectorSlot("StationAtlasTiles", staged.loadSector("StationAtlas"),
			stationDiagnostic);
		require(stationDiagnostic.empty(), "Installing the shipped StationAtlas "
			"into the keyed registry was refused: " + stationDiagnostic);

		auto& registry = pf::render::sectorSheetRegistry();
		require(registry.size() == 2, "Two Sector sheets were installed and the "
			"registry holds " + std::to_string(registry.size()) + "; the second "
			"install displaced the first instead of keying beside it, which is "
			"what a single installed sheet does (#1087)");
		auto const* sector = registry.find("SectorAtlasTiles");
		auto const* station = registry.find("StationAtlasTiles");
		require(sector != nullptr, "The registry resolves no Sector sheet under "
			"'SectorAtlas' after an install that named it");
		require(station != nullptr, "The registry resolves no Sector sheet under "
			"'StationAtlas' after an install that named it");
		// The identity travels with the sheet: whoever resolves a name is
		// told which sheet it resolved without asking it a second time.
		require(sector->name == "SectorAtlasTiles", "The sheet resolved under "
			"'SectorAtlas' names itself '" + sector->name + "', so the identity a "
			"holder reads back is not the key it was resolved by");
		require(station->name == "StationAtlasTiles", "The sheet resolved under "
			"'StationAtlas' names itself '" + station->name + "'");
		// The two sheets disagree about the family, so one installed sheet
		// could not answer both of these correctly.
		require(sector->tileset.family == SectorTilesetFamily::New, "The sheet "
			"under 'SectorAtlas' is not the New family its version 2 authored "
			"tileset puts it in, so the registry is not holding what was "
			"installed under that name");
		require(station->tileset.family == SectorTilesetFamily::Old, "The sheet "
			"under 'StationAtlas' is not the Old family its version 1 authored "
			"tileset puts it in");
		// And each holds its own pixels: the same tile name sits somewhere
		// else on each sheet, because they are different artwork.
		auto const sectorCorridor = sector->tileset.surfaces.find("corridor");
		auto const stationCorridor = station->tileset.surfaces.find("corridor");
		require(sectorCorridor != sector->tileset.surfaces.end()
			&& stationCorridor != station->tileset.surfaces.end(),
			"'corridor' is missing from one of the two installed Sector sheets, "
			"so the two sheets are not the pair this check needs");
		require(sectorCorridor->second.x != stationCorridor->second.x
			|| sectorCorridor->second.y != stationCorridor->second.y, "The two "
			"installed Sector sheets hold the same 'corridor' region, so nothing "
			"here can tell one sheet's pixels from the other's");
		// A name nothing installed resolves to nothing, rather than to the
		// sheet that happens to be drawn.
		require(registry.find("SectorAtlasAlternate") == nullptr, "The registry "
			"resolved a Sector sheet under a name no install ever used");
	}

	// ------------------------------------------------------------------
	// AC (#1091, kept under ADR 0026): a Sector sheet installed alongside
	// the World's sheet does not take the drawn sheet with it.
	//
	// This is the half the artwork reload depends on and the half a keyed
	// registry makes easy to get wrong: putting a second sheet in has to
	// make that sheet resolvable, and must not decide what the sheet on
	// screen is. Both claims are checked against the same two
	// shipped sheets, because the only version worth having is the one that
	// runs the install the application runs.
	// ------------------------------------------------------------------
	void aSheetInstalledAlongsideNeverTakesTheDrawnSheet(smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "alongside-sector-sheet",
			{ "SectorAtlas", "StationAtlas" } };
		pf::render::AtlasInstaller installer;
		auto& registry = pf::render::sectorSheetRegistry();

		std::string worldDiagnostic;
		installer.installSectorSlot("SectorAtlasTiles", staged.loadSector("SectorAtlas"),
			worldDiagnostic);
		require(worldDiagnostic.empty(), "The World's Sector sheet failed to "
			"install: " + worldDiagnostic);

		std::string alongsideDiagnostic;
		installer.installSectorSheet("StationAtlasTiles", staged.loadSector("StationAtlas"),
			alongsideDiagnostic);
		require(alongsideDiagnostic.empty(), "The alongside Sector sheet was refused: "
			+ alongsideDiagnostic);

		// The second sheet resolves under the name it was asked for, and
		// resolves to what that install put there. That is the whole of what
		// resolution by name (#1090) asks of the registry.
		auto const* alongside = registry.find("StationAtlasTiles");
		require(alongside != nullptr, "A Sector sheet installed without being "
			"resolvable under its own name, so anything asking for it would draw "
			"the World's sheet instead");
		require(alongside->name == "StationAtlasTiles"
				&& alongside->tileset.family == SectorTilesetFamily::Old,
			"The sheet resolved under 'StationAtlas' is not the sheet that install "
			"put there");
		// And the drawn sheet is still the World's. Nothing else can make this
		// claim for itself: a second sheet going in has to leave the drawn sheet
		// exactly where the World's selection put it, which is the one outcome
		// an alongside install must never disturb (#1091, ADR 0026).
		require(registry.drawingName() == "SectorAtlasTiles", "An alongside Sector sheet "
			"took the drawn sheet with it - the registry is drawing '"
			+ registry.drawingName() + "' - which would repaint the World with a "
			"sheet its selection never named");
		require(registry.drawing() == registry.find("SectorAtlasTiles"), "The drawn "
			"sheet is not the World's sheet after a second sheet went in beside "
			"it, so the World's own selection stopped being what is on screen");
	}

	// ------------------------------------------------------------------
	// AC (#1087): the World's selected Sector sheet installs under its own
	// name and is the sheet the draw path uses.
	//
	// The registry holds both sheets the whole time. What moves with each
	// install is which one the draw path reaches, and the family is what
	// makes the two distinguishable from the draw side: the draw path
	// reports the sheet that was installed last while the registry still
	// resolves the other one as itself.
	// ------------------------------------------------------------------
	void theDrawPathDrawsTheSheetInstalledLast(smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "drawn-sector-sheet",
			{ "SectorAtlas", "StationAtlas" } };
		pf::render::AtlasInstaller installer;
		auto& registry = pf::render::sectorSheetRegistry();

		std::string diagnostic;
		installer.installSectorSlot("SectorAtlasTiles", staged.loadSector("SectorAtlas"),
			diagnostic);
		require(diagnostic.empty(), "The starting install of the shipped "
			"SectorAtlas was refused: " + diagnostic);
		require(registry.drawingName() == "SectorAtlasTiles", "The registry is "
			"drawing '" + registry.drawingName() + "' after an install that named "
			"'SectorAtlas'");
		require(registry.drawing() == registry.find("SectorAtlasTiles"), "The sheet "
			"the draw path resolves is not the sheet held under the name it is "
			"drawing, so the draw path is not reading the keyed entry");
		require(sectorTilesetIsNewFamily(drawingSectorSheet()), "The draw path does not report the "
			"New family it just installed, so the installed sheet is not the one "
			"being drawn");

		diagnostic.clear();
		installer.installSectorSlot("StationAtlasTiles", staged.loadSector("StationAtlas"),
			diagnostic);
		require(diagnostic.empty(), "Selecting the shipped StationAtlas was "
			"refused: " + diagnostic);
		require(registry.drawingName() == "StationAtlasTiles", "The draw path still "
			"draws '" + registry.drawingName() + "' after a selection that named "
			"'StationAtlas'");
		require(!sectorTilesetIsNewFamily(drawingSectorSheet()), "The draw path still reports the New "
			"family after the Old-family Station sheet was selected, so the "
			"selection did not move what gets drawn");
		// The sheet that stopped being drawn is still held, and still answers
		// for itself while it is not being drawn.
		auto const* sector = registry.find("SectorAtlasTiles");
		require(sector != nullptr && sector->tileset.family
			== SectorTilesetFamily::New, "The sheet that stopped being drawn "
			"dropped out of the registry or lost its family, so a later resolve of "
			"its name has nothing to resolve to");
		require(registry.size() == 2, "The registry holds "
			+ std::to_string(registry.size()) + " sheets where two were installed");

		// Selecting the first sheet again replaces the entry under its own
		// name and moves the draw path back, with no third sheet behind
		// either key.
		diagnostic.clear();
		installer.installSectorSlot("SectorAtlasTiles", staged.loadSector("SectorAtlas"),
			diagnostic);
		require(diagnostic.empty(), "Selecting the SectorAtlas back was refused: "
			+ diagnostic);
		require(registry.size() == 2, "Selecting a name the registry already "
			"holds grew it to " + std::to_string(registry.size()) + "; a "
			"selection replaces the entry under its own name rather than adding "
			"a second one");
		require(registry.drawingName() == "SectorAtlasTiles", "The draw path draws "
			"'" + registry.drawingName() + "' after the SectorAtlas was selected "
			"back");
		require(sectorTilesetIsNewFamily(drawingSectorSheet()), "The draw path does not report the "
			"New family after the SectorAtlas was selected back");
	}

	// ------------------------------------------------------------------
	// AC (#1088): a Sector draw helper draws the sheet it was handed, not
	// the sheet the install happens to be drawing.
	//
	// Two sheets are installed and one is drawn, exactly as #1087 left it.
	// Pinned here is the other half of the same arrangement: every helper
	// answers off the handle it was given while a different sheet is on the
	// draw path. The family and the variant count answer two different ways
	// of two handles at the one moment - which is the thing a single drawn
	// sheet could never manage - and the pixels a cell samples come from the
	// handed sheet's own region divided by that sheet's own dimensions,
	// which is the one piece of arithmetic a helper cannot get right for
	// two sheets at once if it reads the sheet size from anywhere but its
	// argument.
	// ------------------------------------------------------------------
	void aDrawHelperDrawsTheSheetItIsHanded(smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "handed-sector-sheet",
			{ "SectorAtlas", "StationAtlas" } };
		pf::render::AtlasInstaller installer;
		std::string diagnostic;
		installer.installSectorSlot("SectorAtlasTiles", staged.loadSector("SectorAtlas"),
			diagnostic);
		require(diagnostic.empty(), "Staging the shipped SectorAtlas was "
			"refused: " + diagnostic);
		installer.installSectorSlot("StationAtlasTiles", staged.loadSector("StationAtlas"),
			diagnostic);
		require(diagnostic.empty(), "Staging the shipped StationAtlas was "
			"refused: " + diagnostic);
		// The StationAtlas is what the draw path reaches. Every assertion
		// below is made against the other sheet's handle, so none of them
		// can pass by reading the drawn sheet through the back door.
		auto& registry = pf::render::sectorSheetRegistry();
		require(registry.drawingName() == "StationAtlasTiles", "This check needs the "
			"StationAtlas on the draw path and the SectorAtlas handed in; the "
			"registry is drawing '" + registry.drawingName() + "'");
		auto const* sector = registry.find("SectorAtlasTiles");
		require(sector != nullptr, "The SectorAtlas handle resolved to nothing "
			"after an install that named it");
		require(sector != registry.drawing(), "The handle drawn from here is the "
			"sheet on the draw path, so the two are not distinguishable");
		auto const* drawn = drawingSectorSheet();
		require(drawn != nullptr && drawn->name == "StationAtlasTiles", "The handle "
			"the draw path resolves is not the StationAtlas, so the comparisons "
			"below are not the pair this check is built from");

		// The family answers its argument. Both of these hold at the same
		// moment of two different sheets, which is what a drawn-sheet query
		// could not do.
		require(sectorTilesetIsNewFamily(sector), "The New-family sheet answers "
			"the family question as the Old family when it is handed in as "
			"itself, so the query read the drawn sheet rather than its argument");
		require(!sectorTilesetIsNewFamily(drawn), "The Old-family sheet on the "
			"draw path reports the New family, which is not what it was "
			"installed as");
		// So does the variant count: the New sheet declares three Corridor
		// variants, the Old one declares no families at all.
		require(sectorSurfaceVariantCount(sector, "corridor") == 3,
			"The New-family sheet reports "
			+ std::to_string(sectorSurfaceVariantCount(sector, "corridor"))
			+ " Corridor variants when handed in, so the count came from some "
			"other sheet");
		require(sectorSurfaceVariantCount(drawn, "corridor") == 0,
			"The Old-family sheet reports "
			+ std::to_string(sectorSurfaceVariantCount(drawn, "corridor"))
			+ " Corridor variants, which is more than a set with no declared "
			"families has");

		// The two sheets must disagree about where the same name sits, or the
		// sample read back below says nothing about which sheet it came from.
		auto const& handed = sector->tileset.surfaces.at("corridor");
		auto const& drawnRegion = drawn->tileset.surfaces.at("corridor");
		require(handed.x != drawnRegion.x || handed.y != drawnRegion.y,
			"The two staged sheets hold the same 'corridor' region, so nothing "
			"here can tell one sheet's pixels from the other's");

		// One World cell of `corridor`, drawn from the sheet that is not on
		// the draw path, samples that sheet's own region at that sheet's own
		// dimensions.
		WorldDrawList commands{ WorldDrawList::ClipRectangle{ { 0.0f, 0.0f },
			{ 4096.0f, 4096.0f } } };
		require(drawSectorTileSurface(sector, "corridor", &commands,
				{ 0.0f, 0.0f }, { float(CORE_CELL_WIDTH_PIXELS),
					float(CORE_LEVEL_HEIGHT_PIXELS) }, 1.0f),
			"The per-cell loop refused a tile the sheet it was handed carries");
		auto const centre = sampledCentre(commands, *sector);
		auto const close = [](float a, float b)
		{
			return std::abs(a - b) < 1.0f;
		};
		require(close(centre.first,
				float(handed.x) + float(handed.width) / 2.0f)
				&& close(centre.second,
					float(handed.y) + float(handed.height) / 2.0f),
			"A cell drawn from the SectorAtlas sampled the middle of "
			+ std::to_string(int(centre.first)) + ","
			+ std::to_string(int(centre.second)) + " on that sheet rather than "
			"its own 'corridor' at " + std::to_string(handed.x) + ","
			+ std::to_string(handed.y) + ", so the uv was divided by some other "
			"sheet's width and height");
		// And it is not the drawn sheet's cell: same name, different pixels.
		require(!close(centre.first,
				float(drawnRegion.x) + float(drawnRegion.width) / 2.0f)
				|| !close(centre.second,
					float(drawnRegion.y) + float(drawnRegion.height) / 2.0f),
			"The cell handed the SectorAtlas sampled the drawn sheet's "
			"'corridor' region, so the handle did not decide the pixels");
	}

	// ------------------------------------------------------------------
	// AC (#1087): selecting a Sector sheet the install refuses replaces the
	// entry under its name and reports through the existing diagnostic
	// shape, where empty means accepted.
	//
	// The refused sheet is the shipped SectorAtlas with one manifest tile
	// its authored tileset never defines - the same drift the refusal checks
	// above use - installed over a registry that already holds a good sheet
	// under that name. That is what lets this see whether a refusal left
	// the good artwork standing behind the bad name and reporting nothing.
	// ------------------------------------------------------------------
	void aRefusedSectorSheetInstallReplacesItsEntryAndReports(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		std::string diagnostic;
		// The two staged directories never stand in this process at once.
		// Willpower keeps its resource-definition factories in a
		// process-wide map, so a second live resource manager over a second
		// staged manifest collides with the first the moment it registers.
		// Each stage builds its manager, installs from it, and takes it down
		// before the next one starts; the install copies everything the
		// registry ends up holding, so nothing downstream still needs the
		// manager that produced it.
		{
			StagedAtlasDirectory good{ context, "refused-selection-start",
				{ "SectorAtlas" } };
			pf::render::AtlasInstaller installer;
			installer.installSectorSlot("SectorAtlasTiles", good.loadSector("SectorAtlas"),
				diagnostic);
		}
		require(diagnostic.empty(), "The starting install of the shipped "
			"SectorAtlas was refused: " + diagnostic);
		require(hasSectorTileSurface(drawingSectorSheet(), "corridor"), "The starting install left the "
			"draw path with no Sector surface to draw, so there is nothing here "
			"for a later refusal to replace");

		{
			StagedAtlasDirectory drifted{ context, "refused-selection-drift",
				{ "SectorAtlas" }, "SectorAtlas", [](YAML::Node regions)
				{
					auto added = YAML::Node(YAML::NodeType::Map);
					added["name"] = "tile-nobody-authored";
					added["x"] = "0";
					added["y"] = "0";
					added["width"] = "16";
					added["height"] = "16";
					regions.push_back(added);
				} };
			diagnostic.clear();
			pf::render::AtlasInstaller installer;
			installer.installSectorSlot("SectorAtlasTiles",
				drifted.loadSector("SectorAtlas"), diagnostic);
		}
		require(!diagnostic.empty(), "Selecting a Sector sheet the install "
			"refuses reported an empty diagnostic, so the accepted shape and the "
			"refused shape are not the same shape");
		require(diagnostic.find("tile-nobody-authored") != std::string::npos,
			"The refusal does not name the tile it refused: " + diagnostic);
		auto const* sheet = pf::render::sectorSheetRegistry().find("SectorAtlasTiles");
		require(sheet != nullptr, "The refused selection left no entry at all "
			"under 'SectorAtlas', so the name does not resolve to the sheet that "
			"was refused");
		require(sheet->name == "SectorAtlasTiles", "The entry the refused selection "
			"left names itself '" + sheet->name + "'");
		require(sheet->tileset.surfaces.empty(), "The refused selection left "
			+ std::to_string(sheet->tileset.surfaces.size()) + " surface tile(s) "
			"under 'SectorAtlas', so the artwork the accepted install put there "
			"is still being drawn behind a sheet that was refused");
		require(!hasSectorTileSurface(drawingSectorSheet(), "corridor"), "The draw path still resolves "
			"'corridor' after the selection it refused, so the refusal did not "
			"replace what gets drawn");
	}

	// ------------------------------------------------------------------
	// The two Sector sheets this ticket installs side by side: the World's
	// default and the Station sheet that ships beside it. They are
	// the pair every check below needs, because a sheet identity that has
	// only one sheet to choose between is not testable - it cannot be
	// wrong.
	//
	// Both are installed through the install the application runs, and the
	// check then draws from one of them while the draw path is on the other,
	// so no assertion can pass by reading the drawn sheet through the back
	// door.
	// ------------------------------------------------------------------
	class TwoInstalledSheets
	{
	public:
		TwoInstalledSheets(smoke::Context const& context, std::string const& tag)
			: mStaged(context, tag, { "SectorAtlas", "StationAtlas" })
		{
			std::string diagnostic;
			mInstaller.installSectorSlot("SectorAtlasTiles",
				mStaged.loadSector("SectorAtlas"), diagnostic);
			require(diagnostic.empty(), "Staging the shipped SectorAtlas beside "
				"the Station sheet was refused: " + diagnostic);
			diagnostic.clear();
			mInstaller.installSectorSlot("StationAtlasTiles",
				mStaged.loadSector("StationAtlas"), diagnostic);
			require(diagnostic.empty(), "Staging the shipped StationAtlas "
				"beside the default sheet was refused: " + diagnostic);
			// The Station sheet was installed last, so it is the sheet the
			// draw path reaches and the default is the one that has to be
			// named from here on. If that ever stops being true the checks
			// below would be comparing a sheet with itself.
			require(pf::render::sectorSheetRegistry().drawingName()
				== "StationAtlasTiles", "The Station sheet was installed last "
				"and the registry is drawing '"
				+ pf::render::sectorSheetRegistry().drawingName()
				+ "', so this fixture is not the pair it claims to be");
			mDefault = pf::render::sectorSheetRegistry().find("SectorAtlasTiles");
			mAlternate = pf::render::sectorSheetRegistry().find("StationAtlasTiles");
			require(mDefault != nullptr && mAlternate != nullptr
				&& mDefault != mAlternate, "Two Sector sheets were installed and the "
				"registry does not resolve two distinct entries under their "
				"names, so there is nothing here for an identity to choose "
				"between");
			require(mDefault->installed() && mAlternate->installed(), "One of the "
				"two installed Sector sheets has nothing behind its handle, so "
				"the draw below would emit no triangles to read an identity off");
		}

		pf::render::InstalledSectorSheet const* defaultSheet() const
		{
			return mDefault;
		}

	private:
		StagedAtlasDirectory mStaged;
		pf::render::AtlasInstaller mInstaller;
		pf::render::InstalledSectorSheet const* mDefault{};
		pf::render::InstalledSectorSheet const* mAlternate{};
	};

	// The clip every sheet check draws under: wide enough that no cell is
	// culled, so a missing triangle means the sheet did not draw and nothing
	// else.
	WorldDrawList::ClipRectangle sheetCheckClip()
	{
		return { { 0.0f, 0.0f }, { 4096.0f, 4096.0f } };
	}

	// One World cell of `corridor`, drawn from the sheet handed in. Every
	// check that compares two sheets draws this same rect, so the geometry
	// that comes back is the same geometry and the only fact that can tell
	// the two runs apart is the sheet.
	void drawOneCorridorCell(pf::render::InstalledSectorSheet const* sheet,
		WorldDrawList* commands)
	{
		require(drawSectorTileSurface(sheet, "corridor", commands,
				{ 0.0f, 0.0f }, { float(CORE_CELL_WIDTH_PIXELS),
					float(CORE_LEVEL_HEIGHT_PIXELS) }, 1.0f),
			"The per-cell surface loop refused a 'corridor' cell from a sheet "
			"that carries it, so the stream this check reads was never written");
	}

	std::vector<WorldDrawList::Triangle const*> sectorTrianglesOf(
		WorldDrawList const& commands)
	{
		std::vector<WorldDrawList::Triangle const*> triangles;
		for (auto const& command : commands.commands())
			if (auto const* triangle = std::get_if<WorldDrawList::Triangle>(
				&command))
				if (triangle->texture == WorldDrawList::Texture::SectorAtlas)
					triangles.push_back(triangle);
		return triangles;
	}

	// ------------------------------------------------------------------
	// AC (#1089): a recorded Sector triangle keeps the Sector atlas as its
	// family and gains a sheet identity that resolves to an installed sheet
	// with no graphics context.
	//
	// The triangle is recorded by the real per-cell loop handed the real
	// installed sheet and read back through the command seam the renderer
	// exposes. Nothing in this process makes a render stack, an OpenGL
	// context or an MPP resource: the identity resolves through the same
	// GPU-free registry the install wrote (#1087), which is the whole point
	// of putting it on the command rather than on the pass.
	// ------------------------------------------------------------------
	void aSectorTriangleCarriesTheSheetItWasDrawnFrom(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		TwoInstalledSheets sheets{ context, "triangle-sheet-identity" };
		// Drawn from the default sheet while the draw path is on the Station
		// one, so the identity that comes back cannot be the drawn sheet's
		// name picked up off the registry by a helper that ignored its
		// argument.
		WorldDrawList commands{ sheetCheckClip() };
		drawOneCorridorCell(sheets.defaultSheet(), &commands);
		auto const triangles = sectorTrianglesOf(commands);
		require(!triangles.empty(), "Drawing a 'corridor' cell recorded no "
			"Sector-family triangle at all, so there is no recorded command to "
			"read a sheet identity off");

		for (auto const* triangle : triangles)
		{
			// The family is untouched: every existing assertion that a
			// Sector surface triangle's texture is the Sector atlas still
			// reads this field and still means the same thing (#1089).
			require(triangle->texture == WorldDrawList::Texture::SectorAtlas,
				"A Sector surface triangle came back with a texture family other "
				"than the Sector atlas, so the family the existing assertions "
				"read has moved");
			require(triangle->sectorSheet == "SectorAtlasTiles",
				"A triangle drawn from the default Sector sheet carries the "
				"sheet identity '" + triangle->sectorSheet + "', so the "
				"recording did not take the sheet it was handed");
			// The identity resolves here, with no render context: the answer
			// is the sheet the install put under that name, and it is the
			// sheet this triangle was drawn from.
			auto const* resolved = pf::render::sectorSheetRegistry()
				.find(triangle->sectorSheet);
			require(resolved != nullptr, "The sheet identity '"
				+ triangle->sectorSheet + "' resolves to no installed sheet, so "
				"the identity on the command is not a key into what was "
				"installed");
			require(resolved == sheets.defaultSheet(), "The identity on the "
				"triangle resolves to a different sheet than the one it was "
				"drawn from, so resolving it would bind the wrong texture at "
				"batch creation");
			require(resolved->installed(), "The resolved sheet has no pixels "
				"behind its handle, so a batch bound to it would bind nothing");
		}
	}

	// ------------------------------------------------------------------
	// #1122: every Sector draws the sheet the registry says is drawn.
	//
	// #1087 put the sheets in a keyed, GPU-free registry, #1088 made every
	// draw helper take the handle it was handed, and #1089 put the sheet on
	// the recorded triangle. What #1090 added on top of that - the draw path
	// asking which sheet a Sector's Layer wants - is what #1122 takes back
	// out: the draw path asks one question, which sheet is drawn, and every
	// Sector on every Layer and every frame laid against them gets the same
	// answer. The aperture recursion still needs no arithmetic of its own;
	// it now needs no answer of its own either.
	//
	// Everything below drives the real render pass over a real World with
	// the real install behind it and reads the recorded command stream back.
	// No render stack and no OpenGL context anywhere in the process: the
	// sheet a triangle carries resolves through the install registry
	// (#1087), which is the seam this was built to be assertable at.
	// ------------------------------------------------------------------

	// Sector sheets installed through the install the application runs, for
	// the checks that read a sheet identity off a recorded frame. Two are
	// staged because one is not enough to say anything: with a single sheet
	// installed, every frame names it whatever the draw path resolved, and no
	// assertion about *which* sheet was named could be wrong (#1122).
	class InstalledSectorSheets
	{
	public:
		explicit InstalledSectorSheets(smoke::Context const& context,
			std::string const& tag)
			: mStaged(context, tag, { "SectorAtlas", "StationAtlas" })
		{
			// The alternate sheet first and the World's default last, so the
			// sheet the draw path reaches is the World's own and the alternate
			// stands beside it, installed and resolvable but not drawn.
			install("StationAtlas");
			install("SectorAtlas");
		}

		// Installs one shipped sheet and makes it the sheet the draw path
		// draws, which is what selecting another sector Image set for the
		// World does. `name` is the sheet's atlas name; the slot is keyed by
		// the tileset resource beside it (#1133).
		void install(std::string const& name)
		{
			auto const slot = mStaged.slotName(name);
			std::string diagnostic;
			mInstaller.installSectorSlot(slot, mStaged.loadSector(name), diagnostic);
			require(diagnostic.empty(), "Staging the shipped " + name
				+ " Sector sheet was refused: " + diagnostic);
			require(pf::render::sectorSheetRegistry().drawingName() == slot,
				"Installing " + name + " left the draw path on '"
					+ pf::render::sectorSheetRegistry().drawingName()
					+ "', so the install did not make it the sheet that draws");
		}

		pf::render::InstalledSectorSheet const* find(std::string const& name) const
		{
			return pf::render::sectorSheetRegistry().find(mStaged.slotName(name));
		}

		std::string drawnName() const
		{
			return pf::render::sectorSheetRegistry().drawingName();
		}

	private:
		StagedAtlasDirectory mStaged;
		pf::render::AtlasInstaller mInstaller;
	};

	// A two-Layer World whose front wall carries one Window and one Door,
	// both looking into the Layer behind. Those are the two recursions that
	// put a second Layer's Sector surface into one recorded frame: in each
	// case the back Sector is drawn by the front Sector's pass, under a clip
	// the threshold pushed, which is what lets a check tell the two Layers
	// apart by where each draw came from (#1122).
	struct LayerSheetScene
	{
		std::shared_ptr<core::World> world;
		std::shared_ptr<const core::Sector> front;
		std::shared_ptr<const core::Sector> back;
		std::shared_ptr<core::Door> door;
		std::shared_ptr<const core::Window> window;
	};

	std::shared_ptr<const core::Sector> onlySectorOnLayer(core::World const& world,
		uint32_t layer)
	{
		std::shared_ptr<const core::Sector> found;
		int count{};
		for (uint32_t index = 0; index < world.getNumSectors(); ++index)
		{
			auto const sector = world.getSector(index);
			if (sector && sector->getLayerIndex() == layer)
			{
				found = sector;
				++count;
			}
		}
		require(count == 1, "Layer " + std::to_string(layer) + " holds "
			+ std::to_string(count) + " Sectors; the fixture puts exactly one "
			"wall on each Layer so a recorded pass over it has one answer");
		return found;
	}

	// The threshold authored *on* a Sector, as opposed to the one the Sector
	// only carries as the back registration of a threshold written on the
	// Layer in front of it. Which side a threshold was authored on is the
	// threshold's fact to state, so it is asked rather than guessed.
	std::shared_ptr<core::Door> doorAuthoredOn(
		std::shared_ptr<const core::Sector> const& sector)
	{
		for (uint32_t index = 0; index < sector->getNumObjects(); ++index)
		{
			auto const object = sector->getObject(index);
			if (!object || object->getObjectType() != core::SectorObjectType::Door)
				continue;
			auto const door = std::static_pointer_cast<core::DoorSectorObject>(
				object)->getDoor();
			if (door && door->getFrontSector() == sector) return door;
		}
		return nullptr;
	}

	std::shared_ptr<const core::Window> windowAuthoredOn(
		std::shared_ptr<const core::Sector> const& sector)
	{
		for (uint32_t index = 0; index < sector->getNumObjects(); ++index)
		{
			auto const object = sector->getObject(index);
			if (!object || object->getObjectType()
					!= core::SectorObjectType::Window) continue;
			auto const window = std::static_pointer_cast<
				core::WindowSectorObject>(object)->getWindow();
			if (window && window->getFrontSector() == sector) return window;
		}
		return nullptr;
	}

	// Builds the fixture: one Room on each of two Layers, with one Window at
	// column 1 and one Door at column 3 of the front wall and the back wall
	// directly behind each of them.
	LayerSheetScene layerSheetScene()
	{
		auto world = std::make_shared<core::World>("Drawn sheet frame world",
			16, 6);
		while (world->getLayerCount() < 2) world->addLayer();
		world->addRoom("Front", 0, 0, 0, 4, 1);
		world->addRoom("Back", 1, 0, 0, 4, 1);
		world->addSectorWindow(0, 0, 1, 1, 1);
		world->addSectorDoor(0, 0, 3);
		world->finishBuild();
		world->pauseSimulation();

		LayerSheetScene scene;
		scene.world = world;
		scene.front = onlySectorOnLayer(*world, 0);
		scene.back = onlySectorOnLayer(*world, 1);
		require(scene.front != nullptr && scene.back != nullptr,
			"The fixture lost a Layer's wall, so there is no front pass to "
			"record and nothing behind it to see through an aperture");
		scene.window = windowAuthoredOn(scene.front);
		scene.door = doorAuthoredOn(scene.front);
		require(scene.window != nullptr && scene.door != nullptr,
			"The fixture's front wall lost the Window or the Door, so one of the "
			"two aperture recursions this fixture exists to exercise is not "
			"being exercised");
		require(scene.window->getBackSector() == scene.back
				&& scene.door->getBackSector() == scene.back,
			"Neither threshold looks into the Layer the fixture put behind it, so "
			"the recursion would draw some other Sector and the sheet read back "
			"would not be Layer 1's");
		return scene;
	}

	// Drives a Door to an exact open fraction through its own timing, so the
	// renderer reads a real device state. A closed Door culls the space
	// behind it - its leaves cover the whole doorway - so a check that wants
	// to see through one has to open it first.
	void driveTo(std::shared_ptr<core::Door> const& door, float fraction)
	{
		door->close();
		while (!door->isClosed()) door->update(door->getOpenCloseTime());
		if (fraction <= 0.0f) return;
		door->open();
		door->update(door->getOpenCloseTime() * fraction);
		require(door->getOpenPercentage() >= fraction,
			"The Door fixture could not be driven to " + std::to_string(fraction)
				+ " open, reached " + std::to_string(door->getOpenPercentage()));
	}

	// The clip every pass here is recorded under: wide enough that nothing is
	// culled, so a missing draw means the pass did not draw and nothing else.
	// Anything drawn under a *narrower* clip came down a threshold's aperture
	// rather than out of the Sector's own pass, which is the one distinction
	// that separates the two Layers in a recorded frame.
	WorldDrawList::ClipRectangle wideClip()
	{
		return { { -100000.0f, -100000.0f }, { 100000.0f, 100000.0f } };
	}

	// Records one Sector through the real pass with the World published, the
	// way renderWorld() publishes it. The pass reads the drawn sheet off the
	// install registry, which the published World's selection is what put
	// there.
	WorldDrawList recordSectorPass(std::shared_ptr<const core::World> const& world,
		std::shared_ptr<const core::Sector> const& sector, uint32_t layer,
		LayerRenderStyle style)
	{
		WorldDrawList commands{ wideClip() };
		RenderWorldScope scope(world);
		renderSector(sector, layer, style, false, packColour(214, 96, 32, 255),
			&commands);
		return commands;
	}

	// One Sector-family triangle read back out of a recorded frame, with the
	// two facts every check below sorts on: which sheet it says it came from,
	// and whether it was drawn under the Sector's own clip or under one a
	// threshold pushed. `own` is the Sector whose pass was recorded - the
	// clip its own drawing carries is its `getBounds()` box, narrowed by the
	// wide clip this recorder opens with.
	struct DrawnSectorTile
	{
		std::string sheet;
		bool ownClip{ true };
	};

	bool sameClip(WorldDrawList::ClipRectangle const& left,
		WorldDrawList::ClipRectangle const& right)
	{
		return left.minimum.x == right.minimum.x
			&& left.minimum.y == right.minimum.y
			&& left.maximum.x == right.maximum.x
			&& left.maximum.y == right.maximum.y;
	}

	std::vector<DrawnSectorTile> drawnSectorTiles(WorldDrawList const& commands,
		core::Sector const& own)
	{
		auto const outer = headless::sectorOwnClip(own, wideClip());
		std::vector<DrawnSectorTile> out;
		for (auto const& command : commands.commands())
		{
			if (auto const* triangle = std::get_if<WorldDrawList::Triangle>(
				&command))
			{
				if (triangle->texture == WorldDrawList::Texture::SectorAtlas)
					out.push_back({ triangle->sectorSheet,
						sameClip(triangle->clip, outer) });
			}
		}
		return out;
	}

	std::vector<DrawnSectorTile> underClip(
		std::vector<DrawnSectorTile> const& tiles, bool ownClip)
	{
		std::vector<DrawnSectorTile> out;
		for (auto const& tile : tiles)
			if (tile.ownClip == ownClip) out.push_back(tile);
		return out;
	}

	std::string sheetText(std::vector<DrawnSectorTile> const& tiles)
	{
		std::string out;
		for (auto const& tile : tiles)
		{
			if (!out.empty()) out += ", ";
			out += tile.sheet.empty() ? std::string("<none>") : tile.sheet;
		}
		return out.empty() ? std::string("<nothing>") : out;
	}

	// The distinct sheets a set of tiles carries, in first-drawn order.
	std::vector<std::string> distinctSheets(
		std::vector<DrawnSectorTile> const& tiles)
	{
		std::vector<std::string> out;
		for (auto const& tile : tiles)
			if (std::find(out.begin(), out.end(), tile.sheet) == out.end())
				out.push_back(tile.sheet);
		return out;
	}

	// ------------------------------------------------------------------
	// AC (#1122): every Sector triangle in a frame spanning several Layers
	// names the drawn sheet, so no Layer can point anywhere else.
	//
	// The frame is recorded through the real Sector pass over a two-Layer
	// World: the front wall's own surface, the Doorframe and Windowframe
	// laid against it, and the back wall reached through both apertures.
	// The two Layers are told apart by their clip - the front wall's tiles
	// carry the clip the recorder opened, the back wall's carry one the
	// threshold pushed - so "this frame spans two Layers" is a statement
	// about where each draw came from rather than about how many Sectors
	// the fixture happens to hold. A single-Layer fixture cannot produce
	// the second set, and the check says so outright rather than passing
	// on one Layer.
	//
	// The assertion is made on the recorded draw segments rather than on
	// the triangles' own fields, because the segment is what a batch
	// binds: one segment names one sheet, so a Sector that resolved
	// anywhere else would have opened a segment naming it. The segment
	// totals are then checked against the stream, so no Sector triangle
	// escapes the assertion by sitting outside a Sector segment.
	//
	// Two sheets stand in the registry the whole time and only one of them
	// is drawn, so "the drawn sheet" is a choice with something to be
	// wrong against rather than the only sheet there is.
	// ------------------------------------------------------------------
	void everySectorTriangleInAMultiLayerFrameNamesTheDrawnSheet(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		InstalledSectorSheets sheets{ context, "drawn-sheet-one-frame" };
		auto& registry = pf::render::sectorSheetRegistry();
		auto const drawn = sheets.drawnName();
		require(drawn == "SectorAtlasTiles", "This check needs the World's own sheet "
			"on the draw path, and the draw path is on '" + drawn + "'");
		require(registry.find("StationAtlasTiles") != nullptr
				&& registry.find("StationAtlasTiles") != registry.drawing(),
			"No second sheet stands beside the drawn one, so every frame would "
			"name the drawn sheet whatever it resolved to and this check could "
			"not be wrong");

		auto const scene = layerSheetScene();
		// The Door is driven open. A closed Door culls the space behind it,
		// so a closed fixture would silently exercise the Window alone and
		// leave one of the two aperture recursions unreached.
		driveTo(scene.door, 0.5f);

		auto const commands = recordSectorPass(scene.world, scene.front, 0,
			LayerRenderStyle::Solid);
		auto const tiles = drawnSectorTiles(commands, *scene.front);
		require(!underClip(tiles, true).empty(), "The front Sector drew no "
			"Sector-family tile under its own clip, so this frame holds no "
			"front Layer to span from");
		require(!underClip(tiles, false).empty(), "Nothing was drawn under a "
			"clip a threshold pushed, so this frame holds one Layer and cannot "
			"show several Layers drawing one sheet; the aperture recursion did "
			"not run, and a single-Layer fixture would have satisfied what "
			"follows without proving anything (#1122)");
		auto const names = distinctSheets(tiles);
		require(names.size() == 1 && names.front() == drawn, "The Sector "
			"triangles of one frame carry " + std::to_string(names.size())
			+ " sheet(s) ('" + sheetText(tiles) + "') where every one of them "
			"should name the drawn sheet '" + drawn + "'");

		auto const segments = pf::render::buildDrawSegments(commands);
		std::size_t sectorSegments{};
		std::size_t trianglesInSectorSegments{};
		for (auto const& segment : segments)
		{
			if (segment.kind != pf::render::DrawSegment::Kind::Triangles)
				continue;
			if (segment.texture != WorldDrawList::Texture::SectorAtlas)
				continue;
			++sectorSegments;
			require(segment.sectorSheet == drawn, "A run of Sector triangles "
				"was recorded naming '" + segment.sectorSheet + "' while the "
				"registry draws '" + drawn + "'; every Sector on every Layer "
				"draws the drawn sheet, so that run resolved to something "
				"other than what the install has standing (#1122)");
			require(registry.find(segment.sectorSheet) == registry.drawing(),
				"The sheet name '" + segment.sectorSheet + "' on a Sector "
				"segment does not resolve to the sheet the draw path draws, so "
				"the batch built from that segment would bind pixels other than "
				"the ones on screen");
			trianglesInSectorSegments += segment.triangles.size();
		}
		require(sectorSegments >= 2, "The frame produced "
			+ std::to_string(sectorSegments) + " Sector triangle segment(s). "
			"Tiles under the Sector's own clip cannot share a segment with "
			"tiles under a clip a threshold pushed, so fewer than two means "
			"nothing behind the front wall drew a Sector surface and the frame "
			"is one Layer after all (#1122)");
		require(trianglesInSectorSegments == tiles.size(), "The recorded stream "
			"holds " + std::to_string(tiles.size()) + " Sector-family "
			"triangle(s) and only " + std::to_string(trianglesInSectorSegments)
			+ " of them landed in a Sector-family segment, so some Sector "
			"triangle was never looked at above and the assertion does not "
			"cover the whole frame");
	}

	// ------------------------------------------------------------------
	// The reload: every installed Sector sheet read again from disk (#1093).
	//
	// This is the ticket that makes the reload walk the keyed registry
	// rather than stop at the one sheet the Sector slot carries. Everything
	// below drives the same seam the editor's Reload Artwork button drives -
	// the reload sits in the GPU-free install path for exactly this reason -
	// against a real resource manager over staged copies of the shipped
	// sheets, and changes those staged files between the install and the
	// reload the way an artist changes a sheet between saves.
	//
	// What is pinned, in the order the checks run:
	//
	//   - a changed second sheet is picked up: the sheet installs from the
	//     file as it is now and not from what the first install decoded,
	//     while the World's own sheet - untouched on disk - keeps what it
	//     had, and the sheet on screen does not move;
	//   - the reload re-reads every installed sheet's own dependency chain
	//     rather than serving what the installer last paired, and the second
	//     sheet's authored tileset is read again with it;
	//   - a sheet whose file no longer reads is named in the diagnostic,
	//     and the sheets walked before it and after it keep serving;
	//   - a sheet whose authored tileset no longer pairs with its re-read
	//     `ImageSet` - the refresh succeeds, the install refuses - leaves
	//     the drawn sheet holding every surface it held, keeps its drawn
	//     role, is named in the result, and the walk carries on to the
	//     sheets after it (#1095).
	// ------------------------------------------------------------------

	// Installs the World's own sheet on the draw path and the named sheets
	// beside it, through the alongside write the reload uses, and requires
	// every install to have been accepted. A reload check that started from a
	// refused install would be reporting on nothing.
	void installWorldAndAlongsideSheets(pf::render::AtlasInstaller& installer,
		StagedAtlasDirectory const& staged,
		std::vector<std::string> const& alongside)
	{
		std::string diagnostic;
		installer.installSectorSlot("SectorAtlasTiles", staged.loadSector("SectorAtlas"),
			diagnostic);
		require(diagnostic.empty(), "The World's own Sector sheet was refused: "
			+ diagnostic);
		for (auto const& name : alongside)
		{
			diagnostic.clear();
			installer.installSectorSheet(staged.slotName(name),
				staged.loadSector(name), diagnostic);
			require(diagnostic.empty(), "The Sector sheet '" + name + "' was "
				"refused by the install that puts it beside the World's: "
				+ diagnostic);
		}
	}

	// A refused install keeps its registry entry and holds nothing in it, so
	// the slot resolves and paints the missing-art magenta (#1087).
	bool isEmptyInstalledSectorSheet(pf::render::InstalledSectorSheet const* sheet)
	{
		return sheet != nullptr && sheet->tileset.surfaces.empty()
			&& sheet->tileset.overlays.empty() && sheet->tileset.boundaries.empty();
	}

	// AC: the Sector slot's pixels come from the tileset's own `ImageSet`
	// dependency, and from nowhere else - not from the slot's name, and not
	// from a lookup in any side table (#1133).
	//
	// The install is driven under names no atlas shares, so the only thing
	// that could have supplied the pixels is the dependency the manifest
	// declares. The refusals go through the same seam the application uses,
	// so a broken pairing is reported the way the application reports it:
	// a slot diagnostic and an empty sheet, never a crash and never a
	// missing asset.
	void theSectorSlotTakesItsSheetFromItsTilesetsDependency(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "sector-dependency",
			{ "SectorAtlas", "StationAtlas" } };
		pf::render::AtlasInstaller installer;

		auto const sectorTiles = staged.loadSector("SectorAtlas");
		auto const stationTiles = staged.loadSector("StationAtlas");
		auto const sectorSheet = pf::render::sectorSheetOf(sectorTiles);
		auto const stationSheet = pf::render::sectorSheetOf(stationTiles);
		require(sectorSheet != nullptr
			&& sectorSheet->getQualifiedName() == "SectorAtlas",
			"The staged SectorAtlas tileset does not resolve to the SectorAtlas "
			"sheet through its own `ImageSet` dependency");
		require(stationSheet != nullptr
			&& stationSheet->getQualifiedName() == "StationAtlas",
			"The staged StationAtlas tileset does not resolve to the StationAtlas "
			"sheet through its own `ImageSet` dependency");

		std::string diagnostic;
		installer.installSectorSlot("SectorSlotNamedByNothing", sectorTiles,
			diagnostic);
		require(diagnostic.empty(), "Installing the Sector slot under a name no "
			"atlas shares was refused, so the install is reaching past the "
			"dependency for something it matched by name: " + diagnostic);
		auto const* byNothing = pf::render::sectorSheetRegistry().find(
			"SectorSlotNamedByNothing");
		require(byNothing != nullptr, "The install left no sheet under the name it "
			"was installed as");
		require(byNothing->name == "SectorSlotNamedByNothing",
			"The sheet installed under 'SectorSlotNamedByNothing' names itself '"
				+ byNothing->name + "'");
		require(hasSectorTileSurface(byNothing, "corridor"), "The sheet installed "
			"from the SectorAtlas tileset under an unrelated name carries no "
			"SectorAtlas surface, so its pixels did not come from the paired sheet");

		diagnostic.clear();
		installer.installSectorSlot("StationSlotNamedByNothing", stationTiles,
			diagnostic);
		require(diagnostic.empty(), "Installing the Station tileset into a Sector "
			"slot under an unrelated name was refused: " + diagnostic);
		auto const* stationByNothing = pf::render::sectorSheetRegistry().find(
			"StationSlotNamedByNothing");
		require(stationByNothing != nullptr, "The install left no sheet under the "
			"Station name it was installed as");
		// The two sheets are different artwork, so the widths can only agree
		// if both installs read the same sheet - which would mean the sheet
		// was picked by something other than the dependency.
		require(byNothing->tileset.width != stationByNothing->tileset.width
			|| byNothing->tileset.height != stationByNothing->tileset.height,
			"Both tileset installs landed on the same pixel sheet: "
			+ std::to_string(byNothing->tileset.width) + "x"
			+ std::to_string(byNothing->tileset.height) + " for both, so the sheet "
			"was not taken from each tileset's own `ImageSet` dependency");

		// A sheet handed to the Sector slot directly is refused: the slot
		// takes authored render semantics, and a bare `ImageSet` carries
		// none. The refusal is recoverable - the slot reports and paints
		// magenta rather than losing the asset.
		diagnostic.clear();
		installer.installSectorSlot("SheetInATilesetSlot",
			staged.load("SectorAtlas"), diagnostic);
		require(diagnostic.find("is not a `SectorTileset` resource")
			!= std::string::npos,
			"Handing the Sector slot a bare `ImageSet` did not report the bad "
			"pairing: " + diagnostic);
		// The refused slot keeps its entry and holds nothing: that empty sheet
		// is the shape the canvas paints magenta for, so the bad pairing is
		// recoverable rather than a hole in the draw path (#1087).
		require(isEmptyInstalledSectorSheet(pf::render::sectorSheetRegistry().find(
			"SheetInATilesetSlot")), "The refused bad pairing left artwork "
			"installed under the slot name, so a broken pairing would draw as if "
			"it had worked");

		// A tileset with no `ImageSet` has semantics and no pixels.
		diagnostic.clear();
		installer.installSectorSlot(kUnpairedSectorTiles, staged.loadUnpairedSector(),
			diagnostic);
		require(diagnostic.find("declares no `ImageSet` dependency")
			!= std::string::npos,
			"Installing a tileset with no paired sheet did not report the missing "
			"pixels: " + diagnostic);
		require(isEmptyInstalledSectorSheet(pf::render::sectorSheetRegistry().find(
			kUnpairedSectorTiles)), "A tileset with no sheet still left tiles "
			"installed, so the draw path would have a slot claiming artwork it "
			"never received");
	}

	void reloadPicksUpAChangedSecondSheet(smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "reload-second-sheet",
			{ "SectorAtlas", "StationAtlas" } };
		pf::render::AtlasInstaller installer;
		installWorldAndAlongsideSheets(installer, staged, { "StationAtlas" });
		auto& registry = pf::render::sectorSheetRegistry();
		require(registry.size() == 2, "Two Sector sheets were installed and the "
			"registry holds " + std::to_string(registry.size()) + " before the "
			"reload, so there is no second sheet here for a reload to pick up");

		auto const* before = registry.find("StationAtlasTiles");
		auto const* worldBefore = registry.find("SectorAtlasTiles");
		require(before != nullptr && before->installed(), "The second Sector "
			"sheet is not installed, so this check would prove nothing about a "
			"reload");
		require(worldBefore != nullptr && worldBefore->installed(), "The World's "
			"own Sector sheet is not installed");
		auto const replacement = staged.directory() / "textures/sectors-new.png";
		auto const replacementWidth = pngSize(replacement).first;
		require(before->tileset.width != replacementWidth,
			"The staged second sheet already installs at the width of the image "
			"this check copies over it, so a reload that read nothing at all "
			"would still pass");
		auto const worldWidth = worldBefore->tileset.width;

		// The second sheet's file changes on disk: a different picture at a
		// different size, copied over the staged Station image at the very
		// path the staged manifest names for it. That is what an artist
		// repainting this sheet's artwork does, and it is the whole story the
		// Reload Artwork button exists for.
		std::filesystem::copy_file(replacement,
			staged.directory() / "textures/station-128x320.png",
			std::filesystem::copy_options::overwrite_existing);

		auto const reload = pf::render::reloadSectorSheets(staged.manager(),
			installer);
		require(reload.clean(), "Reloading the installed Sector sheets after a "
			"changed second sheet reported: " + reload.diagnostic());
		// The walk went over the registry rather than over the sheet the
		// World's slot carries: both installed sheets are in the result.
		require(reload.sheets.size() == 2, "The reload walked "
			+ std::to_string(reload.sheets.size()) + " sheet(s) out of a "
			"registry holding 2, so it did not walk the registry (#1093)");

		auto const* after = registry.find("StationAtlasTiles");
		require(after != nullptr && after->installed(), "The second Sector sheet "
			"is not installed after a reload that reported it clean");
		require(after->tileset.width == replacementWidth, "The second Sector "
			"sheet still installs " + std::to_string(after->tileset.width)
			+ " wide after a reload whose image file had become a "
			+ std::to_string(replacementWidth) + "-wide sheet; the reload served "
			"the pixels decoded at the first install instead of reading the "
			"changed file (#1093)");
		// The World's own sheet was untouched on disk and is exactly what it
		// was, still the sheet the draw path reaches.
		auto const* world = registry.find("SectorAtlasTiles");
		require(world != nullptr && world->installed()
			&& world->tileset.width == worldWidth,
			"The World's own Sector sheet changed size across a reload that "
			"changed only the second sheet's file, so the reload put something "
			"other than what it read into a sheet nobody touched");
		require(registry.drawingName() == "SectorAtlasTiles", "The reload moved the "
			"drawn sheet to '" + registry.drawingName() + "'; a reload changes "
			"what every sheet is made of, not which one is on screen");
	}

	// #1133 moved the Sector install onto the resource graph: the slot's
	// tileset is a resource the manifest pairs with the sheet, so the install
	// asks that resource which authored file it draws from rather than a side
	// table beside the manifest. This check pins the reload half of that - the
	// reload really does re-read the authored tileset text, observed by a
	// surface that exists only after the edit - which is what makes the
	// install's "I read nothing" claim honest rather than merely stale: the
	// install reads no files itself, and the reload is the pass that puts new
	// bytes into the resources it pairs (#1093, #1140).
	void reloadRereadsTheAuthoredTileset(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		StagedAtlasDirectory staged{ context, "reload-registry",
			{ "SectorAtlas", "StationAtlas" } };
		pf::render::AtlasInstaller installer;
		installWorldAndAlongsideSheets(installer, staged, { "StationAtlas" });

		// A surface nobody shipped, appended to the staged authored file at
		// the path the staged tileset's `Content` resource names.
		//
		// The assertion is on the tileset resource's parsed names rather than
		// on the installed sheet's surface map. The installed map is the
		// authored names cut against the `ImageSet`'s declared regions, and
		// the staged Station sheet declares one region: a name the sheet has
		// no region for cannot reach the installed map however many times the
		// text is re-read. The parsed resource is where the re-read shows,
		// and the install derives from that resource, so what it cuts next is
		// what was just re-read.
		auto const authored = staged.directory() / "textures/sectors.tileset.yaml";
		auto stationResource = std::dynamic_pointer_cast<
			pf::render::SectorTilesetResource>(
				staged.manager().getResource("StationAtlasTiles"));
		require(stationResource != nullptr, "The staged Station tileset is not a "
			"`SectorTileset` resource, so this check has nothing to re-read");
		require(!stationResource->tileset().surfaceNames.count("reloadAdded"),
			"The staged authored tileset already declares `reloadAdded` before the "
			"edit, so the reload would have nothing new to pick up");

		{
			auto tree = YAML::LoadFile(authored.string());
			auto added = YAML::Node(YAML::NodeType::Sequence);
			for (auto const v : { 0, 0, 16, 16 }) added.push_back(v);
			tree["surfaces"]["reloadAdded"] = added;
			std::ofstream out(authored.string());
			require(bool(out), "Could not rewrite the staged authored tileset at "
				+ authored.string());
			out << YAML::Dump(tree);
		}

		auto const reload = pf::render::reloadSectorSheets(staged.manager(),
			installer);
		require(reload.clean(), "Reloading the installed Sector sheets after an "
			"edited authored tileset reported: " + reload.diagnostic());
		require(reload.sheets.size() == 2, "The reload walked "
			+ std::to_string(reload.sheets.size()) + " sheet(s) out of a registry "
			"holding 2, so it did not walk every installed sheet");
		require(stationResource->tileset().surfaceNames.count("reloadAdded") > 0,
			"The Station tileset still parses " + std::to_string(
				stationResource->tileset().surfaceNames.size()) + " surfaces after a "
			"reload whose authored file had gained `reloadAdded`, so the reload "
			"served the text parsed at the first install instead of re-reading "
			"the file (#1093, #1133)");
	}

	// ------------------------------------------------------------------
	// #1137 - Reload Artwork drives the whole dependency chain.
	//
	// The Reload Artwork button calls `reloadWorldArtwork()`, which calls
	// `WorldRenderStack::reloadImageSets()`, which is now one call to
	// `pf::render::reloadViewportArtwork()`. That function is the whole of
	// the pass, and it lives in the GPU-free install path, which is what
	// makes the button's own work reachable from here: the four viewport
	// slots and every installed Sector sheet, through one pass, over a
	// real resource manager on a staged copy of the shipped manifest.
	//
	// What is asserted:
	//
	//   * one reload picks up an edited PNG and an edited TileSet file
	//     together - the two edits an artist makes, landed by one click;
	//   * the sheet that was drawing before the reload is the sheet that
	//     draws after it, and it was itself re-read on the way there;
	//   * a sheet whose refresh succeeded and whose re-pairing was refused
	//     keeps every surface it had and keeps its drawn role;
	//   * a failure in one sheet names that sheet and does not stop the
	//     other sheet, or the other three slots, from reloading;
	//   * two slots cut from one image decode that image once for the
	//     whole reload, which is the one thing the single record of what
	//     the pass has refreshed buys;
	//   * the button and these checks cannot drift, because the stack's
	//     function is nothing but the delegation.
	// ------------------------------------------------------------------

	// The atlases a reload check stages: the four the viewport draws from,
	// plus the Station sheet beside the World's own. The second Sector sheet
	// is what makes "did the reload walk the registry" a question with an
	// answer other than one.
	std::vector<std::string> const kReloadAtlases{ "SectorAtlas", "StationAtlas",
		"ObjectAtlas", "AgentAtlas", "FurnitureAtlas" };

	// Rewrites one dependency entry of a manifest record to point at a
	// different resource. A single dependency is spelled as a map and
	// several as a sequence, so both shapes are handled rather than either
	// assumed - which one a given record uses is not something a caller
	// should have to know.
	void repointDependency(YAML::Node& record, std::string const& id,
		std::string const& target)
	{
		auto const repoint = [&](YAML::Node& entry)
		{
			if (entry["id"] && entry["id"].as<std::string>() == id)
				entry["ref"] = target;
		};
		auto holder = record["DependentResources"];
		if (!holder.IsDefined() || !holder.IsMap()) return;
		auto entries = holder["DependentResource"];
		if (!entries.IsDefined()) return;
		if (entries.IsSequence()) for (auto entry : entries) repoint(entry);
		else repoint(entries);
	}

	// What the manager actually re-created during a pass, in the order it
	// re-created it.
	//
	// The reload's own report says what came back; this says what was
	// touched. Those are different questions, and "decoded once" can only
	// be answered against the second: a pass that decoded a picture twice
	// and reported once would look exactly as clean as one that decoded it
	// once. `Creating` is the state worth recording because it fires once
	// per real re-creation and not at all for a resource the pass never
	// reached.
	class ReloadObserver
	{
	public:
		resources::ResourceCallback callback() const
		{
			return [this](resources::ResourcePtr const& resource,
				resources::ResourceState state, bool)
			{
				if (state == resources::ResourceState::Creating)
					mCreated.push_back(resource->getQualifiedName());
			};
		}

		int times(std::string const& name) const
		{
			return static_cast<int>(std::count(mCreated.begin(), mCreated.end(),
				name));
		}

		std::string joined() const
		{
			std::ostringstream out;
			for (std::size_t i = 0; i < mCreated.size(); ++i)
				out << (i == 0 ? "" : ", ") << mCreated[i];
			return out.str();
		}

	private:
		mutable std::vector<std::string> mCreated;
	};

	// The four viewport slots and one Sector sheet beside the World's, all
	// installed, on one staged manifest.
	//
	// Every reload check starts here because a reload of nothing proves
	// nothing about a reload: the pass needs slots to walk and a registry to
	// walk, and both have to have come back from a real install before there
	// is anything for a reload to keep or to lose.
	struct ReloadedWorld
	{
		ReloadedWorld(smoke::Context const& context, std::string const& tag,
			std::function<void(YAML::Node&)> const& mutateRecord = {})
			: staged(context, tag, kReloadAtlases, {}, {}, mutateRecord)
			, slots(loadViewportAtlasQuadruple(staged))
		{
			installer.installAll(slots, /*objectsAreMandatory=*/ true);
			require(slots.sectorDiagnostic.empty(), "The Sector slot refused its "
				"shipped atlas before the reload was even asked: "
				+ slots.sectorDiagnostic);
			require(slots.objectDiagnostic.empty(), "The Objects slot refused its "
				"shipped atlas before the reload was even asked: "
				+ slots.objectDiagnostic);
			require(slots.agentDiagnostic.empty(), "The Agent slot refused its "
				"shipped atlas before the reload was even asked: "
				+ slots.agentDiagnostic);
			require(slots.furnitureDiagnostic.empty(), "The Furniture slot refused "
				"its shipped atlas before the reload was even asked: "
				+ slots.furnitureDiagnostic);

			std::string diagnostic;
			installer.installSectorSheet("StationAtlasTiles",
				staged.loadSector("StationAtlas"), diagnostic);
			require(diagnostic.empty(), "The Station Sector sheet was refused by "
				"the install that puts it beside the World's: " + diagnostic);
			require(pf::render::sectorSheetRegistry().size() == 2,
				"Two Sector sheets were installed and the registry holds "
				+ std::to_string(pf::render::sectorSheetRegistry().size())
				+ ", so a reload has no second sheet to walk");
			require(pf::render::sectorSheetRegistry().drawingName()
				== "SectorAtlasTiles", "The alongside install moved the drawn "
				"sheet before any reload ran, so the install is not leaving the "
				"screen alone either");
		}

		StagedAtlasDirectory staged;
		pf::render::AtlasInstaller installer;
		pf::render::ViewportAtlasSlots slots;
	};

	// Appends one surface nobody shipped to a staged version 1 authored
	// sector tileset. A check can then tell a re-read from a re-use: the
	// name is in the parsed resource after the reload and was not in it
	// before. The surface has no `ImageSet` region, so it never reaches the
	// installed sheet - the parsed resource is where the re-read shows.
	void appendAuthoredSurface(std::filesystem::path const& authored,
		std::string const& name)
	{
		auto tree = YAML::LoadFile(authored.string());
		auto added = YAML::Node(YAML::NodeType::Sequence);
		for (auto const v : { 0, 0, 16, 16 }) added.push_back(v);
		tree["surfaces"][name] = added;
		std::ofstream out(authored.string());
		require(bool(out), "Could not rewrite the staged authored tileset at "
			+ authored.string());
		out << YAML::Dump(tree);
	}

	// Adds one sprite of the checker's own to a staged version 2 authored
	// sector tileset, in the first cell of the declared sheet that nothing
	// else claims - two tiles claiming one cell are refused (#1127), and a
	// cell outside the declared sheet is refused, so the cell is found
	// rather than guessed. Like the version 1 helper above, the added name
	// is what a check reads back off the parsed resource to tell a re-read
	// from a re-use.
	void appendAuthoredSprite(std::filesystem::path const& authored,
		std::string const& name)
	{
		auto tree = YAML::LoadFile(authored.string());
		require(tree["sprites"] && tree["sprites"].IsMap(), "The staged "
			"authored tileset at " + authored.string() + " has no `sprites` map, "
			"so it is not the version 2 format this helper writes");
		auto const tileWidth = tree["tile_size"][0].as<int>();
		auto const tileHeight = tree["tile_size"][1].as<int>();
		auto const columns = tree["size"][0].as<int>() / tileWidth;
		auto const rows = tree["size"][1].as<int>() / tileHeight;
		std::set<std::pair<int, int>> claimed;
		for (auto const key : { "sprites", "overlays" })
			if (tree[key])
				for (auto const& tile : tree[key])
					if (tile.second["cell"])
						claimed.insert({ tile.second["cell"][0].as<int>(),
							tile.second["cell"][1].as<int>() });
		for (int row = 0; row < rows; ++row)
			for (int column = 0; column < columns; ++column)
				if (!claimed.count({ column, row }))
				{
					auto sprite = YAML::Node(YAML::NodeType::Map);
					auto cell = YAML::Node(YAML::NodeType::Sequence);
					cell.push_back(column);
					cell.push_back(row);
					auto content = YAML::Node(YAML::NodeType::Sequence);
					for (auto const v : { 0, 0, tileWidth, tileHeight })
						content.push_back(v);
					auto offset = YAML::Node(YAML::NodeType::Sequence);
					auto drawnSize = YAML::Node(YAML::NodeType::Sequence);
					for (auto const v : { 0.0f, 0.0f }) offset.push_back(v);
					for (auto const v : { 1.0f, 1.0f }) drawnSize.push_back(v);
					sprite["cell"] = cell;
					sprite["content"] = content;
					sprite["offset"] = offset;
					sprite["drawn_size"] = drawnSize;
					tree["sprites"][name] = sprite;
					std::ofstream out(authored.string());
					require(bool(out), "Could not rewrite the staged authored "
						"tileset at " + authored.string());
					out << YAML::Dump(tree);
					return;
				}
		require(false, "Every cell of the declared sheet in " + authored.string()
			+ " is claimed, so there was nowhere to add a sprite");
	}

	// Takes one surface out of a staged authored sector tileset. The file
	// stays perfectly readable - it is still valid YAML and a valid tileset
	// with one name missing - so a reload refreshes it without complaint and
	// it is the *pairing* that refuses. That is the half of the failure the
	// second guarantee is about: the refresh is not what goes wrong here.
	void removeAuthoredSurface(std::filesystem::path const& authored,
		std::string const& name)
	{
		auto tree = YAML::LoadFile(authored.string());
		require(tree["surfaces"] && tree["surfaces"][name], "The staged "
			"authored tileset at " + authored.string() + " declares no '" + name
			+ "' surface to remove, so a reload would have nothing to refuse");
		tree["surfaces"].remove(name);
		std::ofstream out(authored.string());
		require(bool(out), "Could not rewrite the staged authored tileset at "
			+ authored.string());
		out << YAML::Dump(tree);
	}

	// `SectorTileRegion` is four ints and no `operator==`, so two surface
	// maps are compared the long way: the same names, and the same four
	// numbers under each of them.
	bool sameRegions(std::map<std::string, SectorTileRegion> const& left,
		std::map<std::string, SectorTileRegion> const& right)
	{
		if (left.size() != right.size()) return false;
		for (auto const& [name, region] : left)
		{
			auto const found = right.find(name);
			if (found == right.end()) return false;
			if (found->second.x != region.x || found->second.y != region.y
				|| found->second.width != region.width
				|| found->second.height != region.height) return false;
		}
		return true;
	}

	// AC: one Reload Artwork action picks up both an edited PNG and an
	// edited TileSet file.
	//
	// These are the two files an artist actually edits - the picture and
	// the file that says what the picture means - and one click has to land
	// both. Nothing here is special-cased to either: both are behind the
	// tileset the sheet names, and the walk reaches both because it reads
	// the tileset's declared dependency list rather than a list of kinds.
	void oneReloadPicksUpAnEditedPngAndAnEditedTileset(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		ReloadedWorld world { context, "reload-png-and-tileset" };
		auto& registry = pf::render::sectorSheetRegistry();

		auto const imageFile = world.staged.directory()
			/ "textures/station-128x320.png";
		auto const authoredFile = world.staged.directory()
			/ "textures/sectors.tileset.yaml";
		auto const* before = registry.find("StationAtlasTiles");
		require(before != nullptr && before->installed(), "The Station Sector "
			"sheet is not installed, so this check has no sheet for a reload to "
			"pick anything up for");
		auto const widthBefore = before->tileset.width;
		auto const surfacesBefore = before->tileset.surfaces.size();

		// The picture changes: a different file at a different size, copied
		// over the very path the staged manifest names for this sheet. That
		// is what an artist repainting this sheet does to it.
		std::filesystem::copy_file(world.staged.directory()
			/ "textures/sectors-new.png", imageFile,
			std::filesystem::copy_options::overwrite_existing);
		require(pngSize(imageFile).first != widthBefore, "The picture copied "
			"over the Station sheet is the same width as the sheet already "
			"installs, so a reload that read nothing at all would still pass");
		// And so does the file that says what the picture means.
		appendAuthoredSurface(authoredFile, "reloadAdded");

		auto const reload = pf::render::reloadViewportArtwork(
			world.staged.manager(), world.installer, world.slots);
		require(reload.clean(), "One reload of the four viewport slots and the "
			"two installed Sector sheets, after an edited picture and an "
			"edited tileset, reported: " + reload.diagnostic());

		auto const* after = registry.find("StationAtlasTiles");
		require(after != nullptr && after->installed(), "The Station Sector "
			"sheet is not installed after a reload that reported itself clean");
		require(after->tileset.width != widthBefore, "The Station sheet still "
			"installs " + std::to_string(after->tileset.width) + " wide from a "
			"file that is now " + std::to_string(pngSize(imageFile).first)
			+ " wide, so the reload left the edited PNG on disk unread");

		// The tileset half is read off the resource rather than off the
		// installed sheet. The added surface has no `ImageSet` region, so it
		// cannot reach the installed map however many times the file is
		// re-read; the parsed resource is where the re-read shows, and the
		// install derives from that resource, so what it pairs next is what
		// was just read again.
		auto const station = std::dynamic_pointer_cast<
			pf::render::SectorTilesetResource>(
				world.staged.manager().getResource("StationAtlasTiles"));
		require(station != nullptr, "The staged Station tileset is not a "
			"`SectorTileset` resource, so this check has nothing to re-read");
		require(station->tileset().surfaceNames.count("reloadAdded") > 0,
			"The Station tileset still parses " + std::to_string(
				station->tileset().surfaceNames.size()) + " surface(s) after a "
			"reload whose authored file had gained `reloadAdded`, so the reload "
			"served the text parsed at the first install");
		require(after->tileset.surfaces.size() == surfacesBefore, "The added "
			"surface reached the installed sheet though the `ImageSet` declares "
			"no region for it: the install paired the authored file rather than "
			"the pixel contract");
	}

	// AC: the sheet that was drawing before the reload is the sheet that
	// draws after it.
	//
	// "Still drawing" would be just as true of a reload that did nothing,
	// so the drawn sheet's own authored file is edited first: the check
	// requires both that the same sheet is still the one on screen and that
	// it was actually re-read on the way to still being there.
	void theDrawnSheetIsStillTheDrawnSheetAfterAReload(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		ReloadedWorld world { context, "reload-drawn-sheet" };
		auto& registry = pf::render::sectorSheetRegistry();
		auto const drawnBefore = registry.drawingName();
		require(drawnBefore == "SectorAtlasTiles", "The World's own sheet was "
			"not the drawn sheet before the reload; it was '" + drawnBefore + "'");
		auto const widthBefore = registry.drawing()->tileset.width;

		appendAuthoredSprite(world.staged.directory()
			/ "textures/sectors-new.tileset.yaml", "reloadAdded");

		auto const reload = pf::render::reloadViewportArtwork(
			world.staged.manager(), world.installer, world.slots);
		require(reload.clean(), "Reloading after an edit to the drawn sheet's "
			"own authored file reported: " + reload.diagnostic());
		require(registry.drawingName() == drawnBefore, "The reload moved the "
			"drawn sheet to '" + registry.drawingName() + "'; a reload changes "
			"what every sheet is made of, not which one is on screen");
		require(registry.drawing() != nullptr && registry.drawing()->installed(),
			"The drawn sheet is not installed after the reload, so the World "
			"would draw nothing where it drew its Sector layer");
		require(registry.drawing()->tileset.width == widthBefore, "The drawn "
			"sheet changed size across a reload that changed only its authored "
			"text, so the reload put something other than what it read into it");

		auto const drawn = std::dynamic_pointer_cast<
			pf::render::SectorTilesetResource>(
				world.staged.manager().getResource(drawnBefore));
		require(drawn != nullptr
			&& drawn->tileset().surfaceNames.count("reloadAdded") > 0,
			"The drawn sheet was never re-read, so 'still the sheet that draws' "
			"would be just as true of a reload that did nothing at all");
	}

	// AC: a reload whose refresh succeeds but whose re-pairing is refused
	// leaves the sheet unchanged.
	//
	// The Station sheet's `ImageSet` declares one region, `corridor`. Take
	// `corridor` out of the authored tileset and the refresh reads the file
	// with nothing the matter with it, while the pairing refuses: the pixel
	// contract names a tile the semantics no longer explain. What the sheet
	// had to draw with is what it keeps, and it keeps its place on screen.
	void aRefusedRepairingLeavesTheSheetExactlyAsItWas(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		ReloadedWorld world { context, "reload-refused-pairing" };
		auto& registry = pf::render::sectorSheetRegistry();

		removeAuthoredSurface(world.staged.directory()
			/ "textures/sectors.tileset.yaml", "corridor");
		auto const* before = registry.find("StationAtlasTiles");
		require(before != nullptr && before->installed()
			&& !before->tileset.surfaces.empty(), "The Station sheet does not "
			"start this check installed with surfaces, so there is nothing here "
			"for a refused re-pairing to keep");
		auto const surfaces = before->tileset.surfaces;
		auto const width = before->tileset.width;

		auto const reload = pf::render::reloadViewportArtwork(
			world.staged.manager(), world.installer, world.slots);
		require(!reload.clean(), "The Station sheet's re-pairing was refused "
			"and the reload still reported itself clean, so a sheet that could "
			"not be paired was counted as having come back");

		auto const* after = registry.find("StationAtlasTiles");
		require(after != nullptr, "The refused sheet left the registry, so a "
			"draw against its name would find no entry at all");
		require(sameRegions(after->tileset.surfaces, surfaces), "The refused "
			"Station sheet no longer holds the surfaces it held - " + std::to_string(
				after->tileset.surfaces.size()) + " against " + std::to_string(
					surfaces.size()) + " - so a reload that could not re-pair it "
			"replaced what it had been drawing with the empty sheet a refused "
			"*selection* stores (#1095)");
		require(after->tileset.width == width, "The refused Station sheet "
			"changed size, so the refusal wrote something other than what was "
			"already there");
		require(registry.drawingName() == "SectorAtlasTiles", "The refused "
			"sheet took the drawn role, so a sheet that could not be re-paired "
			"went on screen");

		// AC (#1146): what the walk recorded against the refused sheet is
		// the reason alone. The sheet's name is what the joined report adds,
		// which is what keeps a multi-sheet failure saying which sheet each
		// line is about while the slot that carries a sheet still shows the
		// same string under its own label without the sheet turning up twice.
		auto const* refused = reload.sector.find("StationAtlasTiles");
		require(refused != nullptr && !refused->diagnostic.empty(),
			"The refused sheet left nothing recorded against it, so the report "
			"has no failure left to name: " + reload.diagnostic());
		require(refused->diagnostic.rfind("StationAtlasTiles: ", 0) != 0,
			"The refused sheet's own diagnostic carries the sheet-name prefix "
			"the report adds, so the name reaches the author twice: "
			+ refused->diagnostic);
		// Nothing else in the pass failed, so the whole report is the one
		// refused sheet's line: the sheet named once, then the reason.
		require(reload.diagnostic() == "StationAtlasTiles: " + refused->diagnostic,
			"The joined reload report is not the refused sheet's name once and "
			"then the bare reason: " + reload.diagnostic());
	}

	// ------------------------------------------------------------------
	// #1144 - a reload that cannot re-read an object tileset leaves that
	// slot drawing what it was drawing.
	//
	// The pass's second guarantee - that a reload never replaces a sheet it
	// could not re-read with the empty sheet a refused *selection* stores -
	// was written down for the whole pass and held only for the Sector
	// sheets. The three object-shaped slots went through `installObjectSlot`,
	// which always writes. That is the right shape for a selection: the
	// operator asked for a set, and the answer to a set that cannot be
	// paired is the empty one that paints magenta. It is the wrong shape for
	// a reload, which asks nothing - and the tileset's own `create()`
	// throwing leaves the resource holding an *empty* set, because the
	// refresh destroys the resource before re-creating it and the throw
	// leaves it uncreated. Installing what it holds is installing nothing:
	// every Door, Window, Lift, Shuttle and Agent sprite goes magenta for
	// the rest of the session, with no way back but a restart.
	//
	// The helpers below break one staged authored object tileset the way an
	// artist's bad save breaks it, and read one slot's installed artwork
	// back as lines through the surface the renderer draws with, so "exactly
	// what it was" is a comparison and not an assertion.
	// ------------------------------------------------------------------

	// Reads a staged authored tileset into a tree the caller edits, and
	// writes it back whole. Text substitution over a YAML file is how a
	// check ends up editing the wrong `version:` key; this cannot.
	YAML::Node loadStagedTilesetTree(std::filesystem::path const& authored)
	{
		return YAML::LoadFile(authored.string());
	}

	void saveStagedTilesetTree(std::filesystem::path const& authored,
		YAML::Node const& tree)
	{
		std::ofstream out(authored.string());
		require(bool(out), "Could not rewrite the staged authored tileset at "
			+ authored.string());
		out << YAML::Dump(tree);
	}

	// Rewrites a staged authored tileset to a version its loader does not
	// know. The file stays valid YAML and the `TextFile` behind it still
	// reads it without complaint, so the throw is the tileset's own
	// `create()` and not something further down the chain - which is the
	// case the reload used to get wrong, and the commonest thing Reload
	// Artwork is asked to pick up (#1144). Either tileset type breaks the
	// same way: both loaders validate the versions they were written for
	// and refuse the rest.
	void breakTilesetCreate(std::filesystem::path const& authored)
	{
		auto tree = loadStagedTilesetTree(authored);
		require(tree["version"] && tree["version"].IsScalar(), "The staged "
			"authored tileset at " + authored.string() + " declares no scalar "
			"`version`, so there is nothing here to make its loader refuse");
		auto const shipped = tree["version"].as<int>();
		require(shipped == 1 || shipped == 2, "The staged authored tileset at "
			+ authored.string() + " is already at version "
			+ std::to_string(shipped) + ", which its loader refuses, so "
			"'breaking' it here would prove nothing about a break");
		tree["version"] = shipped + 10;
		saveStagedTilesetTree(authored, tree);
	}

	// One object-shaped viewport slot, named every way a check needs it.
	struct ObjectSlotProbe
	{
		char const* label;    // what the reload report calls the slot
		char const* atlas;    // the staged sheet its tileset is cut from
		char const* authored; // the staged authored tileset it reads
		char const* prefix;   // its lines in a whole-quadruple snapshot
		std::string pf::render::ViewportAtlasSlots::* diagnostic;
	};

	// One object-shaped slot's lines out of a whole-quadruple snapshot, so a
	// check compares the one slot it broke and not the four slots' worth of
	// lines it never touched. The snapshot reads each slot through the
	// surface the renderer draws with - `objectTileArtwork` for the Objects
	// slot, the sprite-size lookups for the Agent and Furniture slots - so
	// two of these that agree line for line had the same artwork installed,
	// and the first line that differs says which tile and how.
	std::vector<std::string> slotLinesOf(std::vector<std::string> const& snapshot,
		std::string const& prefix)
	{
		std::vector<std::string> lines;
		for (auto const& line : snapshot)
			if (line.rfind(prefix, 0) == 0) lines.push_back(line);
		require(!lines.empty(), "A snapshot holds no line beginning '" + prefix
			+ "', so the slot this check is about was never in it");
		return lines;
	}

	// The first line of a slot's snapshot that says `<absent>`, empty when
	// every tile resolves. A check that started from a slot holding nothing
	// could not tell a preserved picture from a lost one.
	std::string firstAbsentLineOf(std::vector<std::string> const& lines)
	{
		for (auto const& line : lines)
			if (line.find("<absent>") != std::string::npos) return line;
		return {};
	}

	// The first difference between two snapshots of one slot, spelled out
	// for a failure message that has to say which tile moved rather than
	// that one did.
	std::string slotDifference(std::vector<std::string> const& before,
		std::vector<std::string> const& after)
	{
		if (before.size() != after.size())
			return "<" + std::to_string(before.size()) + " line(s) became "
				+ std::to_string(after.size()) + ">";
		for (std::size_t index = 0; index < before.size(); ++index)
			if (before[index] != after[index])
				return before[index] + "   ->   " + after[index];
		return {};
	}

	// AC: a reload where an object tileset's own `create()` throws leaves
	// that slot's installed artwork exactly what it was, and still reports
	// the failure.
	//
	// The break is made after the slot has installed cleanly, so the check
	// starts from artwork that exists and would be lost. The reload is then
	// required to do the two things the ticket asks of it: keep the
	// picture, and tell somebody the picture could not be re-read.
	void requireObjectSlotSurvivesItsBrokenTileset(smoke::Context const& context,
		std::string const& tag, ObjectSlotProbe const& probe)
	{
		ClearInstalledTilesets guard;
		ReloadedWorld world { context, tag };
		auto const entries = manifestEntries(YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string()));
		auto const snapshot = [&entries]()
		{
			return captureInstalledQuadruple(entries);
		};

		auto const before = slotLinesOf(snapshot(), probe.prefix);
		require(firstAbsentLineOf(before).empty(), "The '"
			+ std::string(probe.label) + "' slot does not start this check "
			"holding artwork for every tile its sheet declares - '"
			+ firstAbsentLineOf(before) + "' - so there is nothing here for a "
			"failed reload to keep, and the check would pass on an empty slot");

		breakTilesetCreate(world.staged.directory() / probe.authored);

		ReloadObserver observer;
		auto const reload = pf::render::reloadViewportArtwork(
			world.staged.manager(), world.installer, world.slots,
			observer.callback());
		auto const tilesetName = world.staged.slotName(probe.atlas);

		// The break reached the resource it was aimed at: the refresh
		// destroyed the tileset, its `create()` threw, and it came back
		// holding nothing. This is the state the install used to write.
		auto resource = std::dynamic_pointer_cast<pf::render::ObjectTilesetResource>(
			world.staged.manager().getResource(tilesetName));
		require(resource != nullptr, "The staged '" + tilesetName + "' is not "
			"an `ObjectTilesetResource`, so this check broke something other "
			"than the resource the '" + std::string(probe.label) + "' slot "
			"reads");
		require(resource->tileset().sprites.empty(), "The staged '" + tilesetName
			+ "' resource still holds " + std::to_string(resource->tileset().sprites.size())
			+ " sprite(s) after its `create()` was broken, so the reload never "
			"reached the failure this check is about");
		require(observer.times(tilesetName) == 1, "The refresh "
			"did not try to re-create '" + tilesetName + "', so the failure "
			"this check reports came from somewhere else");

		// AC: the slot still reports the failure, on the slot itself and in
		// the one-line report the reload hands to whoever pressed the button.
		require(!reload.clean(), "The '" + std::string(probe.label)
			+ "' tileset's own `create()` threw and the reload still reported "
			"itself clean, so a slot that could not be re-read was counted as "
			"having come back");
		require(!(world.slots.*probe.diagnostic).empty(), "The '"
			+ std::string(probe.label) + "' slot's own diagnostic came back "
			"empty, so the Artwork panel would show nothing wrong with a slot "
			"whose tileset could not be read");
		require(reload.diagnostic().find(probe.label) != std::string::npos,
			"The reload report does not name the '" + std::string(probe.label)
			+ "' slot: " + reload.diagnostic());
		require(reload.diagnostic().find("Unsupported object tileset version")
			!= std::string::npos, "The reload report does not carry the "
			"loader's own reason: " + reload.diagnostic());

		// AC: the artwork is exactly what it was. Every tile the slot
		// resolved before still resolves, at the same region, offset and
		// drawn size, and no tile changed.
		auto const after = slotLinesOf(snapshot(), probe.prefix);
		require(firstAbsentLineOf(after).empty(), "The '" + std::string(probe.label)
			+ "' slot lost a tile across a reload whose tileset could not be "
			"re-read - '" + firstAbsentLineOf(after) + "' - which is the "
			"wipe #1144 is about: the slot was handed the empty set the "
			"resource was left holding instead of keeping the artwork it had");
		require(slotDifference(before, after).empty(), "The '"
			+ std::string(probe.label) + "' slot's installed artwork changed "
			"across a reload whose tileset could not be re-read: "
			+ slotDifference(before, after));

		// The other two object slots came back clean, which is what makes
		// this one slot's own failure and not the pass's.
		for (auto const& slot : reload.slots)
			if (slot.name != std::string(probe.label))
				require(slot.diagnostic.empty(), "The '" + slot.name
					+ "' slot reported a failure across a reload that broke "
					"only the '" + std::string(probe.label) + "' tileset: "
					+ slot.diagnostic);
	}

	void aFailedObjectTilesetLeavesTheObjectsSlotExactlyAsItWas(
		smoke::Context const& context)
	{
		requireObjectSlotSurvivesItsBrokenTileset(context,
			"reload-broken-objects-tileset",
			{ "Objects", "ObjectAtlas", "textures/objects-new.tileset.yaml",
				"objects/", &pf::render::ViewportAtlasSlots::objectDiagnostic });
	}

	void aFailedAgentTilesetLeavesTheAgentSlotExactlyAsItWas(
		smoke::Context const& context)
	{
		requireObjectSlotSurvivesItsBrokenTileset(context,
			"reload-broken-agent-tileset",
			{ "Agent", "AgentAtlas", "textures/agents-new.tileset.yaml",
				"agent/", &pf::render::ViewportAtlasSlots::agentDiagnostic });
	}

	void aFailedFurnitureTilesetLeavesTheFurnitureSlotExactlyAsItWas(
		smoke::Context const& context)
	{
		requireObjectSlotSurvivesItsBrokenTileset(context,
			"reload-broken-furniture-tileset",
			{ "Furniture", "FurnitureAtlas",
				"textures/furniture-new.tileset.yaml", "furniture/",
				&pf::render::ViewportAtlasSlots::furnitureDiagnostic });
	}

	// AC: a throw deeper in the chain still re-pairs the slot from the
	// tileset it still holds, unchanged from today.
	//
	// The `TextFile` is the first dependency the walk refreshes, so a
	// failure there stops the walk before it reaches the tileset: the
	// resource is never destroyed, keeps the set it parsed at start-up, and
	// the reload pairs that against the sheet it still has and writes it.
	// The picture is re-installed rather than preserved by omission, and the
	// failure is still reported.
	void aFailureDeeperInTheChainRePairsTheObjectSlotFromWhatItStillHolds(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		ReloadedWorld world { context, "reload-broken-object-textfile" };
		auto const entries = manifestEntries(YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string()));

		auto const before = slotLinesOf(captureInstalledQuadruple(entries),
			"objects/");
		require(firstAbsentLineOf(before).empty(), "The Objects slot does not "
			"start this check holding artwork for every tile ObjectAtlas "
			"declares, so there is nothing here to re-pair");

		// The authored file goes away. The tileset's `create()` is never
		// reached, because the read of the file it would parse is what fails.
		auto const authored = world.staged.directory()
			/ "textures/objects-new.tileset.yaml";
		require(std::filesystem::exists(authored), "The staged authored "
			"Objects tileset is not there to remove, so this check cannot "
			"break the chain above the tileset");
		std::filesystem::remove(authored);

		ReloadObserver observer;
		auto const reload = pf::render::reloadViewportArtwork(
			world.staged.manager(), world.installer, world.slots,
			observer.callback());

		require(!reload.clean(), "The Objects tileset's `TextFile` could not "
			"be read and the reload still reported itself clean");
		require(!(world.slots.*&pf::render::ViewportAtlasSlots::objectDiagnostic)
			.empty(), "The Objects slot's own diagnostic came back empty, so "
			"the Artwork panel would show nothing wrong with a tileset whose "
			"file could not be read");
		require(reload.diagnostic().find("Could not read in data stream")
			!= std::string::npos, "The reload report does not carry the "
			"read failure it died on: " + reload.diagnostic());

		// The resource was never destroyed, so it still holds the set it
		// parsed at start-up. This is the difference between this failure
		// and the tileset's own `create()` throwing, and it is why the slot
		// can be re-paired here at all.
		auto resource = std::dynamic_pointer_cast<pf::render::ObjectTilesetResource>(
			world.staged.manager().getResource(
				world.staged.slotName("ObjectAtlas")));
		require(resource != nullptr && !resource->tileset().sprites.empty(),
			"The Objects tileset resource came back empty from a failure that "
			"stopped above it, so the reload had nothing to re-pair and the "
			"artwork below is not evidence of anything");

		// And the slot still resolves every tile it resolved before.
		auto const after = slotLinesOf(captureInstalledQuadruple(entries),
			"objects/");
		require(firstAbsentLineOf(after).empty(), "The Objects slot lost a "
			"tile - '" + firstAbsentLineOf(after) + "' - across a reload that "
			"failed above the tileset and had its artwork to re-pair from");
		require(slotDifference(before, after).empty(), "The Objects slot's "
			"installed artwork changed across a reload that failed above the "
			"tileset: " + slotDifference(before, after));
	}

	// AC: a subsequent good reload restores the slot normally.
	//
	// What the break broke was the resource behind the slot, so that is what
	// "normally" is measured against: the recovery pass is required to
	// actually re-create the tileset - not skip it - to bring the set back
	// whole rather than part-way, to report no failure, to clear the failure
	// the broken pass left on the slot, and to leave the slot carrying the
	// picture it carried before any of this. A pass that recovered by never
	// trying, or that came back with a thinner set than the one that shipped,
	// fails here.
	//
	// The slot's own picture is the one thing that never moves across the
	// whole check, which is the point: the guarantee held through the break,
	// and the repair put the thing behind it back where it belonged.
	void aGoodReloadAfterABrokenOneRestoresTheObjectSlotNormally(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		ReloadedWorld world { context, "reload-recovered-objects" };
		auto const entries = manifestEntries(YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string()));
		auto const authored = world.staged.directory()
			/ "textures/objects-new.tileset.yaml";
		auto const tilesetName = world.staged.slotName("ObjectAtlas");
		auto const resourceNow = [&world, &tilesetName]
		{
			return std::dynamic_pointer_cast<pf::render::ObjectTilesetResource>(
				world.staged.manager().getResource(tilesetName));
		};

		auto const before = slotLinesOf(captureInstalledQuadruple(entries),
			"objects/");
		auto const shipped = resourceNow();
		require(shipped != nullptr && !shipped->tileset().sprites.empty(),
			"The '" + tilesetName + "' resource starts this check holding "
			"nothing, so there is no set here for a break to lose and a "
			"recovery to bring back");
		auto const shippedCount = shipped->tileset().sprites.size();

		breakTilesetCreate(authored);
		auto const broken = pf::render::reloadViewportArtwork(
			world.staged.manager(), world.installer, world.slots,
			ReloadObserver{}.callback());
		require(!broken.clean(), "The broken Objects reload reported itself "
			"clean, so there is no break here to recover from");
		require(resourceNow()->tileset().sprites.empty(), "The failed pass "
			"left the '" + tilesetName + "' resource holding its set, so this "
			"is not the broken state the recovery is measured against");

		// Repaired: the file back at the version its loader knows.
		auto tree = loadStagedTilesetTree(authored);
		tree["version"] = 2;
		saveStagedTilesetTree(authored, tree);

		ReloadObserver observer;
		auto const recovered = pf::render::reloadViewportArtwork(
			world.staged.manager(), world.installer, world.slots,
			observer.callback());

		require(recovered.clean(), "The repaired Objects reload reported a "
			"failure: " + recovered.diagnostic());
		require((world.slots.*&pf::render::ViewportAtlasSlots::objectDiagnostic)
			.empty(), "The repaired reload left the Objects slot's diagnostic set "
			"from the pass before it, so the panel would still show a failure "
			"that had been repaired");
		require(observer.times(tilesetName) == 1, "The repaired reload did not "
			"re-create '" + tilesetName + "', so it recovered by not trying "
			"rather than by succeeding");
		require(resourceNow()->tileset().sprites.size() == shippedCount, "The "
			"repaired reload brought back "
			+ std::to_string(resourceNow()->tileset().sprites.size())
			+ " sprite(s) into a set that shipped "
			+ std::to_string(shippedCount) + ", so the resource is not whole");

		// And the slot came back to exactly the picture it held before any
		// of this: the guarantee held through the break, and the repair put
		// the thing behind it back where it belonged.
		require(slotDifference(before,
			slotLinesOf(captureInstalledQuadruple(entries), "objects/")).empty(),
			"The Objects slot's artwork is not what it was after a clean "
			"recovery reload: " + slotDifference(before,
				slotLinesOf(captureInstalledQuadruple(entries), "objects/")));
	}

	// AC: a failure in one sheet names that sheet and does not stop the
	// other sheets reloading.
	//
	// The World's own sheet is the one that falls over. It is the sheet the
	// Sector slot carries, which is what makes the panel's own line
	// reachable from here: the slot's diagnostic is the string the Artwork
	// panel puts behind its label, and #1146 is about that line naming the
	// slot once. The Station sheet sits on the other side of the registry
	// and the three object-shaped slots sit after the whole Sector walk, so
	// everything the pass had left to do is required to have done it.
	void oneSheetFailingNamesItAndLeavesTheOthersReloading(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		ReloadedWorld world { context, "reload-one-sheet-fails" };
		breakTilesetCreate(world.staged.directory()
			/ "textures/sectors-new.tileset.yaml");

		ReloadObserver observer;
		auto const reload = pf::render::reloadViewportArtwork(
			world.staged.manager(), world.installer, world.slots,
			observer.callback());

		auto const report = reload.diagnostic();
		require(report.find("SectorAtlasTiles") != std::string::npos,
			"The reload report does not name the sheet that failed: " + report);
		require(reload.sector.sheets.size() == 2, "The reload walked "
			+ std::to_string(reload.sector.sheets.size()) + " Sector sheet(s) "
			"out of a registry holding 2, so it stopped at the one that failed");
		auto const* failed = reload.sector.find("SectorAtlasTiles");
		require(failed != nullptr && !failed->diagnostic.empty(),
			"The drawn sheet could not be re-read and the result recorded "
			"nothing against it: " + report);
		auto const* station = reload.sector.find("StationAtlasTiles");
		require(station != nullptr && station->diagnostic.empty(),
			"The Station Sector sheet did not reload after the drawn sheet's "
			"failure: "
			+ (station == nullptr ? std::string("it is not in the result")
				: station->diagnostic));
		require(reload.slots.size() == 3, "The pass reported "
			+ std::to_string(reload.slots.size()) + " object-shaped slot(s); it "
			"walks three, so a Sector failure cut one of them out of the pass");
		for (auto const& slot : reload.slots)
			require(slot.diagnostic.empty(), "The '" + slot.name + "' slot did "
				"not reload after a Sector sheet's failure, so one sheet took "
				"the rest of the pass down with it: " + slot.diagnostic);

		// AC (#1146): the Sector slot's panel line names the slot once, in
		// the shape the three object-shaped slots already use. The slot
		// holds the sheet's bare reason rather than the sheet-named line the
		// joined report makes, so the label the panel adds is the only
		// naming the author gets.
		require(world.slots.sectorDiagnostic == failed->diagnostic,
			"The Sector slot's diagnostic is not the bare reason the walk "
			"recorded for its sheet: '" + world.slots.sectorDiagnostic
			+ "' against '" + failed->diagnostic + "'");
		require(world.slots.sectorDiagnostic.rfind("SectorAtlasTiles: ", 0) != 0,
			"The Sector slot's diagnostic still carries the sheet-name prefix "
			"the reload used to write, so the panel's line names the sheet "
			"before it says anything: " + world.slots.sectorDiagnostic);
		auto const panelLine = editor::artworkSlotUnavailableText(
			editor::ArtworkSlot::Sector, world.slots.sectorDiagnostic);
		require(panelLine == "Sector Tileset unavailable: " + failed->diagnostic,
			"The Sector slot's panel line is not its own label once and then "
			"the reason: " + panelLine);

		// The report saying the others came back is one thing; the manager
		// having actually re-created them is the thing that says the pass
		// carried on rather than skipping them.
		require(observer.times("SectorAtlasTiles") == 1, "The drawn "
			"Sector sheet was refreshed " + std::to_string(
				observer.times("SectorAtlasTiles")) + " time(s) by a pass that "
			"was supposed to carry on past its own failure: " + observer.joined());
		require(observer.times("StationAtlasTiles") == 1, "The sheet on the "
			"far side of the registry was refreshed " + std::to_string(
				observer.times("StationAtlasTiles")) + " time(s) by a pass that "
			"was supposed to carry on past the drawn sheet's failure: "
			+ observer.joined());
		require(observer.times("ObjectAtlasTiles") == 1
			&& observer.times("AgentAtlasTiles") == 1
			&& observer.times("FurnitureAtlasTiles") == 1,
			"One of the three object-shaped slots was not re-created by the pass "
			"that was supposed to carry on: " + observer.joined());
	}

	// AC: two sheets cut from one image cause that image to be decoded
	// once per reload.
	//
	// The shipped manifest gives every sheet its own picture, so the
	// staged copy repoints the Agent sheet's `Image` at the Objects
	// picture - which is big enough to carry the Agent sheet's declared
	// regions - and the Objects slot and the Agent slot become two cuts of
	// one picture. The sharing is in the declared dependency list and in
	// nothing else: no file anywhere says anyone meant it, which is what
	// makes this the case a hand-ordered reload would have had to think of
	// and a walk over the resource's own list thinks of automatically.
	void twoSlotsCutFromOneImageDecodeThatImageOncePerReload(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		ReloadedWorld world { context, "reload-shared-image",
			[](YAML::Node& record)
			{
				if (!record["name"]) return;
				if (record["name"].as<std::string>() == "AgentAtlas")
					repointDependency(record, "Image", "ObjectAtlasImage");
			} };
		require(std::filesystem::exists(world.staged.directory()
			/ "textures/agents-new.png") == false, "The picture the Agent sheet "
			"was repointed away from was staged anyway, so this check could not "
			"tell a shared decode from a second picture sitting unused beside it");
		require(pngSize(world.staged.directory() / "textures/objects-new.png")
			.first >= 596, "The picture the Agent sheet now shares is narrower "
			"than the Agent sheet's widest declared region, so the sharing is "
			"not actually possible and this check proves nothing");

		ReloadObserver observer;
		auto const reload = pf::render::reloadViewportArtwork(
			world.staged.manager(), world.installer, world.slots,
			observer.callback());
		require(reload.clean(), "Reloading two slots cut from one picture "
			"reported: " + reload.diagnostic());

		require(observer.times("ObjectAtlasImage") == 1, "Two viewport slots "
			"cut from one image and the reload decoded it " + std::to_string(
				observer.times("ObjectAtlasImage")) + " times. A decode is the "
			"most expensive thing a reload does, and one reload is one decode "
			"between them: " + observer.joined());
		require(observer.times("AgentAtlasImage") == 0, "The picture the Agent "
			"sheet was repointed away from was decoded, though nothing in the "
			"staged graph reaches it: " + observer.joined());
		// Sharing a picture is not sharing a sheet. Each `ImageSet` still has
		// to be rebuilt over the picture it now points at, and each slot
		// still has to be re-paired with its own tileset.
		require(observer.times("ObjectAtlas") == 1 && observer.times("AgentAtlas") == 1,
			"One of the two sheets that share a picture was not itself rebuilt: "
			+ observer.joined());
		require(observer.times("ObjectAtlasTiles") == 1
			&& observer.times("AgentAtlasTiles") == 1,
			"One of the two tilesets was not rebuilt over its sheet: "
			+ observer.joined());
	}

	// The text of one function, from its signature to the brace that closes
	// it. Brace-matched rather than line-counted, because the body is the
	// thing being read and a comment or a blank line must not change what
	// the check sees.
	std::string functionBody(std::string const& source, std::string const& signature)
	{
		auto const at = source.find(signature);
		require(at != std::string::npos, "The source read holds no `"
			+ signature + "`, so the seam this check is about has moved");
		auto const open = source.find('{', at);
		require(open != std::string::npos, "No opening brace after `"
			+ signature + "`");
		int depth = 0;
		for (auto i = open; i < source.size(); ++i)
		{
			if (source[i] == '{') ++depth;
			else if (source[i] == '}' && --depth == 0)
				return source.substr(at, i - at + 1);
		}
		require(false, "No closing brace for `" + signature + "`");
		return {};
	}

	// AC: the check drives the same seam the editor's Reload Artwork button
	// drives.
	//
	// Every check above calls `pf::render::reloadViewportArtwork()` and is
	// therefore only the same seam as the button if the stack's function is
	// nothing but that call. If it grew a refresh of its own - a pair of
	// hand-ordered calls, a `refreshResource` it thought it needed - the
	// checks above would keep passing while the button drove something
	// else, and that is exactly the drift #1136 and #1137 exist to end. So
	// the delegation is asserted rather than assumed, by reading the stack's
	// own source: it is the only way to pin the seam without a GL context
	// to build the stack in.
	void theReloadArtworkButtonDrivesThisPass(smoke::Context const& context)
	{
		std::ifstream input(context.fixture("pf-render/src/WorldRenderStack.cpp"));
		require(bool(input), "Could not read the render stack's source");
		auto const source = std::string { std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>() };

		auto const entry = functionBody(source, "std::string reloadWorldArtwork()");
		require(entry.find("reloadImageSets()") != std::string::npos,
			"`reloadWorldArtwork()`, which is what the Reload Artwork button "
			"calls, no longer goes to `reloadImageSets()`: " + entry);

		auto const body = functionBody(source, "std::string reloadImageSets()");
		require(body.find("reloadViewportArtwork") != std::string::npos,
			"`WorldRenderStack::reloadImageSets()` no longer calls "
			"`pf::render::reloadViewportArtwork`, so the Reload Artwork button "
			"drives a pass these checks do not: " + body);
		require(body.find("refresh") == std::string::npos,
			"`WorldRenderStack::reloadImageSets()` refreshes something itself "
			"instead of leaving the whole chain to the shared pass: " + body);
		require(source.find("refreshTilesetChain") == std::string::npos,
			"The hand-ordered tileset chain refresh is still named in the render "
			"stack's source. #1137 moved the reload onto the dependency walk "
			"and the old function was deleted with it.");
	}

	// ------------------------------------------------------------------
	// #1097 - the Sector sheet holdings release what nothing binds.
	//
	// `WorldRenderStack` holds every Sector sheet it took up beyond the one
	// its Sector slot carries - any sheet a recorded Sector batch bound
	// itself to (#1089), and any other name it has taken up for a draw.
	// Until #1097 the only thing that let any of them go was the stack's
	// destructor, so a sheet nothing bound any more left its resource held.
	// The holding half of that moved
	// into `pf::render::SectorSheetHoldings`, which needs no GL context,
	// and that is what these checks drive: the same acquire and the same
	// release the stack runs, against a real resource manager over the
	// shipped manifest.
	//
	// The half that cannot be driven here is the batch drop - a batch is a
	// GPU object, and the stack is the only place one exists. What the checks
	// below pin is the release contract the stack relies on when it drops
	// the binding batches and calls `release()` with the answer: what comes
	// down, what stays up, and that one held sheet means exactly one
	// reference handed back.
	// ------------------------------------------------------------------

	// The staged atlas pair every check below works from: the World's own
	// Sector sheet and the Station sheet installed beside it. Each check
	// stages it under its own tag, so no check reads a directory another one
	// had still to write.
	struct StagedSheets
	{
		StagedAtlasDirectory staged;
		StagedSheets(smoke::Context const& context, std::string const& tag)
			: staged(context, tag, { "SectorAtlas", "StationAtlas" })
		{
		}

		resources::ResourceManager& manager() const { return staged.manager(); }
	};

	// A resource the check acquired by hand, handed back on the way out so a
	// throw part-way through a check cannot leave a second holder standing on
	// the manager.
	struct ExtraHolder
	{
		~ExtraHolder()
		{
			if (!resource) return;
			try { manager->releaseResource(resource); }
			catch (std::exception const&) {}
			resource.reset();
		}

		resources::ResourceManager* manager{};
		resources::ResourcePtr resource;
	};

	// Whether a sheet this stack took up has come back down. "Down" is
	// unloaded: the manager has given up the loaded state, which for an
	// `Image` means the decoded sheet and its MPP texture go with it.
	// Willpower keeps a released resource *created* until something destroys
	// it, and destroying is the manager's and the Map guard's business
	// (#1092), not the holdings' - the render stack releases and lets its
	// own teardown take the GPU objects down.
	bool isDown(resources::ResourceManager& manager,
		resources::ResourcePtr const& resource)
	{
		return resource && !manager.isResourceLoaded(resource);
	}

	std::string heldText(std::vector<std::string> const& names)
	{
		std::string text;
		for (auto const& name : names)
		{
			if (!text.empty()) text += ", ";
			text += name;
		}
		return text.empty() ? std::string("<none>") : text;
	}

	// An unbound sheet is named by `unbound`, is still up until `release`
	// is called with that answer, and is down once it has been.
	void anUnboundSheetIsReleasedAndComesDown(smoke::Context const& context)
	{
		StagedSheets sheets(context, "holdings-release");
		auto& manager = sheets.manager();
		pf::render::SectorSheetHoldings holdings;

		auto const held = holdings.hold(manager, "StationAtlasTiles");
		require(held != nullptr, "Holding the Station Sector sheet produced no "
			"resource, so there was nothing here for the release to give back");
		require(manager.isResourceLoaded(held) && manager.isResourceCreated(held),
			"The held Station Sector sheet is not loaded and created, so it was "
			"never actually taken up and coming down would prove nothing (#1097)");
		require(holdings.holds("StationAtlasTiles") && holdings.size() == 1,
			"The holdings do not report the sheet they took up: "
			+ heldText(holdings.names()));

		// The question is asked, not acted on. A caller that has to put its
		// GPU bindings down first would have nothing to put down if asking
		// were the same as releasing.
		auto const going = holdings.unbound({});
		require(going == std::vector<std::string>{ "StationAtlasTiles" },
			"An unbound sheet was not named as releasable: " + heldText(going));
		require(manager.isResourceLoaded(held), "Asking which sheets are unbound "
			"released one with it; the answer has to arrive before the release so "
			"the caller can drop the batches binding it (#1097)");

		require(holdings.release(manager, going) == 1,
			"Releasing one unbound sheet gave back "
			+ std::to_string(holdings.size()) + " reference(s), not one");
		require(!holdings.holds("StationAtlasTiles") && holdings.empty(),
			"The holdings still report a sheet that was released: "
			+ heldText(holdings.names()));
		require(isDown(manager, held), "The released Station Sector sheet is still "
			"loaded or created, so the release handed back no reference the "
			"manager counted (#1097)");
	}

	// A sheet a Layer still binds is not releasable, and releasing the rest
	// leaves it exactly where it was.
	void aStillBoundSheetIsKeptAndOnlyTheUnboundOneGoes(smoke::Context const& context)
	{
		StagedSheets sheets(context, "holdings-still-bound");
		auto& manager = sheets.manager();
		pf::render::SectorSheetHoldings holdings;

		auto const worldSheet = holdings.hold(manager, "SectorAtlasTiles");
		auto const alternateSheet = holdings.hold(manager, "StationAtlasTiles");
		require(worldSheet != nullptr && alternateSheet != nullptr && holdings.size() == 2,
			"Two Sector sheets were not both taken up: " + heldText(holdings.names()));

		// The World's own sheet is still bound; the Layer's is not.
		auto const going = holdings.unbound({ "SectorAtlasTiles" });
		require(going == std::vector<std::string>{ "StationAtlasTiles" },
			"Unbinding one of two held sheets named " + heldText(going)
			+ "; a still-bound sheet was offered up for release, or the unbound "
			"one was left out (#1097)");

		require(holdings.release(manager, going) == 1,
			"Releasing one of two held sheets did not give back exactly one");
		require(holdings.names() == std::vector<std::string>{ "SectorAtlasTiles" },
			"The holdings are " + heldText(holdings.names())
			+ " after releasing the unbound sheet; the still-bound one went with it, "
			"or the unbound one stayed");
		require(manager.isResourceLoaded(worldSheet),
			"The still-bound Sector sheet came down with the unbound one, so a "
			"release that names one sheet took down a sheet somebody still binds "
			"(#1097)");
		require(isDown(manager, alternateSheet),
			"The unbound Station Sector sheet is still standing after its release, "
			"which is the gap #1097 closes");
	}

	// The release gives back this holder's reference and no more: a sheet
	// somebody else also holds stays up, and comes down when that holder
	// lets go. The same unload symmetry the Map load guard keeps (#1092).
	void aSecondHolderKeepsTheSheetUpWhenThisOneLetsGo(
		smoke::Context const& context)
	{
		StagedSheets sheets(context, "holdings-second-holder");
		auto& manager = sheets.manager();
		pf::render::SectorSheetHoldings holdings;
		ExtraHolder other{&manager, manager.acquireResource("StationAtlasTiles")};
		require(other.resource != nullptr, "The manager acquired no Station Sector "
			"sheet for the second holder");
		manager.createResource(other.resource);
		manager.loadResource(other.resource);

		auto const held = holdings.hold(manager, "StationAtlasTiles");
		require(held != nullptr && manager.isResourceLoaded(held),
			"The Station Sector sheet was not taken up for the holdings");

		require(holdings.release(manager, { "StationAtlasTiles" }) == 1,
			"Releasing the held Station sheet reported nothing released");
		require(manager.isResourceLoaded(other.resource),
			"Releasing the sheet took it down under a holder that still holds it, "
			"which is the one thing a Sector sheet release must never do (#1097)");

		auto const extra = other.resource;
		other.resource.reset();
		manager.releaseResource(extra);
		require(isDown(manager, held), "The last holder of the Station Sector "
			"sheet did not bring it down, so the holdings' release was not the "
			"balanced half of its acquire (#1097)");
	}

	// Asking for a name already held takes no second reference: the sheet
	// comes down on one release, which is the only way a held sheet can be
	// given back at all.
	void holdingTheSameNameTwiceTakesOneReferenceAndComesDownOnce(
		smoke::Context const& context)
	{
		StagedSheets sheets(context, "holdings-held-twice");
		auto& manager = sheets.manager();
		pf::render::SectorSheetHoldings holdings;

		auto const first = holdings.hold(manager, "StationAtlasTiles");
		auto const second = holdings.hold(manager, "StationAtlasTiles");
		require(first == second, "Holding the same sheet twice returned two "
			"different resources");
		require(holdings.size() == 1, "Holding the same sheet twice left "
			+ std::to_string(holdings.size()) + " held sheets; a sheet held twice "
			"by one stack is a sheet that never comes down (#1091)");

		require(holdings.releaseAll(manager) == 1,
			"Releasing a sheet held twice needed more than one release to give it "
			"back, so the second ask put a reference on the manager that nothing "
			"could return (#1097)");
		require(isDown(manager, first), "The Station Sector sheet is still standing "
			"after the one release that should have been enough for it");
	}

	// A name that is not a Sector tileset is refused, and the refusal leaves
	// nothing held under it - the acquisition goes back before the throw.
	// The Sector holdings take the tileset resource, since that is the name
	// the slot keys by (#1133).
	void aResourceOfTheWrongKindIsRefusedAndLeavesNothingHeld(
		smoke::Context const& context)
	{
		StagedSheets sheets(context, "holdings-wrong-kind");
		auto& manager = sheets.manager();
		pf::render::SectorSheetHoldings holdings;

		// `SectorAtlasImage` is staged here and is a real shipped resource -
		// the `Image` the Sector sheet cuts its regions from. It is exactly
		// the wrong kind to hold as a Sector sheet: the holdings take the
		// tileset, not the pixels the tileset is cut from.
		std::string refusal;
		try
		{
			holdings.hold(manager, "SectorAtlasImage");
			require(false, "Holding an `Image` as a Sector sheet was accepted");
		}
		catch (std::exception const& error) { refusal = error.what(); }
		require(refusal.find("not a SectorTileset") != std::string::npos,
			"The refusal of a wrong-kind Sector sheet does not say what was wrong "
			"with it: " + refusal);
		require(holdings.empty(), "A refused Sector sheet is held anyway: "
			+ heldText(holdings.names()));
		auto const image = manager.getResource("SectorAtlasImage");
		require(isDown(manager, image), "The wrong-kind resource was left loaded "
			"or created by the refusal that should have handed its acquisition "
			"back before throwing (#1097)");
	}

	// `releaseAll` brings every held sheet down, which is what the render
	// stack's destructor calls on the way to the manager that handed them
	// out.
	void releaseAllBringsEveryHeldSheetDown(smoke::Context const& context)
	{
		StagedSheets sheets(context, "holdings-release-all");
		auto& manager = sheets.manager();
		pf::render::SectorSheetHoldings holdings;

		auto const worldSheet = holdings.hold(manager, "SectorAtlasTiles");
		auto const alternateSheet = holdings.hold(manager, "StationAtlasTiles");
		require(holdings.size() == 2, "Two Sector sheets were not both taken up: "
			+ heldText(holdings.names()));
		require(holdings.releaseAll(manager) == 2,
			"Releasing two held sheets gave back something other than two");
		require(holdings.empty(), "Held sheets survived `releaseAll`: "
			+ heldText(holdings.names()));
		require(isDown(manager, worldSheet) && isDown(manager, alternateSheet),
			"A held Sector sheet survived `releaseAll` still loaded or created, so "
			"the stack's teardown would leave artwork standing after the stack that "
			"took it up was gone (#1097)");
	}
}

void render_smoke::registerAtlasInstallPath(std::vector<smoke::Check>& checks)
{
	checks.push_back({ "atlasInstall/everyRegisteredImageSetInstallsFromTheShippedManifest",
		isolated<everyRegisteredImageSetInstallsFromTheShippedManifest> });
	checks.push_back({ "atlasInstall/theInstalledRegionIsTheImageSetsNotTheTilesets",
		isolated<theInstalledRegionIsTheImageSetsNotTheTilesets> });
	checks.push_back({ "atlasInstall/aRegionEscapingTheAtlasImageIsNeverLoadable",
		isolated<aRegionEscapingTheAtlasImageIsNeverLoadable> });
	checks.push_back({ "atlasInstall/aManifestTileTheAuthoredTilesetNeverDefinesIsRefused",
		isolated<aManifestTileTheAuthoredTilesetNeverDefinesIsRefused> });
	checks.push_back({ "atlasInstall/everyViewportAtlasMatchesItsTilesetNameForName",
		isolated<everyViewportAtlasMatchesItsTilesetNameForName> });
	checks.push_back({ "atlasInstall/theFourSlotsInstallThroughTheRenderStacksPass",
		isolated<theFourSlotsInstallThroughTheRenderStacksPass> });
	checks.push_back({ "atlasInstall/aMissingAtlasLeavesItsSlotEmptyAndReported",
		isolated<aMissingAtlasLeavesItsSlotEmptyAndReported> });
	checks.push_back({ "atlasInstall/aBadObjectsAtlasRefusesAMandatoryInstall",
		isolated<aBadObjectsAtlasRefusesAMandatoryInstall> });
	checks.push_back({ "atlasInstall/theInstallReadsNoFiles",
		isolated<theInstallReadsNoFiles> });
	checks.push_back({ "atlasInstall/everyShippedAgentPoseTileResolvesInTheInstalledAgentAtlas",
		isolated<everyShippedAgentPoseTileResolvesInTheInstalledAgentAtlas> });
	checks.push_back({ "atlasInstall/everyShippedFurnitureTileResolvesInTheInstalledFurnitureAtlas",
		isolated<everyShippedFurnitureTileResolvesInTheInstalledFurnitureAtlas> });
	checks.push_back({ "atlasInstall/installedSectorSheetsAreKeyedByAtlasName",
		isolated<installedSectorSheetsAreKeyedByAtlasName> });
	checks.push_back({ "atlasInstall/aSheetInstalledAlongsideNeverTakesTheDrawnSheet",
		isolated<aSheetInstalledAlongsideNeverTakesTheDrawnSheet> });
	checks.push_back({ "atlasInstall/theDrawPathDrawsTheSheetInstalledLast",
		isolated<theDrawPathDrawsTheSheetInstalledLast> });
	checks.push_back({ "atlasInstall/aDrawHelperDrawsTheSheetItIsHanded",
		isolated<aDrawHelperDrawsTheSheetItIsHanded> });
	checks.push_back({ "atlasInstall/aRefusedSectorSheetInstallReplacesItsEntryAndReports",
		isolated<aRefusedSectorSheetInstallReplacesItsEntryAndReports> });
	checks.push_back({ "atlasInstall/aSectorTriangleCarriesTheSheetItWasDrawnFrom",
		isolated<aSectorTriangleCarriesTheSheetItWasDrawnFrom> });
	checks.push_back({ "atlasInstall/everySectorTriangleInAMultiLayerFrameNamesTheDrawnSheet",
		isolated<everySectorTriangleInAMultiLayerFrameNamesTheDrawnSheet> });
	checks.push_back({ "atlasInstall/theSectorSlotTakesItsSheetFromItsTilesetsDependency",
		isolated<theSectorSlotTakesItsSheetFromItsTilesetsDependency> });
	checks.push_back({ "artworkReload/aChangedSecondSheetIsPickedUp",
		isolated<reloadPicksUpAChangedSecondSheet> });
	checks.push_back({ "artworkReload/theAuthoredTilesetIsReread",
		isolated<reloadRereadsTheAuthoredTileset> });
	checks.push_back({ "artworkReload/oneReloadPicksUpAnEditedPngAndAnEditedTileset",
		isolated<oneReloadPicksUpAnEditedPngAndAnEditedTileset> });
	checks.push_back({ "artworkReload/theDrawnSheetIsStillTheDrawnSheetAfterAReload",
		isolated<theDrawnSheetIsStillTheDrawnSheetAfterAReload> });
	checks.push_back({ "artworkReload/aRefusedRepairingLeavesTheSheetExactlyAsItWas",
		isolated<aRefusedRepairingLeavesTheSheetExactlyAsItWas> });
	checks.push_back({ "artworkReload/aFailedObjectTilesetLeavesTheObjectsSlotExactlyAsItWas",
		isolated<aFailedObjectTilesetLeavesTheObjectsSlotExactlyAsItWas> });
	checks.push_back({ "artworkReload/aFailedAgentTilesetLeavesTheAgentSlotExactlyAsItWas",
		isolated<aFailedAgentTilesetLeavesTheAgentSlotExactlyAsItWas> });
	checks.push_back({ "artworkReload/aFailedFurnitureTilesetLeavesTheFurnitureSlotExactlyAsItWas",
		isolated<aFailedFurnitureTilesetLeavesTheFurnitureSlotExactlyAsItWas> });
	checks.push_back({ "artworkReload/aFailureDeeperInTheChainRePairsTheObjectSlotFromWhatItStillHolds",
		isolated<aFailureDeeperInTheChainRePairsTheObjectSlotFromWhatItStillHolds> });
	checks.push_back({ "artworkReload/aGoodReloadAfterABrokenOneRestoresTheObjectSlotNormally",
		isolated<aGoodReloadAfterABrokenOneRestoresTheObjectSlotNormally> });
	checks.push_back({ "artworkReload/oneSheetFailingNamesItAndLeavesTheOthersReloading",
		isolated<oneSheetFailingNamesItAndLeavesTheOthersReloading> });
	checks.push_back({ "artworkReload/twoSlotsCutFromOneImageDecodeThatImageOncePerReload",
		isolated<twoSlotsCutFromOneImageDecodeThatImageOncePerReload> });
	checks.push_back({ "artworkReload/theReloadArtworkButtonDrivesThisPass",
		isolated<theReloadArtworkButtonDrivesThisPass> });
	checks.push_back({ "sheetHoldings/anUnboundSheetIsReleasedAndComesDown",
		isolated<anUnboundSheetIsReleasedAndComesDown> });
	checks.push_back({ "sheetHoldings/aStillBoundSheetIsKeptAndOnlyTheUnboundOneGoes",
		isolated<aStillBoundSheetIsKeptAndOnlyTheUnboundOneGoes> });
	checks.push_back({ "sheetHoldings/aSecondHolderKeepsTheSheetUpWhenThisOneLetsGo",
		isolated<aSecondHolderKeepsTheSheetUpWhenThisOneLetsGo> });
	checks.push_back({ "sheetHoldings/holdingTheSameNameTwiceTakesOneReferenceAndComesDownOnce",
		isolated<holdingTheSameNameTwiceTakesOneReferenceAndComesDownOnce> });
	checks.push_back({ "sheetHoldings/aResourceOfTheWrongKindIsRefusedAndLeavesNothingHeld",
		isolated<aResourceOfTheWrongKindIsRefusedAndLeavesNothingHeld> });
	checks.push_back({ "sheetHoldings/releaseAllBringsEveryHeldSheetDown",
		isolated<releaseAllBringsEveryHeldSheetDown> });
}
