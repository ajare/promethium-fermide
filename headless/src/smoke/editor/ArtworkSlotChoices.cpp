// What the Artwork panel offers each of its four slots, and whether what it
// offers is the thing that slot can draw (#1138).
//
// The panel used to hand all four combos the same list - every `ImageSet`
// in the application manifest - and label all four "ImageSet". That asked
// the author to know, on every click, that the Sector slot wants a sector
// tileset and the Objects, Furniture and Agent slots want an object
// tileset, and it named the sheet of pixels rather than the tileset that
// says what those pixels mean. The pairing between a tileset and its sheet
// became a resource dependency in #1133 and #1134, which is what made the
// right-type list expressible at all: the tileset names its own sheet, so
// the panel no longer has to offer the sheet for the author to pick.
//
// The four slots and their types are a model in `ArtworkSlots.h` rather
// than four literals beside four widgets, for the reason the floor depth
// wording is: what the author is *offered* is the user-visible half of
// the feature, and a check that cannot reach it can only prove the World's
// state. These checks walk the model, hold it against what ships, and hold
// the panel's source to the shape that makes the model the panel's only
// source of offers.
//
// What is asserted here, and what is left to the render tier:
//
//   * every slot's label names a tileset and no label names an image set;
//   * each slot is bound to exactly one resource type, the Sector slot to
//     `SectorTileset` and the three object-shaped slots to `ObjectTileset`,
//     and neither binding is the sheet type the panel used to list;
//   * the names that type resolves to in the shipped manifest are all of
//     that shape - no `ImageSet`, no `Image`, and no name from the other
//     tileset family - and the two families do not overlap;
//   * the list the panel used to build is not empty, so this is a change
//     in what an author can click and not a no-op dressed as one;
//   * the selection each slot currently holds is one of the options that
//     slot lists, on a fresh World and after a repoint, which is what
//     makes the combo's own display line honest;
//   * the panel builds every combo from the model rather than from a
//     literal list, and no string the Artwork section shows names an
//     image set.
//
// Whether each offered option actually lands in its slot is install-path
// behaviour and is pinned in the render tier's `ArtworkSlotSwitching.cpp`,
// which drives the same `AtlasInstaller` pass the application runs.

#include "Checks.h"
#include "State.h"

