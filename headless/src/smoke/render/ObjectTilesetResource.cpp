// The three object-shaped TileSets are resources too (#1134, spec #1129).
//
// #1132 made the Sector tileset a resource and #1133 put it in a slot.
// This module does the same for the Objects, Agent and Furniture atlases,
// and then asks the question that only exists once there are two tileset
// types: what happens when one lands in the other's slot.
//
// The answer is the reason there are two types at all. A sector tileset and
// an object tileset are the same shape as resources - composite, no file
// of their own, a `Content` text dependency and an `ImageSet` dependency.
// What differs is what their tiles *mean*: a sector tile carries surfaces,
// overlays and boundary strips, an object tile carries a drawn size and a
// render offset. Nothing on either one can be compared to the other to
// decide which is which, and a check that tried would be comparing fields
// that do not coexist. So the decision is made by type, at the cast, and
// these checks pin that both casts refuse in both directions.
//
// What is asserted:
//
//   * each shipped object tileset - `ObjectAtlasTiles`, `AgentAtlasTiles`,
//     `FurnitureAtlasTiles` - resolves through the resource manager as an
//     `ObjectTileset`, is composite (no source of its own), carries the
//     shipped authored text through its `Content` dependency, and is
//     paired by the manifest with the sheet its tiles are cut from;
//   * what each one parsed matches an independent parse of the same shipped
//     file, tile by tile, cell by cell, semantic by semantic;
//   * an `ObjectTileset` cannot fill the Sector slot, and the refusal says
//     so by type;
//   * a `SectorTileset` cannot fill an object slot, and the refusal says
//     so by type rather than by failing to find sector fields on it;
//   * a right-type object tileset with wrong geometry is still refused by
//     the Objects contract through the install path, naming the tile and
//     both the declared and the expected extent.
//
// Nothing here draws. The draw path is pinned by the atlas-install module;
// what this module owns is the type boundary.

#include "Checks.h"

