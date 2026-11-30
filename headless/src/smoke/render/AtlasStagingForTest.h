#pragma once

// The staging a check needs to install a shipped atlas through the real
// resource path (#1134, #1135, #1138).
//
// A tileset cannot be installed from thin air: it depends on a `TextFile`
// of authored content and on the `ImageSet` whose pixel regions it pairs
// with, and the install resolves both by name through a resource manager.
// Rather than fake that, a check stages a real resource directory out of
// the committed application manifest - the dependency closure of the names
// it cares about, with the files those records point at copied beside them -
// and builds a real manager over it. What the check then drives is the same
// `AtlasInstaller` pass the application runs, against the same records the
// application ships.
//
// This was the custom-theme module's own scaffolding. It moved here so the
// Artwork slot checks can drive the same install path rather than invent a
// second one that would test less.

#include "AtlasInstall.h"
#include "TilesetResources.h"
#include "Smoke.h"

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

namespace atlas_staging
{
	using smoke::require;
	namespace resources = wp::application::resourcesystem;

inline std::string readFile(std::filesystem::path const& path)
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
inline std::vector<DeclaredDependency> declaredDependencies(YAML::Node const& record)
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
inline std::shared_ptr<resources::TextFileResource> contentOf(
	resources::ResourcePtr const& resource)
{
	return std::dynamic_pointer_cast<resources::TextFileResource>(
		resource->getDependentResource(pf::render::kTilesetContentDependency));
}

inline std::shared_ptr<resources::ImageSetResource> sheetOf(
	resources::ResourcePtr const& resource)
{
	return std::dynamic_pointer_cast<resources::ImageSetResource>(
		resource->getDependentResource(pf::render::kTilesetImageSetDependency));
}
}