#include "ArtworkSlots.h"
#include "EditorDocument.h"
#include "TilesetResources.h"
#include "core/World.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
	using smoke::require;

	// Closes whatever document the check opened, so a later check in the same
	// process never reads a World this one left behind.
	struct CloseOnExit
	{
		~CloseOnExit() { editor::closeDocument(); }
	};

	// The selection one slot holds, read the way the panel reads it.
	std::string const& slotSelection(core::World const& world,
		editor::ArtworkSlot slot)
	{
		switch (slot)
		{
		case editor::ArtworkSlot::Sector: return world.sectorTilesetResourceName();
		case editor::ArtworkSlot::Objects: return world.objectTilesetResourceName();
		case editor::ArtworkSlot::Furniture: return world.furnitureTilesetResourceName();
		case editor::ArtworkSlot::Agent: return world.agentTilesetResourceName();
		}
		return world.sectorTilesetResourceName();
	}

	// Every declared name in the shipped application manifest, grouped by the
	// resource type it is declared as.
	//
	// This is the same pool `applicationResourceNames()` reads: that call is
	// the resource manager's `getResourcesByType()` answer turned into sorted
	// names, and the manager builds those records out of this file. Reading
	// the file here asks the same question without a render stack, which the
	// editor tier does not have; the render tier asks it of a live manager.
	std::map<std::string, std::vector<std::string>> manifestNamesByType(
		smoke::Context const& context)
	{
		auto const shipped = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		auto const records = shipped["Resources"]["Resource"];
		require(records.IsDefined() && records.IsSequence(),
			"resources/Resources.yaml declares no Resources/Resource sequence");
		std::map<std::string, std::vector<std::string>> grouped;
		for (auto const& entry : records)
		{
			YAML::Node const record = entry;
			if (!record.IsMap() || !record["type"] || !record["name"]) continue;
			grouped[record["type"].as<std::string>()].push_back(
				record["name"].as<std::string>());
		}
		for (auto& entry : grouped)
		{
			auto& names = entry.second;
			std::sort(names.begin(), names.end());
			names.erase(std::unique(names.begin(), names.end()), names.end());
		}
		return grouped;
	}

	std::vector<std::string> namesOfType(
		std::map<std::string, std::vector<std::string>> const& grouped,
		std::string const& type)
	{
		auto const found = grouped.find(type);
		return found == grouped.end() ? std::vector<std::string>{} : found->second;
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

	bool lists(std::vector<std::string> const& names, std::string const& name)
	{
		return std::find(names.begin(), names.end(), name) != names.end();
	}

	// The editor's own source, read as text.
	//
	// Reading the panel's source is the only way to pin its call shape: the
	// widgets live in the editor executable, which no check may link, so
	// nothing this process can run will ever call the Artwork section. What
	// the check can do is hold the source to the shape that makes the slot
	// model the only place an offer comes from.
	std::string readEditorSource(smoke::Context const& context)
	{
		std::ifstream input(context.fixture("editor/src/UI.cpp"), std::ios::binary);
		require(input.is_open(), "the check could not read the editor's UI source");
		return std::string{std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>{}};
	}

	// The source with its `//` comments taken out.
	//
	// The shape being pinned is a fact about the code, not about the prose
	// written around it, and prose is exactly where a future editor would
	// record "this used to list ImageSets" - which a raw text search would
	// report as a violation of the thing it was written to explain.
	std::string codeOnly(std::string const& source)
	{
		std::string out;
		out.reserve(source.size());
		std::size_t line = 0;
		while (line < source.size())
		{
			auto const end = source.find('\n', line);
			auto const length = end == std::string::npos ? source.size() - line
				: end - line;
			auto const text = source.substr(line, length);
			auto const comment = text.find("//");
			out += comment == std::string::npos ? text : text.substr(0, comment);
			if (end == std::string::npos) break;
			out += '\n';
			line = end + 1;
		}
		return out;
	}

	// The slice between two markers, the first marker included and the second
	// not. Matched by content rather than by line number because line numbers
	// move with every unrelated edit.
	std::string sliceBetween(std::string const& source, std::string const& from,
		std::string const& until)
	{
		auto const start = source.find(from);
		require(start != std::string::npos, "no \"" + from + "\" in the editor source");
		auto const end = source.find(until, start);
		require(end != std::string::npos, "no \"" + until + "\" after \"" + from
			+ "\" in the editor source");
		return source.substr(start, end - start);
	}

	// The text with every run of whitespace taken out.
	//
	// A call written across two lines is the same call as one written on one,
	// so the shape search reads a copy with no line breaks in it rather than
	// holding the author to a line length.
	std::string tightCode(std::string const& text)
	{
		std::string out;
		out.reserve(text.size());
		for (auto const c : text)
			if (c != ' ' && c != '\t' && c != '\n' && c != '\r') out += c;
		return out;
	}

	std::size_t countOccurrences(std::string const& haystack, std::string const& needle)
	{
		std::size_t count = 0;
		for (auto at = haystack.find(needle); at != std::string::npos;
			at = haystack.find(needle, at + needle.size()))
			++count;
		return count;
	}

	// Every string literal in a slice of source.
	//
	// The claim is about what the panel *shows*, and what it shows arrives as
	// a literal. Identifiers elsewhere still carry the old word - the render
	// stack's `selectWorldSectorImageSet` installer is one - so searching the
	// whole text for "ImageSet" would report a function name as a caption.
	// The World's own accessors stopped carrying it at #1142, when they were
	// renamed for the tileset each one holds.
	std::vector<std::string> stringLiterals(std::string const& text)
	{
		std::vector<std::string> literals;
		for (std::size_t i = 0; i < text.size(); ++i)
		{
			if (text[i] != '"') continue;
			auto const close = text.find('"', i + 1);
			require(close != std::string::npos, "an unterminated string literal in "
				"the Artwork section of the editor source");
			literals.push_back(text.substr(i + 1, close - i - 1));
			i = close;
		}
		return literals;
	}
}

