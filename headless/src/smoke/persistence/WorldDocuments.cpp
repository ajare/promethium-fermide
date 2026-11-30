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
		// The four viewport slot keys as schema 77 writes them, and as the same
		// four slots wrote them before #1142 renamed the keys. Slot order is
		// Sector, Objects, Agent, Furniture throughout.
		std::vector<std::string> const kSlotKeys{ "sectorTileset", "objectTileset",
			"agentTileset", "furnitureTileset" };
		std::vector<std::string> const kPreRenameSlotKeys{ "sectorImageSet",
			"objectImageSet", "agentImageSet", "furnitureImageSet" };

		// The four slot selections rewritten on one otherwise-identical document
		// under the keys schema 77 writes, so the only thing a load can react to
		// is the selection under test. A null name removes the field, which is
		// what a pre-selection document looks like.
		std::string withSlotSelections(std::string const& base, char const* sector, char const* object,
			char const* agent, char const* furniture)
		{
			auto document = YAML::Load(base);
			auto const apply = [&](char const* field, char const* value) {
				if (value) document[field] = value;
				else document.remove(field);
			};
			apply("sectorTileset", sector);
			apply("objectTileset", object);
			apply("agentTileset", agent);
			apply("furnitureTileset", furniture);
			return YAML::Dump(document);
		}

		// The same four selections written the way the slots wrote them before
		// the rename (#1142): the current keys are taken out first and the
		// pre-rename ones put in, so the document carries each selection under
		// one spelling only, and it is the old one. Leaving both in would let a
		// passing load hide on whichever key it happened to read first.
		std::string withPreRenameSlotKeys(std::string const& base, char const* sector,
			char const* object, char const* agent, char const* furniture)
		{
			auto document = YAML::Load(base);
			for (auto const& key : kSlotKeys) document.remove(key);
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

		// The document one World writes, as text.
		std::string writeWorld(core::World const& world)
		{
			core::SerializationWorkData workData;
			auto const writer = core::YamlSerializer::toString();
			world.serialize(*writer, workData);
			writer->serialize();
			return writer->getSerializedString();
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

		// One World's four slot selections, read back as a list of names so a
		// check can compare all four in one assertion.
		std::vector<std::string> slotNames(core::World const& world)
		{
			return { world.sectorTilesetResourceName(), world.objectTilesetResourceName(),
				world.agentTilesetResourceName(), world.furnitureTilesetResourceName() };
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
		require(fresh.sectorTilesetResourceName() == "SectorAtlasTiles",
			"A new World does not default to the SectorAtlas tileset");
		require(fresh.objectTilesetResourceName() == "ObjectAtlasTiles",
			"A new World does not default to the ObjectAtlas tileset");
		require(fresh.agentTilesetResourceName() == "AgentAtlasTiles",
			"A new World does not default to the AgentAtlas tileset");
		require(fresh.furnitureTilesetResourceName() == "FurnitureAtlasTiles",
			"A new World does not default to the FurnitureAtlas tileset");

		// The defaults round-trip through the document they are written into.
		fresh.addRoom("Round-trip room", 0, 0, 0, 3, 2);
		fresh.finishBuild();
		auto const base = writeWorld(fresh);
		for (auto const* field : { "sectorTileset: SectorAtlasTiles",
				"objectTileset: ObjectAtlasTiles",
				"agentTileset: AgentAtlasTiles",
				"furnitureTileset: FurnitureAtlasTiles" })
			require(base.find(field) != std::string::npos,
				std::string("A new World did not write its default: ") + field);

		auto const roundTripped = loadAtlasDocument(base, "canonical defaults");
		require(slotNames(*roundTripped) == expectedNames("SectorAtlasTiles",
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
		auto const document = writeWorld(base);

		auto const themed = loadAtlasDocument(withSlotSelections(document,
			"StationAtlas", "CustomObjects", "CustomAgents", "StationFurnitureAtlas"),
			"custom theme");
		// The stored names in all four slots are migrated to the tileset names
		// the slots key by, so a document naming a bare sheet still names a
		// resource each slot can resolve. The migration is idempotent: a name
		// already carrying the suffix is left alone rather than doubled
		// (#1133 for the Sector slot, #1134 for the other three).
		require(slotNames(*themed) == expectedNames("StationAtlasTiles",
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
			withSlotSelections(document, nullptr, nullptr, nullptr, nullptr), "unselected");
		require(slotNames(*unselected) == expectedNames("SectorAtlasTiles",
			"ObjectAtlasTiles", "AgentAtlasTiles", "FurnitureAtlasTiles"),
			"A document naming no atlases did not read the canonical defaults");
		require(unselected->getLoadWarnings().empty(), "A document naming no atlases warned on load");
	}

	// AC: a document written before version 77 loads and draws the same four
	// sheets it drew before (#1142).
	//
	// The rename moved the key, not the selection. What is under test is a
	// pre-rename body: the four slots under their `*ImageSet` keys, each
	// holding the atlas name it held then. The load takes each one from the old
	// key and resolves it through the same `<AtlasName>` -> `<AtlasName>Tiles`
	// rule that moved the slots onto tileset resources (#1133, #1134), which is
	// the tileset cut from the sheet the stored name named. So the four sheets
	// behind the four slots after the load are the four sheets the same
	// document drew before it - and the render tier already pins that a named
	// tileset installs the sheet its manifest entry pairs with, and that a name
	// that resolves to nothing draws magenta instead.
	//
	// A deliberately-chosen custom theme crossing the rename is the case that
	// matters most: reading only the new key would drop it to the default and
	// hand the author back stock artwork they never asked for.
	void aPreRenameDocumentStillDrawsItsFourSheets(smoke::Context const&)
	{
		core::World base("Pre-rename slot keys", 4, 2);
		base.addRoom("Pre-rename room", 0, 0, 0, 3, 2);
		base.finishBuild();
		auto const document = writeWorld(base);

		// The document this build writes carries no pre-rename key, so what the
		// load below reads can only have come from the body this check spliced in.
		for (auto const& legacy : kPreRenameSlotKeys)
			require(document.find(legacy) == std::string::npos,
				"This build wrote a pre-rename slot key: " + legacy);

		auto const themed = loadAtlasDocument(withPreRenameSlotKeys(document,
			"StationAtlas", "DoctorFemale1Atlas", "CustomAgents", "StationFurnitureAtlas"),
			"pre-rename custom theme");
		require(slotNames(*themed) == expectedNames("StationAtlasTiles",
			"DoctorFemale1AtlasTiles", "CustomAgentsTiles", "StationFurnitureAtlasTiles"),
			"A document written under the pre-rename slot keys lost the artwork it named");
		require(themed->getLoadWarnings().empty(),
			"A pre-rename themed World warned on load: "
			+ (themed->getLoadWarnings().empty() ? std::string{} : themed->getLoadWarnings().front()));

		// The four default atlases, spelled the way every shipped World spelled
		// them before the slots could be repointed, read as the four default
		// tilesets - the same four a fresh World carries.
		auto const defaults = loadAtlasDocument(withPreRenameSlotKeys(document,
			"SectorAtlas", "ObjectAtlas", "AgentAtlas", "FurnitureAtlas"),
			"pre-rename defaults");
		require(slotNames(*defaults) == expectedNames("SectorAtlasTiles",
			"ObjectAtlasTiles", "AgentAtlasTiles", "FurnitureAtlasTiles"),
			"The four pre-rename default atlases did not read as the four default tilesets");
		require(defaults->getLoadWarnings().empty(),
			"A pre-rename default World warned on load: "
			+ (defaults->getLoadWarnings().empty() ? std::string{} : defaults->getLoadWarnings().front()));

		// The save that follows the pre-rename load is written under the current
		// keys, so the old spelling cannot survive a round-trip and come back as
		// a second source of truth.
		auto const resaved = writeWorld(*themed);
		for (auto const& legacy : kPreRenameSlotKeys)
			require(resaved.find(legacy) == std::string::npos,
				"A pre-rename slot key survived the save that followed its load: " + legacy);
		require(slotNames(*loadAtlasDocument(resaved, "re-saved pre-rename theme"))
			== slotNames(*themed),
			"The artwork read from a pre-rename document did not survive the save that followed");
	}

	// AC: no persisted key referring to an image set remains in the World's
	// slot vocabulary (#1142).
	//
	// The four slots name tilesets, and the document says so. A `*ImageSet`
	// key in a written document would mean the writer still thought the slot
	// held a pixel sheet, and would leave the old spelling alive as a second
	// key the reader has to keep honouring forever. The sheet is not the
	// World's business at all: it hangs off the tileset as that resource's own
	// `ImageSet` dependency, which is why the World can stop naming it.
	void theWriterPersistsNoImageSetSlotKey(smoke::Context const&)
	{
		core::World world("No image-set slot key", 4, 2);
		world.addRoom("Slot key room", 0, 0, 0, 3, 2);
		// A themed World too: the check is about the keys, and a repointed slot
		// is the one case where an old key could plausibly be thought to come
		// back. It must not.
		world.setSectorTilesetResourceName("StationAtlasTiles");
		world.setObjectTilesetResourceName("StationFurnitureAtlasTiles");
		world.setAgentTilesetResourceName("DoctorFemale1AtlasTiles");
		world.setFurnitureTilesetResourceName("StationFurnitureAtlasTiles");
		world.finishBuild();
		auto const document = writeWorld(world);

		for (auto const& legacy : kPreRenameSlotKeys)
			require(document.find(legacy) == std::string::npos,
				"The World writer persisted a slot key naming an image set: " + legacy);
		for (auto const& key : kSlotKeys)
			require(document.find(key + ":") != std::string::npos,
				"The World writer left a tileset slot key out of the document: " + key);
	}

	// AC: a document written at version 77 round-trips without change (#1142).
	//
	// The rename is pure naming, so nothing about it may show up as drift: the
	// bytes out must be the bytes in, with no key renamed on the way through,
	// no selection re-resolved to a different resource, and no field added by
	// a reader that could not resist tidying. The version line is held to the
	// current version on both writes so a bump cannot hide a change here.
	void aCurrentWorldDocumentRoundTripsWithoutChange(smoke::Context const&)
	{
		core::World original("Version 77 round-trip", 4, 2);
		original.addRoom("Round-trip lounge", 0, 0, 0, 3, 2);
		original.setSectorTilesetResourceName("StationAtlasTiles");
		original.setObjectTilesetResourceName("StationFurnitureAtlasTiles");
		original.setAgentTilesetResourceName("DoctorFemale1AtlasTiles");
		original.setFurnitureTilesetResourceName("StationFurnitureAtlasTiles");
		original.finishBuild();
		auto const first = writeWorld(original);
		require(first.find(smoke::currentWorldVersionLine()) != std::string::npos,
			"The written document does not carry this build's schema version");

		auto const reloaded = loadAtlasDocument(first, "current-version round-trip");
		auto const second = writeWorld(*reloaded);
		require(second.find(smoke::currentWorldVersionLine()) != std::string::npos,
			"The re-written document does not carry this build's schema version");
		require(first == second, "A document written at this build's schema version "
			"did not round-trip byte for byte (" + std::to_string(first.size())
			+ " bytes written, " + std::to_string(second.size()) + " re-written)");
		require(slotNames(*reloaded) == expectedNames("StationAtlasTiles",
			"StationFurnitureAtlasTiles", "DoctorFemale1AtlasTiles",
			"StationFurnitureAtlasTiles"),
			"The four slot selections did not survive the round-trip");
	}

}
