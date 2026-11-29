// The tileset loaders take text (#1131).
//
// Both authored tileset loaders used to begin at a file: `load(path)` opened
// it, parsed it, validated it and returned. That made the file the loader's
// starting point rather than one way of getting bytes to it, which is the
// wrong shape for a tileset that is about to become a resource - a resource
// is handed its content by the resource manager and has no business opening
// a file of its own.
//
// So the loaders now begin at the text. `loadFromText()` is the loader, and
// `load(path)` is a wrapper that reads the file and calls it. Everything
// this file pins is a consequence of that split:
//
//   * the two forms of one document come to the same thing - same sheet
//     size, same family, same tiles with the same cells, content and render
//     semantics, same names in the same kind, same variant counts;
//   * the version 1 and version 2 formats both parse through the text form,
//     so nothing about the seam is version-specific;
//   * every refusal is the same refusal, with the same message, whichever
//     form the bad document arrived through;
//   * the one deliberate difference is the file name a refusal carries. The
//     file form names the file it read; the text form has no file, and the
//     caller that supplied the text owns the name. A refusal that named a
//     file the text form never had would be a lie, and a refusal that lost
//     the name the file form has would be a worse diagnostic than the one
//     this replaced.
//
// Nothing here installs, draws or reloads. The seam under test is the
// loader's own front door, and the assertions are on what comes back out of
// it and on what a bad document makes it say.

#include "Checks.h"