namespace editor_smoke
{
	// ------------------------------------------------------------------
	// AC: all four labels name a tileset, not an image set.
	//
	// The label is the whole of the user-visible difference. A slot names
	// the thing being chosen - the tileset, which says what the picture
	// means - and not the `ImageSet` of pixels beneath it, which the
	// author does not pick and which the tileset names for itself as its
	// own `ImageSet` dependency. The report line under each combo is held
	// to the same rule because it repeats the label and would undo it.
	// ------------------------------------------------------------------
	void everySlotLabelNamesATilesetAndNotAnImageSet(smoke::Context const&)
	{
		std::set<std::string> labels;
		for (auto const slot : editor::kArtworkSlots)
		{
			auto const name = std::string { editor::artworkSlotName(slot) };
			auto const label = editor::artworkSlotLabel(slot);
			require(label == name + " Tileset", "the " + name + " slot's label is '"
				+ label + "'; it should name the thing chosen as a tileset, as '"
				+ name + " Tileset' does.");
			require(label.find("ImageSet") == std::string::npos, "the " + name
				+ " slot's label names an image set: " + label);
			require(labels.insert(label).second, "two artwork slots share the label "
				+ label + ", so an author could not tell the combos apart.");

			// The unavailable report leads with the same label, so a report
			// about four slots that all failed still says which four, and says
			// it in the words the combo above it uses.
			auto const report = editor::artworkSlotUnavailableText(slot,
				"no such resource");
			require(report == label + " unavailable: no such resource", "the "
				+ name + " slot's unavailable report does not lead with its own "
				"label: " + report);
			require(report.find("ImageSet") == std::string::npos, "the " + name
				+ " slot's unavailable report names an image set: " + report);
		}
		require(labels.size() == editor::kArtworkSlots.size(), "the artwork slots "
			"do not have one label each");
	}

	// ------------------------------------------------------------------
	// AC: the Sector slot lists `SectorTileset` resources and the Objects,
	// Furniture and Agent slots list `ObjectTileset` resources.
	//
	// The binding is one fact per slot, and this pins the fact rather than
	// four call sites. The two types are distinct resource types rather
	// than one type with a `kind` field, which is what makes a cross-slot
	// choice a failed cast in the install (#1134) rather than a
	// comparison somebody has to remember to run.
	// ------------------------------------------------------------------
	void eachSlotIsBoundToOneTilesetTypeAndNeverASheet(smoke::Context const&)
	{
		require(std::string(editor::artworkSlotResourceType(
			editor::ArtworkSlot::Sector)) == pf::render::kSectorTilesetType,
			"the Sector slot is not bound to the sector tileset type");
		for (auto const slot : { editor::ArtworkSlot::Objects,
			editor::ArtworkSlot::Furniture, editor::ArtworkSlot::Agent })
			require(std::string(editor::artworkSlotResourceType(slot))
				== pf::render::kObjectTilesetType, "the "
				+ std::string { editor::artworkSlotName(slot) } + " slot is not "
				"bound to the object tileset type");

		require(std::string(pf::render::kSectorTilesetType)
			!= std::string(pf::render::kObjectTilesetType),
			"the sector and object tileset types are the same name, so the shape "
			"rule cannot separate them");

		// The type the panel used to list is offered to no slot. This is the
		// half of the change that removes something rather than renaming it.
		for (auto const slot : editor::kArtworkSlots)
		{
			auto const type = std::string { editor::artworkSlotResourceType(slot) };
			require(type != "ImageSet", "the "
				+ std::string { editor::artworkSlotName(slot) } + " slot is still "
				"bound to the sheet type the panel used to list for all four");
			require(type != "Image", "the "
				+ std::string { editor::artworkSlotName(slot) } + " slot is bound "
				"to a raw image type");
		}
	}

