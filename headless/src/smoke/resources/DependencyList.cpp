// DependencyList checks the read-only dependency list #1130 put on
// `Resource` against the manifest the application actually ships.
//
// `Resource` has always known what it depends on. It has also always kept
// that knowledge to itself: the list was private, and the only way into it
// was to already know the id you wanted and call `getDependentResource()`
// for it. Nothing outside the class could ask the open question - what
// does this resource depend on, all of it - and the open question was not
// even answerable in principle, because a dependency the manifest declares
// with no `id` is registered in the list and in no id map at all.
//
// #1130 added the accessor. Nothing consumes it yet. The ticket that will
// is the dependency-driven refresh, which has to walk a composite down to
// its sheet and its text without a hand-ordered list of names behind it,
// and deduplicate the walk by pointer identity where two composites share
// one sheet. What is pinned here is that such a walk would find everything
// it is looking for, and would find it once.
//
// The declared side of every comparison is read out of the shipped
// `resources/Resources.yaml` by this file, independently of the
// `ResourceManager` that reads the same file. That independence is the
// point. A manifest edit moves the expectation along with it, so a
// dependency added to the manifest and not carried into the list fails
// here rather than going unnoticed; a check that read its expectation off
// the resource itself would be asking the thing under test to mark its own
// homework.
//
// Only `Image` and `ImageSet` records are staged. `scanLocations()`
// instantiates every record it reads, and the factories for the shipped
// `World`, `Map`, `AgentType` and friends are compiled into the
// application tier, which this module deliberately does not link.
// Instantiation is also all that is needed: the dependency list is filled
// while records are turned into resources, before anything is created,
// loaded or decoded, so these checks need no render system, no decoded PNG
// and no GPU.

#include "Checks.h"

