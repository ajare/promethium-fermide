// The Sector TileSet is a resource (#1132, spec #1129).
//
// A tileset used to be a file the renderer opened, and which tileset
// belonged to which pixel sheet was written down in a side table no
// code owned and nothing validated. One manifest record
// replaces both: it names the tileset, the text file the tileset is
// written in, and the `ImageSet` whose pixels it draws. That record is
// now the only statement of the pairing (#1140).
//
// Every check here asks the resource manager. None of them constructs a
// `SectorTilesetResource` by hand, because the thing worth knowing is not
// that the class parses text when it is handed text - #1131 pinned that at
// the loader's own front door - but that the manifest record, the factory
// registration, the dependency wiring and the class together produce a
// live, typed, parsed tileset when somebody asks for it by name. That is
// the seam the whole feature is tested at, and it is the seam #1133 will
// install from.
//
// What is asserted:
//
//   * asking for `SectorAtlasTiles` returns a `SectorTilesetResource`,
//     of the type the manifest names, registered through the render
//     module's own entry point;
//   * its parsed tiles are the tiles the authored YAML describes, read
//     here by path and independently of the resource that parsed them;
//   * its `Content` dependency is the shipped text and its `ImageSet`
//     dependency resolves to the Sector sheet;
//   * it declares no file of its own and reads none: with the content file
//     deleted from the staged directory the tileset rebuilds to exactly
//     what it was, because the only content it ever had was what its
//     `Content` dependency held in memory;
//   * a tileset record wired without its `Content` dependency is refused
//     by name rather than quietly handing back an empty set.
//
// Nothing here installs or draws. The tileset reaches a viewport slot in
// #1133; what #1132 claims is that the resource exists, and these checks
// go and get it the way any consumer would.

