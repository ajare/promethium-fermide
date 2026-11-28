#include "Checks.h"
#include "EditorState.h"
#include "ImGuiContext.h"
#include <memory>
#include <stdexcept>
#include <string>

#include "core/World.h"
#include "core/YamlSerializer.h"
#include "core/BinarySerializer.h"
#include "core/SerializationException.h"
#include "core/Agent.h"
#include "core/DoorSectorObject.h"
#include "core/WalkwaySectorObject.h"
#include "core/LiftSectorObject.h"
#include "core/BulkheadDoorSectorObject.h"
#include "core/Exceptions.h"
#include "core/Graph.h"
#include "core/Edge.h"
#include "core/Path.h"
#include "core/Vertex.h"
#include "imgui/imgui.h"
#include "imgui_internal.h"
#include "PermissionsPanel.h"
#include "DocumentEdit.h"

namespace
{
	void require(bool condition, std::string const& message)
	{ if (!condition) throw std::runtime_error(message); }

	std::string save(core::World& world)
	{
		core::SerializationWorkData work;
		auto writer = core::YamlSerializer::toString();
		world.serialize(*writer, work); writer->serialize();
		return writer->getSerializedString();
	}

	std::shared_ptr<core::World> load(std::string const& yaml)
	{
		auto world = std::make_shared<core::World>("target", 1, 1);
		core::SerializationWorkData work;
		auto reader = core::YamlSerializer::fromString(yaml); reader->deserialize();
		require(world->deserialize(*reader, work), "permission World did not load");
		return world;
	}

	core::World::CreateLiftResult permissionLift(core::World& world, bool platform,
		uint32_t room, uint32_t x, core::World::CreateLiftOptions options)
	{
		if (!platform) return world.addLift(1, 0, x, options);
		options.cellsWide = 1;
		options.platformStopDurationSeconds = 20.0f;
		auto created = world.addSectorPlatformLift(room, 0, x, options);
		return { created.lift, {}, created.traversalResource, created.interiorSelector };
	}

}

void permission_smoke::registerDestinationEditor(std::vector<smoke::Check>& checks)
{
}
