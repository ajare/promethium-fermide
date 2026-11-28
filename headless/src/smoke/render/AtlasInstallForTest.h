#pragma once

#include "AtlasInstall.h"
#include "AuthoredGridRegions.h"
#include "ObjectTileset.h"
#include "SectorTileset.h"
#include "Smoke.h"

#include "yaml-cpp/yaml.h"

#include <map>
#include <string>

namespace test_install
{
	// The only way a test turns a loaded tileset into something that can
	// draw: install it against a manifest, through the same
	// `installAtlasTiles` the application uses (#1128).
	//
	// The manifest here is cut from the set's own authored grid, which is
	// what `scripts/atlas_new.py` cuts the real sheet from. A check that
	// cares which pixels the install chose builds its own manifest instead
	// of using this - see `AtlasInstallPath.cpp` for that case.

	// The tile size the version 1 object sheet is authored on.
	int const kV1TileWidth = 64;
	int const kV1TileHeight = 160;

	inline ObjectTileset fromGrid(AuthoredObjectTileset const& authored,
		int tileWidth, int tileHeight, std::string const& atlasName = "ObjectAtlas")
	{
		AtlasPixelRegions regions;
		for (auto const& [name, tile] : authored.sprites)
			regions.emplace(name,
				authored_grid::region(tile, tileWidth, tileHeight));
		auto tiles = installAtlasTiles(authored.sprites, regions, authored.width,
			authored.height, atlasName);
		ObjectTileset installed;
		installed.width = authored.width;
		installed.height = authored.height;
		installed.sprites = std::move(tiles);
		installed.variantCounts = authored.variantCounts;
		installed.declaresRenderSemantics = authored.declaresRenderSemantics;
		return installed;
	}

	inline ObjectTileset v1Fixture(smoke::Context const& context,
		char const* fixturePath, std::string const& atlasName = "ObjectAtlas")
	{
		return fromGrid(AuthoredObjectTileset::load(context.fixture(fixturePath)),
			kV1TileWidth, kV1TileHeight, atlasName);
	}

	inline ObjectTileset newFixture(smoke::Context const& context,
		char const* fixturePath, std::string const& atlasName = "ObjectAtlas")
	{
		return fromGrid(AuthoredObjectTileset::load(context.fixture(fixturePath)),
			authored_grid::kNewTileWidth, authored_grid::kNewTileHeight,
			atlasName);
	}

	// The pixel regions one `ImageSet` entry of the committed application
	// manifest declares, read from the file rather than restated, so a
	// region asserted against them is the region the game draws from.
	inline std::map<std::string, AtlasPixelRegion> manifestRegions(
		smoke::Context const& context, std::string const& setName)
	{
		auto const manifest = YAML::LoadFile(
			context.fixture("resources/Resources.yaml").string());
		std::map<std::string, AtlasPixelRegion> regions;
		for (auto const& resource : manifest["Resources"]["Resource"])
		{
			if (!resource.IsMap()) continue;
			if (resource["name"].as<std::string>() != setName) continue;
			if (auto const definitions = resource["Definitions"])
				if (auto const definition = definitions["Definition"])
					if (auto const images = definition["Images"])
						for (auto const& image : images["Image"])
							regions.emplace(image["name"].as<std::string>(),
								AtlasPixelRegion{ image["x"].as<int>(),
									image["y"].as<int>(),
									image["width"].as<int>(),
									image["height"].as<int>() });
			return regions;
		}
		throw std::runtime_error(
			"The application manifest registers no " + setName + " resource");
	}

	// Installs an authored sector set against the `ImageSet` the committed
	// manifest declares, routing the names the file authored under
	// `overlays` into their own map the way the application's install
	// routes them (#1054, #1128).
	inline SectorTileset sectorFromManifest(smoke::Context const& context,
		AuthoredSectorTileset const& authored, std::string const& setName)
	{
		SectorTileset installed;
		installed.width = authored.width;
		installed.height = authored.height;
		installed.family = authored.family;
		installed.variantCounts = authored.variantCounts;
		installed.tiles = installAtlasTiles(authored.tiles,
			manifestRegions(context, setName), authored.width, authored.height,
			setName);
		for (auto const& [name, artwork] : installed.tiles)
		{
			if (authored.overlayNames.count(name) > 0)
				installed.overlays.emplace(name, artwork.region);
			else installed.surfaces.emplace(name, artwork.region);
		}
		return installed;
	}

	// The same, against a manifest cut from the set's own authored grid,
	// for the fixture sheets a check writes itself. Those sheets have no
	// committed `ImageSet`, and the committed one would not describe them
	// (#1128).
	inline SectorTileset sectorFromGrid(AuthoredSectorTileset const& authored,
		int tileWidth, int tileHeight, std::string const& atlasName = "SectorAtlas")
	{
		AtlasPixelRegions regions;
		for (auto const& [name, tile] : authored.tiles)
			regions.emplace(name,
				authored_grid::region(tile, tileWidth, tileHeight));
		SectorTileset installed;
		installed.width = authored.width;
		installed.height = authored.height;
		installed.family = authored.family;
		installed.variantCounts = authored.variantCounts;
		installed.tiles = installAtlasTiles(authored.tiles, regions,
			authored.width, authored.height, atlasName);
		for (auto const& [name, artwork] : installed.tiles)
		{
			if (authored.overlayNames.count(name) > 0)
				installed.overlays.emplace(name, artwork.region);
			else installed.surfaces.emplace(name, artwork.region);
		}
		return installed;
	}
}
