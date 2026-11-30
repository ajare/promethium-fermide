#pragma once

// Which authored TileSet belongs to which atlas, read out of the
// application manifest itself (#1139, spec #1129).
//
// The manifest already carries the whole pairing, and carries it as the
// thing the application actually runs on. A `SectorTileset` or
// `ObjectTileset` record names two dependencies: `Content`, which is a
// `TextFile` record, and `ImageSet`, which is the sheet its tiles are cut
// from. So the walk from an atlas to its authored semantics is four hops
// of the graph the resource manager resolves at start-up:
//
//     atlas name -> tileset resource -> `Content` dependency
//                -> `TextFile` record -> that record's `location`
//
// Reading the pairing this way means a check never has to be told twice.
// The side table this replaced was a second statement of a fact the
// manifest already made, and two statements of one fact is one that can
// drift - and that table is gone now (#1140). What this header asks
// instead is whether the manifest's own declaration lines
// up with the file it points at.
//
// The second half of the point is the load. `loadAuthoredSector` and
// `loadAuthoredObject` take the resolved location and read the file
// through the path-taking loader, which is a fresh parse of the bytes on
// disk. A check that compared installed artwork against the tileset
// resource the install itself parsed would be comparing a thing with
// itself: whatever the install did to that object, the check would agree
// with. Reading the file again by path is what makes the comparison a
// check rather than a tautology.
//
// The sector/object distinction comes out of the resource type and nothing
// else. There is no `kind` field consulted here - the type the manifest
// declares *is* the distinction, which is the same thing the install
// enforces by cast, so a sheet put in the wrong slot is refused by the
// same fact this header reports.

#include "ObjectTileset.h"
#include "SectorTileset.h"
#include "Smoke.h"
#include "TilesetResources.h"

#include <yaml-cpp/yaml.h>

