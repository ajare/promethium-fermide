#include "ApplicationResources.h"
#include "Map.h"
#include "TilesetResources.h"

#include <filesystem>
#include <stdexcept>
#include <type_traits>

#include <willpower/application/resourcesystem/DataStream.h>
#include <willpower/application/resourcesystem/DirectoryResourceLocation.h>
#include <willpower/application/resourcesystem/ResourceExceptions.h>
#include <willpower/application/resourcesystem/ResourceManager.h>

#include "core/AgentBehaviourRegistry.h"
#include "core/AgentTagRegistry.h"
#include "core/SerializationException.h"
#include "core/SerializationWorkData.h"
#include "core/World.h"
#include "core/Furniture.h"
#include "core/YamlSerializer.h"
#include "game/WorldRuntime.h"

namespace resources = wp::application::resourcesystem;
namespace
{
	std::filesystem::path sourcePath(resources::Resource const& resource)
	{
		auto source = std::filesystem::path(resource.getSource());
		if (source.is_absolute()) return source;
		return std::filesystem::path(resource.getDefinitionFile()).parent_path() / source;
	}

	template <typename ResourceType>
	class Factory final : public resources::ResourceFactory
	{
	public:
		explicit Factory(std::string type) : ResourceFactory(std::move(type)) {}

		resources::Resource* createResource(std::string const& name,
			std::string const& namesp, std::string const& source,
			std::map<std::string, std::string> const& tags,
			resources::ResourceLocation* location) override
		{
			return new ResourceType(name, namesp, source, tags, location);
		}
	};
}

LuaScriptResource::LuaScriptResource(std::string const& name,
	std::string const& namesp, std::string const& source,
	std::map<std::string, std::string> const& tags,
	resources::ResourceLocation* location)
	: Resource(name, namesp, "LuaScript", source, tags, location)
{
}

void LuaScriptResource::create(resources::DataStreamPtr data,
	resources::ResourceManager*)
{
	if (!data) throw resources::ResourceException(this, "has no Lua source");
	mText.assign(reinterpret_cast<char const*>(data->getData()), data->getSize());
}

void LuaScriptResource::destroy()
{
	mText.clear();
}

AgentTagRegistryResource::AgentTagRegistryResource(std::string const& name,
	std::string const& namesp, std::string const& source,
	std::map<std::string, std::string> const& tags,
	resources::ResourceLocation* location)
	: Resource(name, namesp, "AgentTagRegistry", source, tags, location)
{
}

void AgentTagRegistryResource::create(resources::DataStreamPtr,
	resources::ResourceManager*)
{
	mRegistry = core::AgentTagRegistry::loadFrom(sourcePath(*this).string());
}

void AgentTagRegistryResource::destroy()
{
	mRegistry.reset();
}

AgentBehaviourRegistryResource::AgentBehaviourRegistryResource(
	std::string const& name, std::string const& namesp,
	std::string const& source, std::map<std::string, std::string> const& tags,
	resources::ResourceLocation* location)
	: Resource(name, namesp, "AgentBehaviourRegistry", source, tags, location)
{
}

void AgentBehaviourRegistryResource::create(resources::DataStreamPtr,
	resources::ResourceManager*)
{
	mRegistry = core::AgentBehaviourRegistry::loadFrom(sourcePath(*this).string());
}

void AgentBehaviourRegistryResource::destroy()
{
	mRegistry.reset();
}

FurnitureCatalogueResource::FurnitureCatalogueResource(std::string const& name,
	std::string const& namesp, std::string const& source,
	std::map<std::string, std::string> const& tags, resources::ResourceLocation* location)
	: Resource(name, namesp, "FurnitureCatalogue", source, tags, location) {}

void FurnitureCatalogueResource::create(resources::DataStreamPtr, resources::ResourceManager*)
{
	// Geometry and scripts are catalogue-owned; artwork availability is a
	// recoverable renderer concern resolved through the World's ImageSet.
	mCatalogue = core::FurnitureCatalogue::readFile(sourcePath(*this));
}
void FurnitureCatalogueResource::destroy() { mCatalogue.reset(); }

