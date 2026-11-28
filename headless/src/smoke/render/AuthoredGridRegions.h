#pragma once

// The pixels an authored grid implies for one tile.
//
// The tileset loader stopped resolving a cell and its content into a drawn
// rectangle: the atlas's `ImageSet` declares the pixels, and
// `installAtlasTiles()` is the only place one is chosen (#1128). What is
// left to say, in the checks that speak of a tile's artwork in pixels, is
// where that artwork sits on the sheet - which is the same arithmetic
// `scripts/atlas_new.py` performs when it cuts the manifest, written once
// here so no check invents its own.
//
// `content` is measured in image pixels from the top-left of the tile's
// own cell, so the cell's column and row scale by the sheet's tile size
// and the content is added to that. The result is what a generated
// `ImageSet` entry states, and what the install pairs with the tile's
// render semantics.

#include "TileArtwork.h"

namespace authored_grid
{
	inline AtlasPixelRegion region(AuthoredTile const& tile, int tileWidth,
		int tileHeight)
	{
		return { tile.cell.column * tileWidth + tile.content.x,
			tile.cell.row * tileHeight + tile.content.y,
			tile.content.width, tile.content.height };
	}

	// The tile size every version 2 sheet in the bundle is authored on.
	int const kNewTileWidth = 128;
	int const kNewTileHeight = 320;

	// The same, for the version 2 sheets, which all share one tile size.
	inline AtlasPixelRegion newSheetRegion(AuthoredTile const& tile)
	{
		return region(tile, kNewTileWidth, kNewTileHeight);
	}
}
