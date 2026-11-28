#pragma once

#include <map>
#include <string>

#include "DrawTypes.h"

// One tile's artwork as the shared renderer holds it after install (#1014).
//
// Two authorities meet here and neither one derives the other:
//
//   * The pixel region is the runtime contract. It comes from the atlas's
//     Willpower `ImageSet` resource, exactly as ADR 0010 requires.
//   * The two render semantics - the render offset and the drawn size - are
//     authored per tile in the tileset definition that the `ImageSet` names.
//     They are read from there. They are never derived from a tile's name,
//     and the drawn size is never taken from the physical extent of whatever
//     object the tile is drawn for.
//
// What a tile looks like is settled by its pixels and nothing else. No colour
// is multiplied into a tile on the way to the screen: the artwork the sheet
// carries is the artwork that draws, so a picture that needs to be darker,
// lighter or another hue is a different picture rather than the same one
// drawn differently.
//
// That separation is what lets a Walkway keep a deliberately zero-height
// physical shape - it must never obstruct pathing - while its artwork hangs
// below the floor line of the cell it was authored in. CONTEXT.md keeps the
// same line: Support elevation is a physical fact and is explicitly not a
// render offset.
struct SectorTileRegion { int x, y, width, height; };

// The cell one sprite authors, in columns and rows of the authored grid.
// Carried alongside the tile's own rectangle because a caller that has to
// ask whether two maps of one sheet claim the same cell cannot recover the
// cell from a drawn region without dividing by the tile size and hoping
// the content rectangle starts at the cell's edge - which an over-wide
// Pose is free not to do.
struct AuthoredCell
{
    int column{}, row{};
};

struct TileArtwork
{
    SectorTileRegion region{ 0, 0, 0, 0 };
    // Render offset in World units from the tile's anchor: +x right, +y up.
    pf::render::Vec2 offset{ 0.0f, 0.0f };
    // Drawn size in World units. An artwork's visual extent is its own and
    // says nothing about what the tile physically blocks.
    pf::render::Vec2 drawnSize{ 0.0f, 0.0f };
};

using TileArtworkMap = std::map<std::string, TileArtwork>;

// The pixel region one `ImageSet` entry declares. Kept apart from
// TileArtwork so the install seam names both authorities explicitly.
struct AtlasPixelRegion { int x{ 0 }, y{ 0 }, width{ 0 }, height{ 0 }; };
using AtlasPixelRegions = std::map<std::string, AtlasPixelRegion>;

// One tile as its authored tileset declares it: where it stands on the
// artist's grid, what its picture covers inside that cell, and what it
// means to draw it.
//
// There is no drawn rectangle here, and that is the whole point. The
// pixels a tile draws from are declared by the atlas's Willpower
// `ImageSet` resource, and `installAtlasTiles()` below is the only place
// one is ever chosen (#1128). What the tileset owns is the render
// semantics the vendored `ImageSet` schema cannot carry, plus the authored
// layout its loader validates.
//
// `content` stays cell-relative rather than folded into an absolute region
// on the way in because a variant takes its base's content and stands it
// on the variant's *own* cell. Content that had already been anchored to
// the base's cell could not move with the variant, and the cell is the one
// thing a variant authors.
struct AuthoredTile
{
    AuthoredCell cell{};
    // Image pixels, measured from the top-left of `cell`.
    SectorTileRegion content{ 0, 0, 0, 0 };
    // Render offset in World units from the tile's anchor: +x right, +y up.
    pf::render::Vec2 offset{ 0.0f, 0.0f };
    // Drawn size in World units, as the tileset authored it.
    pf::render::Vec2 drawnSize{ 0.0f, 0.0f };
};

using AuthoredTileMap = std::map<std::string, AuthoredTile>;

// The shared core of the atlas install path (#1014): pairs the pixel regions
// an `ImageSet` declares with the render semantics the authored tileset
// declared under the same tile name.
//
// A region that escapes the atlas image is refused, and so is a tile the
// `ImageSet` declares that the tileset never authored - the renderer would
// be left with no declared visual extent for it, which is the drift this
// split exists to prevent.
//
// The authored map is taken for its semantics and nothing else. It carries
// no drawn rectangle to conflict with the `ImageSet`'s, which is what
// makes this the one place a tile's pixels are settled (#1128).
TileArtworkMap installAtlasTiles(AuthoredTileMap const& authored,
    AtlasPixelRegions const& regions, int imageWidth, int imageHeight,
    std::string const& atlasName);