std::shared_ptr<FurnitureCatalogueResource> FurnitureCatalogueResource::createSnapshot(
	resources::ResourceManager& manager, std::filesystem::path const& path)
{
	// A preflight snapshot is not a new selectable catalogue. Keep it private:
	// registering each attempt polluted the selector, even when reload failed.
	// The returned immutable catalogue remains alive in any World that accepts it.
	auto resource = std::make_shared<FurnitureCatalogueResource>(
		path.filename().string(), "", std::filesystem::weakly_canonical(path).string(),
		std::map<std::string, std::string>{}, nullptr);
	manager.createResource(resource);
	manager.loadResource(resource);
	return resource;
}

WorldResource::WorldResource(std::string const& name,
	std::string const& namesp, std::string const& source,
	std::map<std::string, std::string> const& tags,
	resources::ResourceLocation* location)
	: Resource(name, namesp, "World", source, tags, location)
{
}

void WorldResource::create(resources::DataStreamPtr data,
	resources::ResourceManager*)
{
	if (!data) throw resources::ResourceException(this, "has no World document");
	std::string yaml(reinterpret_cast<char const*>(data->getData()), data->getSize());
	auto serializer = core::YamlSerializer::fromString(yaml);
	serializer->deserialize();
	// The World is built here while it is still a plain document being read.
	// The last step hands it to a WorldRuntime, which owns it exclusively from
	// then on: nothing in this resource, and nothing reachable from it, holds a
	// mutable World afterwards (#970).
	auto world = std::make_unique<core::World>("Loading", 1, 1);
	core::SerializationWorkData workData;
	if (hasDependentResource("Furniture"))
	{
		auto dependency = std::dynamic_pointer_cast<FurnitureCatalogueResource>(getDependentResource("Furniture"));
		if (!dependency || !dependency->catalogue())
			throw resources::ResourceException(this, "Furniture dependency is not a loaded FurnitureCatalogue");
		workData.furnitureCatalogue = dependency->catalogue();
	}
	if (!world->deserialize(*serializer, workData))
		throw core::SerializationException("Could not deserialize World resource");

	if (world->hasAgentTagRegistryReference())
	{
		if (!hasDependentResource("AgentTags"))
			throw resources::ResourceException(this,
				"references an Agent tag registry but has no AgentTags dependency");
		auto dependency = std::dynamic_pointer_cast<AgentTagRegistryResource>(
			getDependentResource("AgentTags"));
		if (!dependency || !dependency->registry())
			throw resources::ResourceException(this,
				"AgentTags dependency is not a loaded AgentTagRegistry");
		world->resolveAgentTagRegistry(dependency->registry());
	}

	if (world->hasAgentBehaviourRegistryReference())
	{
		try
		{
			if (!hasDependentResource("AgentBehaviours"))
				throw std::runtime_error(
					"World has no AgentBehaviours resource dependency");
			auto dependency = std::dynamic_pointer_cast<AgentBehaviourRegistryResource>(
				getDependentResource("AgentBehaviours"));
			if (!dependency || !dependency->registry())
				throw std::runtime_error(
					"AgentBehaviours dependency is not a loaded AgentBehaviourRegistry");
			world->resolveAgentBehaviourRegistry(dependency->registry());
		}
		catch (std::exception const& error)
		{
			// ADR 0008: a behaviour-package refusal is recoverable dependency
			// state; the World structure and authored assignments remain loaded.
			world->markAgentBehaviourRegistryUnavailable(error.what());
		}
	}
	mRuntime = std::make_shared<game::WorldRuntime>(std::move(world));
}

void WorldResource::destroy()
{
	mRuntime.reset();
}

void registerApplicationResourceTypes(resources::ResourceManager& manager)
{
	pf::application::registerMapResourceTypes(manager);
	// The tileset resource classes live in the render module with the code
	// that draws from them, and arrive through their own registration entry
	// point: pf-render owns the classes, this function owns the decision to
	// register them, and no dependency runs from the renderer back down to
	// the application's resource module (#1132).
	pf::render::registerTilesetResourceTypes(manager);
	manager.addResourceFactory(new Factory<LuaScriptResource>("LuaScript"));
	manager.addResourceFactory(new Factory<AgentTypeResource>("AgentType"));
	manager.addResourceFactory(new Factory<AgentTagRegistryResource>(
		"AgentTagRegistry"));
	manager.addResourceFactory(new Factory<AgentBehaviourRegistryResource>(
		"AgentBehaviourRegistry"));
	manager.addResourceFactory(new Factory<FurnitureCatalogueResource>("FurnitureCatalogue"));
	manager.addResourceFactory(new Factory<WorldResource>("World"));
}
