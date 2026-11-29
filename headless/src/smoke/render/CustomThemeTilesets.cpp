// The custom themes are tileset resources, and two of them read one text
// file (#1135, spec #1129).
//
// #1132 and #1133 made the Sector tileset a resource and put it in a
// slot; #1134 did the same for the three canonical object atlases. This
// module does it for the three custom-theme sheets, which is where the
// shape earns its keep. `StationFurnitureAtlas` and `DoctorFemale1Atlas`
// are authored against the same object vocabulary, so both read
// `textures/objects.tileset.yaml`. Before the move that meant the install
// path opened the same file twice, once per theme, and nothing anywhere
// said the two reads were of one thing. After it, the file is a `TextFile`
// resource named for itself, both tilesets depend on that name, and the
// resource manager resolves a name into the one instance it holds under
// it. The sharing is a fact in the manifest instead of an accident of two
// identical paths.
//
// The naming follows from that. A `TextFile` is named by file, not by
// consumer: `ObjectsTilesetYaml`, not `StationFurnitureTilesetYaml`,
// because naming it after either theme would make the other's dependency
// a lie. A tileset is named `<AtlasName>Tiles`, because that is the name
// a viewport slot keys it by and the name an old save's bare atlas name
// migrates to.
//
// These three themes also carry the version 1 authored format, which is
// the other thing worth pinning. The resource type is the same one the
// version 2 canonical sets use - the version is a fact about the file,
// not about the resource - so a v1 set arriving through `SectorTileset`
// and `ObjectTileset` is the proof that the move asked nothing of the
// author. The v1 semantics that matter are pinned here rather than left
// implied: the sector set is the Old family with its seven surfaces and
// four boundary strips, and the object set declares no render semantics
// of its own, which is exactly why the Objects contract does not ask it
// the questions a v2 set has to answer.
//
// What is asserted:
//
//   * each themed tileset - `StationAtlasTiles`, `StationFurnitureAtlasTiles`,
//     `DoctorFemale1AtlasTiles` - resolves through the resource manager as
//     the tileset type its kind calls for, composite with no source of its
//     own, with its `Content` text and its `ImageSet` pairing intact;
//   * the two object themes' `Content` dependencies are the *same object*
//     in memory, not two `TextFile`s holding equal text, and the manager
//     holds exactly one resource under that name;
//   * what each themed tileset parsed matches an independent parse of the
//     same shipped file, and the version 1 facts - the sector family, the
//     surface and boundary names, the object set's silence about its own
//     render semantics - are what the shipped files state;
//   * each themed atlas installs into the slot that names it and draws: the
//     installed artwork covers every region the themed sheet declares, at
//     the pixels the manifest gives and with the semantics the tileset
//     carries;
//   * each of the four viewport slots switches between its default atlas
//     and a themed atlas and back, through the same install pass the
//     application runs, with no diagnostic either way and the newly
//     installed sheet the one that draws.

#include "Checks.h"

#include "AtlasInstall.h"
#include "AtlasInstallForTest.h"
#include "DrawTypes.h"
#include "ObjectTileset.h"
#include "SectorDrawSheet.h"
#include "SectorTileset.h"
#include "TileArtwork.h"
#include "TilesetResources.h"