#include "Checks.h"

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

	// The name the shipped manifest declares the sector tileset under. The
	// rest of the chain - the text file, the sheet, the sheet's image - is
	// followed out of the manifest by `ref` rather than named here, so a
	// rename anywhere in it moves these checks along instead of leaving
	// them pointing at something that is no longer there.
	std::string const kTilesetResource{ "SectorAtlasTiles" };

	// ------------------------------------------------------------------
	// Reading the shipped manifest and the shipped authored text.
	// ------------------------------------------------------------------

	std::string readFile(std::filesystem::path const& path)
	{
		std::ifstream input(path, std::ios::binary);
		require(bool(input), "Could not read " + path.string());
		return { std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>() };
	}

	// One `DependentResource` entry as the manifest spells it. `id` is
	// empty when the entry declared none.
	struct DeclaredDependency
	{
		std::string id;
		std::string ref;
	};

	// The `DependentResource` entries off one record. A single dependency
	// is spelled as a map and several as a sequence, so both shapes are
	// read rather than either assumed, and every field is guarded on its
	// own because a yaml-cpp node that was never written is a zombie whose
	// accessors throw.
	std::vector<DeclaredDependency> declaredDependencies(YAML::Node const& record)
	{
		auto const readOne = [](YAML::Node const& entry) -> DeclaredDependency {
			DeclaredDependency dependency;
			if (entry["id"]) dependency.id = entry["id"].as<std::string>();
			if (entry["ref"]) dependency.ref = entry["ref"].as<std::string>();
			return dependency;
		};

		std::vector<DeclaredDependency> declared;
		// `IsMap()` asks for the node's type, and a const subscript that found
		// nothing hands back a zombie whose type query throws rather than
		// answering "no map". `IsDefined()` is the question that can be asked
		// of a zombie, so it goes first and the shape check follows.
		auto const holder = record["DependentResources"];
		if (!holder.IsDefined() || !holder.IsMap()) return declared;
		auto const entries = holder["DependentResource"];
		if (!entries.IsDefined()) return declared;
		if (entries.IsSequence())
			for (auto const& entry : entries) declared.push_back(readOne(entry));
		else declared.push_back(readOne(entries));
		return declared;
	}

	// The authored sector tileset, read off the shipped file by the loader
	// and not off the resource.
	//
	// The independence is deliberate. A check that read its expectation off
	// the same parsed object the resource produced would be asking the
	// thing under test to mark its own homework: a parse that dropped a
	// tile would drop it on both sides and pass. Reading the file again
	// through the same loader means the two parses have to agree on their
	// own, and the only thing shared between them is the bytes.
	AuthoredSectorTileset authoredFromShipped(smoke::Context const& context,
		std::string const& relative)
	{
		return AuthoredSectorTileset::load(context.fixture("resources/" + relative));
	}

	// ------------------------------------------------------------------
	// What "matches the authored YAML" means, field by field.
	// ------------------------------------------------------------------

	bool sameCell(AuthoredCell const& a, AuthoredCell const& b)
	{
		return a.column == b.column && a.row == b.row;
	}

	bool sameRect(SectorTileRegion const& a, SectorTileRegion const& b)
	{
		return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
	}

	bool sameVec(pf::render::Vec2 const& a, pf::render::Vec2 const& b)
	{
		return a.x == b.x && a.y == b.y;
	}

	char const* familyName(SectorTilesetFamily family)
	{
		return family == SectorTilesetFamily::New ? "the New family"
			: "the Old family";
	}

	// The names two string sets disagree on, one line each. Empty when they
	// hold the same names.
	std::string nameSetDifference(std::string const& what,
		std::set<std::string> const& parsed, std::set<std::string> const& authored)
	{
		std::ostringstream out;
		if (parsed.size() != authored.size())
			out << "    " << what << ": the resource holds " << parsed.size()
				<< " and the authored file declares " << authored.size() << "\n";
		for (auto const& name : authored)
			if (!parsed.count(name))
				out << "    " << what << " '" << name
					<< "': the authored file declares it and the resource does not "
					"hold it\n";
		for (auto const& name : parsed)
			if (!authored.count(name))
				out << "    " << what << " '" << name
					<< "': the resource holds it and the authored file declares "
					"nothing of it\n";
		return out.str();
	}

	// The variant families two count maps disagree on. The count is the
	// author's own number, so a resource that lost one or invented one is
	// named with both numbers rather than with a bare mismatch.
	std::string variantCountDifference(std::map<std::string, int> const& parsed,
		std::map<std::string, int> const& authored)
	{
		std::ostringstream out;
		if (parsed.size() != authored.size())
			out << "    variant families: the resource holds " << parsed.size()
				<< " and the authored file declares " << authored.size() << "\n";
		for (auto const& [name, count] : authored)
		{
			auto const found = parsed.find(name);
			if (found == parsed.end())
				out << "    variant family '" << name << "': the authored file "
					"declares " << count << " and the resource holds none\n";
			else if (found->second != count)
				out << "    variant family '" << name << "': the authored file "
					"declares " << count << " and the resource holds "
					<< found->second << "\n";
		}
		for (auto const& [name, count] : parsed)
			if (!authored.count(name))
				out << "    variant family '" << name << "': the resource holds "
					<< count << " and the authored file declares none\n";
		return out.str();
	}

	// Where each tile authored itself on the sheet, by name. The tile's own
	// `cell` is what the install stands the tile on; this map is the sheet
	// position the loader keeps keyed by name beside it. A resource that
	// lost either half would install tiles that agree with neither, so both
	// are compared.
	std::string cellMapDifference(std::map<std::string, AuthoredCell> const& parsed,
		std::map<std::string, AuthoredCell> const& authored)
	{
		std::ostringstream out;
		if (parsed.size() != authored.size())
			out << "    authored cells: the resource holds " << parsed.size()
				<< " and the authored file declares " << authored.size() << "\n";
		for (auto const& [name, cell] : authored)
		{
			auto const found = parsed.find(name);
			if (found == parsed.end())
				out << "    authored cell '" << name << "': the authored file "
					"puts it at (" << cell.column << ", " << cell.row
					<< ") and the resource holds none\n";
			else if (!sameCell(found->second, cell))
				out << "    authored cell '" << name << "': the resource holds ("
					<< found->second.column << ", " << found->second.row
					<< ") and the authored file says (" << cell.column << ", "
					<< cell.row << ")\n";
		}
		for (auto const& [name, cell] : parsed)
			if (!authored.count(name))
				out << "    authored cell '" << name << "': the resource holds ("
					<< cell.column << ", " << cell.row << ") and the authored file "
					"declares none\n";
		return out.str();
	}

	// Every way the tileset the resource parsed differs from the tileset
	// the authored file describes, as lines a person could go and fix.
	// Empty means the two agree on the sheet, the family, every tile's
	// cell, content, render offset and drawn size, every variant family
	// and every name in every kind.
	std::string tilesetDifference(AuthoredSectorTileset const& parsed,
		AuthoredSectorTileset const& authored)
	{
		std::ostringstream out;
		if (parsed.width != authored.width || parsed.height != authored.height)
			out << "    sheet size: the resource holds " << parsed.width << "x"
				<< parsed.height << " and the authored file says " << authored.width
				<< "x" << authored.height << "\n";
		if (parsed.family != authored.family)
			out << "    family: the resource holds " << familyName(parsed.family)
				<< " and the authored file says " << familyName(authored.family)
				<< "\n";
		if (parsed.tiles.size() != authored.tiles.size())
			out << "    tile count: the resource holds " << parsed.tiles.size()
				<< " and the authored file authors " << authored.tiles.size()
				<< "\n";
		for (auto const& [name, tile] : authored.tiles)
		{
			auto const found = parsed.tiles.find(name);
			if (found == parsed.tiles.end())
			{
				out << "    tile '" << name << "': the authored file authors it "
					"and the resource holds no such tile\n";
				continue;
			}
			if (!sameCell(found->second.cell, tile.cell))
				out << "    tile '" << name << "'.cell: the resource holds ("
					<< found->second.cell.column << ", " << found->second.cell.row
					<< ") and the authored file says (" << tile.cell.column << ", "
					<< tile.cell.row << ")\n";
			if (!sameRect(found->second.content, tile.content))
				out << "    tile '" << name << "'.content: the resource holds ("
					<< found->second.content.x << ", " << found->second.content.y
					<< ", " << found->second.content.width << ", "
					<< found->second.content.height << ") and the authored file "
					"says (" << tile.content.x << ", " << tile.content.y << ", "
					<< tile.content.width << ", " << tile.content.height << ")\n";
			if (!sameVec(found->second.offset, tile.offset))
				out << "    tile '" << name << "'.offset: the resource holds ("
					<< found->second.offset.x << ", " << found->second.offset.y
					<< ") and the authored file says (" << tile.offset.x << ", "
					<< tile.offset.y << ")\n";
			if (!sameVec(found->second.drawnSize, tile.drawnSize))
				out << "    tile '" << name << "'.drawnSize: the resource holds ("
					<< found->second.drawnSize.x << ", "
					<< found->second.drawnSize.y << ") and the authored file says ("
					<< tile.drawnSize.x << ", " << tile.drawnSize.y << ")\n";
		}
		for (auto const& [name, tile] : parsed.tiles)
			if (!authored.tiles.count(name))
				out << "    tile '" << name << "': the resource holds it and the "
					"authored file authors nothing of it\n";
		// The nested comparisons report their own strings, so the whole
		// report is assembled by concatenation rather than by writing into
		// the stream above.
		std::string difference = out.str();
		difference += variantCountDifference(parsed.variantCounts,
			authored.variantCounts);
		difference += cellMapDifference(parsed.cells, authored.cells);
		difference += nameSetDifference("surface name", parsed.surfaceNames,
			authored.surfaceNames);
		difference += nameSetDifference("boundary name", parsed.boundaryNames,
			authored.boundaryNames);
		difference += nameSetDifference("overlay name", parsed.overlayNames,
			authored.overlayNames);
		return difference;
	}

	// ------------------------------------------------------------------
	// The shipped sector tileset's dependency chain, staged.
	// ------------------------------------------------------------------

	// A resource directory staged out of the shipped manifest, holding the
	// sector tileset's whole dependency chain and nothing else.
	//
	// The records are `YAML::Clone`s of the shipped ones, so what the
	// manager instantiates is what ships. The chain is followed by `ref`
	// from the tileset record down through its text and its sheet to the
	// sheet's own image, so a manifest edit that repoints a dependency
	// restages the right records and the right files rather than leaving
	// this module behind.
	//
	// Nothing outside the chain is staged. `scanLocations()` instantiates
	// every record it reads, and the factories for the shipped `World`,
	// `Map`, `AgentType` and friends are compiled into the application
	// tier, which this module deliberately does not link.
	class StagedTilesetChain
	{
	public:
		// `mutateTileset`, when given, edits the staged tileset record on
		// the way in. The chain is closed over the *shipped* record first,
		// so a mutation that drops a dependency leaves the dropped record
		// staged and unreferenced. The refusal that follows is then about
		// the tileset's own declaration and cannot be confused with a
		// resource that was never in the manifest to be found.
		explicit StagedTilesetChain(smoke::Context const& context,
			std::string const& tag,
			std::function<void(YAML::Node&)> const& mutateTileset = {})
			: mDirectory(context.temporaryRoot() / tag)
		{
			auto const manifest = context.fixture("resources/Resources.yaml");
			auto const shipped = YAML::LoadFile(manifest.string());
			// Every shape check is preceded by a definedness check for the
			// same reason as in `declaredDependencies`: a missing key reads
			// back as a zombie, and asking a zombie what shape it is throws
			// instead of answering.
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
				// yaml-cpp's sequence iterator yields a `detail::iterator_value`,
				// which derives from `Node` but is not assignable to one. Naming
					// the type at the binding is what turns the handle into a plain
					// node rather than a pair-shaped something that cannot be stored.
				YAML::Node const record = entry;
				if (record.IsMap() && record["name"])
					byName[record["name"].as<std::string>()] = record;
			}

			auto const tileset = byName.find(kTilesetResource);
			require(tileset != byName.end(), "The shipped manifest registers no '"
				+ kTilesetResource + "' resource, so there is no sector tileset "
				"chain to stage");
			auto const tilesetType = tileset->second["type"];
			require(tilesetType.IsDefined() && tilesetType.IsScalar()
				&& tilesetType.as<std::string>() == pf::render::kSectorTilesetType,
				"The shipped manifest's '" + kTilesetResource + "' is not a `"
					+ pf::render::kSectorTilesetType + "`");
			// Composite, at the manifest end of the contract. A record that
			// declares a location while also declaring dependencies is one
			// the manager will silently ignore the location of; saying so
			// here is what stops that silence meaning anything.
			require(!tileset->second["location"], "The shipped '"
				+ kTilesetResource + "' record declares a `location`. A tileset "
				"is composite: it has no file of its own and takes its content "
				"from its `Content` dependency.");

			// The chain, followed by reference from the tileset down.
			std::vector<YAML::Node> chain;
			std::set<std::string> seen;
			std::vector<std::string> queue{ kTilesetResource };
			while (!queue.empty())
			{
				auto const name = queue.back();
				queue.pop_back();
				if (!seen.insert(name).second) continue;
				auto const found = byName.find(name);
				require(found != byName.end(), "The '" + kTilesetResource
					+ "' dependency chain names no '" + name + "' resource in the "
					"shipped manifest");
				chain.push_back(found->second);
				for (auto const& dependency : declaredDependencies(found->second))
					queue.push_back(dependency.ref);
			}

			// The content file, named by the tileset's own `Content`
			// dependency rather than hardcoded here, so the check that
			// deletes it deletes the file this manifest actually points at.
			for (auto const& dependency : declaredDependencies(tileset->second))
			{
				if (dependency.id != pf::render::kTilesetContentDependency)
					continue;
				auto const content = byName.find(dependency.ref);
				require(content != byName.end() && content->second["location"],
					"The '" + kTilesetResource + "` record's `Content` "
					"dependency names no resource with a location, so there is "
					"no authored text file to stage or to delete");
				mContentLocation = content->second["location"].as<std::string>();
			}
			require(!mContentLocation.empty(), "The shipped '" + kTilesetResource
				+ "' record declares no `Content` dependency, so the sector "
				"tileset has no authored text to be a resource about");

			// The clones the staged sequence points into. A yaml-cpp sequence
			// stores a raw pointer to each node pushed into it and takes no
			// share of the memory that owns that node, so a clone that died at
			// the end of its iteration would leave the sequence pointing at
			// freed memory and the dump reading a corpse. This vector owns
			// them, and is declared before the sequence so it outlives it.
			std::vector<YAML::Node> owners;
			auto records = YAML::Node(YAML::NodeType::Sequence);
			for (std::size_t index = 0; index < chain.size(); ++index)
			{
				owners.push_back(YAML::Clone(chain[index]));
				auto& clone = owners.back();
				// The tileset record is the first one pushed, because the
				// walk started from it.
				if (index == 0 && mutateTileset) mutateTileset(clone);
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

			// Every record in the chain that is not composite names a file
			// the manager will want to find. They come along as byte-for-
			// byte copies at the same relative paths.
			for (auto const& relative : mFiles)
			{
				auto const destination = mDirectory / relative;
				std::filesystem::create_directories(destination.parent_path());
				std::filesystem::copy_file(
					context.fixture("resources/" + relative), destination,
					std::filesystem::copy_options::overwrite_existing);
			}
		}

		std::filesystem::path const& directory() const { return mDirectory; }
		// The authored tileset YAML, relative to the staged directory and
		// to the shipped `resources/` bundle alike.
		std::string const& contentLocation() const { return mContentLocation; }

	private:
		std::filesystem::path mDirectory;
		std::string mContentLocation;
		std::vector<std::string> mFiles;
	};

	// ------------------------------------------------------------------
	// A real resource manager over a staged chain.
	// ------------------------------------------------------------------

	// The application's own resource manager, built the way the
	// application builds its own - location factory, location, scan - over
	// `directory`, with the render module's tileset types registered on
	// top of the types the manager registers itself.
	//
	// The registration is the render module's `registerTilesetResource-
	// Types()`, which is the same entry point the application's
	// `registerApplicationResourceTypes()` calls. That is the seam the
	// render module owns: it owns the classes and the one function that
	// puts them in a manager, and the application owns the decision to
	// call it. The wiring of that decision into the application's own
	// registration is pinned by the application-level render test, which
	// is the only place that can reach it.
	//
	// No render system is passed, and none is asked for: creating and
	// loading a tileset reads text and parses it, and the `ImageSet` and
	// `Image` beneath it declare their MPP resources without a GPU.
	class TilesetResourceManager
	{
	public:
		explicit TilesetResourceManager(std::filesystem::path directory)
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

		TilesetResourceManager(TilesetResourceManager const&) = delete;
		TilesetResourceManager& operator=(TilesetResourceManager const&) =
			delete;

		// The full trip a consumer takes: acquire, create, load. Both the
		// create and the load recurse into dependencies, so this brings the
		// text file, the sheet and the sheet's image with it in the right
		// order without anything here naming them.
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

		resources::ResourceManager& manager() const { return *mManager; }

		~TilesetResourceManager()
		{
			// A check that threw part-way through still has to hand back
			// what it acquired, and a destructor that throws on the way out
			// would turn one failure into an abort.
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
		try
		{
			attempt();
		}
		catch (std::exception const& error)
		{
			return std::string(error.what());
		}
		return {};
	}

	// ------------------------------------------------------------------
	// The checks.
	// ------------------------------------------------------------------

	// Asking the resource manager for the sector tileset by name returns a
	// live, typed, parsed tileset resource whose dependencies resolve.
	void sectorTilesetResolvesThroughTheResourceManager(
		smoke::Context const& context)
	{
		StagedTilesetChain staged(context, "resolves");
		TilesetResourceManager manager(staged.directory());

		auto const resource = manager.acquireCreatedAndLoaded(kTilesetResource);
		auto const tileset = std::dynamic_pointer_cast<
			pf::render::SectorTilesetResource>(resource);
		require(tileset != nullptr, "Asking the resource manager for '"
			+ kTilesetResource + "' returned no `SectorTilesetResource`. The "
			"type the shipped manifest declares is not registered with the "
			"application's resource types.");
		require(resource->getType() == pf::render::kSectorTilesetType,
			"The sector tileset resource reports its type as '" + resource->getType()
				+ "'; the manifest declares `" + pf::render::kSectorTilesetType
				+ "` and the two are the same fact stated twice.");
		require(resource->getName() == kTilesetResource, "The sector tileset "
			"resource came back under the name '" + resource->getName() + "'.");

		// Composite: no file of its own, at the resource end of the
		// contract. The manifest declares no location, so the manager hands
		// the resource no source, and there is nothing here for a path to
		// have come from.
		require(resource->getSource().empty(), "The sector tileset resource "
			"carries a source of its own ('" + resource->getSource() + "'). It is "
			"composite: it declares no file and its content arrives through its "
			"`Content` dependency.");

		// The tiles the resource parsed are the tiles the authored YAML
		// describes.
		auto const authored = authoredFromShipped(context, staged.contentLocation());
		require(tilesetDifference(tileset->tileset(), authored).empty(),
			"The sector tileset resource did not parse its content as the authored "
			"YAML describes it:\n"
			+ tilesetDifference(tileset->tileset(), authored));

		// The text dependency is the shipped authored text, not something
		// else that happens to be the right shape.
		auto const content = std::dynamic_pointer_cast<resources::TextFileResource>(
			resource->getDependentResource(pf::render::kTilesetContentDependency));
		require(content != nullptr, "The sector tileset resource has no `Content` "
			"dependency that resolves to a `TextFile`.");
		require(content->getText()
			== readFile(context.fixture("resources/" + staged.contentLocation())),
			"The sector tileset's `Content` dependency holds text other than the "
			"shipped authored tileset, so the resource is not being fed the file "
			"the manifest points at.");

		// The sheet dependency resolves to the Sector sheet.
		require(resource->hasDependentResource(pf::render::kTilesetImageSetDependency),
			"The sector tileset resource has no `ImageSet` dependency. The "
			"pairing between a tileset and its sheet is a resource dependency, "
			"and without it there is nothing to pair.");
		auto const sheet = std::dynamic_pointer_cast<resources::ImageSetResource>(
			resource->getDependentResource(pf::render::kTilesetImageSetDependency));
		require(sheet != nullptr, "The sector tileset's `ImageSet` dependency did "
			"not resolve to an `ImageSetResource`.");
		require(sheet->getName() == "SectorAtlas", "The sector tileset's "
			"`ImageSet` dependency resolved to '" + sheet->getName() + "'; the "
			"shipped manifest pairs it with the Sector sheet.");
	}

	// The tileset reads no file of its own, and that is checked by taking
	// the files away.
	//
	// The resource is built and loaded first, so its `Content` dependency
	// holds the authored text in memory. Then the content file is deleted
	// from the staged directory and the tileset is rebuilt on its own -
	// destroy, create, load again, with nothing on disk behind the text it
	// was fed. A tileset that opened a file of its own, which is what the
	// renderer used to do, fails here. A tileset that reads only what it
	// was handed comes back with every tile it had.
	//
	// This is also the shape reload takes: the text is re-read, the tileset
	// is rebuilt from it, and no part of the tileset goes looking for a
	// path. #1137 drives that chain across a whole dependency tree; this
	// pins that one link of it cannot touch the filesystem.
	void sectorTilesetReadsNoFileOfItsOwn(smoke::Context const& context)
	{
		StagedTilesetChain staged(context, "no-file");
		TilesetResourceManager manager(staged.directory());

		auto const resource = manager.acquireCreatedAndLoaded(kTilesetResource);
		auto const tileset = std::dynamic_pointer_cast<
			pf::render::SectorTilesetResource>(resource);
		require(tileset != nullptr, "Asking the resource manager for '"
			+ kTilesetResource + "' returned no `SectorTilesetResource`.");

		// Read the expectation before anything is removed, from the shipped
		// file rather than the staged copy, so this check cannot be
		// affected by the deletion it is about to perform.
		auto const authored = authoredFromShipped(context, staged.contentLocation());

		auto const onDisk = staged.directory() / staged.contentLocation();
		require(std::filesystem::exists(onDisk), "The staged content file is not "
			"where the staged manifest said it was: " + onDisk.string());
		require(std::filesystem::remove(onDisk), "Could not remove the staged "
			"content file: " + onDisk.string());
		require(!std::filesystem::exists(onDisk), "The staged content file "
			"survived removal, so the check below would not have been testing "
			"anything: " + onDisk.string());

		require(refusal([&]
			{
				manager.manager().refreshResource(resource);
			}).empty(), "Rebuilding the sector tileset with its content file gone "
			"raised a refusal, which means it reached for a file rather than for "
			"the text its `Content` dependency holds.");

		require(tilesetDifference(tileset->tileset(), authored).empty(),
			"Rebuilding the sector tileset with its content file gone did not "
			"come back with the tiles the authored YAML describes:\n"
			+ tilesetDifference(tileset->tileset(), authored));
	}

	// A tileset wired without its text is refused by name.
	//
	// The mistake this guards is a manifest edit that keeps the sheet and
	// drops the content. A resource that accepted that would come back as
	// an empty tileset with no complaint attached, and the first anyone
	// would hear of it is a viewport drawing nothing. The refusal names the
	// resource and the dependency that is missing, which is the whole of
	// what an author needs in order to fix the right file.
	void aTilesetWithoutItsContentDependencyIsRefused(
		smoke::Context const& context)
	{
		StagedTilesetChain staged(context, "no-content", [](YAML::Node& record)
		{
			// Keep the sheet and drop the text. The ref is read off the
			// record's own declaration rather than written here, so the
			// mutation stays pointed at the real sheet if it is ever renamed.
			auto const before = YAML::Clone(record);
			std::string sheet;
			for (auto const& dependency : declaredDependencies(before))
				if (dependency.id == pf::render::kTilesetImageSetDependency)
					sheet = dependency.ref;
			require(!sheet.empty(), "The shipped sector tileset declares no "
				"`ImageSet` dependency for this check to keep");
			record["DependentResources"]["DependentResource"] =
				YAML::Node(YAML::NodeType::Map);
			record["DependentResources"]["DependentResource"]["id"] =
				pf::render::kTilesetImageSetDependency;
			record["DependentResources"]["DependentResource"]["ref"] = sheet;
		});
		TilesetResourceManager manager(staged.directory());

		auto const message = refusal([&]
		{
			manager.acquireCreatedAndLoaded(kTilesetResource);
		});
		require(!message.empty(), "A sector tileset declared with a sheet and no "
			"`Content` dependency created without refusal. It would have handed "
			"its consumers an empty tileset and no reason.");
		require(message.find(kTilesetResource) != std::string::npos,
			"The refusal did not name the resource at fault: " + message);
		require(message.find(pf::render::kTilesetContentDependency)
			!= std::string::npos, "The refusal did not name the missing `Content` "
			"dependency: " + message);
	}
}

void render_smoke::registerSectorTilesetResource(std::vector<smoke::Check>& checks)
{
	checks.push_back({
		"tilesetResource/sectorTilesetResolvesThroughTheResourceManager",
		isolated<sectorTilesetResolvesThroughTheResourceManager> });
	checks.push_back({ "tilesetResource/sectorTilesetReadsNoFileOfItsOwn",
		isolated<sectorTilesetReadsNoFileOfItsOwn> });
	checks.push_back({ "tilesetResource/aTilesetWithoutItsContentDependencyIsRefused",
		isolated<aTilesetWithoutItsContentDependencyIsRefused> });
}