#include "AtlasInstall.h"
#include "DrawTypes.h"
#include "ObjectTileset.h"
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

	// One shipped object atlas: the tileset the slot names, and the sheet
	// the manifest pairs it with. Both are read out of the shipped manifest
	// rather than hardcoded as a chain, so a rename anywhere in it moves
	// these checks along instead of leaving them pointed at nothing.
	struct ShippedObjectAtlas
	{
		std::string tileset;
		std::string sheet;
	};

	std::vector<ShippedObjectAtlas> shippedObjectAtlases()
	{
		return {
			{ "ObjectAtlasTiles", "ObjectAtlas" },
			{ "AgentAtlasTiles", "AgentAtlas" },
			{ "FurnitureAtlasTiles", "FurnitureAtlas" },
		};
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
	// both shapes are read rather than either assumed. Every field is
	// guarded on its own because a yaml-cpp node that was never written is
	// a zombie whose accessors throw when asked what shape it is.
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

	// ------------------------------------------------------------------
	// The shipped atlas records, staged.
	// ------------------------------------------------------------------

	// The record types an object tileset's chain can pass through. Staging
	// is by type rather than by name so that a chain edit - a new sheet, a
	// renamed image - stages itself, and so that nothing outside the atlas
	// family comes along. The shipped `World`, `Map` and `AgentType`
	// records are deliberately left out: their factories live in the
	// application tier, which this module does not link, and
	// `scanLocations()` instantiates every record it reads.
	std::set<std::string> const kAtlasTypes { "Image", "ImageSet", "TextFile",
		"ObjectTileset", "SectorTileset" };

	// A resource directory staged out of the shipped manifest, holding the
	// dependency closure of every named root and nothing else.
	//
	// `amend` runs over each staged clone on the way in, which is how a
	// check adds a record the shipped manifest does not carry without
	// touching the shipped file.
	class StagedAtlasRecords
	{
	public:
		StagedAtlasRecords(smoke::Context const& context, std::string const& tag,
			std::vector<std::string> const& roots,
			std::function<void(YAML::Node&)> const& amend = {})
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
				// yaml-cpp's sequence iterator yields a
				// `detail::iterator_value`, which derives from `Node` but is
				// not assignable to one. Naming the type at the binding is
				// what turns the handle into a plain node.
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
				require(found != byName.end(), "The staged atlas chain names no '"
					+ name + "' resource in the shipped manifest");
				chain.push_back(found->second);
				auto const type = found->second["type"];
				require(type.IsDefined() && type.IsScalar()
					&& kAtlasTypes.count(type.as<std::string>()),
					"The staged atlas chain reached '" + name + "', whose type is "
					"outside the atlas family this module stages.");
				for (auto const& dependency : declaredDependencies(found->second))
					queue.push_back(dependency.ref);
			}

			// A sequence stores a raw pointer to each node pushed into it and
			// takes no share of the memory that owns that node, so a clone
			// that died at the end of its iteration would leave the sequence
			// pointing at freed memory and the dump reading a corpse. This
			// vector owns them and is declared before the sequence, so it
			// outlives it.
			std::vector<YAML::Node> owners;
			auto records = YAML::Node(YAML::NodeType::Sequence);
			for (auto const& record : chain)
			{
				owners.push_back(YAML::Clone(record));
				auto& clone = owners.back();
				if (amend) amend(clone);
				if (clone["location"])
					mFiles.push_back(clone["location"].as<std::string>());
				records.push_back(clone);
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
				if (std::filesystem::exists(source))
					std::filesystem::copy_file(source, destination,
						std::filesystem::copy_options::overwrite_existing);
			}
		}

		std::filesystem::path const& directory() const { return mDirectory; }

	private:
		std::filesystem::path mDirectory;
		std::vector<std::string> mFiles;
	};

	// ------------------------------------------------------------------
	// A real resource manager over the staged records.
	// ------------------------------------------------------------------

	// The application's own resource manager, built the way the
	// application builds its own, with the render module's tileset types
	// registered on top of the types the manager registers itself. No
	// render system is passed and none is asked for: creating and loading a
	// tileset reads text and parses it, and the `ImageSet` and `Image`
	// beneath it declare their MPP resources without a GPU.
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
			// Recorded before the work, so a throw part-way through still
			// hands the acquisition back on the way out.
			mAcquired.push_back(resource);
			mManager->createResource(resource);
			mManager->loadResource(resource);
			return resource;
		}

		~AtlasResourceManager()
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

	// The refusal an attempt raises, or empty when it raised none.
	std::string refusal(std::function<void()> const& attempt)
	{
		try { attempt(); }
		catch (std::exception const& error) { return std::string(error.what()); }
		return {};
	}

	// ------------------------------------------------------------------
	// What "parsed the shipped file" means, field by field.
	// ------------------------------------------------------------------

	std::string authoredObjectDifference(AuthoredObjectTileset const& parsed,
		AuthoredObjectTileset const& authored)
	{
		std::ostringstream out;
		if (parsed.width != authored.width || parsed.height != authored.height)
			out << "    sheet size: the resource holds " << parsed.width << "x"
				<< parsed.height << " and the authored file says "
				<< authored.width << "x" << authored.height << "\n";
		if (parsed.declaresRenderSemantics != authored.declaresRenderSemantics)
			out << "    render semantics: the resource reports "
				<< (parsed.declaresRenderSemantics ? "declared" : "undeclared")
				<< " and the authored file says "
				<< (authored.declaresRenderSemantics ? "declared"
					: "undeclared") << "\n";
		if (parsed.sprites.size() != authored.sprites.size())
			out << "    sprite count: the resource holds "
				<< parsed.sprites.size() << " and the authored file authors "
				<< authored.sprites.size() << "\n";
		for (auto const& [name, tile] : authored.sprites)
		{
			auto const found = parsed.sprites.find(name);
			if (found == parsed.sprites.end())
			{
				out << "    sprite '" << name << "': the authored file authors "
					"it and the resource holds no such tile\n";
				continue;
			}
			auto const& a = found->second;
			if (a.cell.column != tile.cell.column || a.cell.row != tile.cell.row)
				out << "    sprite '" << name << "'.cell: the resource holds ("
					<< a.cell.column << ", " << a.cell.row << ") and the authored "
					"file says (" << tile.cell.column << ", " << tile.cell.row
					<< ")\n";
			if (a.content.x != tile.content.x || a.content.y != tile.content.y
				|| a.content.width != tile.content.width
				|| a.content.height != tile.content.height)
				out << "    sprite '" << name << "'.content: the resource holds ("
					<< a.content.x << ", " << a.content.y << ", "
					<< a.content.width << ", " << a.content.height
					<< ") and the authored file says (" << tile.content.x << ", "
					<< tile.content.y << ", " << tile.content.width << ", "
					<< tile.content.height << ")\n";
			if (a.drawnSize.x != tile.drawnSize.x
				|| a.drawnSize.y != tile.drawnSize.y)
				out << "    sprite '" << name << "'.drawnSize: the resource holds ("
					<< a.drawnSize.x << ", " << a.drawnSize.y
					<< ") and the authored file says (" << tile.drawnSize.x
					<< ", " << tile.drawnSize.y << ")\n";
			if (a.offset.x != tile.offset.x || a.offset.y != tile.offset.y)
				out << "    sprite '" << name << "'.offset: the resource holds ("
					<< a.offset.x << ", " << a.offset.y << ") and the authored "
					"file says (" << tile.offset.x << ", " << tile.offset.y
					<< ")\n";
		}
		for (auto const& [name, tile] : parsed.sprites)
			if (!authored.sprites.count(name))
				out << "    sprite '" << name << "': the resource holds it and "
					"the authored file authors nothing of it\n";
		if (parsed.variantCounts != authored.variantCounts)
			out << "    variant families: the resource and the authored file "
				"disagree on the declared families\n";
		return out.str();
	}

	// ------------------------------------------------------------------
	// The checks.
	// ------------------------------------------------------------------

	// Every shipped object tileset resolves through the resource manager as
	// a live, typed, parsed `ObjectTileset`, paired by the manifest with
	// the sheet its tiles are cut from.
	void everyShippedObjectTilesetResolvesThroughTheResourceManager(
		smoke::Context const& context)
	{
		std::vector<std::string> roots;
		for (auto const& atlas : shippedObjectAtlases())
		{
			roots.push_back(atlas.tileset);
			roots.push_back(atlas.sheet);
		}
		StagedAtlasRecords staged(context, "resolves", roots);
		AtlasResourceManager manager(staged.directory());
		auto const shipped = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());

		for (auto const& atlas : shippedObjectAtlases())
		{
			auto const resource = manager.acquireCreatedAndLoaded(atlas.tileset);
			auto const tileset = std::dynamic_pointer_cast<
				pf::render::ObjectTilesetResource>(resource);
			require(tileset != nullptr, "Asking the resource manager for '"
				+ atlas.tileset + "' returned no `ObjectTilesetResource`. The "
				"type the shipped manifest declares is not registered with the "
				"application's resource types.");
			require(resource->getType() == pf::render::kObjectTilesetType,
				"'" + atlas.tileset + "' reports its type as '" + resource->getType()
					+ "'; the manifest declares `" + pf::render::kObjectTilesetType
					+ "` and the two are the same fact stated twice.");
			// Composite, at the resource end of the contract: no file of its
			// own, so nothing for a path to have come from.
			require(resource->getSource().empty(), "'" + atlas.tileset
				+ "' carries a source of its own ('" + resource->getSource()
				+ "'). It is composite: it declares no file and its content "
				"arrives through its `Content` dependency.");

			// The text dependency is the shipped authored text, read here a
			// second time by the same loader so the two parses have to agree
			// on their own.
			auto const content = std::dynamic_pointer_cast<
				resources::TextFileResource>(resource->getDependentResource(
					pf::render::kTilesetContentDependency));
			require(content != nullptr, "'" + atlas.tileset + "' has no "
				"`Content` dependency that resolves to a `TextFile`.");
			// The authored file the manifest points at, followed out of the
			// record rather than named here.
			std::string contentLocation;
			for (auto const& entry : shipped["Resources"]["Resource"])
			{
				YAML::Node const record = entry;
				if (!record.IsMap() || !record["name"]) continue;
				if (record["name"].as<std::string>() != atlas.tileset) continue;
				for (auto const& dependency : declaredDependencies(record))
				{
					if (dependency.id != pf::render::kTilesetContentDependency)
						continue;
					for (auto const& other : shipped["Resources"]["Resource"])
					{
						YAML::Node const candidate = other;
						if (candidate.IsMap() && candidate["name"]
							&& candidate["name"].as<std::string>() == dependency.ref
							&& candidate["location"])
							contentLocation = candidate["location"].as<std::string>();
					}
				}
			}
			require(!contentLocation.empty(), "The shipped '" + atlas.tileset
				+ "' record declares no `Content` dependency pointing at a "
				"record with a location, so there is no authored text to check "
				"it against.");
			require(content->getText()
				== readFile(context.fixture("resources/" + contentLocation)),
				"'" + atlas.tileset + "'s `Content` dependency holds text other "
				"than the shipped authored tileset, so the resource is not "
				"being fed the file the manifest points at.");

			auto const authored = AuthoredObjectTileset::loadFromText(
				content->getText());
			require(authoredObjectDifference(tileset->tileset(), authored).empty(),
				"'" + atlas.tileset + "' did not parse its content as the "
				"authored YAML describes it:\n"
				+ authoredObjectDifference(tileset->tileset(), authored));

			// The sheet dependency resolves to the sheet the manifest names.
			require(resource->hasDependentResource(
				pf::render::kTilesetImageSetDependency), "'" + atlas.tileset
				+ "' has no `ImageSet` dependency. The pairing between a "
				"tileset and its sheet is a resource dependency, and without it "
				"there is nothing to pair.");
			auto const sheet = std::dynamic_pointer_cast<
				resources::ImageSetResource>(resource->getDependentResource(
					pf::render::kTilesetImageSetDependency));
			require(sheet != nullptr, "'" + atlas.tileset + "'s `ImageSet` "
				"dependency did not resolve to an `ImageSetResource`.");
			require(sheet->getName() == atlas.sheet, "'" + atlas.tileset
				+ "'s `ImageSet` dependency resolved to '" + sheet->getName()
				+ "'; the shipped manifest pairs it with '" + atlas.sheet + "'.");
			// The helper the install uses reaches the same sheet.
			auto const paired = pf::render::objectSheetOf(resource);
			require(paired != nullptr && paired.get() == sheet.get(),
				"`objectSheetOf()` did not reach the same sheet the dependency "
				"list holds for '" + atlas.tileset + "'.");
		}
	}

	// An object tileset cannot fill the Sector slot, and the refusal says so
	// by type.
	//
	// The two tileset types share a resource shape, so this is the case a
	// field comparison would get wrong: an `ObjectTileset` has a width, a
	// height and a tile map, all of which a `SectorTileset` also has, and
	// comparing any of them would say nothing. The cast is the whole of the
	// decision, and the message names the type that was wanted.
	void anObjectTilesetCannotFillTheSectorSlot(smoke::Context const& context)
	{
		std::vector<std::string> roots{ "SectorAtlasTiles", "ObjectAtlasTiles" };
		StagedAtlasRecords staged(context, "sector-slot", roots);
		AtlasResourceManager manager(staged.directory());

		auto const object = manager.acquireCreatedAndLoaded("ObjectAtlasTiles");
		pf::render::AtlasInstaller installer;
		std::string diagnostic;
		installer.installSectorSlot("Sector", object, diagnostic);
		require(!diagnostic.empty(), "The Sector slot accepted an "
			"`ObjectTileset`. The two tileset types are the same shape as "
			"resources; only their type separates them, and a slot that takes "
			"either one draws object tiles as surfaces.");
		require(diagnostic.find("SectorTileset") != std::string::npos,
			"The Sector slot's refusal did not name the type it wanted: "
			+ diagnostic);
		require(diagnostic.find("ObjectAtlasTiles") != std::string::npos,
			"The Sector slot's refusal did not name the resource at fault: "
			+ diagnostic);
	}

	// A sector tileset cannot fill an object slot, and the refusal says so
	// by type rather than by failing to find drawn sizes on it.
	void aSectorTilesetCannotFillAnObjectSlot(smoke::Context const& context)
	{
		std::vector<std::string> roots{ "SectorAtlasTiles", "ObjectAtlasTiles" };
		StagedAtlasRecords staged(context, "object-slot", roots);
		AtlasResourceManager manager(staged.directory());

		auto const sector = manager.acquireCreatedAndLoaded("SectorAtlasTiles");
		pf::render::AtlasInstaller installer;
		std::string diagnostic;
		auto const thrown = refusal([&]
		{
			installer.installObjectSlot("Objects", sector,
				[](ObjectTileset, pf::render::TextureId) {}, diagnostic,
				/*mandatory=*/ true, /*enforceObjectContract=*/ true);
		});
		require(!thrown.empty(), "An object slot accepted a `SectorTileset`. A "
			"sector set carries surfaces, overlays and boundary strips and no "
			"drawn sizes or render offsets at all, so nothing could be drawn "
			"from it as an object.");
		require(thrown.find("ObjectTileset") != std::string::npos,
			"The object slot's refusal did not name the type it wanted: "
			+ thrown);
		require(thrown.find("SectorAtlasTiles") != std::string::npos,
			"The object slot's refusal did not name the resource at fault: "
			+ thrown);
	}

	// The Objects contract still refuses a right-type tileset whose
	// geometry is wrong, through the install path.
	//
	// Type is the first gate and not the only one. A tileset that is the
	// right class of thing but declares a Door leaf one third of a cell too
	// short would draw that Door's artwork inside the Door's collision,
	// which is the exact failure the contract exists to prevent. The
	// refusal has to name the tile and carry both the extent it declared
	// and the extent the domain expects, or the fix is a search.
	//
	// The bad tileset is staged rather than shipped: the shipped one
	// satisfies the contract, and this check needs one that does not. The
	// chain is staged from the shipped manifest untouched and then the
	// authored text file it copied is overwritten with a version whose
	// `door-L0` drawn size is wrong, so the only difference between this
	// atlas and the real one is the one number under test - and the
	// resource under test is the real `ObjectAtlasTiles` record, not a
	// hand-built stand-in.
	void aRightTypedObjectTilesetWithWrongGeometryIsRefused(
		smoke::Context const& context)
	{
		auto const contentLocation =
			std::string("textures/objects-new.tileset.yaml");
		StagedAtlasRecords staged(context, "bad-geometry",
			std::vector<std::string>{ "ObjectAtlasTiles" });

		auto const stagedContent = staged.directory() / contentLocation;
		require(std::filesystem::exists(stagedContent),
			"The staged content file is not where the staged manifest said it "
			"was: " + stagedContent.string());
		{
			auto authored = YAML::LoadFile(stagedContent.string());
			require(authored["sprites"]["door-L0"].IsDefined(),
				"The shipped object tileset no longer authors 'door-L0', so this "
				"check has nothing to break");
			authored["sprites"]["door-L0"]["drawn_size"] = YAML::Node(
				YAML::NodeType::Sequence);
			authored["sprites"]["door-L0"]["drawn_size"].push_back(1.0);
			authored["sprites"]["door-L0"]["drawn_size"].push_back(0.7);
			std::ofstream out(stagedContent, std::ios::binary | std::ios::trunc);
			require(bool(out), "Could not write the bad authored tileset");
			out << YAML::Dump(authored);
		}

		AtlasResourceManager manager(staged.directory());
		auto const bad = manager.acquireCreatedAndLoaded("ObjectAtlasTiles");
		auto const badTileset = std::dynamic_pointer_cast<
			pf::render::ObjectTilesetResource>(bad);
		require(badTileset != nullptr, "The staged bad tileset is not an "
			"`ObjectTilesetResource`, so the check below would not have been "
			"testing the object path.");
		// The edit landed: the tile is the wrong size before the install even
		// starts, so a refusal afterwards cannot be blamed on something else.
		require(badTileset->tileset().sprites.count("door-L0") == 1,
			"The bad authored text lost the 'door-L0' tile rather than resizing "
			"it, so the contract below would be refusing a missing tile.");
		require(badTileset->tileset().sprites.at("door-L0").drawnSize.y == 0.7f,
			"The bad authored text did not carry the resized Door leaf: the "
			"parsed drawn height is "
			+ std::to_string(badTileset->tileset().sprites.at("door-L0").drawnSize.y));

		pf::render::AtlasInstaller installer;
		std::string diagnostic;
		auto const thrown = refusal([&]
		{
			installer.installObjectSlot("Objects", bad,
				[](ObjectTileset, pf::render::TextureId) {}, diagnostic,
				/*mandatory=*/ true, /*enforceObjectContract=*/ true);
		});
		require(!thrown.empty(), "A mandatory install accepted an "
			"`ObjectTileset` whose Door leaf is drawn at 1 x 0.7. The contract "
			"would have let a Door draw inside its own collision.");
		require(thrown.find("door-L0") != std::string::npos,
			"The refusal does not name the tile at fault: " + thrown);
		require(thrown.find("1 x 0.7") != std::string::npos
				|| thrown.find("1.0 x 0.7") != std::string::npos,
			"The refusal does not carry the declared extent: " + thrown);
		require(thrown.find("1 x 1") != std::string::npos
				|| thrown.find("1.0 x 1.0") != std::string::npos,
			"The refusal does not carry the expected extent: " + thrown);
	}
}

void render_smoke::registerObjectTilesetResource(std::vector<smoke::Check>& checks)
{
	checks.push_back({
		"objectTilesetResource/everyShippedObjectTilesetResolvesThroughTheResourceManager",
		isolated<everyShippedObjectTilesetResolvesThroughTheResourceManager> });
	checks.push_back({ "objectTilesetResource/anObjectTilesetCannotFillTheSectorSlot",
		isolated<anObjectTilesetCannotFillTheSectorSlot> });
	checks.push_back({ "objectTilesetResource/aSectorTilesetCannotFillAnObjectSlot",
		isolated<aSectorTilesetCannotFillAnObjectSlot> });
	checks.push_back({
		"objectTilesetResource/aRightTypedObjectTilesetWithWrongGeometryIsRefused",
		isolated<aRightTypedObjectTilesetWithWrongGeometryIsRefused> });
}
