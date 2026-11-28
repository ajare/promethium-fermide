#pragma once

#include <map>
#include <string>

#include "TileArtwork.h"

#include <yaml-cpp/yaml.h>

// The authored tile grid the grid-based atlas formats share (#1014, #1017).
//
// A tile is placed in a cell of the uniform grid the artist laid the sheet
// out on, and its content rectangle is given inside that cell in image
// pixels. The grid is the artist's layout, not the World cell: the renderer
// stretches a resolved region into whatever destination it is drawn into, so
// the grid is never compared with the cell. All that is required is that
// whole authored cells cover the image with no remainder, because a cell
// coordinate that leaves a remainder resolves to nothing (#1006).
//
// What comes back is authored placement and render semantics, never a drawn
// rectangle. The resolution from cell plus content to image pixels happens
// once, at build time, in `scripts/atlas_new.py`, and lands in the atlas's
// `ImageSet` manifest; the install pairs that manifest with the semantics
// read here (#1128). Resolving it a second time here would be a second
// implementation of one rule, in a second language, that only ever got
// thrown away.
//
// `declaresRenderSemantics` is the version 2 clause: the file authors an
// explicit render offset and drawn size per tile. A version 1 grid authors
// neither, and its drawn size is whatever its content rectangle measures
// over the authored grid.
//
// `tileNoun` names the kind in a refusal - "object sprite", "sector
// surface" - so the atlas loaders report in their own vocabulary while
// resolving the grid once.
//
// ## Every position is read, never computed
//
// Every sprite this loads - base or variant - authors its own `cell`, and
// nothing here turns a count into a coordinate (#1127). That is the whole
// point of the shape: repositioning artwork is a routine edit in an art
// pipeline, and a position a program computes is a position that cannot be
// moved without moving the program with it. The loader's job at this seam is
// to *validate* what was authored, not to derive where anything sits.
//
// Nor does it resolve a placement into a drawn rectangle. The cell plus the
// content inside it is the authored form; the pixels a tile draws from are
// the atlas's `ImageSet` manifest's to declare, and it declares them once,
// at build time (#1128).
//
// What a variant does inherit is geometry, by name. A sprite named `X-Vn`
// takes its content rectangle, render offset and drawn size from the sprite
// named `X`, and authors exactly one thing of its own: the cell it stands
// on. Adding a variant is therefore a picture decision and never a
// re-declaration of geometry, and moving one is a one-line edit to that
// sprite's `cell` and nothing else.
//
// Name-based inheritance is a substitute, not a preference: yaml-cpp does
// not implement YAML merge keys, so `<<: *anchor` parses as a literal `<<`
// key rather than as a merge and cannot carry the inheritance. Refusing a
// `-Vn` sprite anything but its cell is what keeps that substitute from
// quietly meaning two things.
enum class AuthoredVariantFamilies
{
    // The variant vocabulary is not part of this map. A sprite carrying the
    // `variants` key is refused, and a `-Vn` name is an ordinary name: with
    // no families spoken for here, nothing makes that shape mean anything,
    // and a legacy custom theme keeps the `door-V1` it may already be
    // carrying.
    Refused,
    // The variant vocabulary is live in this map. A `-Vn` sprite is a
    // variant of the base its name names, and a base may state `variants: N`
    // as how many its family has - a count the loader checks against the
    // authored `-Vn` names rather than a count it expands into anything.
    Declared
};

// The cell one sprite authors lives with the tile itself, as `AuthoredCell`
// from `TileArtwork.h`; this grid keeps an index of those cells by name.
struct AuthoredTileGrid
{
    int width{}, height{};
    int tileWidth{}, tileHeight{};
    // Every tile the sheet holds, base and variant alike, each with the cell
    // its own sprite authored and its picture still measured inside that
    // cell. No drawn rectangle: the atlas's `ImageSet` declares those, and
    // `installAtlasTiles()` is where one gets chosen (#1128).
    AuthoredTileMap tiles;
    // How many variants each base sprite's family has, keyed by that
    // sprite's own name and answered from the authored `-Vn` names rather
    // than from any count. A caller sizes a swatch strip from this instead
    // of from a constant it would have to keep in step with the tileset.
    // Only filled where the map speaks the variant vocabulary; the count is
    // the author's statement, so a caller can tell "declared none" from
    // "never had the option". A `-Vn` tile is not a base and holds no count
    // of its own.
    std::map<std::string, int> variantCounts;
    // The cell each sprite authored, keyed by name - the same placement the
    // tiles carry, indexed for a caller holding two grids off one sheet that
    // has to check them against each other without going through the tile
    // it does not want (#1127).
    std::map<std::string, AuthoredCell> cells;
};

// Where the sprites are read from is a parameter rather than a constant
// because the same grid authors more than one kind of tile in one file. A
// version 2 sector tileset keeps its surfaces under `sprites` and its
// doorframes under `overlays`, and both are cells on the same sheet with
// the same content rule and the same refusals - which is exactly why one
// loader reads them both rather than a second one written beside it
// (#1054).
//
// The key is required here: a defined Null at `spritesKey` is refused as
// "missing", and anything that is neither a Null nor a map is refused as
// the wrong shape. A caller that means the key to be optional - a version
// 2 sector file may leave `overlays` out entirely, or stub it with no
// entries - has to settle that shape question before calling, because the
// grid has no notion of an optional map (#1066).
//
// What this refuses, in every map it reads:
//
//   * a sprite with no `cell`, or a `cell` outside the declared sheet;
//   * two sprites claiming the same cell, which would draw over each other;
//   * a `-Vn` sprite whose base the sheet never authored, or whose base is
//     itself a variant, or which authors geometry of its own instead of
//     inheriting it;
//   * a `variants: N` that the authored `-Vn` names do not match, wherever
//     the map speaks the vocabulary.
AuthoredTileGrid loadAuthoredTileGrid(YAML::Node const& root,
    bool declaresRenderSemantics, std::string const& tileNoun,
    AuthoredVariantFamilies variantFamilies
        = AuthoredVariantFamilies::Refused,
    std::string const& spritesKey = "sprites");
