// Whether every option the Artwork panel lists actually lands in the slot
// that lists it (#1138).
//
// The panel filters each slot's list by resource type: the Sector slot
// lists `SectorTileset` resources and the Objects, Furniture and Agent
// slots list `ObjectTileset` resources. The editor tier pins the model,
// the labels and the call shape; what only this tier can pin is that the
// filter resolves against a real resource manager, and that each name it
// lets through installs into that slot and is the sheet that then draws.
//
// "Switches correctly" is not one rule across the four slots, and the
// difference is the interesting part:
//
//   * the Sector slot takes any sector tileset;
//   * the Agent and Furniture slots take any object tileset, and ask it
//     nothing beyond being one;
//   * the Objects slot asks a further question - whether the sheet can
//     carry the door, lift and shuttle geometry the object renderer draws
//     at fixed sizes - and refuses the ones that cannot. Four of the five
//     object tilesets shipped are refused there, which is the ticket's
//     "a right-type sheet has wrong geometry" and is why the refusal is
//     asserted rather than worked around: a set that cannot carry a Door's
//     collision must not draw a Door's artwork over it (#1022).
//
// A refusal is asserted to be *complete*. The Objects slot is emptied
// rather than left holding the tiles that happened to match, because a
// half-installed atlas draws some doors at the right size and others not,
// which is worse than a canvas that is honestly magenta.
//
// Everything here is driven off the shipped manifest and the slot model in
// `ArtworkSlots.h`: the options walked are the ones the panel would list,
// not a list restated in the check.

#include "Checks.h"