	// ------------------------------------------------------------------
	// AC: each slot lists only the tileset type that fits it, over the
	// manifest that actually ships.
	//
	// The list is a type filter, so what it can contain is decided by the
	// manifest. This holds the filter's answer for each slot against every
	// other type the manifest declares: a name in a slot's list must be of
	// that slot's type and of no other, which rules out a sheet, a raw
	// image, and a tileset of the wrong shape. The panel's own call shape
	// is pinned separately below; together the two say the combos offer
	// exactly these names and nothing else.
	// ------------------------------------------------------------------
	void eachSlotListsOnlyTheTilesetTypeThatFits(smoke::Context const& context)
	{
		auto const grouped = manifestNamesByType(context);
		auto const sectorSets = namesOfType(grouped, pf::render::kSectorTilesetType);
		auto const objectSets = namesOfType(grouped, pf::render::kObjectTilesetType);
		require(!sectorSets.empty(), "the shipped manifest declares no `"
			+ std::string { pf::render::kSectorTilesetType } + "` resource, so the "
			"Sector slot would list nothing at all");
		require(!objectSets.empty(), "the shipped manifest declares no `"
			+ std::string { pf::render::kObjectTilesetType } + "` resource, so the "
			"Objects, Furniture and Agent slots would list nothing at all");

		for (auto const& name : sectorSets)
			require(!lists(objectSets, name), "'" + name + "' is declared as both a "
				"sector tileset and an object tileset, so the shape rule would put "
				"it in four slots and refuse it in some");
		for (auto const& name : objectSets)
			require(!lists(sectorSets, name), "'" + name + "' is declared as both an "
				"object tileset and a sector tileset");

		// The types the panel used to offer, and no longer does.
		auto const sheets = namesOfType(grouped, "ImageSet");
		auto const images = namesOfType(grouped, "Image");
		require(!sheets.empty(), "the shipped manifest declares no `ImageSet` "
			"resource, so this check would prove nothing about the list the panel "
			"used to build");
		require(!images.empty(), "the shipped manifest declares no `Image` "
			"resource, so this check would prove nothing about raw images");

		for (auto const slot : editor::kArtworkSlots)
		{
			auto const slotName = std::string { editor::artworkSlotName(slot) };
			auto const listed = namesOfType(grouped,
				editor::artworkSlotResourceType(slot));
			require(!listed.empty(), "the " + slotName
				+ " slot resolves no resources of the type it is bound to");
			for (auto const& other : grouped)
			{
				if (other.first == std::string { editor::artworkSlotResourceType(slot) })
					continue;
				for (auto const& name : other.second)
					require(!lists(listed, name), "the " + slotName + " slot's list "
						"would carry '" + name + "', which the manifest declares as "
						"a `" + other.first + "` and not as a `"
						+ std::string { editor::artworkSlotResourceType(slot) }
						+ "`: " + joined(listed));
			}
		}
	}

	// ------------------------------------------------------------------
	// AC: the current selection is shown correctly in each combo on open.
	//
	// A combo displays its current selection whether or not that name is
	// one of its options, so "shown correctly" means the selection is in
	// the list it is displayed against. This pins that on a fresh World,
	// where the four defaults are the canonical four, and again after a
	// repoint in both families - a themed sector set into the Sector slot
	// and a themed object set into the Agent slot - so the rule is not a
	// fact only about the defaults.
	// ------------------------------------------------------------------
	void theCurrentSelectionIsOneOfTheOptionsItsSlotLists(
		smoke::Context const& context)
	{
		State state;
		CloseOnExit const closer;
		auto const world = editor::openNewWorld("Artwork slot choices", 8, 2);
		require(world != nullptr, "the editor opened no World");
		auto const grouped = manifestNamesByType(context);

		auto const everySlotShowsItsOwnSelection = [&](char const* when)
		{
			for (auto const slot : editor::kArtworkSlots)
			{
				auto const slotName = std::string { editor::artworkSlotName(slot) };
				auto const listed = namesOfType(grouped,
					editor::artworkSlotResourceType(slot));
				auto const& selection = slotSelection(*world, slot);
				require(lists(listed, selection), "on a " + std::string { when }
					+ " World the " + slotName + " slot shows '" + selection
					+ "', which is not among the options that slot lists: "
					+ joined(listed));
			}
		};

		everySlotShowsItsOwnSelection("fresh");

		// A repoint in the sector family: the new selection is still one of
		// the two the Sector slot lists, and the other three slots are
		// untouched by it.
		world->setSectorTilesetResourceName("StationAtlasTiles");
		everySlotShowsItsOwnSelection("repointed");
		require(world->sectorTilesetResourceName() == "StationAtlasTiles",
			"the Sector repoint did not reach the World the panel binds to");
		require(world->objectTilesetResourceName() == "ObjectAtlasTiles"
				&& world->agentTilesetResourceName() == "AgentAtlasTiles"
				&& world->furnitureTilesetResourceName() == "FurnitureAtlasTiles",
			"repointing the Sector slot moved an object-shaped slot with it");

		// A repoint in the object family, into a sheet that is not the
		// default for that slot.
		world->setAgentTilesetResourceName("DoctorFemale1AtlasTiles");
		everySlotShowsItsOwnSelection("agent-repointed");
		require(world->agentTilesetResourceName() == "DoctorFemale1AtlasTiles",
			"the Agent repoint did not reach the World the panel binds to");

		// And the four selections are four names from two families, never a
		// sheet name: the panel no longer offers sheets, so a World holding
		// one would show a selection its combo cannot list.
		auto const sheets = namesOfType(grouped, "ImageSet");
		for (auto const slot : editor::kArtworkSlots)
		{
			auto const& selection = slotSelection(*world, slot);
			require(!lists(sheets, selection), "the "
				+ std::string { editor::artworkSlotName(slot) } + " slot holds '"
				+ selection + "', which is a sheet of pixels and not a tileset");
		}
	}

