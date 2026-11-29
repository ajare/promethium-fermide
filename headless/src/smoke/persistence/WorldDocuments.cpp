#include <algorithm>
#include "WorldVersion.h"
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/Exceptions.h"

#include "core/Graph.h"
#include "core/World.h"
#include "core/BulkheadDoorSectorObject.h"
#include "core/Defines.h"
#include "core/Door.h"
#include "core/DoorSectorObject.h"
#include "core/SerializationException.h"
#include "core/LadderTransit.h"
#include "core/LiftTransit.h"
#include "core/ShuttleTransit.h"
#include "core/Stairwell.h"
#include "core/StairwellTransit.h"
#include "core/Staircase.h"
#include "core/StaircaseTransit.h"
#include "core/YamlSerializer.h"
#include "core/BinarySerializer.h"
#include <yaml-cpp/yaml.h>

#include "WorldChecks.h"

namespace persistence
{
	using smoke::require;

	namespace
	{
		// The four atlas fields rewritten on one otherwise-identical document, so
		// the only thing a load can react to is the selection under test. A null
		// name removes the field, which is what a pre-selection document looks
		// like.
		std::string withAtlases(std::string const& base, char const* sector, char const* object,
			char const* agent, char const* furniture)
		{
			auto document = YAML::Load(base);
			auto const apply = [&](char const* field, char const* value) {
				if (value) document[field] = value;
				else document.remove(field);
			};
			apply("sectorImageSet", sector);
			apply("objectImageSet", object);
			apply("agentImageSet", agent);
			apply("furnitureImageSet", furniture);
			return YAML::Dump(document);
		}

		std::unique_ptr<core::World> loadAtlasDocument(std::string const& yaml, std::string const& label)
		{
			auto reader = core::YamlSerializer::fromString(yaml);
			reader->deserialize();
			auto world = std::make_unique<core::World>("placeholder", 1, 1);
			core::SerializationWorkData workData;
			if (!world->deserialize(*reader, workData))
				throw std::runtime_error("Atlas document failed to load: " + label);
			return world;
		}

		// One World's four selections, read back as a tuple of names so a check
		// can compare all four in one assertion.
		std::vector<std::string> atlasNames(core::World const& world)
		{
			return { world.sectorImageSetResourceName(), world.objectImageSetResourceName(),
				world.agentImageSetResourceName(), world.furnitureImageSetResourceName() };
		}

		std::vector<std::string> expectedNames(char const* sector, char const* object,
			char const* agent, char const* furniture)
		{
			return { sector, object, agent, furniture };
		}
	}

	// The four canonical sets are what a World created from nothing asks for,
	// and what a document that names none reads. Since the #1013 terminus
	// dropped the `New` suffix there is one family of transition sets and its
	// name is the plain one, so a fresh World and a pre-selection document
	// agree on all four names.
	void worldsDefaultToTheCanonicalAtlases(smoke::Context const&)
	{
		core::World fresh("Canonical atlas defaults", 4, 2);
		// All four slots name the tileset resource rather than the sheet it is
		// cut from, so every canonical default carries the `Tiles` suffix
		// (#1133 for the Sector slot, #1134 for the three object-shaped ones).
		require(fresh.sectorImageSetResourceName() == "SectorAtlasTiles",
			"A new World does not default to the SectorAtlas tileset");
		require(fresh.objectImageSetResourceName() == "ObjectAtlasTiles",
			"A new World does not default to the ObjectAtlas tileset");
		require(fresh.agentImageSetResourceName() == "AgentAtlasTiles",
			"A new World does not default to the AgentAtlas tileset");
		require(fresh.furnitureImageSetResourceName() == "FurnitureAtlasTiles",
			"A new World does not default to the FurnitureAtlas tileset");

		// The defaults round-trip through the document they are written into.
		fresh.addRoom("Round-trip room", 0, 0, 0, 3, 2);
		fresh.finishBuild();
		core::SerializationWorkData writeData;
		auto const writer = core::YamlSerializer::toString();
		fresh.serialize(*writer, writeData);
		writer->serialize();
		auto const base = writer->getSerializedString();
		for (auto const* field : { "sectorImageSet: SectorAtlasTiles",
				"objectImageSet: ObjectAtlasTiles",
				"agentImageSet: AgentAtlasTiles",
				"furnitureImageSet: FurnitureAtlasTiles" })
			require(base.find(field) != std::string::npos,
				std::string("A new World did not write its default: ") + field);

		auto const roundTripped = loadAtlasDocument(base, "canonical defaults");
		require(atlasNames(*roundTripped) == expectedNames("SectorAtlasTiles",
			"ObjectAtlasTiles", "AgentAtlasTiles", "FurnitureAtlasTiles"),
			"The canonical atlas defaults did not round-trip");
		require(roundTripped->getLoadWarnings().empty(),
			"The canonical atlas defaults warned on load: "
			+ (roundTripped->getLoadWarnings().empty() ? std::string{} : roundTripped->getLoadWarnings().front()));
	}

	// Nothing re-skins under the author: a document that names its four sets -
	// custom themes included - reads back exactly what it named, and a document
	// that names none reads the canonical four rather than whatever the World it
	// was saved from was wearing.
	void existingWorldsKeepTheirStoredAtlasSelections(smoke::Context const&)
	{
		core::World base("Atlas selection base", 4, 2);
		base.addRoom("Selection room", 0, 0, 0, 3, 2);
		base.finishBuild();
		core::SerializationWorkData writeData;
		auto const writer = core::YamlSerializer::toString();
		base.serialize(*writer, writeData);
		writer->serialize();
		auto const document = writer->getSerializedString();

		auto const themed = loadAtlasDocument(withAtlases(document,
			"StationAtlas", "CustomObjects", "CustomAgents", "StationFurnitureAtlas"),
			"custom theme");
		// The stored names in all four slots are migrated to the tileset names
		// the slots now key by, so a document written before the move still
		// names a resource each slot can resolve. The migration is
		// idempotent: a name already carrying the suffix is left alone rather
		// than doubled (#1133 for the Sector slot, #1134 for the other three).
		require(atlasNames(*themed) == expectedNames("StationAtlasTiles",
			"CustomObjectsTiles", "CustomAgentsTiles", "StationFurnitureAtlasTiles"),
			"A themed document did not read back the sets it named");
		require(themed->getLoadWarnings().empty(),
			"A themed World warned on load: "
			+ (themed->getLoadWarnings().empty() ? std::string{} : themed->getLoadWarnings().front()));

		// A document predating the four selections names none of them and reads
		// the canonical four - the same four names a freshly created World
		// carries, which is what makes the terminus a terminus rather than a
		// second default to remember.
		auto const unselected = loadAtlasDocument(
			withAtlases(document, nullptr, nullptr, nullptr, nullptr), "unselected");
		require(atlasNames(*unselected) == expectedNames("SectorAtlasTiles",
			"ObjectAtlasTiles", "AgentAtlasTiles", "FurnitureAtlasTiles"),
			"A document naming no atlases did not read the canonical defaults");
		require(unselected->getLoadWarnings().empty(), "A document naming no atlases warned on load");
	}

}