#include "ArtworkSlots.h"
#include "AtlasInstall.h"
#include "AtlasInstallForTest.h"
#include "AtlasStagingForTest.h"
#include "DrawTypes.h"
#include "ObjectTileset.h"
#include "SectorDrawSheet.h"
#include "SectorTileset.h"
#include "TileArtwork.h"
#include "TilesetResources.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
	using smoke::require;
	using atlas_staging::AtlasResourceManager;
	using atlas_staging::ClearInstalledTilesets;
	using atlas_staging::contentOf;
	using atlas_staging::sheetOf;
	namespace resources = wp::application::resourcesystem;

	// The declared names of one resource type in the shipped manifest.
	//
	// The same pool `applicationResourceNames()` reads; check A below asks
	// the question of a live manager rather than of the file, and this is
	// what that answer is held against.
	std::vector<std::string> manifestNamesOfType(smoke::Context const& context,
		std::string const& type)
	{
		auto const shipped = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		auto const records = shipped["Resources"]["Resource"];
		require(records.IsDefined() && records.IsSequence(),
			"resources/Resources.yaml declares no Resources/Resource sequence");
		std::vector<std::string> names;
		for (auto const& entry : records)
		{
			YAML::Node const record = entry;
			if (!record.IsMap() || !record["type"] || !record["name"]) continue;
			if (record["type"].as<std::string>() != type) continue;
			names.push_back(record["name"].as<std::string>());
		}
		std::sort(names.begin(), names.end());
		names.erase(std::unique(names.begin(), names.end()), names.end());
		return names;
	}

	// The `ImageSet` one tileset names as its own sheet.
	std::string sheetOfTileset(smoke::Context const& context,
		std::string const& tileset)
	{
		auto const shipped = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		for (auto const& entry : shipped["Resources"]["Resource"])
		{
			YAML::Node const record = entry;
			if (!record.IsMap() || !record["name"]) continue;
			if (record["name"].as<std::string>() != tileset) continue;
			for (auto const& dependency
				: atlas_staging::declaredDependencies(record))
				if (dependency.id == pf::render::kTilesetImageSetDependency)
					return dependency.ref;
			require(false, "the manifest gives '" + tileset + "' no `ImageSet` "
				"dependency, so it has no sheet to pair with");
		}
		require(false, "the manifest declares no '" + tileset + "' resource");
		return {};
	}

	std::string joined(std::vector<std::string> const& names)
	{
		std::string text;
		for (auto const& name : names)
		{
			if (!text.empty()) text += ", ";
			text += name;
		}
		return text;
	}

	std::vector<std::string> sortedNames(std::set<std::string> const& names)
	{
		return { names.begin(), names.end() };
	}

	// The tile names one slot answers for, as the renderer's own queries see
	// them. This is the drawn fact rather than the installed bookkeeping: a
	// name that answers here is one a draw call can put pixels on.
	bool slotAnswersFor(editor::ArtworkSlot slot, std::string const& tile)
	{
		switch (slot)
		{
		case editor::ArtworkSlot::Sector:
		{
			auto const* sheet = drawingSectorSheet();
			if (!sheet) return false;
			return sheet->tileset.surfaces.count(tile) > 0
				|| sheet->tileset.overlays.count(tile) > 0;
		}
		case editor::ArtworkSlot::Objects:
			return objectTileArtwork(tile).has_value();
		case editor::ArtworkSlot::Agent:
			return agentSpriteSize(tile.c_str()).has_value();
		case editor::ArtworkSlot::Furniture:
			return furnitureSpriteSize(tile.c_str()).has_value();
		}
		return false;
	}

	// Every name the slot answers for, gathered by asking it about every
	// name any atlas declares.
	//
	// The renderer has no "list what you hold" call, and adding one for a
	// check would be the tail wagging the dog. Asking the union of declared
	// names instead gives the same answer with nothing new to maintain: a
	// name no sheet declares is a name no slot can hold.
	std::set<std::string> answersFor(editor::ArtworkSlot slot,
		std::set<std::string> const& candidates)
	{
		std::set<std::string> held;
		for (auto const& name : candidates)
			if (slotAnswersFor(slot, name)) held.insert(name);
		return held;
	}

	// The authored tile names behind one object tileset resource.
	std::set<std::string> authoredObjectNames(
		resources::ResourcePtr const& resource)
	{
		auto const content = contentOf(resource);
		require(content != nullptr, "the staged object tileset has no `Content` "
			"text to author from");
		auto const authored = AuthoredObjectTileset::loadFromText(content->getText());
		std::set<std::string> names;
		for (auto const& [name, sprite] : authored.sprites) names.insert(name);
		return names;
	}

	// The authored tile names behind one sector tileset resource.
	std::set<std::string> authoredSectorNames(
		resources::ResourcePtr const& resource)
	{
		auto const content = contentOf(resource);
		require(content != nullptr, "the staged sector tileset has no `Content` "
			"text to author from");
		auto const authored = AuthoredSectorTileset::loadFromText(content->getText());
		std::set<std::string> names;
		for (auto const& [name, tile] : authored.tiles) names.insert(name);
		return names;
	}

	// The names an install is expected to produce: the regions the sheet
	// declares that the tileset also authors. A region the sheet declares
	// but the tileset never authored is not installed - there is no
	// semantics to pair with it - and a tile with no region is not
	// installed either, because there are no pixels under it.
	std::set<std::string> intersect(std::set<std::string> const& a,
		std::set<std::string> const& b)
	{
		std::set<std::string> out;
		std::set_intersection(a.begin(), a.end(), b.begin(), b.end(),
			std::inserter(out, out.end()));
		return out;
	}

	std::set<std::string> sheetRegions(smoke::Context const& context,
		std::string const& sheet)
	{
		std::set<std::string> names;
		for (auto const& [name, region] : test_install::manifestRegions(context, sheet))
			names.insert(name);
		return names;
	}

	// Installs one combination of the four slots through the pass the
	// application runs, and hands back the diagnostics it recorded.
	struct Install
	{
		pf::render::ViewportAtlasSlots slots;
	};

	Install installSlots(
		std::map<std::string, resources::ResourcePtr> const& loaded,
		std::string const& sector, std::string const& objects,
		std::string const& agent, std::string const& furniture,
		bool objectsAreMandatory)
	{
		pf::render::ViewportAtlasSlots slots;
		slots.sectorName = sector; slots.sector = loaded.at(sector);
		slots.objectName = objects; slots.objects = loaded.at(objects);
		slots.agentName = agent; slots.agent = loaded.at(agent);
		slots.furnitureName = furniture; slots.furniture = loaded.at(furniture);
		pf::render::AtlasInstaller{}.installAll(slots, objectsAreMandatory);
		return Install { std::move(slots) };
	}

	std::map<std::string, resources::ResourcePtr> loadAll(
		AtlasResourceManager& manager, std::vector<std::string> const& names)
	{
		std::map<std::string, resources::ResourcePtr> loaded;
		for (auto const& name : names)
			loaded.emplace(name, manager.acquireCreatedAndLoaded(name));
		return loaded;
	}

	// Every tileset name the four slots list between them, in the order the
	// slots are drawn.
	std::vector<std::string> allListedTilesets(smoke::Context const& context)
	{
		std::vector<std::string> names;
		for (auto const& name : manifestNamesOfType(context,
			pf::render::kSectorTilesetType)) names.push_back(name);
		for (auto const& name : manifestNamesOfType(context,
			pf::render::kObjectTilesetType)) names.push_back(name);
		return names;
	}

	// ------------------------------------------------------------------
	// AC: each slot lists only the tileset type that fits - asked of a
	// live resource manager.
	//
	// `applicationResourceNames()` is the resource manager's
	// `getResourcesByType()` answer turned into names, so this is the
	// filter the panel runs, run for real. Held against the manifest: the
	// answer is exactly the type's own names, and carries no sheet, no raw
	// image, and nothing from the other tileset family.
	// ------------------------------------------------------------------
	void theTypeFilterEachSlotUsesResolvesToTilesetsAndNotToSheets(
		smoke::Context const& context)
	{
		auto const roots = allListedTilesets(context);
		atlas_staging::StagedAtlasRecords staged(context, "slot-filter", roots);
		AtlasResourceManager manager(staged.directory());

		auto const sheets = manifestNamesOfType(context, "ImageSet");
		auto const images = manifestNamesOfType(context, "Image");
		require(!sheets.empty() && !images.empty(), "the staged manifest holds no "
			"sheets or images to exclude, so the filter would prove nothing");

		for (auto const slot : editor::kArtworkSlots)
		{
			auto const slotName = std::string { editor::artworkSlotName(slot) };
			auto const type = std::string { editor::artworkSlotResourceType(slot) };
			std::vector<std::string> resolved;
			for (auto const& resource : manager.manager().getResourcesByType(type))
				if (resource) resolved.push_back(resource->getName());
			std::sort(resolved.begin(), resolved.end());

			auto const declared = manifestNamesOfType(context, type);
			require(resolved == declared, "the " + slotName + " slot's type filter "
				"resolved " + joined(resolved) + "; the manifest declares `" + type
				+ "` for " + joined(declared));
			require(!resolved.empty(), "the " + slotName + " slot's type filter "
				"resolved nothing, so its combo would be empty");

			for (auto const& name : resolved)
			{
				require(std::find(sheets.begin(), sheets.end(), name)
					== sheets.end(), "the " + slotName + " slot's filter resolved '"
					+ name + "', which is a sheet of pixels");
				require(std::find(images.begin(), images.end(), name)
					== images.end(), "the " + slotName + " slot's filter resolved '"
					+ name + "', which is a raw image");
			}
		}

		// The two filters are disjoint: no name passes both, so no tileset
		// can be offered to a slot that cannot draw it.
		std::vector<std::string> sectorResolved;
		for (auto const& resource : manager.manager().getResourcesByType(
			pf::render::kSectorTilesetType))
			if (resource) sectorResolved.push_back(resource->getName());
		for (auto const& resource : manager.manager().getResourcesByType(
			pf::render::kObjectTilesetType))
		{
			require(resource != nullptr, "the object tileset filter yielded no resource");
			require(std::find(sectorResolved.begin(), sectorResolved.end(),
				resource->getName()) == sectorResolved.end(), "'"
				+ resource->getName() + "' passes both the sector and the object "
				"filter, so the shape rule cannot separate the two families");
		}
	}

	// ------------------------------------------------------------------
	// AC: selecting any listed option switches that slot correctly - the
	// Sector slot.
	//
	// Each sector tileset the Sector slot lists is installed in turn and
	// the drawn sheet is held to exactly the names that install should
	// produce: the sheet's declared regions that the tileset also authors.
	// Exactly, rather than "at least one", because a switch that left the
	// previous sheet's surfaces behind would still draw something.
	// ------------------------------------------------------------------
	void everySectorTilesetTheSectorSlotListsSwitchesTheSectorSlot(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		auto const options = manifestNamesOfType(context,
			pf::render::kSectorTilesetType);
		require(options.size() >= 2, "the Sector slot lists fewer than two "
			"tilesets, so a switch between them cannot be shown");
		auto const roots = allListedTilesets(context);
		atlas_staging::StagedAtlasRecords staged(context, "sector-switch", roots);
		AtlasResourceManager manager(staged.directory());
		auto const loaded = loadAll(manager, roots);

		// Every name any atlas declares, which is everything the drawn sheet
		// could possibly answer for.
		std::set<std::string> candidates;
		for (auto const& name : roots)
		{
			auto const resource = loaded.at(name);
			auto const sheet = sheetOf(resource);
			require(sheet != nullptr, "'" + name + "' has no `ImageSet` sheet "
				"dependency to declare regions");
			for (auto const& [tile, region] : test_install::manifestRegions(context,
				sheet->getName())) candidates.insert(tile);
		}

		for (auto const& option : options)
		{
			auto const sheet = sheetOfTileset(context, option);
			auto const expected = intersect(sheetRegions(context, sheet),
				authoredSectorNames(loaded.at(option)));
			require(!expected.empty(), "'" + option + "' authors no tile that its "
				"own sheet declares, so installing it would draw nothing");

			auto const install = installSlots(loaded, option, "ObjectAtlasTiles",
				"AgentAtlasTiles", "FurnitureAtlasTiles", /*mandatory=*/ true);
			require(install.slots.sectorDiagnostic.empty(), "the Sector slot refused "
				"'" + option + "', which its own list offers: "
				+ install.slots.sectorDiagnostic);

			auto const held = answersFor(editor::ArtworkSlot::Sector, candidates);
			require(held == expected, "the Sector slot holding '" + option + "' "
				"answers for " + joined(sortedNames(held)) + "; installing it "
				"should leave exactly " + joined(sortedNames(expected)));
		}
	}

	// ------------------------------------------------------------------
	// AC: selecting any listed option switches that slot correctly - the
	// Agent and Furniture slots.
	//
	// Both slots take any object tileset and ask it nothing beyond being
	// one, so every one of the five shipped sets must land in both. Each
	// is installed into one slot at a time, the way the panel switches
	// one, and the other object slots are held to their defaults so a
	// write that crossed slots would be caught rather than admired.
	// ------------------------------------------------------------------
	void everyObjectTilesetTheAgentAndFurnitureSlotsListSwitchesBothSlots(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		auto const options = manifestNamesOfType(context,
			pf::render::kObjectTilesetType);
		require(options.size() >= 3, "the object slots list fewer than three "
			"tilesets, so the walk below would say too little");
		auto const roots = allListedTilesets(context);
		atlas_staging::StagedAtlasRecords staged(context, "agent-furniture-switch",
			roots);
		AtlasResourceManager manager(staged.directory());
		auto const loaded = loadAll(manager, roots);

		// Every name any object sheet declares, which is everything the two
		// slots could possibly answer for.
		std::set<std::string> candidates;
		for (auto const& other : options)
			for (auto const& [tile, region] : test_install::manifestRegions(context,
				sheetOfTileset(context, other)))
				candidates.insert(tile);

		for (auto const slot : { editor::ArtworkSlot::Agent,
			editor::ArtworkSlot::Furniture })
		{
			auto const slotName = std::string { editor::artworkSlotName(slot) };
			for (auto const& option : options)
			{
				auto const sheet = sheetOfTileset(context, option);
				auto const expected = intersect(sheetRegions(context, sheet),
					authoredObjectNames(loaded.at(option)));
				require(!expected.empty(), "'" + option + "' authors no tile that "
					"its own sheet declares, so installing it would draw nothing");

				if (slot == editor::ArtworkSlot::Agent)
				{
					auto const install = installSlots(loaded, "SectorAtlasTiles",
						"ObjectAtlasTiles", option, "FurnitureAtlasTiles",
						/*mandatory=*/ true);
					require(install.slots.agentDiagnostic.empty(), "the Agent slot "
						"refused '" + option + "', which its own list offers: "
						+ install.slots.agentDiagnostic);
				}
				else
				{
					auto const install = installSlots(loaded, "SectorAtlasTiles",
						"ObjectAtlasTiles", "AgentAtlasTiles", option,
						/*mandatory=*/ true);
					require(install.slots.furnitureDiagnostic.empty(), "the "
						"Furniture slot refused '" + option + "', which its own "
						"list offers: "
						+ install.slots.furnitureDiagnostic);
				}

				auto const held = answersFor(slot, candidates);
				require(held == expected, "the " + slotName + " slot holding '"
					+ option + "' answers for " + joined(sortedNames(held))
					+ "; installing it should leave exactly "
					+ joined(sortedNames(expected)));
			}
		}
	}

	// ------------------------------------------------------------------
	// AC: the Objects slot still shows its contract diagnostic when a
	// right-type sheet has wrong geometry - and refuses completely.
	//
	// The Objects slot is the one slot with a question past the type. It
	// accepts the set that carries the door, lift and shuttle geometry and
	// refuses the four that do not, and the refusal is the whole point:
	// the diagnostic names what is missing, and nothing from the refused
	// sheet is left installed. A slot that kept the tiles that happened to
	// match would draw a Door's artwork over a collision it does not fit.
	// ------------------------------------------------------------------
	void theObjectsSlotAcceptsTheSetThatCarriesItsContractAndRefusesTheRest(
		smoke::Context const& context)
	{
		ClearInstalledTilesets guard;
		auto const options = manifestNamesOfType(context,
			pf::render::kObjectTilesetType);
		auto const roots = allListedTilesets(context);
		atlas_staging::StagedAtlasRecords staged(context, "objects-contract", roots);
		AtlasResourceManager manager(staged.directory());
		auto const loaded = loadAll(manager, roots);

		std::size_t accepted = 0;
		std::size_t refused = 0;
		for (auto const& option : options)
		{
			auto const sheet = sheetOfTileset(context, option);
			auto const expected = intersect(sheetRegions(context, sheet),
				authoredObjectNames(loaded.at(option)));
			require(!expected.empty(), "'" + option + "' authors no tile that its "
				"own sheet declares, so installing it would draw nothing");

			// Not mandatory: a live selection reports rather than throws,
			// which is what the panel's own diagnostic path is.
			auto const install = installSlots(loaded, "SectorAtlasTiles", option,
				"AgentAtlasTiles", "FurnitureAtlasTiles", /*mandatory=*/ false);
			auto const held = answersFor(editor::ArtworkSlot::Objects, expected);

			if (install.slots.objectDiagnostic.empty())
			{
				++accepted;
				require(held == expected, "the Objects slot accepted '" + option
					+ "' without installing its artwork; it answers for "
					+ joined(sortedNames(held)) + " of "
					+ joined(sortedNames(expected)));
				continue;
			}

			++refused;
			auto const& diagnostic = install.slots.objectDiagnostic;
			require(diagnostic.find("cannot be used by this World")
				!= std::string::npos, "the Objects slot refused '" + option + "' "
				"with something other than the contract's own words: " + diagnostic);
			require(diagnostic.find("is not in the atlas") != std::string::npos,
				"the Objects slot's refusal of '" + option + "' does not name a "
				"tile the sheet is missing, so the author is told nothing to fix: "
				+ diagnostic);
			// The refusal is complete: none of the refused sheet's tiles are
			// installed, so the slot draws magenta rather than a mix.
			require(held.empty(), "the Objects slot refused '" + option + "' but "
				"left " + joined(sortedNames(held)) + " of its tiles installed, so "
				"the World would draw part of a sheet it turned down");
		}

		require(accepted >= 1, "the Objects slot refused every object tileset, "
			"including the one that carries its geometry");
		require(refused >= 1, "the Objects slot accepted every object tileset, so "
			"its contract is not being asked at all");
	}
}

namespace render_smoke
{
	void registerArtworkSlotSwitching(std::vector<smoke::Check>& checks)
	{
		checks.push_back({
			"artworkSlots/theTypeFilterEachSlotUsesResolvesToTilesetsAndNotToSheets",
			isolated<theTypeFilterEachSlotUsesResolvesToTilesetsAndNotToSheets> });
		checks.push_back({
			"artworkSlots/everySectorTilesetTheSectorSlotListsSwitchesTheSectorSlot",
			isolated<everySectorTilesetTheSectorSlotListsSwitchesTheSectorSlot> });
		checks.push_back({
			"artworkSlots/everyObjectTilesetTheAgentAndFurnitureSlotsListSwitchesBothSlots",
			isolated<everyObjectTilesetTheAgentAndFurnitureSlotsListSwitchesBothSlots> });
		checks.push_back({
			"artworkSlots/theObjectsSlotAcceptsTheSetThatCarriesItsContractAndRefusesTheRest",
			isolated<theObjectsSlotAcceptsTheSetThatCarriesItsContractAndRefusesTheRest> });
	}
}
