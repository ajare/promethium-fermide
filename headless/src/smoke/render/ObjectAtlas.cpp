// The object atlas loader's contract (#1006): the authored tile grid is the
// artist's layout, not the World cell. A fixture laid out on a grid nothing
// like the current cell must load, and its sprite regions must resolve in that
// grid's own units. What still refuses an atlas is what always refused it: a
// sprite that escapes the image, and a grid that leaves a remainder.
//
// Every number below is artwork - the invented fixture's own pixels - except
// where CORE_CELL_WIDTH_PIXELS / CORE_LEVEL_HEIGHT_PIXELS are named to prove
// the fixture really is unlike the World cell.

#include "AtlasInstallForTest.h"
#include "Checks.h"

#include "ObjectTileset.h"
#include "WorldDrawList.h"

#include "core/Defines.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
	void require(bool condition, std::string const& message)
	{
		if (!condition) throw std::runtime_error(message);
	}

	// One authored sprite exactly as objects.tileset.yaml spells it: its cell in
	// the authored grid, and its content rectangle inside that cell.
	struct AuthoredSprite
	{
		char const* name;
		int column, row;
		int x, y, width, height;
	};

	// The invented atlas: 192 x 120 pixels laid out on a 32 x 40 authored grid,
	// so six cells across and three down. Neither the current World cell
	// (64 x 160) nor a scaled copy of it.
	int const kTileWidth = 32, kTileHeight = 40;
	int const kImageWidth = 192, kImageHeight = 120;

	std::vector<AuthoredSprite> completeSet()
	{
		return {
			{"door", 0, 0, 2, 4, 28, 32},
			{"button-enabled", 1, 0, 10, 14, 12, 12},
			{"button-disabled", 2, 0, 10, 14, 12, 12},
			{"window-clear", 3, 0, 2, 8, 28, 24},
			{"window-frosted", 4, 0, 2, 8, 28, 24},
			{"window-tinted", 5, 0, 2, 8, 28, 24},
			{"booth-window-open", 0, 1, 2, 8, 28, 24},
			{"booth-window-closed", 1, 1, 2, 8, 28, 24},
			{"agent", 2, 1, 8, 6, 16, 28},
			{"marker", 3, 1, 10, 10, 12, 12},
			{"platform-lift", 4, 1, 1, 2, 30, 36},
			{"shuttle-car-left", 5, 1, 0, 4, 32, 32},
			{"shuttle-car-middle", 0, 2, 0, 4, 32, 32},
			{"shuttle-car-right", 1, 2, 0, 4, 32, 32},
			{"shuttle-car-connector", 2, 2, 4, 12, 24, 16},
			{"lift-car", 3, 2, 1, 2, 30, 36},
			// Content may start in its own cell and run on into the neighbour,
			// as the bundled atlas does with its wide Lying tile. The loader has
			// never required a content rectangle to stay inside one cell.
			{"human-lying", 4, 2, 0, 14, 40, 26},
		};
	}

	AuthoredObjectTileset loadFixture(smoke::Context const& context, std::string const& tag,
		int imageWidth, int imageHeight, int tileWidth, int tileHeight,
		std::vector<AuthoredSprite> const& sprites)
	{
		std::ostringstream yaml;
		yaml << "version: 1\n"
			<< "image: invented.png\n"
			<< "size: [" << imageWidth << ", " << imageHeight << "]\n"
			<< "tile_size: [" << tileWidth << ", " << tileHeight << "]\n"
			<< "sprites:\n";
		for (auto const& sprite : sprites)
			yaml << "  " << sprite.name << ":\n"
				<< "    cell: [" << sprite.column << ", " << sprite.row << "]\n"
				<< "    content: [" << sprite.x << ", " << sprite.y << ", "
				<< sprite.width << ", " << sprite.height << "]\n";
		auto const path = context.temporaryRoot() / (tag + ".tileset.yaml");
		std::ofstream out(path, std::ios::binary | std::ios::trunc);
		out << yaml.str();
		require(bool(out), "Could not write authored-grid fixture: " + path.string());
		out.close();
		return AuthoredObjectTileset::load(path);
	}

	// Writes a fixture the loader is expected to refuse and hands back its reason.
	std::string refusal(smoke::Context const& context, std::string const& tag,
		int imageWidth, int imageHeight, int tileWidth, int tileHeight,
		std::vector<AuthoredSprite> const& sprites, char const* expectation)
	{
		try
		{
			loadFixture(context, tag, imageWidth, imageHeight, tileWidth, tileHeight, sprites);
		}
		catch (std::exception const& error)
		{
			return error.what();
		}
		throw std::runtime_error(std::string("Atlas was accepted but should not have been: ") + expectation);
	}

	// A version 2 authored sprite: the version 1 fields plus the render
	// offset and the drawn size the format gained (#1014). Every field is
	// spelled as text so a fixture can write `.nan` or leave a field out
	// entirely, which is what the loader is being asked to notice.
	struct V2Sprite
	{
		std::string name;
		int column{}, row{};
		int x{}, y{}, width{}, height{};
		bool hasOffset{ true };
		bool hasDrawnSize{ true };
		std::string offsetX{ "0" }, offsetY{ "0" };
		std::string drawnWidth{ "1" }, drawnHeight{ "1" };
		// The variant family the base declares, as text; empty means the key
		// is absent. Text rather than an int so a fixture can write `two`,
		// `1.5` or `-1` and ask the loader which of them it notices (#1053).
		std::string variants{};
		// A variant authors its cell and nothing else - geometry comes from
		// the base its name names - so a fixture that sets this writes only
		// `cell`, which is the whole of what a `-Vn` sprite owns (#1127).
		bool cellOnly{ false };
	};

	std::string v2Block(V2Sprite const& sprite)
	{
		std::ostringstream out;
		out << "  " << sprite.name << ":\n"
			<< "    cell: [" << sprite.column << ", " << sprite.row << "]\n";
		if (sprite.cellOnly) return out.str();
		out << "    content: [" << sprite.x << ", " << sprite.y << ", "
			<< sprite.width << ", " << sprite.height << "]\n";
		if (!sprite.variants.empty())
			out << "    variants: " << sprite.variants << "\n";
		if (sprite.hasOffset)
			out << "    offset: [" << sprite.offsetX << ", " << sprite.offsetY << "]\n";
		if (sprite.hasDrawnSize)
			out << "    drawn_size: [" << sprite.drawnWidth << ", " << sprite.drawnHeight
				<< "]\n";
		return out.str();
	}

	// The same invented 192 x 120 image on the same 32 x 40 authored grid,
	// written as a version 2 tileset.
	AuthoredObjectTileset loadV2Fixture(smoke::Context const& context, std::string const& tag,
		std::vector<V2Sprite> const& sprites, int imageWidth = kImageWidth,
		int imageHeight = kImageHeight, int tileWidth = kTileWidth,
		int tileHeight = kTileHeight)
	{
		std::ostringstream yaml;
		yaml << "version: 2\n"
			<< "image: invented.png\n"
			<< "size: [" << imageWidth << ", " << imageHeight << "]\n"
			<< "tile_size: [" << tileWidth << ", " << tileHeight << "]\n"
			<< "sprites:\n";
		for (auto const& sprite : sprites) yaml << v2Block(sprite);
		auto const path = context.temporaryRoot() / (tag + ".v2.tileset.yaml");
		std::ofstream out(path, std::ios::binary | std::ios::trunc);
		out << yaml.str();
		require(bool(out), "Could not write version 2 fixture: " + path.string());
		out.close();
		return AuthoredObjectTileset::load(path);
	}

	std::string v2Refusal(smoke::Context const& context, std::string const& tag,
		std::vector<V2Sprite> const& sprites, char const* expectation)
	{
		try
		{
			loadV2Fixture(context, tag, sprites);
		}
		catch (std::exception const& error)
		{
			return error.what();
		}
		throw std::runtime_error(std::string("Version 2 atlas was accepted but should not "
			"have been: ") + expectation);
	}

	V2Sprite slab()
	{
		V2Sprite sprite;
		sprite.name = "slab";
		sprite.column = 0; sprite.row = 0;
		sprite.x = 0; sprite.y = 0; sprite.width = 32; sprite.height = 8;
		sprite.offsetX = "0"; sprite.offsetY = "-0.2";
		sprite.drawnWidth = "1"; sprite.drawnHeight = "0.2";
		return sprite;
	}

	// A variant sprite as the file writes it: a name and a cell, and nothing
	// else. The geometry it draws with comes from its base.
	V2Sprite variantOf(std::string const& baseName, int index, int column, int row)
	{
		V2Sprite sprite;
		sprite.name = baseName + "-V" + std::to_string(index);
		sprite.column = column;
		sprite.row = row;
		sprite.cellOnly = true;
		return sprite;
	}

	// Writes raw fixture YAML and hands back the loader's refusal of it, or
	// empty when the file was accepted. Used where the shape being asked
	// about - a version 1 sprite carrying a version 2 key - is not one the
	// typed fixture builders can write.
	std::string rawRefusal(smoke::Context const& context, std::string const& tag,
		std::string const& yaml)
	{
		auto const path = context.temporaryRoot() / (tag + ".tileset.yaml");
		std::ofstream out(path, std::ios::binary | std::ios::trunc);
		out << yaml;
		out.close();
		require(bool(out), "Could not write the fixture tileset: " + path.string());
		try
		{
			AuthoredObjectTileset::load(path);
		}
		catch (std::exception const& error)
		{
			return error.what();
		}
		return {};
	}

	// The same invented sheet, written as a version 1 tileset: the complete
	// required set, with the key the version 1 format does not take put on
	// the `door` sprite when asked for. Written whole rather than as one
	// bare sprite because the version 1 loader holds its required-tile
	// contract, and the refusal under test has to be the key rather than the
	// shape around it.
	std::string v1SheetWithVariants(bool withVariants)
	{
		std::ostringstream yaml;
		yaml << "version: 1\n"
			<< "image: invented.png\n"
			<< "size: [" << kImageWidth << ", " << kImageHeight << "]\n"
			<< "tile_size: [" << kTileWidth << ", " << kTileHeight << "]\n"
			<< "sprites:\n";
		for (auto const& sprite : completeSet())
		{
			yaml << "  " << sprite.name << ":\n"
				<< "    cell: [" << sprite.column << ", " << sprite.row << "]\n";
			if (withVariants && std::string(sprite.name) == "door")
				yaml << "    variants: 2\n";
			yaml << "    content: [" << sprite.x << ", " << sprite.y << ", "
				<< sprite.width << ", " << sprite.height << "]\n";
		}
		return yaml.str();
	}


	// The same version 1 sheet with one extra sprite wearing a `-Vn` name,
	// in the one cell of the invented grid the complete set leaves empty.
	// Nothing in a version 1 file derives a family - the key is refused -
	// so no name shape is spoken for there, and a legacy custom theme that
	// carries a `door-V1` carries it legitimately (#1069).
	std::string v1SheetWithADerivedShapeName()
	{
		return v1SheetWithVariants(false)
			+ "  door-V1:\n"
			  "    cell: [5, 2]\n"
			  "    content: [0, 0, 32, 40]\n";
	}

	AuthoredSprite& find(std::vector<AuthoredSprite>& sprites, std::string const& name)
	{
		for (auto& sprite : sprites)
			if (name == sprite.name) return sprite;
		throw std::runtime_error("Fixture sprite missing: " + name);
	}

	void authoredGridNeedNotMatchTheCell(smoke::Context const& context)
	{
		// Were the fixture ever re-cut onto the World cell, this check would stop
		// proving anything without failing, so say so out loud.
		require(kTileWidth != CORE_CELL_WIDTH_PIXELS || kTileHeight != CORE_LEVEL_HEIGHT_PIXELS,
			"The authored-grid fixture must not be laid out on the World cell");

		auto const sprites = completeSet();
		auto const tiles = loadFixture(context, "authored-grid", kImageWidth, kImageHeight,
			kTileWidth, kTileHeight, sprites);
		require(tiles.width == kImageWidth && tiles.height == kImageHeight,
			"Atlas image size must be the authored image size");

		// What the loader hands back is the placement as it was authored: the
		// cell the sprite stands on, and its content measured inside that cell
		// in image pixels. Nothing is folded into an absolute rectangle on the
		// way out, and nothing is rescaled by whatever the World cell happens
		// to be (#1128).
		auto const& agentTile = tiles.sprites.at("agent");
		require(agentTile.cell.column == 2 && agentTile.cell.row == 1
				&& agentTile.content.x == 8 && agentTile.content.y == 6
				&& agentTile.content.width == 16
				&& agentTile.content.height == 28,
			"The authored cell and content were not read straight through");
		auto const& liftTile = tiles.sprites.at("platform-lift");
		require(liftTile.cell.column == 4 && liftTile.cell.row == 1
				&& liftTile.content.x == 1 && liftTile.content.y == 2
				&& liftTile.content.width == 30
				&& liftTile.content.height == 36,
			"A second authored cell was not read straight through");
		// Content that starts in its cell and runs into the neighbour is kept as
		// authored, not clipped to the cell.
		auto const& lying = tiles.sprites.at("human-lying");
		require(lying.cell.column == 4 && lying.cell.row == 2
				&& lying.content.x == 0 && lying.content.width == 40
				&& lying.content.height == 26,
			"Content spanning its authored cell was not preserved");
		for (auto const& [name, sprite] : tiles.sprites)
		{
			auto const& c = sprite.content;
			require(c.width > 0 && c.height > 0
				&& sprite.cell.column * kTileWidth + c.width <= kImageWidth
				&& sprite.cell.row * kTileHeight + c.height <= kImageHeight,
				"Authored content escaped the atlas image: " + name);
		}

		// The pixels that reach the sampler are the `ImageSet`'s, divided by
		// the image's own size; the authored grid appears nowhere in the
		// recorded command. This fixture has no committed manifest, so the
		// regions below stand in for one, cut from the same grid
		// `scripts/atlas_new.py` cuts the real sheet from - and the install
		// is the one path the render stack uses (#1128).
		AtlasPixelRegions regions;
		for (auto const& [name, sprite] : tiles.sprites)
			regions.emplace(name, authored_grid::region(sprite, kTileWidth,
				kTileHeight));
		ObjectTileset installed;
		installed.width = tiles.width;
		installed.height = tiles.height;
		installed.sprites = installAtlasTiles(tiles.sprites, regions,
			tiles.width, tiles.height, "ObjectAtlas");
		auto const& agent = installed.sprites.at("agent").region;
		require(agent.x == 2 * kTileWidth + 8 && agent.y == 1 * kTileHeight + 6
				&& agent.width == 16 && agent.height == 28,
			"The installed region is not the region the manifest declared");
		setObjectTileset(installed, static_cast<TextureId>(1));
		WorldDrawList list(WorldDrawList::ClipRectangle{{-1000, -1000}, {1000, 1000}});
		auto const before = list.commands().size();
		require(drawObjectSprite("agent", &list, {0, 0}, {100, 200}),
			"An authored-grid sprite must draw");
		require(list.commands().size() == before + 2,
			"One sprite image must draw one two-triangle quad");
		auto const& triangle = std::get<WorldDrawList::Triangle>(list.commands()[before]);
		require(triangle.texture == WorldDrawList::Texture::ObjectAtlas,
			"Sprite must draw from the object atlas channel");
		auto near = [](float a, float b) { return std::abs(a - b) < 0.0001f; };
		require(near(triangle.texcoords[0].x, (agent.x + 0.5f) / kImageWidth)
			&& near(triangle.texcoords[0].y, (agent.y + 0.5f) / kImageHeight)
			&& near(triangle.texcoords[2].x, (agent.x + agent.width - 0.5f) / kImageWidth)
			&& near(triangle.texcoords[2].y, (agent.y + agent.height - 0.5f) / kImageHeight),
			"Sprite UVs did not come from the authored region over the authored image");
		// The destination is World geometry and the source is artwork: stretching
		// one into the other is the renderer's job, so a destination of any size
		// is legal against this grid.
		require(drawObjectSprite("platform-lift", &list, {0, 0},
			{3 * CORE_CELL_WIDTH_PIXELS, 2 * CORE_LEVEL_HEIGHT_PIXELS}),
			"An authored-grid sprite must stretch into a World-sized destination");
		clearObjectTileset();
	}

	void escapingContentAndRemaindersAreRefused(smoke::Context const& context)
	{
		// Content starting outside its authored cell: still refused, in either axis.
		auto sideways = completeSet();
		find(sideways, "door").x = kTileWidth;
		auto const escaped = refusal(context, "escaped-x", kImageWidth, kImageHeight,
			kTileWidth, kTileHeight, sideways, "content starting outside its authored cell");
		require(escaped.find("cell") != std::string::npos,
			"Escaped content must be refused by the per-sprite bounds check: " + escaped);

		auto downwards = completeSet();
		find(downwards, "marker").y = kTileHeight;
		require(refusal(context, "escaped-y", kImageWidth, kImageHeight,
			kTileWidth, kTileHeight, downwards, "content starting below its authored cell")
			.find("cell") != std::string::npos,
			"Content starting below its authored cell must be refused");

		// Content that clears its cell but runs off the end of the image.
		auto offImage = completeSet();
		auto& car = find(offImage, "lift-car");
		car.column = 5; car.row = 2; car.x = 10;
		require(refusal(context, "off-image", kImageWidth, kImageHeight,
			kTileWidth, kTileHeight, offImage, "content running past the image edge")
			.find("cell") != std::string::npos,
			"Content running past the image edge must be refused");

		// A grid that does not divide the image leaves a cell that resolves to
		// nothing, so it is refused - and the reason states the real requirement
		// instead of naming a magic pixel size.
		auto const uneven = refusal(context, "uneven-grid", kImageWidth - 2, kImageHeight,
			kTileWidth, kTileHeight, completeSet(), "an authored grid leaving a remainder");
		require(uneven.find("authored") != std::string::npos && uneven.find("tile") != std::string::npos,
			"The rejection must state the authored-grid requirement: " + uneven);
		require(!std::any_of(uneven.begin(), uneven.end(),
			[](char c) { return c >= '0' && c <= '9'; }),
			"The rejection must not name a pixel size: " + uneven);
	}

	// A version 2 tileset authors the render semantics the renderer reads:
	// the offset it draws at and the size it draws at, in World units
	// (#1014).
	void versionTwoSemanticsAreReadFromTheFile(smoke::Context const& context)
	{
		auto const tiles = loadV2Fixture(context, "v2-valid", { slab() });
		auto const& sprite = tiles.sprites.at("slab");
		auto near = [](float a, float b) { return std::abs(a - b) < 0.0001f; };
		require(near(sprite.offset.x, 0.0f) && near(sprite.offset.y, -0.2f),
			"The render offset was not read from the file");
		require(near(sprite.drawnSize.x, 1.0f) && near(sprite.drawnSize.y, 0.2f),
			"The drawn size was not read from the file");
		// The placement comes back as authored: the cell it stands on and the
		// pixels measured inside that cell, with no absolute rectangle resolved
		// on the way out (#1128).
		require(sprite.cell.column == 0 && sprite.cell.row == 0
			&& sprite.content.x == 0 && sprite.content.y == 0
			&& sprite.content.width == 32 && sprite.content.height == 8,
			"The authored cell and content stopped coming through");
	}

	// A tile with no render offset is refused. A default of zero would be a
	// claim no author made, and it is exactly the claim that would put a
	// Walkway back on the floor line.
	void missingRenderOffsetIsRefused(smoke::Context const& context)
	{
		auto missing = slab();
		missing.hasOffset = false;
		auto const reason = v2Refusal(context, "v2-no-offset", { missing },
			"a tile with no render offset");
		require(reason.find("offset") != std::string::npos,
			"The refusal must name the missing render offset: " + reason);
	}

	// A non-finite offset is refused rather than carried into a destination
	// rectangle, where it would silently become nothing or everything.
	void nonFiniteRenderOffsetIsRefused(smoke::Context const& context)
	{
		for (auto const* value : { ".nan", ".inf", "-.inf" })
		{
			auto nonFinite = slab();
			nonFinite.offsetY = value;
			auto const reason = v2Refusal(context, std::string("v2-offset-") + value,
				{ nonFinite }, "a non-finite render offset");
			require(reason.find("finite") != std::string::npos,
				std::string("A non-finite render offset must be refused as non-finite (")
				+ value + "): " + reason);
		}
		auto sideways = slab();
		sideways.offsetX = ".nan";
		require(v2Refusal(context, "v2-offset-x-nan", { sideways },
			"a non-finite x render offset").find("finite") != std::string::npos,
			"A non-finite x render offset must be refused too");
	}

	// A drawn size that cannot be expressed inside the atlas image is
	// refused: one World unit of authored art is one authored tile, so a
	// drawn size wider or taller than the whole image could never be drawn
	// from it.
	void drawnSizeThatDoesNotFitTheImageIsRefused(smoke::Context const& context)
	{
		// 8 World units across a 32px tile is 256px in a 192px image.
		auto tooWide = slab();
		tooWide.drawnWidth = "8";
		auto const wide = v2Refusal(context, "v2-drawn-too-wide", { tooWide },
			"a drawn size wider than the atlas image");
		require(wide.find("drawn size") != std::string::npos
			&& wide.find("fit") != std::string::npos,
			"The refusal must state that the drawn size does not fit: " + wide);

		// 4 World units down a 40px tile is 160px in a 120px image.
		auto tooTall = slab();
		tooTall.drawnHeight = "4";
		require(v2Refusal(context, "v2-drawn-too-tall", { tooTall },
			"a drawn size taller than the atlas image")
			.find("drawn size") != std::string::npos,
			"A drawn size taller than the image must be refused");

		// A drawn size of zero or less is refused as not positive.
		auto zero = slab();
		zero.drawnWidth = "0";
		require(v2Refusal(context, "v2-drawn-zero", { zero },
			"a zero drawn size").find("positive") != std::string::npos,
			"A zero drawn size must be refused as not positive");

		auto negative = slab();
		negative.drawnHeight = "-1";
		require(v2Refusal(context, "v2-drawn-negative", { negative },
			"a negative drawn size").find("positive") != std::string::npos,
			"A negative drawn size must be refused as not positive");

		auto nonFinite = slab();
		nonFinite.drawnWidth = ".nan";
		require(v2Refusal(context, "v2-drawn-nan", { nonFinite },
			"a non-finite drawn size").find("finite") != std::string::npos,
			"A non-finite drawn size must be refused as non-finite");

		// A missing drawn size is refused as loudly as a missing offset.
		auto absent = slab();
		absent.hasDrawnSize = false;
		require(v2Refusal(context, "v2-no-drawn-size", { absent },
			"a tile with no drawn size").find("drawn_size") != std::string::npos,
			"The refusal must name the missing drawn size");
	}

	// ------------------------------------------------------------------
	// Variant families (#1053): a base sprite states a count and the family
	// descends beneath it in the base's own column.
	// ------------------------------------------------------------------

	// The invented sheet is 192 x 120 on a 32 x 40 grid: six columns, three
	// rows. A family has to live inside that, so the deepest a base can sit
	// and still claim a variant below itself is row 1.
	int const kSheetRows = kImageHeight / kTileHeight;

	// A variant authors its cell and nothing else. Everything it draws with -
	// the content it cuts, the offset it draws at, the size it draws at,
	// whether it takes a tint - comes from the base its own name names,
	// because adding a variant is a picture decision and never a
	// re-declaration of geometry. The cell is the variant's own, and can be
	// anywhere on the sheet: nothing about where it sits is computed (#1127).
	void variantFamiliesAreReadFromTheirAuthoredCells(smoke::Context const& context)
	{
		using smoke::require;
		auto base = slab();
		base.column = 1;
		base.variants = "2";
		// Placed away from each other and away from any lane a derivation
		// would have chosen, so the test cannot pass by coincidence with a
		// rule that no longer exists.
		auto const tiles = loadV2Fixture(context, "v2-variants", {
			base, variantOf("slab", 1, 4, 2), variantOf("slab", 2, 0, 1) });
		require(tiles.sprites.size() == 3,
			"A base declaring two variants did not load three sprites: "
				+ std::to_string(tiles.sprites.size()));
		auto const& parent = tiles.sprites.at("slab");
		int const placed[][2] = { { 4, 2 }, { 0, 1 } };
		for (int step = 1; step <= 2; ++step)
		{
			auto const variant = "slab-V" + std::to_string(step);
			require(tiles.sprites.count(variant), variant + " was not loaded");
			auto const& loaded = tiles.sprites.at(variant);
			require(loaded.cell.column == placed[step - 1][0]
					&& loaded.cell.row == placed[step - 1][1],
				variant + " was not read at the cell it authored");
			require(loaded.content.width == parent.content.width
					&& loaded.content.height == parent.content.height,
				variant + " cuts different content than its base cuts");
			require(loaded.offset.x == parent.offset.x
					&& loaded.offset.y == parent.offset.y
					&& loaded.drawnSize.x == parent.drawnSize.x
					&& loaded.drawnSize.y == parent.drawnSize.y,
				variant + " did not inherit its base's render semantics");
		}
		// The count the author stated is kept with the base that stated it,
		// so a caller can size a strip of leaves from the tileset rather
		// than from a constant it would have to keep in step.
		require(tiles.variantCounts.size() == 1
				&& tiles.variantCounts.at("slab") == 2,
			"The declared count was not kept with the base that declared it");
		// A variant is not the base of a family, so it holds no count of
		// its own; answering 2 there would invite a family under a family.
		require(!tiles.variantCounts.count("slab-V1"),
			"A variant reported a family of its own");
		// The authored placement is readable back out of the grid, which is
		// what makes a moved tile a moved tile with nothing to recompute.
		require(tiles.cells.at("slab-V1").column == 4
				&& tiles.cells.at("slab-V1").row == 2,
			"The authored cell was not readable back out of the grid");
	}

	// A base may declare no family at all, and a family of zero is the same
	// as none: the sheet holds the base and nothing descends from it.
	void aBaseWithNoDeclaredFamilyStandsAlone(smoke::Context const& context)
	{
		using smoke::require;
		auto const plain = loadV2Fixture(context, "v2-no-variants", { slab() });
		require(plain.sprites.size() == 1 && plain.variantCounts.empty(),
			"A base with no `variants` key gained a family");
		auto zero = slab();
		zero.variants = "0";
		auto const none = loadV2Fixture(context, "v2-zero-variants", { zero });
		require(none.sprites.size() == 1,
			"A base declaring zero variants loaded a tile anyway");
		require(none.variantCounts.count("slab")
				&& none.variantCounts.at("slab") == 0,
			"A declared count of zero was not recorded as the statement it is");
	}

	// A variant that re-declares its base's geometry is refused rather than
	// silently overridden, because the disagreement says the author meant
	// something the file does not carry. And a `-Vn` whose base is absent
	// inherits from nothing, so it is refused too - the name promises an
	// inheritance the sheet does not supply (#1127).
	void aVariantThatRepeatsItsBaseGeometryIsRefused(
		smoke::Context const& context)
	{
		using smoke::require;
		auto base = slab();
		base.variants = "1";
		auto repeat = slab();
		repeat.name = "slab-V1";
		repeat.column = 2;
		auto const reason = v2Refusal(context, "v2-variant-repeats-geometry",
			{ base, repeat }, "a variant re-declaring its base's geometry");
		require(reason.find("slab-V1") != std::string::npos
				&& reason.find("does not own") != std::string::npos,
			"A variant re-declaring its base's geometry was accepted: " + reason);
		auto orphan = variantOf("slab", 1, 2, 2);
		require(v2Refusal(context, "v2-orphan-variant", { orphan },
				"a `-Vn` sprite with no base authored")
				.find("does not author") != std::string::npos,
			"A `-Vn` sprite whose base is absent was accepted");
	}

	// A family is one level deep. `slab-V1-V1` would inherit from a sprite
	// that is itself an echo, and an echo of an echo is how a sheet ends up
	// with tiles nobody drew.
	void aVariantOfAVariantIsRefused(smoke::Context const& context)
	{
		using smoke::require;
		auto base = slab();
		base.variants = "1";
		auto nested = variantOf("slab-V1", 1, 2, 2);
		auto const reason = v2Refusal(context, "v2-nested-family",
			{ base, variantOf("slab", 1, 1, 1), nested },
			"a variant of a variant");
		require(reason.find("one level deep") != std::string::npos,
			"A variant of a variant was accepted: " + reason);
	}

	// The count is the whole of the author's statement about a family, so
	// it has to say a whole number. A word, a fraction or a boolean is not
	// that, and rounding one into a family - or dropping one - is the loader
	// inventing what the file did not say.
	void aVariantCountThatIsNotAWholeNumberIsRefused(
		smoke::Context const& context)
	{
		using smoke::require;
		for (auto const* value : { "two", "1.5", "true", "[1]" })
		{
			auto base = slab();
			base.variants = value;
			auto const reason = v2Refusal(context,
				std::string("v2-variants-not-whole-") + value,
				{ base }, "a non-integer `variants` count");
			require(reason.find("whole number") != std::string::npos,
				std::string("A non-integer `variants` count (") + value
					+ ") was not refused as one: " + reason);
		}
	}

	// A negative count describes a family climbing above its base, which is
	// not what the column means and not what any cell was laid out for.
	void aNegativeVariantCountIsRefused(smoke::Context const& context)
	{
		using smoke::require;
		auto base = slab();
		base.variants = "-1";
		auto const reason = v2Refusal(context, "v2-variants-negative", { base },
			"a negative `variants` count");
		require(reason.find("negative") != std::string::npos,
			"A negative `variants` count was not refused as one: " + reason);
	}

	// A cell outside the declared sheet resolves to nothing, and a sheet
	// that quietly stops short of what was authored is the silent failure a
	// refusal is here to avoid. The refusal names the cell and the sheet's
	// extent, because "it does not fit" without both numbers is not
	// something an author can act on.
	void aCellOutsideTheDeclaredSheetIsRefused(smoke::Context const& context)
	{
		using smoke::require;
		auto off = slab();
		off.row = kSheetRows;
		auto const reason = v2Refusal(context, "v2-cell-past-the-sheet", { off },
			"a sprite placed past the last declared row");
		require(reason.find("outside the declared sheet") != std::string::npos,
			"A sprite placed past the last declared row was accepted: " + reason);
		require(reason.find(std::to_string(kImageWidth / kTileWidth) + " x "
					+ std::to_string(kSheetRows))
				!= std::string::npos,
			"The refusal must name the sheet's extent in cells: " + reason);
		auto const lastRow = kSheetRows - 1;
		auto last = slab();
		last.row = lastRow;
		require(loadV2Fixture(context, "v2-cell-last-row", { last })
				.sprites.size() == 1,
			"A sprite on the sheet's last row was not accepted");
	}

	// Two sprites reaching for one cell draw over each other, and which of
	// them wins comes down to draw order rather than to the artwork.
	void twoSpritesClaimingOneCellAreRefused(smoke::Context const& context)
	{
		using smoke::require;
		auto first = slab();
		auto second = slab();
		second.name = "plinth";
		auto const reason = v2Refusal(context, "v2-two-sprites-one-cell",
			{ first, second }, "two sprites claiming one cell");
		require(reason.find("plinth") != std::string::npos
				&& reason.find("already occupies") != std::string::npos,
			"Two sprites claiming one cell were accepted: " + reason);
	}

	// The version 1 object format takes no family. It authors no render
	// semantics at all - a v1 tile's drawn size is whatever its content
	// rectangle measures over the grid - so a family beneath such a base is
	// a family nobody sized, and the refusal says so rather than accepting
	// a key the format cannot describe (#1053).
	void theVersionOneObjectFormatRefusesVariantFamilies(
		smoke::Context const& context)
	{
		using smoke::require;
		auto const reason = rawRefusal(context, "v1-variants",
			v1SheetWithVariants(true));
		require(!reason.empty(),
			"A version 1 object sprite declaring a variant family was accepted");
		require(reason.find("door") != std::string::npos
				&& reason.find("does not speak") != std::string::npos,
			"The refusal must name the sprite and say the format does not speak "
			"the vocabulary: " + reason);
		// The same version 1 file without the key still loads, so the refusal
		// is the key and not the shape around it.
		auto const without = rawRefusal(context, "v1-no-variants",
			v1SheetWithVariants(false));
		require(without.empty(),
			"The version 1 fixture stopped loading once the `variants` key was "
			"taken out of it: " + without);
	}

	// The version 1 object format speaks no variant vocabulary, so the
	// `-Vn` shape means nothing in it and is not reserved. Nothing derives
	// those names, so nothing can collide with them: a legacy custom theme
	// is free to call a tile `door-V1` and have it be just a tile (#1069,
	// #1127).
	void theVersionOneObjectFormatReservesNoVariantNames(
		smoke::Context const& context)
	{
		using smoke::require;
		auto const reason = rawRefusal(context, "v1-derived-shape-name",
			v1SheetWithADerivedShapeName());
		require(reason.empty(),
			"A version 1 object sprite wearing a `-Vn` name was refused, though "
			"the version 1 format speaks no variant vocabulary and reserves no "
			"name shape: " + reason);
	}
}