#include <mpp/Logger.h>
#include <mpp/ResourceManager.h>
#include <willpower/application/resourcesystem/DirectoryResourceLocation.h>
#include <willpower/application/resourcesystem/ImageSetResource.h>
#include <willpower/application/resourcesystem/Resource.h>
#include <willpower/application/resourcesystem/ResourceManager.h>
#include <willpower/application/resourcesystem/TextFileResource.h>
#include <willpower/common/Logger.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{
	using smoke::require;
	namespace resources = wp::application::resourcesystem;

	// One custom-theme atlas: the tileset resource a slot names, the sheet
	// the manifest pairs it with, the `TextFile` its content comes from and
	// the file that text is read out of. Read out of the shipped manifest
	// rather than hardcoded as a chain, so a rename anywhere in it moves
	// these checks along instead of leaving them pointed at nothing.
	struct ThemedAtlas
	{
		std::string tileset;
		std::string sheet;
		std::string content;
		std::string contentLocation;
		// `sector` or `object`, following the atlas-set registry's kind.
		std::string kind;
	};

	std::vector<ThemedAtlas> customThemeAtlases()
	{
		return {
			{ "StationAtlasTiles", "StationAtlas", "SectorsTilesetYaml",
				"textures/sectors.tileset.yaml", "sector" },
			{ "StationFurnitureAtlasTiles", "StationFurnitureAtlas",
				"ObjectsTilesetYaml", "textures/objects.tileset.yaml", "object" },
			{ "DoctorFemale1AtlasTiles", "DoctorFemale1Atlas",
				"ObjectsTilesetYaml", "textures/objects.tileset.yaml", "object" },
		};
	}

	std::string tilesetTypeFor(std::string const& kind)
	{
		require(kind == "sector" || kind == "object", "A themed atlas was given a "
			"kind of '" + kind + "', which is neither 'sector' nor 'object'.");
		return kind == "sector" ? pf::render::kSectorTilesetType
			: pf::render::kObjectTilesetType;
	}

	std::string readFile(std::filesystem::path const& path)
	{
		std::ifstream input(path, std::ios::binary);
		require(bool(input), "Could not read " + path.string());
		return { std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>() };
	}

	// One `DependentResource` entry as the manifest spells it.
	struct DeclaredDependency
	{
		std::string id;
		std::string ref;
	};

	// A single dependency is spelled as a map and several as a sequence, so
	// both shapes are read rather than either assumed.
	std::vector<DeclaredDependency> declaredDependencies(YAML::Node const& record)
	{
		auto const readOne = [](YAML::Node const& entry) -> DeclaredDependency {
			DeclaredDependency dependency;
			if (entry["id"]) dependency.id = entry["id"].as<std::string>();
			if (entry["ref"]) dependency.ref = entry["ref"].as<std::string>();
			return dependency;
		};
		std::vector<DeclaredDependency> declared;
		auto const holder = record["DependentResources"];
		if (!holder.IsDefined() || !holder.IsMap()) return declared;
		auto const entries = holder["DependentResource"];
		if (!entries.IsDefined()) return declared;
		if (entries.IsSequence())
			for (auto const& entry : entries) declared.push_back(readOne(entry));
		else declared.push_back(readOne(entries));
		return declared;
	}

	// The record types a themed tileset's chain can pass through.
	std::set<std::string> const kAtlasTypes { "Image", "ImageSet", "TextFile",
		"ObjectTileset", "SectorTileset" };

	// A resource directory staged out of the shipped manifest, holding the
	// dependency closure of every named root and nothing else.
	class StagedAtlasRecords
	{
	public:
		StagedAtlasRecords(smoke::Context const& context, std::string const& tag,
			std::vector<std::string> const& roots)
			: mDirectory(context.temporaryRoot() / tag)
		{
			auto const shipped = YAML::LoadFile(
				context.fixture("resources/Resources.yaml").string());
			auto const section = shipped["Resources"];
			require(section.IsDefined(), "resources/Resources.yaml has no "
				"`Resources` section");
			auto const shippedRecords = section["Resource"];
			require(shippedRecords.IsDefined() && shippedRecords.IsSequence(),
				"resources/Resources.yaml declares no Resources/Resource "
				"sequence");

			std::map<std::string, YAML::Node> byName;
			for (auto const& entry : shippedRecords)
			{
				YAML::Node const record = entry;
				if (record.IsMap() && record["name"])
					byName[record["name"].as<std::string>()] = record;
			}

			std::vector<YAML::Node> chain;
			std::set<std::string> seen;
			std::vector<std::string> queue = roots;
			while (!queue.empty())
			{
				auto const name = queue.back();
				queue.pop_back();
				if (!seen.insert(name).second) continue;
				auto const found = byName.find(name);
				require(found != byName.end(), "The staged chain names no '"
					+ name + "' resource in the shipped manifest");
				chain.push_back(found->second);
				auto const type = found->second["type"];
				require(type.IsDefined() && type.IsScalar()
					&& kAtlasTypes.count(type.as<std::string>()),
					"The staged chain reached '" + name + "', whose type is "
					"outside the atlas family this module stages.");
				for (auto const& dependency : declaredDependencies(found->second))
					queue.push_back(dependency.ref);
			}

			// A sequence stores a raw pointer to each node pushed into it and
			// takes no share of the memory that owns that node, so this vector
			// owns the clones and is declared before the sequence writes them.
			std::vector<YAML::Node> owners;
			auto records = YAML::Node(YAML::NodeType::Sequence);
			for (auto const& record : chain)
			{
				owners.push_back(YAML::Clone(record));
				if (owners.back()["location"])
					mFiles.push_back(owners.back()["location"].as<std::string>());
				records.push_back(owners.back());
			}

			auto staged = YAML::Node(YAML::NodeType::Map);
			staged["Resources"]["Resource"] = records;
			std::filesystem::create_directories(mDirectory);
			{
				std::ofstream out(mDirectory / "Resources.yaml",
					std::ios::binary | std::ios::trunc);
				require(bool(out), "Could not write the staged manifest into "
					+ mDirectory.string());
				out << YAML::Dump(staged);
			}

			for (auto const& relative : mFiles)
			{
				auto const destination = mDirectory / relative;
				std::filesystem::create_directories(destination.parent_path());
				auto const source = context.fixture("resources/" + relative);
				require(std::filesystem::exists(source), "The staged manifest "
					"names '" + relative + "' and no such file ships.");
				std::filesystem::copy_file(source, destination,
					std::filesystem::copy_options::overwrite_existing);
			}
		}

		std::filesystem::path const& directory() const { return mDirectory; }

	private:
		std::filesystem::path mDirectory;
		std::vector<std::string> mFiles;
	};

	// A real resource manager over the staged records, built the way the
	// application builds its own, with the render module's tileset types
	// registered on top. No render system is passed and none is asked for:
	// creating and loading a tileset reads text and parses it, and the
	// `ImageSet` and `Image` beneath it declare their MPP resources
	// without a GPU.
	class AtlasResourceManager
	{
	public:
		explicit AtlasResourceManager(std::filesystem::path directory)
			: mDirectory(std::move(directory))
			, mRenderLogger()
			, mRenderResources(nullptr, &mRenderLogger)
			, mLogger()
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
			pf::render::registerTilesetResourceTypes(*mManager);
			mManager->addResourceLocation("Directory", mDirectory.string(),
				"Resources.yaml");
			mManager->scanLocations();
		}

		AtlasResourceManager(AtlasResourceManager const&) = delete;
		AtlasResourceManager& operator=(AtlasResourceManager const&) = delete;

		// The full trip a consumer takes: acquire, create, load.
		resources::ResourcePtr acquireCreatedAndLoaded(std::string const& name)
		{
			auto resource = mManager->acquireResource(name);
			require(resource != nullptr, "The resource manager acquired no '"
				+ name + "' resource");
			mAcquired.push_back(resource);
			mManager->createResource(resource);
			mManager->loadResource(resource);
			return resource;
		}

		resources::ResourceManager& manager() const { return *mManager; }

		~AtlasResourceManager()
		{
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

	// The four tilesets are process-global state and these checks install
	// into them. Each hands them back empty on the way out.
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

	// The `TextFile` one resource's `Content` dependency resolves to.
	std::shared_ptr<resources::TextFileResource> contentOf(
		resources::ResourcePtr const& resource)
	{
		return std::dynamic_pointer_cast<resources::TextFileResource>(
			resource->getDependentResource(pf::render::kTilesetContentDependency));
	}

	std::shared_ptr<resources::ImageSetResource> sheetOf(
		resources::ResourcePtr const& resource)
	{
		return std::dynamic_pointer_cast<resources::ImageSetResource>(
			resource->getDependentResource(pf::render::kTilesetImageSetDependency));
	}

	// ------------------------------------------------------------------
	// AC: each custom-theme atlas is a tileset resource with its text and
	// its `ImageSet` dependency declared.
	// ------------------------------------------------------------------
	void everyCustomThemeTilesetResolvesThroughTheResourceManager(
		smoke::Context const& context)
	{
		std::vector<std::string> roots;
		for (auto const& atlas : customThemeAtlases())
		{
			roots.push_back(atlas.tileset);
			roots.push_back(atlas.sheet);
		}
		StagedAtlasRecords staged(context, "themed-resolves", roots);
		AtlasResourceManager manager(staged.directory());

		for (auto const& atlas : customThemeAtlases())
		{
			auto const type = tilesetTypeFor(atlas.kind);
			auto const resource = manager.acquireCreatedAndLoaded(atlas.tileset);
			require(resource->getType() == type, "'" + atlas.tileset + "' reports "
				"its type as '" + resource->getType() + "'; the manifest declares `"
				+ type + "` for the " + atlas.kind + " theme.");
			// Composite: no file of its own, so nothing for a path to have
			// come from.
			require(resource->getSource().empty(), "'" + atlas.tileset + "' "
				"carries a source of its own ('" + resource->getSource() + "'). "
				"It is composite: it declares no file and its content arrives "
				"through its `Content` dependency.");

			auto const content = contentOf(resource);
			require(content != nullptr, "'" + atlas.tileset + "' has no `Content` "
				"dependency that resolves to a `TextFile`.");
			require(content->getText()
				== readFile(context.fixture("resources/" + atlas.contentLocation)),
				"'" + atlas.tileset + "'s `Content` dependency holds text other "
				"than the shipped authored tileset, so the resource is not being "
				"fed the file the manifest points at.");

			require(sheetOf(resource) != nullptr, "'" + atlas.tileset + "' has no "
				"`ImageSet` dependency that resolves to a sheet. The pairing "
				"between a tileset and its sheet is a resource dependency, and "
				"without it there is nothing to pair.");
			require(sheetOf(resource)->getName() == atlas.sheet, "'" + atlas.tileset
				+ "'s `ImageSet` dependency resolved to '" + sheetOf(resource)->getName()
				+ "'; the shipped manifest pairs it with '" + atlas.sheet + "'.");
		}
	}

	// ------------------------------------------------------------------
	// AC: the shared TileSet file is one text resource, and the two
	// tilesets that read it reach the same instance of it.
	//
	// Equal text would not be enough. Two `TextFile`s holding the same
	// bytes would reload twice, would let one be refreshed while the other
	// went stale, and would mean the manifest's sharing was only a
	// coincidence of two identical `location` fields. The claim is that
	// the name resolves to one object, so this asserts pointer identity
	// and then that the manager holds exactly one resource under the name.
	// ------------------------------------------------------------------
	void theSharedTilesetTextIsOneInstanceAcrossBothThemes(
		smoke::Context const& context)
	{
		StagedAtlasRecords staged(context, "shared-text",
			std::vector<std::string>{ "StationFurnitureAtlasTiles",
				"DoctorFemale1AtlasTiles" });
		AtlasResourceManager manager(staged.directory());

		auto const furniture = manager.acquireCreatedAndLoaded(
			"StationFurnitureAtlasTiles");
		auto const doctor = manager.acquireCreatedAndLoaded(
			"DoctorFemale1AtlasTiles");

		auto const furnitureContent = contentOf(furniture);
		auto const doctorContent = contentOf(doctor);
		require(furnitureContent != nullptr && doctorContent != nullptr,
			"Neither themed object tileset resolved a `Content` `TextFile`, so "
			"there is no sharing to check.");
		require(furnitureContent.get() == doctorContent.get(), "The two themed "
			"object tilesets reached two different `TextFile` instances. The "
			"sharing was supposed to be the resource manager's doing - one name, "
			"one instance - and instead each consumer holds its own copy of the "
			"file, which is what the shared `TextFile` resource exists to stop.");
		require(furnitureContent->getName() == "ObjectsTilesetYaml"
				&& doctorContent->getName() == "ObjectsTilesetYaml",
			"The shared content resource is not named for its file: the Station "
			"furniture theme reaches '" + furnitureContent->getName() + "' and "
			"the Doctor theme reaches '" + doctorContent->getName() + "'.");

		// Exactly one, not one plus a near-name. `getResourcesByType` walks
		// the manager's own lookup, so this is the count of instances that
		// exist rather than the count of records that were staged.
		std::vector<std::string> textFiles;
		for (auto const& resource : manager.manager().getResourcesByType("TextFile"))
			textFiles.push_back(resource->getName());
		require(std::count(textFiles.begin(), textFiles.end(), "ObjectsTilesetYaml")
			== 1, "The manager holds " + std::to_string(
				std::count(textFiles.begin(), textFiles.end(), "ObjectsTilesetYaml"))
				+ " resources named `ObjectsTilesetYaml`. Two themed tilesets "
				"depend on that one name and it must resolve to one instance.");

		// The two tilesets are still two tilesets: sharing text does not
		// merge them, and each keeps its own sheet.
		require(furniture.get() != doctor.get(), "The two themed object tilesets "
			"resolved to one resource. Sharing a `Content` dependency is not "
			"sharing a tileset: each theme pairs the same vocabulary with a "
			"different sheet.");
		require(sheetOf(furniture)->getName() == "StationFurnitureAtlas"
				&& sheetOf(doctor)->getName() == "DoctorFemale1Atlas",
			"Sharing the text moved a themed tileset off its own sheet.");
	}

	// ------------------------------------------------------------------
	// AC: the version 1 authored format parses under the new resource
	// types with no change to the file's semantics.
	//
	// "No change" is pinned two ways. First, the resource's parse matches
	// an independent parse of the same shipped file, so the resource type
	// did not bend the reading. Second, the version 1 facts themselves are
	// asserted rather than left implied, because a loader that quietly
	// upgraded a v1 set would satisfy the first half while changing what
	// the theme draws.
	// ------------------------------------------------------------------
	void theVersionOneTilesetsKeepTheirMeaningUnderTheNewTypes(
		smoke::Context const& context)
	{
		std::vector<std::string> roots;
		for (auto const& atlas : customThemeAtlases())
		{
			roots.push_back(atlas.tileset);
			roots.push_back(atlas.sheet);
		}
		StagedAtlasRecords staged(context, "v1-meaning", roots);
		AtlasResourceManager manager(staged.directory());

		// The sector theme: the Old family, seven surfaces, four boundary
		// strips, no variant families.
		{
			auto const resource = manager.acquireCreatedAndLoaded(
				"StationAtlasTiles");
			auto const tileset = std::dynamic_pointer_cast<
				pf::render::SectorTilesetResource>(resource);
			require(tileset != nullptr, "`StationAtlasTiles` did not resolve as a "
				"`SectorTilesetResource`, so the checks below would not be "
				"reading the version 1 sector set.");
			auto const authored = AuthoredSectorTileset::loadFromText(
				contentOf(resource)->getText());

			require(tileset->tileset().family == SectorTilesetFamily::Old,
				"The version 1 sector set came up as a family other than Old, so "
				"the Station theme would draw the New family's surfaces.");
			require(tileset->tileset().family == authored.family
					&& tileset->tileset().surfaceNames == authored.surfaceNames
					&& tileset->tileset().boundaryNames == authored.boundaryNames
					&& tileset->tileset().variantCounts == authored.variantCounts,
				"The resource's parse of the version 1 sector set disagrees with "
				"an independent parse of the same shipped file.");
			require(tileset->tileset().surfaceNames.size() == 7, "The version 1 "
				"sector set authored " + std::to_string(
					tileset->tileset().surfaceNames.size()) + " surfaces; the "
				"format's own contract is seven.");
			require(tileset->tileset().boundaryNames.size() == 4, "The version 1 "
				"sector set authored " + std::to_string(
					tileset->tileset().boundaryNames.size()) + " boundary strips; "
				"the format's own contract is four.");
			// A v1 set declares no variant families, and the count is the
			// honest empty answer rather than a missing one.
			require(tileset->tileset().variantCounts.empty(), "The version 1 "
				"sector set came back declaring variant families, which the "
				"format has none of.");
			// Every tile the sheet's `ImageSet` declares has to be one the
			// tileset authored, or the install refuses the theme.
			for (auto const& [name, region] : test_install::manifestRegions(
				context, "StationAtlas"))
				require(tileset->tileset().tiles.count(name) > 0, "The Station "
					"sheet declares a region '" + name + "' its version 1 tileset "
					"never authored, so the install would refuse the theme.");
		}

		// The object themes: version 1, so no declared render semantics,
		// which is the fact that keeps the Objects contract from asking a
		// v1 set the questions it cannot answer.
		for (auto const& atlas : customThemeAtlases())
		{
			if (atlas.kind != "object") continue;
			auto const resource = manager.acquireCreatedAndLoaded(atlas.tileset);
			auto const tileset = std::dynamic_pointer_cast<
				pf::render::ObjectTilesetResource>(resource);
			require(tileset != nullptr, "'" + atlas.tileset + "' did not resolve "
				"as an `ObjectTilesetResource`, so the version 1 object checks "
				"below would not be reading it.");
			auto const authored = AuthoredObjectTileset::loadFromText(
				contentOf(resource)->getText());

			require(!tileset->tileset().declaresRenderSemantics, "'" + atlas.tileset
				+ "' reports its version 1 set as declaring its own render "
				"semantics. A v1 set derives them from each tile's content rect "
				"and makes no declaration, and a set that claimed one would be "
				"put to the Objects contract it cannot satisfy.");
			require(tileset->tileset().declaresRenderSemantics
					== authored.declaresRenderSemantics, "'" + atlas.tileset
					+ "' disagrees with an independent parse of the shipped file "
					"about whether the set declares render semantics.");
			require(tileset->tileset().sprites.size() == authored.sprites.size(),
				"'" + atlas.tileset + "' holds " + std::to_string(
					tileset->tileset().sprites.size()) + " object tiles and the "
				"shipped version 1 file authors " + std::to_string(
					authored.sprites.size()) + ".");
			for (auto const& [name, tile] : authored.sprites)
				require(tileset->tileset().sprites.count(name) > 0, "The shipped "
					"version 1 object file authors '" + name + "' and '"
					+ atlas.tileset + "' holds no such tile.");
			// The vocabulary is shared: both themes read one file, so both
			// hold the same tile names.
			require(atlas.content == "ObjectsTilesetYaml", "The themed object "
				"atlas '" + atlas.tileset + "' does not read the shared "
				"`ObjectsTilesetYaml`, so this check's sharing claim is stale.");
		}
	}

	// ------------------------------------------------------------------
	// AC: both custom-theme atlases draw correctly when selected.
	//
	// "Draws" is asserted at the install, which is the only place a drawn
	// region is chosen: the slot accepts the themed tileset with no
	// diagnostic, and the artwork that lands covers every region the
	// themed sheet declares, at the pixels the manifest gives and with
	// the semantics the tileset carries. A themed sheet that installed
	// empty would still "select" without complaint and paint magenta, so
	// the tile count is asserted rather than the absence of an error.
	// ------------------------------------------------------------------
	void bothCustomThemeAtlasesDrawWhenSelected(smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		std::vector<std::string> roots;
		for (auto const& atlas : customThemeAtlases())
		{
			roots.push_back(atlas.tileset);
			roots.push_back(atlas.sheet);
		}
		StagedAtlasRecords staged(context, "themed-draw", roots);
		AtlasResourceManager manager(staged.directory());
		pf::render::AtlasInstaller installer;

		// The Sector theme, into the Sector slot.
		{
			auto const tiles = manager.acquireCreatedAndLoaded("StationAtlasTiles");
			std::string diagnostic;
			installer.installSectorSlot("Sector", tiles, diagnostic);
			require(diagnostic.empty(), "The Sector slot refused the Station "
				"theme: " + diagnostic);
			auto const* sheet = drawingSectorSheet();
			require(sheet != nullptr && sheet->installed(), "Nothing was "
				"installed behind the Sector slot after selecting the Station "
				"theme, so the World would paint magenta for every Sector.");
			require(sheet->tileset.family == SectorTilesetFamily::Old, "The "
				"installed Station sheet is not the Old family, so its Shuttle "
				"and Staircase would fall back to borrowed art.");
			auto const regions = test_install::manifestRegions(context,
				"StationAtlas");
			require(sheet->tileset.surfaces.size() == regions.size(), "The "
				"installed Station sheet carries " + std::to_string(
					sheet->tileset.surfaces.size()) + " surfaces and the themed "
				"sheet declares " + std::to_string(regions.size()) + ", so some "
				"declared region never reached the draw path.");
			for (auto const& [name, region] : regions)
			{
				auto const found = sheet->tileset.surfaces.find(name);
				require(found != sheet->tileset.surfaces.end(), "The Station "
					"sheet declares '" + name + "' and the installed sheet has no "
					"such surface.");
				require(found->second.x == region.x && found->second.y == region.y
						&& found->second.width == region.width
						&& found->second.height == region.height, "The installed "
					"Station surface '" + name + "' is not at the pixels the "
					"manifest declares for it.");
			}
		}

		// The two object themes, into the Objects, Agent and Furniture
		// slots - the three slots a themed object sheet can be selected
		// into.
		struct ObjectSlotCase
		{
			std::string label;
			std::string tileset;
			std::string sheet;
			void (*install)(ObjectTileset, pf::render::TextureId);
		};
		std::vector<ObjectSlotCase> cases {
			{ "Objects", "StationFurnitureAtlasTiles", "StationFurnitureAtlas",
				setObjectTileset },
			{ "Agent", "DoctorFemale1AtlasTiles", "DoctorFemale1Atlas",
				setAgentTileset },
			{ "Furniture", "StationFurnitureAtlasTiles", "StationFurnitureAtlas",
				setFurnitureTileset },
		};
		for (auto const& slot : cases)
		{
			auto const tiles = manager.acquireCreatedAndLoaded(slot.tileset);
			std::string diagnostic;
			installer.installObjectSlot(slot.label, tiles, slot.install,
				diagnostic, /*mandatory=*/ true, /*enforceObjectContract=*/ true);
			require(diagnostic.empty(), "The " + slot.label + " slot refused '"
				+ slot.tileset + "': " + diagnostic);
			auto const regions = test_install::manifestRegions(context, slot.sheet);
			require(!regions.empty(), "The themed sheet '" + slot.sheet
				+ "' declares no regions, so this case has nothing to draw.");
			// Every region the themed sheet declares has to have landed as
			// installed artwork. `objectTileArtwork` reads the Objects
			// slot; the Agent and Furniture slots are read through their
			// own size queries, which answer nullopt for a tile that never
			// installed.
			for (auto const& [name, region] : regions)
			{
				std::optional<pf::render::Vec2> size;
				if (slot.label == "Objects")
				{
					auto const art = objectTileArtwork(name);
					require(art.has_value(), "The " + slot.label + " slot installed "
						"no artwork for '" + name + "' from '" + slot.tileset
						+ "', so that tile would draw magenta.");
					require(art->region.x == region.x && art->region.y == region.y
							&& art->region.width == region.width
							&& art->region.height == region.height, "The "
						+ slot.label + " slot installed '" + name + "' at pixels "
						"other than the manifest's for '" + slot.sheet + "'.");
					size = Vec2 { float(art->region.width),
						float(art->region.height) };
				}
				else if (slot.label == "Agent") size = agentSpriteSize(name.c_str());
				else size = furnitureSpriteSize(name.c_str());
				require(size.has_value(), "The " + slot.label + " slot has no "
					"installed '" + name + "' from '" + slot.tileset + "', so "
					"that tile would draw magenta.");
				require(size->x == float(region.width)
						&& size->y == float(region.height), "The " + slot.label
					+ " slot installed '" + name + "' at a size other than the "
					"manifest's for '" + slot.sheet + "'.");
			}
		}
	}

	// ------------------------------------------------------------------
	// AC: a viewport slot switches between a default atlas and a themed
	// atlas, for every slot that worked before.
	//
	// The switch is driven through `installAll`, the one pass the
	// application runs, with one slot's name and resource swapped for the
	// themed pair and the other three left on their defaults. Each way is
	// asserted to produce no diagnostic for the switched slot and to leave
	// the newly installed sheet as the one that draws - which for the
	// Sector slot is the registry's drawn sheet and for the object slots
	// is the sprite the slot's own size query answers.
	//
	// The discriminator is a tile each side owns and the other does not:
	// the default object atlas has `door-L0` and no `chair-L0`, the
	// Station furniture theme the reverse; the default agent atlas has
	// `android-standing` and the Doctor theme does not; the default
	// furniture atlas has `bed-M0` and the Station theme has `bed-left`.
	// A switch that installed nothing, or installed the wrong sheet, moves
	// at least one of those and fails loudly.
	// ------------------------------------------------------------------
	void aViewportSlotSwitchesBetweenADefaultAtlasAndAThemedAtlas(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		std::vector<std::string> roots { "SectorAtlasTiles", "ObjectAtlasTiles",
			"AgentAtlasTiles", "FurnitureAtlasTiles", "StationAtlasTiles",
			"StationFurnitureAtlasTiles", "DoctorFemale1AtlasTiles" };
		StagedAtlasRecords staged(context, "slot-switch", roots);
		AtlasResourceManager manager(staged.directory());

		// Loaded once each and reused: the switch changes which resource a
		// slot names, not what is behind either.
		std::map<std::string, resources::ResourcePtr> loaded;
		for (auto const& name : roots)
			loaded.emplace(name, manager.acquireCreatedAndLoaded(name));

		auto const installWith = [&](std::string const& sector,
			std::string const& objects, std::string const& agent,
			std::string const& furniture)
		{
			pf::render::ViewportAtlasSlots slots;
			slots.sectorName = sector; slots.sector = loaded.at(sector);
			slots.objectName = objects; slots.objects = loaded.at(objects);
			slots.agentName = agent; slots.agent = loaded.at(agent);
			slots.furnitureName = furniture; slots.furniture = loaded.at(furniture);
			pf::render::AtlasInstaller{}.installAll(slots,
				/*objectsAreMandatory=*/ true);
			return slots;
		};

		// The Sector slot: default, themed, default.
		{
			auto const before = installWith("SectorAtlasTiles", "ObjectAtlasTiles",
				"AgentAtlasTiles", "FurnitureAtlasTiles");
			require(before.sectorDiagnostic.empty(), "The Sector slot refused its "
				"default atlas: " + before.sectorDiagnostic);
			require(drawingSectorSheet() != nullptr
					&& drawingSectorSheet()->tileset.family
						== SectorTilesetFamily::New,
				"The default Sector sheet is not the New family, so the "
				"discriminator below says nothing.");

			auto const themed = installWith("StationAtlasTiles", "ObjectAtlasTiles",
				"AgentAtlasTiles", "FurnitureAtlasTiles");
			require(themed.sectorDiagnostic.empty(), "The Sector slot refused the "
				"Station theme: " + themed.sectorDiagnostic);
			require(drawingSectorSheet() != nullptr
					&& drawingSectorSheet()->tileset.family
						== SectorTilesetFamily::Old,
				"Selecting the Station theme left a New-family sheet drawing, so "
				"the switch did not replace what is on screen.");
			require(drawingSectorSheet()->tileset.surfaces.count("corridor") == 1,
				"The installed Station sheet has no `corridor` surface, so every "
				"corridor in the World would draw magenta.");

			auto const back = installWith("SectorAtlasTiles", "ObjectAtlasTiles",
				"AgentAtlasTiles", "FurnitureAtlasTiles");
			require(back.sectorDiagnostic.empty(), "The Sector slot refused its "
				"default atlas after having held the Station theme: "
				+ back.sectorDiagnostic);
			require(drawingSectorSheet() != nullptr
					&& drawingSectorSheet()->tileset.family
						== SectorTilesetFamily::New,
				"Switching back from the Station theme left the themed sheet "
				"drawing.");
		}

		// The Objects slot.
		{
			require(objectTileArtwork("door-L0").has_value(), "The default "
				"Objects atlas holds no `door-L0`, so the discriminator below "
				"says nothing.");
			require(!objectTileArtwork("chair-L0").has_value(), "The default "
				"Objects atlas already holds `chair-L0`, so the discriminator "
				"below says nothing.");

			auto const themed = installWith("SectorAtlasTiles",
				"StationFurnitureAtlasTiles", "AgentAtlasTiles",
				"FurnitureAtlasTiles");
			require(themed.objectDiagnostic.empty(), "The Objects slot refused the "
				"Station furniture theme: " + themed.objectDiagnostic);
			require(objectTileArtwork("chair-L0").has_value(), "The Objects slot "
				"switched to the Station furniture theme without installing "
				"`chair-L0`, so Furniture would draw magenta.");
			require(!objectTileArtwork("door-L0").has_value(), "The Objects slot "
				"still holds the default atlas's `door-L0` after switching to "
				"the Station furniture theme, so the switch did not replace the "
				"slot.");

			auto const back = installWith("SectorAtlasTiles", "ObjectAtlasTiles",
				"AgentAtlasTiles", "FurnitureAtlasTiles");
			require(back.objectDiagnostic.empty(), "The Objects slot refused its "
				"default atlas after having held the themed one: "
				+ back.objectDiagnostic);
			require(objectTileArtwork("door-L0").has_value()
					&& !objectTileArtwork("chair-L0").has_value(),
				"Switching the Objects slot back to the default atlas left the "
				"themed artwork in place.");
		}

		// The Agent slot.
		{
			require(agentSpriteSize("android-standing").has_value(), "The default "
				"Agent atlas holds no `android-standing`, so the discriminator "
				"below says nothing.");
			auto const themed = installWith("SectorAtlasTiles", "ObjectAtlasTiles",
				"DoctorFemale1AtlasTiles", "FurnitureAtlasTiles");
			require(themed.agentDiagnostic.empty(), "The Agent slot refused the "
				"Doctor theme: " + themed.agentDiagnostic);
			require(agentSpriteSize("human-standing").has_value(), "The Agent "
				"slot switched to the Doctor theme without installing "
				"`human-standing`, so the player would draw magenta.");
			require(!agentSpriteSize("android-standing").has_value(), "The Agent "
				"slot still holds the default atlas's `android-standing` after "
				"switching to the Doctor theme.");

			auto const back = installWith("SectorAtlasTiles", "ObjectAtlasTiles",
				"AgentAtlasTiles", "FurnitureAtlasTiles");
			require(back.agentDiagnostic.empty(), "The Agent slot refused its "
				"default atlas after having held the Doctor theme: "
				+ back.agentDiagnostic);
			require(agentSpriteSize("android-standing").has_value(), "Switching "
				"the Agent slot back left the themed atlas in place.");
		}

		// The Furniture slot.
		{
			require(furnitureSpriteSize("bed-M0").has_value(), "The default "
				"Furniture atlas holds no `bed-M0`, so the discriminator below "
				"says nothing.");
			auto const themed = installWith("SectorAtlasTiles", "ObjectAtlasTiles",
				"AgentAtlasTiles", "StationFurnitureAtlasTiles");
			require(themed.furnitureDiagnostic.empty(), "The Furniture slot "
				"refused the Station furniture theme: "
				+ themed.furnitureDiagnostic);
			require(furnitureSpriteSize("bed-left").has_value(), "The Furniture "
				"slot switched to the Station furniture theme without "
				"installing `bed-left`.");
			require(!furnitureSpriteSize("bed-M0").has_value(), "The Furniture slot "
				"still holds the default atlas's `bed-M0` after switching to "
				"the Station furniture theme.");

			auto const back = installWith("SectorAtlasTiles", "ObjectAtlasTiles",
				"AgentAtlasTiles", "FurnitureAtlasTiles");
			require(back.furnitureDiagnostic.empty(), "The Furniture slot refused "
				"its default atlas after having held the themed one: "
				+ back.furnitureDiagnostic);
			require(furnitureSpriteSize("bed-M0").has_value()
					&& !furnitureSpriteSize("bed-left").has_value(),
				"Switching the Furniture slot back left the themed artwork in "
				"place.");
		}
	}
}

void render_smoke::registerCustomThemeTilesets(std::vector<smoke::Check>& checks)
{
	checks.push_back({
		"customThemeTilesets/everyCustomThemeTilesetResolvesThroughTheResourceManager",
		isolated<everyCustomThemeTilesetResolvesThroughTheResourceManager> });
	checks.push_back({
		"customThemeTilesets/theSharedTilesetTextIsOneInstanceAcrossBothThemes",
		isolated<theSharedTilesetTextIsOneInstanceAcrossBothThemes> });
	checks.push_back({
		"customThemeTilesets/theVersionOneTilesetsKeepTheirMeaningUnderTheNewTypes",
		isolated<theVersionOneTilesetsKeepTheirMeaningUnderTheNewTypes> });
	checks.push_back({
		"customThemeTilesets/bothCustomThemeAtlasesDrawWhenSelected",
		isolated<bothCustomThemeAtlasesDrawWhenSelected> });
	checks.push_back({
		"customThemeTilesets/aViewportSlotSwitchesBetweenADefaultAtlasAndAThemedAtlas",
		isolated<aViewportSlotSwitchesBetweenADefaultAtlasAndAThemedAtlas> });
}