#include "ObjectTileset.h"
#include "SectorTileset.h"
#include "TileArtwork.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
	using smoke::require;

	std::string const kSectorV2{ "resources/textures/sectors-new.tileset.yaml" };
	std::string const kSectorV1{ "resources/textures/sectors.tileset.yaml" };
	std::string const kObjectV2{ "resources/textures/objects-new.tileset.yaml" };
	std::string const kObjectV1{ "resources/textures/objects.tileset.yaml" };

	// A fixture read as the text the loader takes, so the check drives the
	// seam a caller that already holds the text drives rather than a
	// stand-in for it.
	std::string readFixture(smoke::Context const& context,
		std::string const& relative)
	{
		std::ifstream input(context.fixture(relative), std::ios::binary);
		require(bool(input), "Could not read the tileset fixture: " + relative);
		return {std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>()};
	}

	// One authored document written into the check's own temporary
	// directory, so the file form is driven with a real file and not with
	// a node built in memory.
	std::filesystem::path writeFixture(smoke::Context const& context,
		std::string const& tag, std::string const& yaml)
	{
		auto const path = context.temporaryRoot() / (tag + ".tileset.yaml");
		std::ofstream out(path, std::ios::binary | std::ios::trunc);
		out << yaml;
		out.close();
		require(bool(out), "Could not write the tileset fixture: " + path.string());
		return path;
	}

	// The refusal an attempt raises, or empty when it raised none. Both
	// forms get asked through this so a refusal is compared as a string and
	// an acceptance as the absence of one.
	std::string refusal(std::function<void()> const& attempt)
	{
		try
		{
			attempt();
		}
		catch (std::exception const& error)
		{
			return std::string(error.what());
		}
		return {};
	}

	bool sameCell(AuthoredCell const& a, AuthoredCell const& b)
	{
		return a.column == b.column && a.row == b.row;
	}

	bool sameTile(AuthoredTile const& a, AuthoredTile const& b)
	{
		return sameCell(a.cell, b.cell) && a.content.x == b.content.x
			&& a.content.y == b.content.y
			&& a.content.width == b.content.width
			&& a.content.height == b.content.height
			&& a.offset.x == b.offset.x && a.offset.y == b.offset.y
			&& a.drawnSize.x == b.drawnSize.x
			&& a.drawnSize.y == b.drawnSize.y;
	}

	// The first difference between two maps of authored tiles, named well
	// enough to go and look at. Empty means every tile matched, name for
	// name and field for field.
	std::string tileMapDifference(std::string const& what,
		AuthoredTileMap const& byFile, AuthoredTileMap const& byText)
	{
		if (byFile.size() != byText.size())
			return what + " count: " + std::to_string(byFile.size())
				+ " read from the file, " + std::to_string(byText.size())
				+ " read from the text";
		for (auto const& [name, tile] : byFile) {
			auto const other = byText.find(name);
			if (other == byText.end())
				return what + " '" + name
					+ "' was read from the file and not from the text";
			if (!sameTile(tile, other->second))
				return what + " '" + name
					+ "' differs between the file read and the text read";
		}
		return {};
	}

	std::string cellMapDifference(std::map<std::string, AuthoredCell> const& byFile,
		std::map<std::string, AuthoredCell> const& byText)
	{
		if (byFile.size() != byText.size())
			return "authored cell count: " + std::to_string(byFile.size())
				+ " read from the file, " + std::to_string(byText.size())
				+ " read from the text";
		for (auto const& [name, cell] : byFile) {
			auto const other = byText.find(name);
			if (other == byText.end())
				return "authored cell for '" + name
					+ "' was read from the file and not from the text";
			if (!sameCell(cell, other->second))
				return "authored cell for '" + name
					+ "' differs between the file read and the text read";
		}
		return {};
	}

	// The first difference between the two ways of reading one Sector
	// tileset, across every field the loader fills. Empty means the two
	// reads came to the same thing.
	std::string sectorDifference(AuthoredSectorTileset const& byFile,
		AuthoredSectorTileset const& byText)
	{
		if (byFile.width != byText.width || byFile.height != byText.height)
			return "sheet size: " + std::to_string(byFile.width) + "x"
				+ std::to_string(byFile.height) + " read from the file, "
				+ std::to_string(byText.width) + "x"
				+ std::to_string(byText.height) + " read from the text";
		if (byFile.family != byText.family)
			return "family differs between the file read and the text read";
		if (auto const difference = tileMapDifference("tile", byFile.tiles,
			byText.tiles); !difference.empty()) return difference;
		if (auto const difference = cellMapDifference(byFile.cells, byText.cells);
			!difference.empty()) return difference;
		if (byFile.surfaceNames != byText.surfaceNames)
			return "the surface names differ between the file read and the "
				"text read";
		if (byFile.boundaryNames != byText.boundaryNames)
			return "the boundary names differ between the file read and the "
				"text read";
		if (byFile.overlayNames != byText.overlayNames)
			return "the overlay names differ between the file read and the "
				"text read";
		if (byFile.variantCounts != byText.variantCounts)
			return "the variant counts differ between the file read and the "
				"text read";
		return {};
	}

	std::string objectDifference(AuthoredObjectTileset const& byFile,
		AuthoredObjectTileset const& byText)
	{
		if (byFile.width != byText.width || byFile.height != byText.height)
			return "sheet size: " + std::to_string(byFile.width) + "x"
				+ std::to_string(byFile.height) + " read from the file, "
				+ std::to_string(byText.width) + "x"
				+ std::to_string(byText.height) + " read from the text";
		if (byFile.declaresRenderSemantics != byText.declaresRenderSemantics)
			return "whether the set declares its own render semantics differs "
				"between the file read and the text read";
		if (auto const difference = tileMapDifference("sprite", byFile.sprites,
			byText.sprites); !difference.empty()) return difference;
		if (auto const difference = cellMapDifference(byFile.cells, byText.cells);
			!difference.empty()) return difference;
		if (byFile.variantCounts != byText.variantCounts)
			return "the variant counts differ between the file read and the "
				"text read";
		return {};
	}

	// Reads one fixture both ways and requires the two reads to agree.
	void sectorFormsAgree(smoke::Context const& context,
		std::string const& fixture)
	{
		auto const byFile = AuthoredSectorTileset::load(context.fixture(fixture));
		auto const byText = AuthoredSectorTileset::loadFromText(
			readFixture(context, fixture));
		require(!byFile.tiles.empty(),
			fixture + " authored no tiles to compare");
		require(sectorDifference(byFile, byText).empty(),
			fixture + " read differently by text than by file: "
				+ sectorDifference(byFile, byText));
	}

	void objectFormsAgree(smoke::Context const& context,
		std::string const& fixture)
	{
		auto const byFile = AuthoredObjectTileset::load(context.fixture(fixture));
		auto const byText = AuthoredObjectTileset::loadFromText(
			readFixture(context, fixture));
		require(!byFile.sprites.empty(),
			fixture + " authored no sprites to compare");
		require(objectDifference(byFile, byText).empty(),
			fixture + " read differently by text than by file: "
				+ objectDifference(byFile, byText));
	}

	// The version 2 authored grid, read through the text form, is the set
	// the shipped atlases install.
	void sectorTextFormReadsWhatTheFileFormReads(smoke::Context const& context)
	{
		sectorFormsAgree(context, kSectorV2);
	}

	void objectTextFormReadsWhatTheFileFormReads(smoke::Context const& context)
	{
		objectFormsAgree(context, kObjectV2);
	}

	// Both formats parse through the text form, not just the newer one. The
	// version 1 format is the shape the custom theme sheets are authored
	// in, so a text seam that only worked for version 2 would leave those
	// sheets with nowhere to go.
	void versionOneContentParsesThroughTheTextForm(smoke::Context const& context)
	{
		auto const sector = AuthoredSectorTileset::loadFromText(
			readFixture(context, kSectorV1));
		require(sector.family == SectorTilesetFamily::Old,
			"A version 1 sector tileset read by text is not the Old family");
		require(sector.surfaceNames.size() == 7,
			"A version 1 sector tileset read by text authored "
				+ std::to_string(sector.surfaceNames.size())
				+ " surfaces, expected the draft's seven");
		require(sector.boundaryNames.size() == 4,
			"A version 1 sector tileset read by text authored "
				+ std::to_string(sector.boundaryNames.size())
				+ " boundary strips, expected the draft's four");
		// The v1 tile stands on the sheet's own cell and carries no content
		// of its own - the format authors no grid (#1128).
		require(sector.tiles.count("corridor") > 0
				&& sector.tiles.at("corridor").cell.column == 0
				&& sector.tiles.at("corridor").cell.row == 0,
			"A version 1 sector surface read by text did not land on the "
				"sheet's own cell");

		auto const object = AuthoredObjectTileset::loadFromText(
			readFixture(context, kObjectV1));
		require(!object.declaresRenderSemantics,
			"A version 1 object tileset read by text claimed to declare its "
				"own render semantics");
		require(object.sprites.count("door") > 0
				&& object.sprites.count("lift-car") > 0,
			"A version 1 object tileset read by text lost the tiles its "
				"contract requires");
	}

	// Every refusal the file form raised is the refusal the text form
	// raises, word for word. The fixtures below are written to fail at each
	// of the checks the ticket names, and the two forms are asked for the
	// same words.
	void bothFormsRefuseTheSameWay(smoke::Context const& context)
	{
		struct Case
		{
			std::string tag;
			std::string yaml;
			std::string expected;
		};
		std::vector<Case> const sectorCases{
			{
				"unsupported-version",
				"version: 3\nsize: [64, 64]\n",
				"Unsupported sector tileset version"
			},
			{
				"bad-dimensions",
				"version: 1\nsize: [0, 64]\nsurfaces:\n  corridor: [0, 0, 8, 8]\n",
				"Invalid sector atlas dimensions"
			},
			{
				"region-out-of-bounds",
				"version: 1\nsize: [64, 64]\nsurfaces:\n  corridor: [0, 0, 96, 8]\n",
				"Sector atlas region is out of bounds"
			},
			{
				"missing-surface",
				"version: 1\nsize: [64, 64]\nsurfaces:\n  corridor: [0, 0, 8, 8]\n"
					"  ladder: [8, 0, 8, 8]\n  lift: [16, 0, 8, 8]\n"
					"  shuttle: [24, 0, 8, 8]\n  stairwell: [32, 0, 8, 8]\n"
					"  staircase: [40, 0, 8, 8]\nboundaries:\n  floor: [0, 8, 8, 8]\n"
					"  ceiling: [8, 8, 8, 8]\n  left: [16, 8, 8, 8]\n"
					"  right: [24, 8, 8, 8]\n",
				"Missing sector surface: room"
			},
			{
				"missing-boundary",
				"version: 1\nsize: [64, 64]\nsurfaces:\n  corridor: [0, 0, 8, 8]\n"
					"  room: [8, 0, 8, 8]\n  ladder: [16, 0, 8, 8]\n"
					"  lift: [24, 0, 8, 8]\n  shuttle: [32, 0, 8, 8]\n"
					"  stairwell: [40, 0, 8, 8]\n  staircase: [48, 0, 8, 8]\n"
					"boundaries:\n  ceiling: [0, 8, 8, 8]\n  left: [8, 8, 8, 8]\n"
					"  right: [16, 8, 8, 8]\n",
				"Missing sector boundary: floor"
			},
		};
		for (auto const& testCase : sectorCases) {
			auto const path = writeFixture(context, "sector-" + testCase.tag,
				testCase.yaml);
			auto const byFile = refusal([&] { AuthoredSectorTileset::load(path); });
			auto const byText = refusal([&]
				{ AuthoredSectorTileset::loadFromText(testCase.yaml); });
			require(byFile.find(testCase.expected) != std::string::npos,
				std::string(testCase.tag) + ": the file form refused with '"
					+ byFile + "', expected '" + testCase.expected + "'");
			require(byText == byFile,
				std::string(testCase.tag) + ": the text form refused with '"
					+ byText + "', expected the file form's '" + byFile + "'");
		}

		std::vector<Case> const objectCases{
			{
				"unsupported-version",
				"version: 3\nsize: [64, 64]\ntile_size: [32, 32]\nsprites:\n"
					"  door:\n    cell: [0, 0]\n    content: [0, 0, 32, 32]\n",
				"Unsupported object tileset version"
			},
			{
				"missing-sprite",
				"version: 1\nsize: [64, 64]\ntile_size: [32, 32]\nsprites:\n"
					"  door:\n    cell: [0, 0]\n    content: [0, 0, 32, 32]\n",
				"Missing object sprite:"
			},
		};
		for (auto const& testCase : objectCases) {
			auto const path = writeFixture(context, "object-" + testCase.tag,
				testCase.yaml);
			auto const byFile = refusal([&] { AuthoredObjectTileset::load(path); });
			auto const byText = refusal([&]
				{ AuthoredObjectTileset::loadFromText(testCase.yaml); });
			require(byFile.find(testCase.expected) != std::string::npos,
				std::string(testCase.tag) + ": the file form refused with '"
					+ byFile + "', expected '" + testCase.expected + "'");
			require(byText == byFile,
				std::string(testCase.tag) + ": the text form refused with '"
					+ byText + "', expected the file form's '" + byFile + "'");
		}
	}

	// The one place the two forms are allowed to say different things.
	//
	// A version 2 refusal has always ended by naming the file that was
	// refused, and the file form still does: a check that reads authored
	// content by path gets the diagnostic it always got. The text form has
	// no file, so it says nothing about one - the caller that handed it the
	// text is what knows a name worth printing, which from here is the
	// resource that read it. A placeholder in its place would name nothing
	// and read as though something had.
	void theFileFormNamesItsFileAndTheTextFormNamesNothing(
		smoke::Context const& context)
	{
		std::string const refused = "version: 2\nboundaries: {}\n";
		auto const path = writeFixture(context, "named-refusal", refused);
		auto const byFile = refusal([&] { AuthoredSectorTileset::load(path); });
		auto const byText = refusal([&]
			{ AuthoredSectorTileset::loadFromText(refused); });
		require(!byFile.empty() && !byText.empty(),
			"A version 2 set declaring boundary strips was accepted");
		require(byFile.find("named-refusal.tileset.yaml") != std::string::npos,
			"The file form stopped naming the file it refused: " + byFile);
		require(byText.find("named-refusal") == std::string::npos,
			"The text form named a file it was never given: " + byText);
		// Same complaint, minus the naming clause the file form ends with.
		std::string const naming = " ('named-refusal.tileset.yaml')";
		require(byFile.size() > naming.size()
				&& byFile.compare(byFile.size() - naming.size(), naming.size(),
					naming) == 0
				&& byFile.substr(0, byFile.size() - naming.size()) == byText,
			"The two forms no longer say the same thing about the same "
				"refusal - file: " + byFile + ", text: " + byText);
	}

	// A caller that supplies a name gets it back in the refusal. This is
	// what the resource layer will pass so a bad tileset names the resource
	// that was broken rather than nothing at all.
	void theTextFormNamesTheSourceItIsGiven(smoke::Context const& context)
	{
		std::string const refused = "version: 2\nboundaries: {}\n";
		// The same bytes written out first, so the check can say the named
		// text read named the source it was handed and not some file the
		// bytes happen to sit in next door.
		auto const path = writeFixture(context, "sourced-refusal", refused);
		require(path.filename().string() != "SectorAtlasTiles",
			"The fixture tag collides with the source name under test");
		auto const byText = refusal([&]
		{
			AuthoredSectorTileset::loadFromText(refused, "SectorAtlasTiles");
		});
		require(byText.find("SectorAtlasTiles") != std::string::npos,
			"A named text read did not carry the name into the refusal: "
				+ byText);
		require(byText.find("sourced-refusal") == std::string::npos,
			"A named text read named a file rather than the source it was "
				"given: " + byText);
	}
}

void render_smoke::registerTilesetLoaders(std::vector<smoke::Check>& checks)
{
	checks.push_back({ "tilesetLoaders/sectorTextFormReadsWhatTheFileFormReads",
		isolated<sectorTextFormReadsWhatTheFileFormReads> });
	checks.push_back({ "tilesetLoaders/objectTextFormReadsWhatTheFileFormReads",
		isolated<objectTextFormReadsWhatTheFileFormReads> });
	checks.push_back({ "tilesetLoaders/versionOneContentParsesThroughTheTextForm",
		isolated<versionOneContentParsesThroughTheTextForm> });
	checks.push_back({ "tilesetLoaders/bothFormsRefuseTheSameWay",
		isolated<bothFormsRefuseTheSameWay> });
	checks.push_back({
		"tilesetLoaders/theFileFormNamesItsFileAndTheTextFormNamesNothing",
		isolated<theFileFormNamesItsFileAndTheTextFormNamesNothing> });
	checks.push_back({ "tilesetLoaders/theTextFormNamesTheSourceItIsGiven",
		isolated<theTextFormNamesTheSourceItIsGiven> });
}