void render_smoke::registerObjectAtlas(std::vector<smoke::Check>& checks)
{
	checks.push_back({ "objectAtlas/authoredGridNeedNotMatchTheCell",
		isolated<authoredGridNeedNotMatchTheCell> });
	checks.push_back({ "objectAtlas/escapingContentAndRemaindersAreRefused",
		isolated<escapingContentAndRemaindersAreRefused> });
	checks.push_back({ "objectAtlas/versionTwoSemanticsAreReadFromTheFile",
		isolated<versionTwoSemanticsAreReadFromTheFile> });
	checks.push_back({ "objectAtlas/missingRenderOffsetIsRefused",
		isolated<missingRenderOffsetIsRefused> });
	checks.push_back({ "objectAtlas/nonFiniteRenderOffsetIsRefused",
		isolated<nonFiniteRenderOffsetIsRefused> });
	checks.push_back({ "objectAtlas/drawnSizeThatDoesNotFitTheImageIsRefused",
		isolated<drawnSizeThatDoesNotFitTheImageIsRefused> });
	checks.push_back({ "objectAtlas/variantFamiliesAreReadFromTheirAuthoredCells",
		isolated<variantFamiliesAreReadFromTheirAuthoredCells> });
	checks.push_back({ "objectAtlas/aBaseWithNoDeclaredFamilyStandsAlone",
		isolated<aBaseWithNoDeclaredFamilyStandsAlone> });
	checks.push_back({ "objectAtlas/aVariantThatRepeatsItsBaseGeometryIsRefused",
		isolated<aVariantThatRepeatsItsBaseGeometryIsRefused> });
	checks.push_back({ "objectAtlas/aVariantOfAVariantIsRefused",
		isolated<aVariantOfAVariantIsRefused> });
	checks.push_back({ "objectAtlas/aVariantCountThatIsNotAWholeNumberIsRefused",
		isolated<aVariantCountThatIsNotAWholeNumberIsRefused> });
	checks.push_back({ "objectAtlas/aNegativeVariantCountIsRefused",
		isolated<aNegativeVariantCountIsRefused> });
	checks.push_back({ "objectAtlas/aCellOutsideTheDeclaredSheetIsRefused",
		isolated<aCellOutsideTheDeclaredSheetIsRefused> });
	checks.push_back({ "objectAtlas/twoSpritesClaimingOneCellAreRefused",
		isolated<twoSpritesClaimingOneCellAreRefused> });
	checks.push_back({ "objectAtlas/theVersionOneObjectFormatRefusesVariantFamilies",
		isolated<theVersionOneObjectFormatRefusesVariantFamilies> });
	checks.push_back({ "objectAtlas/theVersionOneObjectFormatReservesNoVariantNames",
		isolated<theVersionOneObjectFormatReservesNoVariantNames> });
}
