// The dependency-driven refresh walk (#1136, spec #1129).
//
// Reload Artwork has to re-read a tileset and everything behind it: the
// authored text it parses, the sheet whose pixels it cuts, the decoded
// image underneath that sheet. The manager's own `refreshResource` reads
// the one resource it is handed and deliberately nothing else, so the
// cascade had to live somewhere, and where it lived was the problem.
//
// Until #1136 it lived in a hand-ordered list of resource kinds. That
// worked, and it was the kind of thing that keeps working right up until
// the day a resource grows a third dependency and nobody edits the list,
// after which reload refreshes three of four things and reports that it
// reloaded. Nothing fails loudly. The stale resource draws.
//
// The walk in `refreshWithDependencies()` reads `getDependentResources()`
// instead - the list the resource already carries, in the order it was
// declared - and so has no kind order to get out of date. These checks are
// built around that claim rather than around the tileset chain it happens
// to be used on, because the claim is the thing that could quietly stop
// being true.
//
// Three of the six chains below are not tilesets at all. A `ChainNode`
// resource is a type the application does not have, linked by hand through
// the protected `addDependentResource`; a diamond is two paths to one
// shared node; a cycle is a graph with no bottom. If the walk only worked
// for the four kinds it was written against, it would be the old list with
// an extra step, and a check that only ever walks a tileset could not tell
// the two apart. The sixth chain is the one where a shared dependency fails
// to re-read (#1145), built on a resource whose `destroy()` deliberately
// keeps its content so the failure is not hidden by the type's own
// housekeeping.
//
// What is asserted:
//
//   * a real shipped tileset chain refreshes deepest first - every resource
//     is refreshed strictly after everything its own list reaches - and
//     the text, the image and the parsed tiles are each observably re-read
//     rather than kept;
//   * a dependency whose refresh threw is left out of the caller's record,
//     so a second consumer sharing it retries it and fails too rather than
//     reporting clean against content that was never re-read;
//   * the walk follows the declared list and not a kind order, on chains
//     of a type it has never seen, at depths from one to thirteen;
//   * a dependency two paths reach is refreshed once and not twice, and a
//     resource already refreshed by the pass is not refreshed again;
//   * two sheets cut from one image refresh that image once, driven
//     through the shipped manifest with one sheet's `Image` dependency
//     repointed at the other's;
//   * a cycle is refused with both names in the message instead of being
//     followed into a recursion that never ends.

#include "Checks.h"

#include "ResourceRefresh.h"
#include "SectorTileset.h"
#include "TileArtwork.h"
#include "TilesetResources.h"