	// ------------------------------------------------------------------
	// AC: the panel builds every combo from the slot model.
	//
	// The widgets cannot be driven headlessly, so this pins the call shape
	// that makes the model the only place an offer comes from: four combos,
	// each labelled by `artworkSlotLabel` and filled by
	// `applicationResourceNames(artworkSlotResourceType(...))`, and no
	// string the Artwork section shows naming an image set. A fifth combo
	// built off a literal list would fail the count, and a combo that went
	// back to listing sheets would fail both the count and the literals.
	// ------------------------------------------------------------------
	void thePanelBuildsEveryArtworkComboFromTheSlotModel(
		smoke::Context const& context)
	{
		auto const section = sliceBetween(codeOnly(readEditorSource(context)),
			"ImGui::CollapsingHeader(\"Artwork\")",
			"renderFurniturePanel(world, gWorldFilepath");

		require(countOccurrences(section, "ImGui::BeginCombo")
			== editor::kArtworkSlots.size(), "the Artwork section holds "
			+ std::to_string(countOccurrences(section, "ImGui::BeginCombo"))
			+ " combos for " + std::to_string(editor::kArtworkSlots.size())
			+ " artwork slots");

		// Read with whitespace taken out: these calls are long and wrap, and a
		// wrapped call is the same call as one written on a single line.
		auto const calls = tightCode(section);

		for (auto const slot : editor::kArtworkSlots)
		{
			// The slot's word is also its enumerator's word, which is what
			// lets this walk the model rather than spell four names.
			auto const slotName = std::string { editor::artworkSlotName(slot) };
			auto const enumerator = "editor::ArtworkSlot::" + slotName;
			require(countOccurrences(calls,
				"artworkSlotLabel(" + enumerator + ")") >= 1, "the Artwork section "
				"never labels its " + slotName + " combo from the slot model");
			require(countOccurrences(calls,
				"artworkSlotResourceType(" + enumerator + ")") == 1, "the Artwork "
				"section does not fill exactly one combo from the " + slotName
				+ " slot's modelled type");
		}

		// Every list the section builds goes through the model's type.
		require(countOccurrences(calls, "applicationResourceNames(")
			== editor::kArtworkSlots.size(), "the Artwork section builds "
			+ std::to_string(countOccurrences(calls, "applicationResourceNames("))
			+ " resource lists for " + std::to_string(editor::kArtworkSlots.size())
			+ " artwork slots");
		require(countOccurrences(calls,
			"applicationResourceNames(editor::artworkSlotResourceType(")
			== editor::kArtworkSlots.size(), "an Artwork combo is not filled from "
			"the slot model's resource type");

		// Nothing the section shows names an image set.
		for (auto const& literal : stringLiterals(section))
			require(literal.find("ImageSet") == std::string::npos, "the Artwork "
				"section shows a string naming an image set: \"" + literal + "\"");
	}

	void registerArtworkSlotChoices(std::vector<smoke::Check>& checks)
	{
		checks.push_back({
			"world-artwork/everySlotLabelNamesATilesetAndNotAnImageSet",
			everySlotLabelNamesATilesetAndNotAnImageSet });
		checks.push_back({
			"world-artwork/eachSlotIsBoundToOneTilesetTypeAndNeverASheet",
			eachSlotIsBoundToOneTilesetTypeAndNeverASheet });
		checks.push_back({
			"world-artwork/eachSlotListsOnlyTheTilesetTypeThatFits",
			eachSlotListsOnlyTheTilesetTypeThatFits });
		checks.push_back({
			"world-artwork/theCurrentSelectionIsOneOfTheOptionsItsSlotLists",
			theCurrentSelectionIsOneOfTheOptionsItsSlotLists });
		checks.push_back({
			"world-artwork/thePanelBuildsEveryArtworkComboFromTheSlotModel",
			thePanelBuildsEveryArtworkComboFromTheSlotModel });
	}
}