#include <cstddef>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tileset_pairing
{
	using smoke::require;

	// One atlas's pairing as the shipped manifest declares it.
	struct AtlasPairing
	{
		// The `ImageSet` the sheet is registered as.
		std::string atlas;
		// The tileset resource that carries this sheet's render semantics.
		std::string tileset;
		// `SectorTileset` or `ObjectTileset`, straight off the record.
		std::string tilesetType;
		// The `TextFile` resource named by the tileset's `Content`.
		std::string content;
		// That `TextFile`'s `location`, relative to `resources/`.
		std::string location;

		bool sector() const { return tilesetType == pf::render::kSectorTilesetType; }
		bool object() const { return tilesetType == pf::render::kObjectTilesetType; }

		// The authored YAML as a smoke fixture path, ready for
		// `Context::fixture`.
		std::filesystem::path fixture() const
		{
			return std::filesystem::path("resources") / location;
		}
	};

	// The `DependentResource` entries one record declares, as (id, ref)
	// pairs. The manifest writes a single dependency as a bare map and
	// several as a sequence, and yaml-cpp reads those two spellings as two
	// different node shapes, so both are read here rather than one being
	// quietly dropped - a tileset read with only half its dependencies is a
	// tileset that pairs with no sheet.
	inline std::vector<std::pair<std::string, std::string>> dependenciesOf(
		YAML::Node const& record)
	{
		std::vector<std::pair<std::string, std::string>> out;
		auto const holder = record["DependentResources"];
		if (!holder.IsMap()) return out;
		auto const entries = holder["DependentResource"];
		if (entries.IsMap())
		{
			if (entries["id"] && entries["ref"])
				out.emplace_back(entries["id"].as<std::string>(),
					entries["ref"].as<std::string>());
		}
		else if (entries.IsSequence())
		{
			for (auto const& entry : entries)
				if (entry.IsMap() && entry["id"] && entry["ref"])
					out.emplace_back(entry["id"].as<std::string>(),
						entry["ref"].as<std::string>());
		}
		return out;
	}

	// The ref one record declares under a dependency id, or the empty
	// string when it declares none under that id.
	inline std::string dependencyRef(
		std::vector<std::pair<std::string, std::string>> const& dependencies,
		std::string const& id)
	{
		for (auto const& [depId, ref] : dependencies)
			if (depId == id) return ref;
		return {};
	}

	// Every record the shipped application manifest registers, keyed by
	// name. Each field is guarded on its own because a yaml-cpp node that
	// was never written is a zombie, and subscripting one throws rather
	// than reading as absent.
	inline std::map<std::string, YAML::Node> shippedRecords(
		smoke::Context const& context)
	{
		auto const manifest = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		require(manifest.IsMap() && manifest["Resources"].IsMap()
			&& manifest["Resources"]["Resource"].IsSequence(),
			"resources/Resources.yaml declares no `Resources.Resource` "
			"sequence of resource records");
		std::map<std::string, YAML::Node> records;
		for (auto const& entry : manifest["Resources"]["Resource"])
		{
			// Spelled through a named `YAML::Node`: a range-for over a
			// yaml-cpp sequence yields the library's internal iterator value,
			// which only converts to a node and cannot be assigned into one
			// directly.
			YAML::Node const record = entry;
			if (!record.IsMap() || !record["name"]) continue;
			records[record["name"].as<std::string>()] = record;
		}
		return records;
	}

	// The walk, over every tileset record the shipped manifest declares.
	//
	// Every hop is required rather than skipped. A tileset with no
	// `Content`, a `Content` that is not a `TextFile`, a `TextFile` with
	// no `location`, a tileset with no `ImageSet` and a sheet that is not
	// an `ImageSet` are each a pairing that cannot be resolved, and each
	// says so with the tileset's name in the message. A pairing that is
	// missing is never quietly left out of the returned map, because a
	// check that asked for that atlas and got an empty answer would read as
	// "no such atlas" rather than "this atlas has no tileset".
	inline std::map<std::string, AtlasPairing> shippedPairings(
		smoke::Context const& context)
	{
		auto const records = shippedRecords(context);
		std::map<std::string, AtlasPairing> pairings;
		for (auto const& [name, record] : records)
		{
			auto const type = record["type"].IsScalar()
				? record["type"].as<std::string>() : std::string{};
			if (type != pf::render::kSectorTilesetType
				&& type != pf::render::kObjectTilesetType)
				continue;
			auto const dependencies = dependenciesOf(record);
			auto const content = dependencyRef(dependencies,
				pf::render::kTilesetContentDependency);
			require(!content.empty(), "The shipped '" + name + "` " + type
				+ "` record declares no `" + pf::render::kTilesetContentDependency
				+ "` dependency, so the manifest says nothing about which "
				"authored TileSet carries its render semantics");
			auto const contentRecord = records.find(content);
			require(contentRecord != records.end(), "The shipped '" + name + "` "
				+ type + "` names '" + content + "' as its `"
				+ pf::render::kTilesetContentDependency + "`, and the manifest "
				"registers no such resource");
			require(contentRecord->second["type"].IsScalar()
					&& contentRecord->second["type"].as<std::string>() == "TextFile",
				"'" + name + "`'s `" + pf::render::kTilesetContentDependency
				+ "` resolves to a '"
				+ (contentRecord->second["type"].IsScalar()
					? contentRecord->second["type"].as<std::string>()
					: std::string{ "<no type>" })
				+ "', not a `TextFile`, so there is no authored YAML behind it");
			require(contentRecord->second["location"].IsScalar(), "'" + name
				+ "`'s `TextFile` '" + content + "' declares no `location`, so "
				"the authored TileSet file cannot be found");

			auto const sheet = dependencyRef(dependencies,
				pf::render::kTilesetImageSetDependency);
			require(!sheet.empty(), "The shipped '" + name + "` " + type
				+ "` record declares no `" + pf::render::kTilesetImageSetDependency
				+ "` dependency, so its tiles are cut from no sheet");
			auto const sheetRecord = records.find(sheet);
			require(sheetRecord != records.end(), "The shipped '" + name + "` "
				+ type + "` names '" + sheet + "' as its `"
				+ pf::render::kTilesetImageSetDependency + "`, and the manifest "
				"registers no such resource");
			require(sheetRecord->second["type"].IsScalar()
					&& sheetRecord->second["type"].as<std::string>() == "ImageSet",
				"'" + name + "`'s `" + pf::render::kTilesetImageSetDependency
				+ "` resolves to a '"
				+ (sheetRecord->second["type"].IsScalar()
					? sheetRecord->second["type"].as<std::string>()
					: std::string{ "<no type>" })
				+ "', not an `ImageSet`, so its tiles have no pixel regions");

			AtlasPairing pairing;
			pairing.atlas = sheet;
			pairing.tileset = name;
			pairing.tilesetType = type;
			pairing.content = content;
			pairing.location = contentRecord->second["location"].as<std::string>();
			require(pairing.sector() || pairing.object(), "'" + name + "' is not "
				"a tileset type this pairing resolves");
			auto const inserted = pairings.emplace(sheet, std::move(pairing));
			require(inserted.second, "Two tileset resources both claim the sheet '"
				+ sheet + "': '" + inserted.first->second.tileset + "' and '" + name
				+ "'. The manifest would resolve one atlas to two authored sets, and "
				"which one wins is whoever was registered last");
		}
		return pairings;
	}

	// The pairing for one atlas, with every hop asserted on the way.
	inline AtlasPairing requirePairing(smoke::Context const& context,
		std::string const& atlas)
	{
		auto const pairings = shippedPairings(context);
		auto const found = pairings.find(atlas);
		require(found != pairings.end(), "The shipped manifest declares no "
			"`SectorTileset` or `ObjectTileset` resource paired to the '" + atlas
			+ "' `ImageSet`, so nothing in the manifest says which authored "
			"TileSet carries this sheet's render semantics");
		return found->second;
	}

	// The atlas names the manifest pairs a tileset with, in name order.
	inline std::vector<std::string> pairedAtlases(
		std::map<std::string, AtlasPairing> const& pairings)
	{
		std::vector<std::string> names;
		for (auto const& [atlas, pairing] : pairings) names.push_back(atlas);
		return names;
	}

	// The authored YAML behind one pairing, read off disk by path. This is
	// the raw node for checks that want a field the typed loader does not
	// surface - `uncovered_footprints`, `reserved_appearances`, `version`.
	inline YAML::Node loadAuthoredYaml(smoke::Context const& context,
		AtlasPairing const& pairing)
	{
		return YAML::LoadFile(context.fixture(pairing.fixture()).string());
	}

	// The authored sector set behind one pairing, through the path-taking
	// loader. A `ObjectTileset` pairing reaching this is refused by the
	// loader over the file's own shape; callers that branch on the type do
	// it on `pairing.sector()`, which is the resource type, not a field.
	inline AuthoredSectorTileset loadAuthoredSector(smoke::Context const& context,
		AtlasPairing const& pairing)
	{
		require(pairing.sector(), "The '" + pairing.atlas + "' pairing is a '"
			+ pairing.tilesetType + "', not a `SectorTileset`, so loading its "
			"authored YAML as a sector set would be asking the wrong question");
		return AuthoredSectorTileset::load(context.fixture(pairing.fixture()));
	}

	// The authored object set behind one pairing, same seam.
	inline AuthoredObjectTileset loadAuthoredObject(smoke::Context const& context,
		AtlasPairing const& pairing)
	{
		require(pairing.object(), "The '" + pairing.atlas + "' pairing is a '"
			+ pairing.tilesetType + "', not an `ObjectTileset`, so loading its "
			"authored YAML as an object set would be asking the wrong question");
		return AuthoredObjectTileset::load(context.fixture(pairing.fixture()));
	}

	// The authored tiles behind one pairing, in the one map shape the
	// install pairs against, whichever kind the pairing is.
	inline AuthoredTileMap loadAuthoredTiles(smoke::Context const& context,
		AtlasPairing const& pairing)
	{
		if (pairing.sector()) return loadAuthoredSector(context, pairing).tiles;
		return loadAuthoredObject(context, pairing).sprites;
	}
}