#include <mpp/Logger.h>
#include <mpp/ResourceManager.h>
#include <willpower/application/resourcesystem/DirectoryResourceLocation.h>
#include <willpower/application/resourcesystem/Resource.h>
#include <willpower/application/resourcesystem/ResourceManager.h>
#include <willpower/common/Logger.h>
#include <yaml-cpp/yaml.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{
	using smoke::require;
	namespace resources = wp::application::resourcesystem;

	// One `DependentResource` entry as the manifest spells it. `id` is
	// empty when the entry declared none, which is the case the by-id
	// accessors cannot reach at all.
	struct DeclaredDependency
	{
		std::string id;
		std::string ref;
	};

	// One composite record: the name it is registered under, and what it
	// declares itself built from, in the order the file writes them.
	struct DeclaredComposite
	{
		std::string name;
		std::vector<DeclaredDependency> declared;
	};

	// Reads the `DependentResource` entries off one manifest record. The
	// manifest spells a single dependency as a map and several as a
	// sequence, so both shapes are read rather than either assumed, and
	// every field is guarded on its own because a yaml-cpp node that was
	// never written is a zombie whose accessors throw.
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
		if (!holder.IsMap()) return declared;
		auto const entries = holder["DependentResource"];
		if (!entries) return declared;
		if (entries.IsSequence())
			for (auto const& entry : entries) declared.push_back(readOne(entry));
		else declared.push_back(readOne(entries));
		return declared;
	}

	// Two aliases staged over one shared `Image`. Named here so the staging
	// below and the check that reads them cannot drift apart.
	constexpr char SharedAliasA[] = "SectorAtlasSharedA";
	constexpr char SharedAliasB[] = "SectorAtlasSharedB";

	// The shipped `Image` the two aliases are cut from.
	constexpr char SharedSheet[] = "SectorAtlasImage";

	// A throwaway resource directory built out of the shipped manifest,
	// and a real `ResourceManager` standing over it.
	//
	// The staged records are `YAML::Clone`s of the shipped `Image` and
	// `ImageSet` records rather than hand-written lookalikes, so what the
	// manager instantiates is what ships. The two aliases are one shipped
	// `ImageSet` with a single field changed - its name - so the sheet
	// they share is the shipped Sector sheet, and the sharing is the
	// manifest's own reference mechanism rather than a fixture trick.
	class StagedManifest
	{
	public:
		StagedManifest(smoke::Context const& context, std::string const& tag)
			: mDirectory(context.temporaryRoot() / tag)
			, mRenderLogger()
			, mRenderResources(nullptr, &mRenderLogger)
			, mLogger()
			, mManager(std::make_unique<resources::ResourceManager>(nullptr,
				&mRenderResources, nullptr, &mLogger))
		{
			auto const manifest = context.fixture("resources/Resources.yaml");
			auto const shipped = YAML::LoadFile(manifest.string());
			require(shipped.IsMap() && shipped["Resources"].IsMap()
				&& shipped["Resources"]["Resource"].IsSequence(),
				"resources/Resources.yaml declares no Resources/Resource sequence");

			auto staged = YAML::Node(YAML::NodeType::Map);
			auto records = YAML::Node(YAML::NodeType::Sequence);
			std::vector<YAML::Node> atlases;
			for (auto const& record : shipped["Resources"]["Resource"])
			{
				if (!record.IsMap()) continue;
				auto const type = record["type"]
					? record["type"].as<std::string>()
					: std::string();
				if (type != "Image" && type != "ImageSet") continue;
				records.push_back(YAML::Clone(record));
				if (type == "ImageSet") atlases.push_back(record);
			}

			// The count is asserted rather than assumed so that a manifest
			// which stops carrying the atlases this module reads fails
			// here, where the reason is legible, rather than later as an
			// empty loop that passes everything.
			require(atlases.size() == 7, "The shipped manifest registers "
				+ std::to_string(atlases.size()) + " `ImageSet`s; these checks "
				"are written against the seven the application ships");

			YAML::Node shared;
			for (auto const& atlas : atlases)
				if (atlas["name"] && atlas["name"].as<std::string>() == "SectorAtlas")
					shared = atlas;
			require(bool(shared), "The shipped manifest registers no `SectorAtlas` "
				"to stage the two sharing aliases over");
			require(declaredDependencies(shared).size() == 1
				&& declaredDependencies(shared).front().ref == SharedSheet,
				std::string("The shipped `SectorAtlas` no longer depends on one `")
				+ SharedSheet + "`, so the sharing aliases staged over it would "
				"share nothing");

			for (auto const* alias : { SharedAliasA, SharedAliasB })
			{
				auto clone = YAML::Clone(shared);
				clone["name"] = alias;
				records.push_back(clone);
			}

			staged["Resources"]["Resource"] = records;
			std::filesystem::create_directories(mDirectory);
			{
				std::ofstream out(mDirectory / "Resources.yaml");
				require(bool(out), "Could not write the staged manifest into "
					+ mDirectory.string());
				out << YAML::Dump(staged);
			}

			// The expectation is collected from the shipped records, before
			// the manager reads the staged copy of them.
			for (auto const& atlas : atlases)
				mComposites.push_back(DeclaredComposite{
					atlas["name"].as<std::string>(), declaredDependencies(atlas) });
			for (auto const* alias : { SharedAliasA, SharedAliasB })
				mComposites.push_back(DeclaredComposite{ alias,
					declaredDependencies(shared) });

			// `validateResourceDefinitions()` requires every non-composite
			// record's `location` to exist under the location root, so the
			// staged manifest brings the sheets it names along with it.
			// They are copied, not decoded: nothing here reads a pixel.
			auto const shippedRoot = manifest.parent_path();
			for (auto const& record : records)
			{
				if (!record["location"]) continue;
				auto const relative = record["location"].as<std::string>();
				auto const source = shippedRoot / relative;
				require(std::filesystem::exists(source), "The staged manifest "
					"declares '" + relative + "', which the shipped resources "
					"directory does not contain");
				auto const target = mDirectory / relative;
				std::filesystem::create_directories(target.parent_path());
				std::filesystem::copy_file(source, target,
					std::filesystem::copy_options::overwrite_existing);
			}

			mManager->addResourceLocationFactory("Directory",
				[logger = &mLogger](std::string const& location,
					std::string const& definition) -> resources::ResourceLocation*
				{
					return new resources::DirectoryResourceLocation(logger,
						location, definition);
				});
			mManager->addResourceLocation("Directory", mDirectory.string(),
				"Resources.yaml");
			mManager->scanLocations();
		}

		StagedManifest(StagedManifest const&) = delete;
		StagedManifest& operator=(StagedManifest const&) = delete;

		// The live resource `scanLocations()` instantiated for a staged
		// record. A missing one is reported rather than thrown raw, so the
		// failure names the composite that was expected.
		resources::ResourcePtr resource(std::string const& name) const
		{
			try
			{
				return mManager->getResource(name);
			}
			catch (std::exception const& error)
			{
				throw smoke::Failure("The staged manifest registered no '" + name
					+ "' resource: " + error.what());
			}
		}

		std::vector<DeclaredComposite> const& composites() const { return mComposites; }

	private:
		std::filesystem::path mDirectory;
		mpp::Logger mRenderLogger;
		mpp::ResourceManager mRenderResources;
		wp::Logger mLogger;
		std::unique_ptr<resources::ResourceManager> mManager;
		std::vector<DeclaredComposite> mComposites;
	};

	// How a declared dependency reads when it has to be named in a
	// diagnostic.
	std::string describe(DeclaredDependency const& dependency)
	{
		return "'" + (dependency.id.empty() ? std::string("(no id)")
			: dependency.id) + "' -> '" + dependency.ref + "'";
	}

	// AC: a check can enumerate the dependencies of a known composite
	// resource and see every dependency declared in its manifest entry.
	//
	// "Every" is checked against the manifest rather than against a literal,
	// and in order: the list is the declaration order, so a walk that takes
	// it as given refreshes a composite's dependencies the way the author
	// wrote them down.
	void everyDeclaredDependencyIsEnumerated(smoke::Context const& context)
	{
		StagedManifest staged(context, "declared");
		require(!staged.composites().empty(),
			"No composite was staged, so there was nothing to enumerate");

		for (auto const& composite : staged.composites())
		{
			auto const resource = staged.resource(composite.name);
			require(resource != nullptr, "No resource was staged for "
				+ composite.name);

			auto const& live = resource->getDependentResources();
			require(live.size() == composite.declared.size(), composite.name
				+ " enumerates " + std::to_string(live.size())
				+ " dependencies; its manifest entry declares "
				+ std::to_string(composite.declared.size()));

			for (std::size_t index = 0; index < live.size(); ++index)
			{
				auto const& declared = composite.declared[index];
				std::string wantNamespace;
				std::string wantName;
				resources::Resource::splitName(declared.ref,
					resource->getNamespace(), &wantNamespace, &wantName);
				require(live[index]->getNamespace() == wantNamespace
					&& live[index]->getName() == wantName, composite.name
					+ " enumerates '" + live[index]->getQualifiedName()
					+ "' at position " + std::to_string(index) + " where its "
					"manifest entry declares " + describe(declared));

				// The two accessors agree on the same object, so a caller
				// that only ever enumerates reaches everything the
				// by-id caller can, and vice versa.
				if (!declared.id.empty())
					require(resource->hasDependentResource(declared.id)
						&& resource->getDependentResource(declared.id).get()
							== live[index].get(), composite.name + " enumerates "
						+ describe(declared) + " but its by-id accessor does not "
						"return that same object");
			}
		}
	}

	// AC: the accessor returns the live dependency objects, not copies.
	//
	// Three things have to hold for a reload walk to deduplicate by
	// pointer. The container is the resource's own, not a fresh vector on
	// every call. Its elements are the resource's own, not copied out. And
	// the object an enumeration yields is the same instance the manager
	// holds, so a set keyed on the pointer meets the dependency the
	// manager will later refresh.
	void enumeratedDependenciesAreLiveObjectsNotCopies(smoke::Context const& context)
	{
		StagedManifest staged(context, "live");
		auto const resource = staged.resource("SectorAtlas");
		require(!resource->getDependentResources().empty(),
			"SectorAtlas enumerated no dependencies to compare");

		auto const& first = resource->getDependentResources();
		auto const& second = resource->getDependentResources();
		require(&first == &second, "Two calls to getDependentResources() returned "
			"two different containers, so the accessor hands out a copy of the "
			"list rather than a view of it");
		require(&first.front() == &second.front(),
			"Two calls to getDependentResources() returned different elements at "
			"position 0, so the list itself is shared but its entries are copied");
		require(first.front().get() == staged.resource(SharedSheet).get(),
			"SectorAtlas enumerates a '" + std::string(SharedSheet)
			+ "' that is not the instance the resource manager holds, so a walk "
			"keyed on the enumerated pointer would never meet the resource the "
			"manager refreshes");
	}

	// AC: pointer identity is preserved for deduplication.
	//
	// Two composites over one sheet must enumerate that sheet as one and
	// the same object. If they did not, a refresh that walks dependencies
	// and deduplicates by pointer would decode the shared sheet once per
	// consumer, which is the cost the sharing was supposed to remove.
	//
	// The manager's own instance is pinned alongside the cross-composite
	// comparison. Without it a list that handed out one shared *copy* per
	// resource would still agree with itself across the two aliases while
	// being nothing like what the manager will refresh.
	void aSharedDependencyEnumeratesAsOneObject(smoke::Context const& context)
	{
		StagedManifest staged(context, "shared");
		auto const first = staged.resource(SharedAliasA);
		auto const second = staged.resource(SharedAliasB);

		require(first->getDependentResources().size() == 1
			&& second->getDependentResources().size() == 1,
			"The two sharing aliases do not each enumerate exactly one "
			"dependency, so they are not staged over one sheet");
		require(first->getDependentResources().front().get()
			== second->getDependentResources().front().get(),
			"The two composites over one sheet enumerated two different "
			"objects, so a dependency-driven walk would visit the shared sheet "
			"once per consumer");
		require(first->getDependentResources().front().get()
			== staged.resource(SharedSheet).get(),
			"The shared sheet enumerated by the two aliases is not the instance "
			"the resource manager holds, so the two agree only about a copy");
	}

	void registerChecks(std::vector<smoke::Check>& checks)
	{
		checks.push_back({ "everyDeclaredDependencyIsEnumerated",
			everyDeclaredDependencyIsEnumerated });
		checks.push_back({ "enumeratedDependenciesAreLiveObjectsNotCopies",
			enumeratedDependenciesAreLiveObjectsNotCopies });
		checks.push_back({ "aSharedDependencyEnumeratesAsOneObject",
			aSharedDependencyEnumeratesAsOneObject });
	}
}

void resources_smoke::registerDependencyList(std::vector<smoke::Check>& checks)
{
	registerChecks(checks);
}