#include <mpp/Logger.h>
#include <mpp/ResourceManager.h>
#include <willpower/application/resourcesystem/DirectoryResourceLocation.h>
#include <willpower/application/resourcesystem/ImageResource.h>
#include <willpower/application/resourcesystem/ImageSetResource.h>
#include <willpower/application/resourcesystem/Resource.h>
#include <willpower/application/resourcesystem/ResourceManager.h>
#include <willpower/application/resourcesystem/TextFileResource.h>
#include <willpower/common/Logger.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
	using smoke::require;
	namespace resources = wp::application::resourcesystem;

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

	// Rewrites the `Image` dependency of one record to point somewhere else.
	// Both spellings of the dependency block are handled, for the same
	// reason `declaredDependencies` reads both: the manifest uses one for a
	// single dependency and the other for several, and which one a given
	// record uses is not something a caller should have to know.
	void repointImageDependency(YAML::Node& record, std::string const& target)
	{
		auto const repoint = [&](YAML::Node& entry)
		{
			if (entry["id"] && entry["id"].as<std::string>() == "Image")
				entry["ref"] = target;
		};
		auto holder = record["DependentResources"];
		if (!holder.IsDefined() || !holder.IsMap()) return;
		auto entries = holder["DependentResource"];
		if (!entries.IsDefined()) return;
		if (entries.IsSequence()) for (auto entry : entries) repoint(entry);
		else repoint(entries);
	}

	// The record types a tileset's chain can pass through.
	std::set<std::string> const kAtlasTypes { "Image", "ImageSet", "TextFile",
		"ObjectTileset", "SectorTileset" };

	// Writes an uncompressed 24-bit BMP of one solid colour.
	//
	// The chain check replaces the staged sheet with a different picture, and
	// "different" has to mean observably different rather than differently
	// ordered bytes. It also has to mean *big enough*: an `ImageSet` checks
	// every region it declares against the extent of the image underneath it
	// when it loads, and refuses the whole set if the picture shrank. The
	// shipped Sector sheet is 1920 x 1920 and its declared regions reach
	// 1536 across and 1920 down, so the replacement is 1536 x 1920 - a
	// width the decoded image will report as changed and an extent every
	// region still fits inside.
	//
	// Written here rather than committed as a fixture because the alternative
	// is a second multi-megabyte binary in the repository to prove one
	// assertion, and a reader of that fixture would have to guess why it
	// exists. These bytes are uncompressed RGB with no palette and no
	// compression, which is the one image format small enough to state in
	// full and that the decoder accepts on content rather than on file name.
	void writeSolidSheet(std::filesystem::path const& path, int width, int height)
	{
		std::ofstream out(path, std::ios::binary | std::ios::trunc);
		require(bool(out), "Could not write the replacement sheet at "
			+ path.string());
		auto const rowBytes = static_cast<std::uint32_t>(width) * 3u;
		auto const pixelBytes = rowBytes * static_cast<std::uint32_t>(height);
		auto const put16 = [&](std::uint16_t value)
		{
			out.write(reinterpret_cast<char const*>(&value), 2);
		};
		auto const put32 = [&](std::uint32_t value)
		{
			out.write(reinterpret_cast<char const*>(&value), 4);
		};
		out.write("BM", 2);
		put32(54u + pixelBytes);
		put32(0u);
		put32(54u);
		put32(40u); // BITMAPINFOHEADER
		put32(static_cast<std::uint32_t>(width));
		put32(static_cast<std::uint32_t>(height));
		put16(1u); // colour planes
		put16(24u); // bits per pixel
		put32(0u); // BI_RGB: stored, not compressed
		put32(pixelBytes);
		put32(2835u); // ~72 dpi, both axes
		put32(2835u);
		put32(0u);
		put32(0u);
		// One row of solid pixels, written once per row. BMP rows run
		// bottom-up, which a solid fill makes a fact with no consequence.
		std::string row(static_cast<std::size_t>(rowBytes), '\0');
		for (std::size_t i = 0; i + 2 < row.size(); i += 3)
		{
			row[i] = '\x10';
			row[i + 1] = '\x20';
			row[i + 2] = '\x30';
		}
		for (int y = 0; y < height; ++y) out.write(row.data(), row.size());
		require(bool(out), "Could not finish writing the replacement sheet at "
			+ path.string());
	}

	// A resource directory staged out of the shipped manifest, holding the
	// dependency closure of every named root and nothing else.
	//
	// The mutation hook runs over the cloned records before the closure is
	// walked, so a check that repoints a dependency stages the graph as it
	// now reads rather than as it was shipped. That matters for the shared
	// image check below: the repointed-away image has to be absent from the
	// staged directory, because a check that leaves it present cannot tell
	// "refreshed once" from "refreshed once and had a second one sitting
	// there unused".
	class StagedRecords
	{
	public:
		StagedRecords(smoke::Context const& context, std::string const& tag,
			std::vector<std::string> const& roots,
			std::function<void(YAML::Node&)> const& mutate = {})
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

			// Clone first, mutate the clones, then walk. The shipped file is
			// never written to, and every check stages its own directory, so
			// no check can see another one's edits.
			std::map<std::string, YAML::Node> byName;
			for (auto const& entry : shippedRecords)
			{
				YAML::Node const record = entry;
				if (record.IsMap() && record["name"])
				{
					auto clone = YAML::Clone(record);
					if (mutate) mutate(clone);
					byName[clone["name"].as<std::string>()] = std::move(clone);
				}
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

			auto records = YAML::Node(YAML::NodeType::Sequence);
			for (auto const& record : chain)
			{
				mRecords.push_back(record);
				if (record["location"])
					mFiles.push_back(record["location"].as<std::string>());
				records.push_back(record);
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

		// Where a staged record's own file landed inside the staged
		// directory, so a check can go and edit it afterwards.
		std::filesystem::path locationOf(std::string const& name) const
		{
			for (auto const& record : mRecords)
				if (record["name"] && record["name"].as<std::string>() == name
					&& record["location"])
					return mDirectory / record["location"].as<std::string>();
			require(false, "The staged manifest holds no '" + name
				+ "' record with a `location` to edit.");
			return {};
		}

	private:
		std::filesystem::path mDirectory;
		std::vector<YAML::Node> mRecords;
		std::vector<std::string> mFiles;
	};

	// A real resource manager over the staged records, built the way the
	// application builds its own, with the render module's tileset types
	// registered on top. No render system is passed and none is asked for:
	// creating and loading a tileset reads text and parses it, and the
	// `ImageSet` and `Image` beneath it declare their MPP resources
	// without a GPU.
	class RefreshResourceManager
	{
	public:
		explicit RefreshResourceManager(std::filesystem::path directory)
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
			// An empty directory means no location at all. The checks that
			// build their graph by hand have nothing to scan, and there is no
			// such thing as an empty manifest to scan - the schema requires at
			// least one record - so a dummy record would be the only way to
			// put a location here, and it would put a resource in the manager
			// that no check is about.
			if (!mDirectory.empty())
			{
				mManager->addResourceLocation("Directory", mDirectory.string(),
					"Resources.yaml");
				mManager->scanLocations();
			}
		}

		// A manager with no resource location at all, for the checks that
		// build their graph by hand. There is no such thing as an empty
		// manifest - the schema requires at least one record - so the way to
		// hold nothing but what a check registers itself is to hold no place
		// to scan.
		RefreshResourceManager() : RefreshResourceManager(std::filesystem::path {}) {}

		RefreshResourceManager(RefreshResourceManager const&) = delete;
		RefreshResourceManager& operator=(RefreshResourceManager const&) = delete;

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

		// A resource registered by hand rather than read from a manifest.
		// The walk has to work for these too, and a cycle is only reachable
		// through them.
		void addProgrammatic(std::shared_ptr<resources::Resource> const& resource)
		{
			mManager->addResource(resource);
			mAcquired.push_back(resource);
		}

		void create(resources::ResourcePtr const& resource)
		{
			mManager->createResource(resource);
		}

		resources::ResourceManager& manager() const { return *mManager; }

		~RefreshResourceManager()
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

	// Records the resources the manager actually re-created, in the order
	// it did it.
	//
	// `Creating` is the state worth recording because it fires exactly once
	// per real re-creation and not at all for a resource that was skipped.
	// `refreshResource` clears the created flag before it goes back
	// through create, so a refresh of an already-created resource still
	// lands here, and a resource the walk never reached never does. This is
	// the manager's own existing observation seam rather than a new one,
	// which means the order recorded is the order the manager acted in and
	// not the order the walk believes it asked for.
	class RefreshRecorder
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

		std::vector<std::string> const& created() const { return mCreated; }

		int times(std::string const& name) const
		{
			return static_cast<int>(std::count(mCreated.begin(), mCreated.end(),
				name));
		}

		// Position in the refresh order, or -1 when the resource was never
		// refreshed at all.
		int indexOf(std::string const& name) const
		{
			auto const found = std::find(mCreated.begin(), mCreated.end(), name);
			return found == mCreated.end() ? -1
				: static_cast<int>(std::distance(mCreated.begin(), found));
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

	// A resource of a type this walk has never heard of.
	//
	// The claim being checked is that the walk reads the declared dependency
	// list rather than a list of known kinds, and the only way to check a
	// claim about everything is to try it on something the implementation
	// cannot have been written around. This is that something: it counts its
	// own creations, links to other nodes through the protected
	// `addDependentResource`, and knows nothing about atlases, sheets,
	// tilesets or text. If `refreshWithDependencies` grew a switch on
	// resource type, this is the resource that would walk wrong.
	class ChainNodeResource final : public resources::Resource
	{
	public:
		explicit ChainNodeResource(std::string const& name)
			: Resource(name, "", "ChainNode", "", {}, nullptr)
		{
		}

		void linkTo(std::shared_ptr<resources::Resource> const& dependency,
			std::string const& id)
		{
			addDependentResource(id, dependency);
		}

		int creations() const { return mCreations; }

	protected:
		void create(resources::DataStreamPtr, resources::ResourceManager*) override
		{
			++mCreations;
		}

	private:
		int mCreations { 0 };
	};

	std::shared_ptr<ChainNodeResource> makeNode(RefreshResourceManager& manager,
		std::string const& name)
	{
		auto node = std::make_shared<ChainNodeResource>(name);
		manager.addProgrammatic(node);
		return node;
	}

	// A dependency that can be made to fail on refresh and that keeps what
	// it last read through its own destruction (#1145).
	//
	// The shared-failed-dependency case cannot be built out of the shipped
	// chain, because `TextFileResource::destroy()` clears its text: a second
	// consumer that skipped the failed re-read then parses empty text and
	// fails anyway, and it fails for a reason that has nothing to do with
	// the walk. That accident is what this type removes. `destroy()` here is
	// deliberately not self-clearing - which is what most resource types do
	// - so after a failed refresh the resource is still holding the content
	// of its last successful read, and "skipped the failed read" and
	// "paired against content that was never re-read" become the same event
	// rather than one hiding behind the other.
	class FailingSharedResource final : public resources::Resource
	{
	public:
		explicit FailingSharedResource(std::string const& name)
			: Resource(name, "", "FailingShared", "", {}, nullptr)
		{
		}

		// Broken from here on rather than for one attempt only: the case is a
		// dependency that stays broken across the pass, so a second consumer
		// cannot be counted on to find a working read waiting for it.
		void breakOnRefresh() { mBroken = true; }

		// What the resource is holding right now. `destroy()` leaves this
		// alone, so after a failed refresh it still says what the last read
		// that succeeded put there.
		std::string const& content() const { return mContent; }
		int creations() const { return mCreations; }
		int destructions() const { return mDestructions; }

	protected:
		void create(resources::DataStreamPtr, resources::ResourceManager*) override
		{
			++mCreations;
			if (mBroken)
				throw std::runtime_error(getQualifiedName()
					+ " is broken and refuses to read again");
			mContent = "read-" + std::to_string(mCreations);
		}

		// Not self-clearing, on purpose. See the class comment.
		void destroy() override { ++mDestructions; }

	private:
		int mCreations { 0 };
		int mDestructions { 0 };
		bool mBroken { false };
		std::string mContent;
	};

	// A consumer that pairs against a dependency's content at create time,
	// the way a tileset parses whatever its `Content` resource is holding.
	// Recording the pairing is what makes "reported clean against content
	// that was never re-read" an assertion about a value rather than a story
	// about what some other type's destructor happens to do.
	class PairingConsumerResource final : public resources::Resource
	{
	public:
		PairingConsumerResource(std::string const& name,
			std::shared_ptr<FailingSharedResource> const& content,
			std::shared_ptr<resources::Resource> const& healthy)
			: Resource(name, "", "PairingConsumer", "", {}, nullptr)
			, mContent(content)
		{
			// Declared in this order on purpose. The walk goes down the list
			// before it refreshes anything, so the dependency that refreshes
			// cleanly is refreshed before the walk reaches the one that fails.
			// A clean dependency sitting after the failure is never reached at
			// all, and the half of the check that says an already-refreshed
			// resource is still skipped would then be resting on nothing.
			addDependentResource("Healthy", healthy);
			addDependentResource("Content", content);
		}

		std::string const& pairedWith() const { return mPairedWith; }
		int creations() const { return mCreations; }

	protected:
		void create(resources::DataStreamPtr, resources::ResourceManager*) override
		{
			++mCreations;
			mPairedWith = mContent->content();
		}

	private:
		std::shared_ptr<FailingSharedResource> mContent;
		int mCreations { 0 };
		std::string mPairedWith;
	};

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

	std::shared_ptr<resources::ImageResource> imageOf(
		resources::ResourcePtr const& sheet)
	{
		return std::dynamic_pointer_cast<resources::ImageResource>(
			sheet->getDependentResource("Image"));
	}

	// ------------------------------------------------------------------
	// AC: refreshing a tileset refreshes its whole chain, deepest first,
	// and the text, the image and the parsed tiles are each re-read.
	// ------------------------------------------------------------------
	void refreshingATilesetRefreshesItsWholeChainDeepestFirst(
		smoke::Context const& context)
	{
		StagedRecords staged(context, "dep-refresh-chain", { "SectorAtlasTiles" });
		RefreshResourceManager manager(staged.directory());
		auto const tileset = manager.acquireCreatedAndLoaded("SectorAtlasTiles");
		auto const content = contentOf(tileset);
		auto const sheet = sheetOf(tileset);
		auto const image = imageOf(sheet);
		require(content && sheet && image, "The staged Sector tileset does not "
			"reach a `TextFile`, an `ImageSet` and an `Image` through its declared "
			"dependencies, so there is no chain here to refresh.");

		// The before-state, taken from the resources themselves rather than
		// from the files, so what the assertions below compare against is
		// what the resources were holding rather than what was shipped.
		auto const textBefore = content->getText();
		auto const widthBefore = image->getWidth();
		auto const cellBefore = std::dynamic_pointer_cast<
			pf::render::SectorTilesetResource>(tileset)->tileset()
				.cells.at("background").column;
		require(cellBefore != 3, "The shipped Sector tileset already places "
			"`background` at column 3, so moving it there would prove nothing "
			"about a re-read.");

		// Two edits, one per leaf of the chain. The authored text moves a
		// tile the check can see in the parsed tileset; the sheet file is
		// replaced with a different picture of a different width, which the
		// decoded image reports.
		{
			auto tree = YAML::LoadFile(staged.locationOf("SectorsNewTilesetYaml")
				.string());
			auto cell = YAML::Node(YAML::NodeType::Sequence);
			cell.push_back(3);
			cell.push_back(5);
			tree["sprites"]["background"]["cell"] = cell;
			std::ofstream out(staged.locationOf("SectorsNewTilesetYaml").string(),
				std::ios::binary | std::ios::trunc);
			require(bool(out), "Could not rewrite the staged authored tileset at "
				+ staged.locationOf("SectorsNewTilesetYaml").string());
			out << YAML::Dump(tree);
		}
		writeSolidSheet(staged.locationOf("SectorAtlasImage"), 1536, 1920);

		RefreshRecorder recorder;
		std::set<resources::Resource*> refreshed;
		pf::render::refreshWithDependencies(manager.manager(), tileset, refreshed,
			recorder.callback());

		// The order the walk produced. `SectorAtlasTiles` declares `Content`
		// first and `ImageSet` second, so a depth-first walk down that list
		// and back up again reads the text before it reaches the image. What
		// the order is required to guarantee is not which of those two comes
		// first - they are independent - but that each one comes before the
		// resource that depends on it, which is every pairwise ordering the
		// chain has, and which is what the exact sequence below pins.
		require(recorder.created() == std::vector<std::string> {
			"SectorsNewTilesetYaml", "SectorAtlasImage", "SectorAtlas",
			"SectorAtlasTiles" },
			"Refreshing the Sector tileset re-created [" + recorder.joined()
			+ "]; the walk was expected to go down the declared list and refresh "
			"deepest first, which for this chain is the content text, then the "
			"image, then the sheet, then the tileset.");
		require(recorder.indexOf("SectorAtlasImage")
			< recorder.indexOf("SectorAtlas"), "The sheet was refreshed before "
			"the image underneath it, so the sheet would have been rebuilt over "
			"pixels that had not been re-read yet.");
		require(recorder.indexOf("SectorAtlas")
			< recorder.indexOf("SectorAtlasTiles"), "The tileset was refreshed "
			"before its sheet, so the tileset would have parsed its text against "
			"a sheet that had not been refreshed.");

		// Deepest first is only worth having if the refresh was real. Each
		// of the three leaves reports the edit made after the first load.
		require(content->getText() != textBefore, "The `Content` text resource "
			"is holding the same text it held before the refresh although its file "
			"was rewritten first, so the refresh re-created the resource without "
			"re-reading the file.");
		require(image->getWidth() != widthBefore, "The `Image` resource still "
			"reports " + std::to_string(widthBefore) + " wide after the file "
			"beneath it was replaced with a different picture, so the image was "
			"never re-decoded.");
		require(image->getWidth() == 1536, "The refreshed image is "
			+ std::to_string(image->getWidth()) + " wide; the replacement sheet "
			"was written at 1536, so the image did not read the file that was "
			"put there.");
		auto const cellAfter = std::dynamic_pointer_cast<
			pf::render::SectorTilesetResource>(tileset)->tileset()
				.cells.at("background").column;
		require(cellAfter == 3, "The tileset still places `background` at column "
			+ std::to_string(cellAfter) + " after a refresh whose authored file "
			"had moved it to column 3, so the tileset re-parsed the text that was "
			"parsed before rather than the text the refreshed `Content` resource "
			"is holding.");

		require(refreshed.size() == 4, "The walk recorded "
			+ std::to_string(refreshed.size()) + " refreshed resource(s) for a "
			"chain of 4, so it either stopped short or went past the chain.");
		require(refreshed.count(tileset.get()) > 0, "The walk left the resource "
			"it started from out of the refreshed set. The root is part of the "
			"chain and the caller's dedup record has to say it was refreshed.");
	}

	// The three checks below take no context because they stage nothing: a
	// hand-built graph needs no directory, no manifest and no shipped file.
	// The parameter is still there because the runner's signature requires
	// it, and is left unnamed rather than given a name it never reads.
	//
	// ------------------------------------------------------------------
	// AC: the walk is driven by the dependency list and not by a
	// hand-ordered list of resource kinds; it works at any chain depth.
	// ------------------------------------------------------------------
	void theWalkFollowsTheDeclaredListAndNotAKindOrder(
		smoke::Context const&)
	{
		// Depths from one to thirteen, including a depth no tileset chain
		// reaches. A walk that recursed through the declared list would not
		// notice; a walk that had been written against the four kinds it was
		// first used on would start getting the order wrong somewhere.
		for (int const depth : { 1, 2, 5, 13 })
		{
			RefreshResourceManager manager {};
			std::vector<std::shared_ptr<ChainNodeResource>> nodes;
			for (int i = 0; i < depth; ++i)
				nodes.push_back(makeNode(manager, "n" + std::to_string(i)));
			// n0 -> n1 -> ... -> n(depth-1). The root is the shallowest and
			// the last node is the deepest thing the walk can reach.
			for (int i = 0; i + 1 < depth; ++i)
				nodes[i]->linkTo(nodes[i + 1], "next");
			manager.create(nodes[0]);
			for (auto const& node : nodes)
				require(node->creations() == 1, "A chain node was not created "
					"exactly once before the refresh, so the refresh count below "
					"would not mean what it says.");

			RefreshRecorder recorder;
			std::set<resources::Resource*> refreshed;
			pf::render::refreshWithDependencies(manager.manager(), nodes[0],
				refreshed, recorder.callback());

			require(recorder.created().size() == static_cast<std::size_t>(depth),
				"A depth-" + std::to_string(depth) + " chain refreshed "
				+ std::to_string(recorder.created().size()) + " resource(s), so "
				"the walk did not reach the whole chain.");
			for (int i = 0; i < depth; ++i)
			{
				auto const expected = "n" + std::to_string(depth - 1 - i);
				require(recorder.created()[i] == expected, "A depth-"
					+ std::to_string(depth) + " chain refreshed '"
					+ recorder.created()[i] + "' at position " + std::to_string(i)
					+ " instead of '" + expected + "', so the walk did not go "
					"deepest first.");
			}
			for (auto const& node : nodes)
				require(node->creations() == 2, "A chain node ended the refresh "
					"with " + std::to_string(node->creations()) + " creation(s) "
					"instead of exactly 2, so the walk either skipped it or "
					"refreshed it more than once.");
			require(refreshed.size() == static_cast<std::size_t>(depth),
				"The refreshed set holds " + std::to_string(refreshed.size())
				+ " entries for a chain of " + std::to_string(depth) + ".");
		}
	}

	// ------------------------------------------------------------------
	// AC: deduplication is by resource identity - a dependency two paths
	// reach is refreshed once, and a resource already refreshed by the
	// pass is not refreshed again.
	// ------------------------------------------------------------------
	void aDependencyTwoPathsReachIsRefreshedOnce(smoke::Context const&)
	{
		RefreshResourceManager manager {};
		auto const root = makeNode(manager, "root");
		auto const left = makeNode(manager, "left");
		auto const right = makeNode(manager, "right");
		auto const shared = makeNode(manager, "shared");
		root->linkTo(left, "left");
		root->linkTo(right, "right");
		left->linkTo(shared, "bottom");
		right->linkTo(shared, "bottom");
		manager.create(root);
		require(shared->creations() == 1, "The shared node was not created once "
			"before the walk, so the count below would not be measuring the walk.");

		RefreshRecorder recorder;
		std::set<resources::Resource*> refreshed;
		pf::render::refreshWithDependencies(manager.manager(), root, refreshed,
			recorder.callback());

		require(recorder.times("shared") == 1, "The walk refreshed the shared "
			"dependency " + std::to_string(recorder.times("shared"))
			+ " times through a diamond that reaches it twice. Two paths meeting at "
			"one resource are one read, because the dedup is by the resource "
			"itself and both paths arrive at the same one.");
		require(shared->creations() == 2, "The shared node reports "
			+ std::to_string(shared->creations()) + " creations after a walk "
			"that reached it twice, so it was read more than once regardless of "
			"what the recorded order says.");
		require(recorder.created() == std::vector<std::string> { "shared",
			"left", "right", "root" }, "The diamond refreshed ["
			+ recorder.joined() + "]; deepest first, with the shared bottom "
			"refreshed once, is shared, left, right, root.");

		// The set is the caller's record across calls, which is what lets a
		// reload of several roots share one read between them.
		pf::render::refreshWithDependencies(manager.manager(), left, refreshed,
			recorder.callback());
		require(recorder.created().size() == 4, "Refreshing a second root that "
			"shares its whole chain with a root already refreshed did "
			+ std::to_string(recorder.created().size() - 4)
			+ " further creation(s). The caller's set spans calls on purpose: a "
			"resource the pass has already read is read once, not once per root.");
	}

	// ------------------------------------------------------------------
	// AC: a resource whose refresh threw is not left in the caller's
	// refreshed set, and a second consumer sharing it does not report clean
	// while pairing against content that was never re-read.
	// ------------------------------------------------------------------
	void aDependencyWhoseRefreshThrewIsNotLeftAsRefreshed(
		smoke::Context const&)
	{
		RefreshResourceManager manager {};
		auto const shared = std::make_shared<FailingSharedResource>("SharedContent");
		manager.addProgrammatic(shared);
		auto const healthy = makeNode(manager, "SharedHealthy");
		auto const first = std::make_shared<PairingConsumerResource>("FirstTiles",
			shared, healthy);
		manager.addProgrammatic(first);
		auto const second = std::make_shared<PairingConsumerResource>("SecondTiles",
			shared, healthy);
		manager.addProgrammatic(second);
		manager.create(first);
		manager.create(second);

		// The before-state: both consumers are standing on the one read the
		// shared dependency took at create time, and nothing is broken yet.
		require(shared->content() == "read-1", "The shared dependency's first "
			"read left '" + shared->content() + "' rather than 'read-1', so the "
			"pairing asserted below would not be measuring a re-read.");
		require(first->pairedWith() == "read-1" && second->pairedWith() == "read-1",
			"A consumer did not pair with the shared dependency's first read "
			"before anything failed, so there is no stale pairing here to be "
			"protected against.");

		shared->breakOnRefresh();

		RefreshRecorder recorder;
		std::set<resources::Resource*> refreshed;
		bool firstRefused = false;
		std::string firstMessage;
		try
		{
			pf::render::refreshWithDependencies(manager.manager(), first,
				refreshed, recorder.callback());
		}
		catch (std::exception const& error)
		{
			firstRefused = true;
			firstMessage = error.what();
		}

		require(firstRefused, "Refreshing a consumer whose shared dependency was "
			"broken came back without an error, so the walk got no further than "
			"nothing at all and reported that it had gone all the way.");
		require(shared->creations() == 2, "The walk made "
			+ std::to_string(shared->creations() - 1) + " attempt(s) at the shared "
			"dependency's re-read; one was expected, and the throw is the failure "
			"this check is built on rather than a thing to be avoided.");
		require(shared->destructions() == 1, "The refresh did not destroy the "
			"shared dependency before attempting to re-read it, so the resource "
			"would not be standing in its post-destroy state and the stale content "
			"asserted next would not be the state a later consumer would meet.");
		// The point of this resource type: the failed refresh leaves the stale
		// read behind. Anything that pairs with it from here is pairing with
		// content that was never re-read.
		require(shared->content() == "read-1", "The failed refresh left '"
			+ shared->content() + "' in the dependency instead of the stale "
			"'read-1' its last successful read put there, so this check would no "
			"longer be able to tell a skipped read from a fresh one.");
		require(refreshed.count(shared.get()) == 0, "The walk left the shared "
			"dependency in the caller's refreshed set although its refresh threw. "
			"That record is a claim that the pass re-read it, and the pass did "
			"not; every later path sharing the set would skip a read that never "
			"happened.");
		require(refreshed.count(first.get()) == 0, "The walk recorded the "
			"resource it started from as refreshed even though it died below it, "
			"so the consumer that never got re-read is now marked as having been.");
		require(first->creations() == 1, "The consumer above the failed "
			"dependency was re-created " + std::to_string(first->creations())
			+ " times; nothing below it was re-read, so it should not have been "
			"rebuilt at all.");
		// The clean dependency is the other half of the record: it was read
		// again, and the failure next to it must not take that fact away.
		require(refreshed.count(healthy.get()) > 0, "The dependency that "
			"refreshed cleanly is not in the caller's set after a pass in which "
			"it was refreshed; a later path would re-read it for nothing, and the "
			"shared-read-once guarantee would be broken by an unrelated failure.");
		require(healthy->creations() == 2, "The cleanly-refreshed dependency "
			"reports " + std::to_string(healthy->creations()) + " creations after "
			"one refresh pass, so it was not refreshed exactly once.");

		// The second consumer, driven with the same set - which is exactly how
		// one reload drives the Sector walk and the three object slots off one
		// record (#1137).
		bool secondRefused = false;
		std::string secondMessage;
		try
		{
			pf::render::refreshWithDependencies(manager.manager(), second,
				refreshed, recorder.callback());
		}
		catch (std::exception const& error)
		{
			secondRefused = true;
			secondMessage = error.what();
		}

		require(secondRefused, "The second consumer sharing the failed "
			"dependency reported clean after a pass in which that dependency "
			"failed to re-read. It was expected to retry the dependency and fail "
			"on it; instead it went on pairing against '" + second->pairedWith()
			+ "', content nothing re-read this pass. The first pass said '"
			+ firstMessage + "'.");
		require(shared->creations() == 3, "Across both passes the shared "
			"dependency was read " + std::to_string(shared->creations() - 1)
			+ " time(s) after the create-time read. Two were expected - one per "
			"pass - and a count of one would mean the second consumer skipped it "
			"on the strength of a record the failed refresh should not have left.");
		require(second->creations() == 1 && second->pairedWith() == "read-1",
			"The second consumer was rebuilt over the failed dependency ("
			+ std::to_string(second->creations()) + " creations, paired with '"
			+ second->pairedWith() + "'); a refusal is allowed to leave this "
			"consumer exactly as it stood, and nothing else.");
		require(refreshed.count(second.get()) == 0, "The second consumer is in "
			"the refreshed set after a pass that refused it, so a third path "
			"would skip a consumer that was never refreshed.");
		require(secondMessage.find("SharedContent") != std::string::npos,
			"The second refusal says '" + secondMessage + "'; a consumer that "
			"failed on a shared dependency has to name it, because that is the "
			"resource a reload report has to say could not be re-read.");
		require(healthy->creations() == 2, "The cleanly-refreshed dependency "
			"was refreshed again on the second pass (" + std::to_string(
				healthy->creations()) + " creations). A resource the pass already "
			"read is read once, and a failure elsewhere in the graph does not "
			"void that.");
	}

	// ------------------------------------------------------------------
	// AC: two sheets cut from one image cause that image to be refreshed
	// once, not twice.
	// ------------------------------------------------------------------
	void twoSheetsCutFromOneImageRefreshThatImageOnce(
		smoke::Context const& context)
	{
		// The shipped manifest pairs each sheet with its own picture, and
		// neither of those two is big enough to carry the other's declared
		// regions. The staged copy repoints both at the Objects atlas, which
		// is big enough for both. That makes these two sheets two cuts of
		// one picture, and it puts the sharing where the walk has to find it:
		// in the declared dependency list, with nothing anywhere saying that
		// anyone meant it.
		StagedRecords staged(context, "dep-refresh-shared-image",
			{ "StationFurnitureAtlasTiles", "DoctorFemale1AtlasTiles" },
			[](YAML::Node& record)
			{
				if (!record["name"]) return;
				auto const name = record["name"].as<std::string>();
				if (name == "StationFurnitureAtlas" || name == "DoctorFemale1Atlas")
					repointImageDependency(record, "ObjectAtlasImage");
			});
		RefreshResourceManager manager(staged.directory());
		auto const furniture = manager.acquireCreatedAndLoaded(
			"StationFurnitureAtlasTiles");
		auto const doctor = manager.acquireCreatedAndLoaded(
			"DoctorFemale1AtlasTiles");
		auto const furnitureSheet = sheetOf(furniture);
		auto const doctorSheet = sheetOf(doctor);
		require(furnitureSheet && doctorSheet, "Neither staged themed tileset "
			"resolves an `ImageSet`, so there are no two sheets here to share.");

		auto const furnitureImage = imageOf(furnitureSheet);
		auto const doctorImage = imageOf(doctorSheet);
		require(furnitureImage && doctorImage, "One of the two staged sheets "
			"resolves no `Image` dependency, so there is no shared image to "
			"count.");
		require(furnitureImage.get() == doctorImage.get(), "The two staged "
			"sheets do not resolve the same `Image` instance, so this check is "
			"not standing on two sheets cut from one image and its count means "
			"nothing.");

		RefreshRecorder recorder;
		std::set<resources::Resource*> refreshed;
		pf::render::refreshWithDependencies(manager.manager(), furniture,
			refreshed, recorder.callback());
		pf::render::refreshWithDependencies(manager.manager(), doctor, refreshed,
			recorder.callback());

		require(recorder.times("ObjectAtlasImage") == 1, "Two sheets cut from "
			"one image refreshed that image "
			+ std::to_string(recorder.times("ObjectAtlasImage"))
			+ " times. A decode is the most expensive thing a reload does and the "
			"two sheets reach the same resource; the walk is required to read it "
			"once.");
		require(recorder.times("StationFurnitureAtlas") == 1
			&& recorder.times("DoctorFemale1Atlas") == 1, "One of the two "
			"sheets was refreshed " + std::to_string(std::max(
				recorder.times("StationFurnitureAtlas"),
				recorder.times("DoctorFemale1Atlas"))) + " times; sharing an "
			"image is not sharing a sheet, and each sheet still has to be "
			"rebuilt.");
		require(recorder.times("StationFurnitureAtlasImage") == 0
			&& recorder.times("DoctorFemale1AtlasImage") == 0, "One of the two "
			"pictures the sheets were repointed away from was refreshed. Neither "
			"is in the staged graph and nothing reaches either one.");
		require(recorder.indexOf("ObjectAtlasImage")
			< recorder.indexOf("DoctorFemale1Atlas"), "The second sheet was "
			"refreshed before the image it shares with the first, so it was "
			"rebuilt over an image the walk had not refreshed yet at that point.");
		require(recorder.times("ObjectsTilesetYaml") == 1, "Both themed "
			"tilesets read one authored text file and the walk refreshed it "
			+ std::to_string(recorder.times("ObjectsTilesetYaml"))
			+ " times. The sharing is the same fact as the shared image, one "
			"level up.");
		require(recorder.created().size() == 6, "Walking two tilesets that share "
			"an image and a text file refreshed " + std::to_string(
				recorder.created().size()) + " resource(s); the graph is 6 "
			"resources and each is expected exactly once.");
	}

	// ------------------------------------------------------------------
	// AC: the walk terminates - a cycle is refused rather than followed.
	// ------------------------------------------------------------------
	void aCycleInTheDeclaredListIsRefusedAndNotFollowed(
		smoke::Context const&)
	{
		RefreshResourceManager manager {};
		auto const first = makeNode(manager, "cycleA");
		auto const second = makeNode(manager, "cycleB");
		first->linkTo(second, "next");
		second->linkTo(first, "back");

		RefreshRecorder recorder;
		std::set<resources::Resource*> refreshed;
		bool refused = false;
		std::string message;
		try
		{
			pf::render::refreshWithDependencies(manager.manager(), first,
				refreshed, recorder.callback());
		}
		catch (std::exception const& error)
		{
			refused = true;
			message = error.what();
		}
		require(refused, "The walk returned from a graph where cycleA reaches "
			"cycleB and cycleB reaches cycleA. There is no deepest resource to "
			"start from, so the walk either has to say so or hang; returning "
			"quietly means it neither.");
		require(message.find("cycleA") != std::string::npos
			&& message.find("cycleB") != std::string::npos, "The refusal says '"
			+ message + "'; a cycle has to be reported with the resources that "
			"form it, because 'a cycle exists' is not something an author can "
			"go and fix.");
		require(recorder.created().empty(), "The walk refreshed "
			+ std::to_string(recorder.created().size()) + " resource(s) on its "
			"way to refusing a cycle. Nothing in a cyclic graph can be refreshed "
			"safely, because nothing in it is deepest.");
		require(refreshed.empty(), "The refreshed set holds "
			+ std::to_string(refreshed.size()) + " entries after a refused "
			"cycle, so a caller reusing the set would believe resources were "
			"read that were not.");
	}
}

void render_smoke::registerDependencyRefresh(std::vector<smoke::Check>& checks)
{
	checks.push_back({
		"dependencyRefresh/refreshingATilesetRefreshesItsWholeChainDeepestFirst",
		isolated<refreshingATilesetRefreshesItsWholeChainDeepestFirst> });
	checks.push_back({
		"dependencyRefresh/theWalkFollowsTheDeclaredListAndNotAKindOrder",
		isolated<theWalkFollowsTheDeclaredListAndNotAKindOrder> });
	checks.push_back({
		"dependencyRefresh/aDependencyTwoPathsReachIsRefreshedOnce",
		isolated<aDependencyTwoPathsReachIsRefreshedOnce> });
	checks.push_back({
		"dependencyRefresh/aDependencyWhoseRefreshThrewIsNotLeftAsRefreshed",
		isolated<aDependencyWhoseRefreshThrewIsNotLeftAsRefreshed> });
	checks.push_back({
		"dependencyRefresh/twoSheetsCutFromOneImageRefreshThatImageOnce",
		isolated<twoSheetsCutFromOneImageRefreshThatImageOnce> });
	checks.push_back({
		"dependencyRefresh/aCycleInTheDeclaredListIsRefusedAndNotFollowed",
		isolated<aCycleInTheDeclaredListIsRefusedAndNotFollowed> });
}
