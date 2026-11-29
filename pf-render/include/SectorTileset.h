#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include "AuthoredTileGrid.h"
#include "TileArtwork.h"
#include "WorldDrawList.h"

// The tilesets' installed-artwork handle, from the shared drawing vocabulary.
// The renderer never dereferences it: it only separates "an atlas is
// installed" from "nothing is", which is what makes a missing atlas draw
// magenta instead of drawing nothing (#1003).
using pf::render::TextureId;

// The installed Sector sheet, defined on the install side of the renderer
// by `AtlasInstall.h` (#1087). Named here rather than included: every draw
// helper below draws from the sheet its caller hands it, and has no reason
// to know what installed it. A caller that needs the sheet's contents -
// its name, its tileset, the handle behind it - includes `AtlasInstall.h`;
// a caller that only passes the handle along sees this declaration and
// nothing more (#1088).
namespace pf::render
{
	struct InstalledSectorSheet;
}

// Which artwork family a sector tileset belongs to, taken from the file's
// own `version`. The two are the same fact stated twice: the version says
// which format the file is written in, the family says what that format
// promises about every Sector type's surface.
//
// The Old family is the version 1 draft: explicit pixel regions on an
// irregular sheet. It declares `shuttle` and `staircase` regions that
// nothing ever drew, because the Shuttle's rail corridor and the
// Staircase's steps are procedural and both wore the plain Lift and
// Stairwell shafts underneath them.
//
// The New family is the version 2 authored grid, where every
// surface-bearing Sector type wears its own full-cell tile (#1017).
//
// The family is a different question from whether a name is present. The
// old sheet has always carried both of those regions, so a renderer that
// repoints a Sector type on presence alone repaints every World that was
// drawn on the old atlas (#1027).
enum class SectorTilesetFamily
{
    Old,
    New
};

// An installed Sector sheet: the pixel regions the atlas's `ImageSet`
// declares, each paired with the render semantics the authored tileset
// declared under the same name. This is what the draw path draws, and it
// exists only on the far side of an install (#1017, #1128).
//
// The version 1 format's irregular rectangles and the version 2 authored
// grid both arrive here the same way - through the install - so a sheet is
// never half authored and half installed.
struct SectorTileset
{
    int width{}, height{};
    // The family the file's `version` puts it in. A set built by hand - a
    // test fixture, or an install that never reached its authored file -
    // starts in the Old family, which is the family every existing World
    // was drawn in: it borrows rather than reaching for a name it was
    // never told to draw (#1027).
    SectorTilesetFamily family{ SectorTilesetFamily::Old };
    std::map<std::string, SectorTileRegion> surfaces;
    std::map<std::string, SectorTileRegion> boundaries;
    // Tiles this atlas carries that are not Sector surfaces (#1054): the
    // doorframes a Door's cells wear instead of the wall's own tile. They
    // are full-cell tiles of the same sheet and the per-cell surface loop
    // can draw them, but they are deliberately kept out of `surfaces` so
    // `hasSectorTileSurface()` keeps answering the question its name asks.
    // A doorframe is part of a wall's dressing derived from a Door, not a
    // surface a Sector is authored with, and a query that answered yes to
    // both would stop being usable for either.
    std::map<std::string, SectorTileRegion> overlays;
    // How many variants each base surface declared (#1038). The count is the
    // author's own number, carried across the install because a paired
    // region says nothing about the base that stated it. A derived `-Vn`
    // name is not a base and holds no count of its own.
    std::map<std::string, int> variantCounts;
    // Every installed tile with the artwork it was paired into, keyed by the
    // name the application manifest declares for it - a boundary keeps its
    // `boundary-` prefix here, because that is the name the install paired
    // against the `ImageSet` (#1014).
    TileArtworkMap tiles;
    // The variant count declared for one base surface, or 0 when that name
    // declares no family. This is the query a caller asks instead of
    // hardcoding how many variants a Sector type has.
    int variantCount(std::string const& kind) const;
};

// The authored Sector tileset, as the loader read it: the sheet's own
// dimensions, every tile's authored placement and render semantics, and
// which kind each tile is. No drawn rectangles (#1128).
//
// The drawn pixels are the atlas's `ImageSet` resource's to declare, and
// `installAtlasTiles()` is the only place one is chosen. What the loader
// owns is what the vendored `ImageSet` schema cannot carry - the render
// offset, the drawn size, the family, the counts, and which names are
// doorframes - plus the authored-grid refusals.
//
// A set that has only been loaded has no pixels and draws nothing. That is
// deliberate: the way to get a drawable Sector sheet is to install one.
struct AuthoredSectorTileset
{
    int width{}, height{};
    SectorTilesetFamily family{ SectorTilesetFamily::Old };
    // Every tile the sheet authors, base and variant alike, with its cell
    // and its content measured inside that cell.
    //
    // The version 1 sector format authors no grid: its rectangles are
    // stated in sheet pixels from the image's own origin, and they describe
    // a draft sheet the install does not draw from. The loader validates
    // them and stops there, so a v1 tile arrives on the sheet's own cell at
    // (0, 0) with no content - the one cell a format with no grid has -
    // carrying only its name and its render semantics (#1128).
    AuthoredTileMap tiles;
    // How many variants each base surface declared (#1038), as the author
    // stated it rather than as anything downstream could count back.
    std::map<std::string, int> variantCounts;
    // Where each tile authored itself on the sheet, keyed by name (#1127).
    std::map<std::string, AuthoredCell> cells;
    // The names of the tiles that draw as Sector surfaces, and the names of
    // the tiles that draw as boundary strips (#1054). Names rather than
    // regions: which kind a tile is is a fact the authored file holds and
    // the `ImageSet` has no column for, and the pixels are not this file's
    // to say anything about.
    std::set<std::string> surfaceNames;
    std::set<std::string> boundaryNames;
    // The tiles authored under `overlays` rather than `sprites` (#1054):
    // the doorframes, which are tiles of the atlas but not Sector surfaces.
    std::set<std::string> overlayNames;
    // Parses tileset content that is already in memory. This is the loader;
    // the path-taking form below is the wrapper that reads a file and calls
    // it.
    //
    // This is the seam that lets a tileset arrive from somewhere other than
    // a file the loader opens - a resource's text content, a string a
    // check built - without a second parser beside the first. Every
    // validation above is this function's, and every refusal it throws is
    // the refusal the file form threw.
    //
    // `source` is what a refusal names as the content it came from, and
    // the path form passes the file's own name. Text has no file, so it
    // passes nothing and the refusal says what is wrong without naming a
    // file that does not exist; whoever supplied the text owns the name,
    // which is the resource that read it.
    static AuthoredSectorTileset loadFromText(std::string const& text,
        std::string const& source = {});
    // Reads `path` and parses what it holds. Kept as the entry point every
    // existing caller uses, and kept as a read-and-delegate wrapper on
    // purpose: a check that wants to read authored content independently
    // of whatever installs it - so a misparse cannot be agreed with itself
    // from both sides - reads it here.
    static AuthoredSectorTileset load(std::filesystem::path const& path);
};
// Installs `tileset` as the default Sector sheet, under the default atlas
// name, and makes it the sheet the draw path draws (#1087). The nameless
// form of the install: the application's own Sector install names its sheet
// and goes through `AtlasInstaller::installSectorSlot()`, which keys the
// same registry by that name. Use this where a caller is standing in for
// the World's Sector artwork and has no sheet name of its own.
void setSectorTileset(SectorTileset tileset, TextureId texture);
// Drops every installed Sector sheet, drawn one included. This is the
// teardown a check hands the process back with; it is not a way to set one
// sheet aside while another keeps drawing.
void clearSectorTileset();
// Whether the sheet a caller holds carries a surface tile under this
// name. A caller that has a type-specific tile and a borrowed one asks
// this before drawing, so an atlas that predates the specific tile keeps
// drawing the borrowed art instead of the missing-tile magenta (#1017).
//
// The sheet is the one the caller names rather than the one some other code
// last installed, because "does this sheet carry the name" is a question
// that only means something of a sheet the asker is looking at. A draw
// path that asks it of a sheet it is not drawing is how a Sector ends up
// wearing artwork off another sheet entirely, which is what the handle is
// here to make unrepresentable (#1088).
//
// A null handle is no sheet installed, and a sheet installed behind an
// empty handle has no pixels behind it; both answer false, which is the
// caller's cue to fall back rather than to draw magenta.
//
// This answers "is the name there", not "does this family want the tile
// drawn". For a surface the old family declared and never drew - the
// Shuttle's and the Staircase's - it is the wrong question, and the
// caller asks the family below instead (#1027).
bool hasSectorTileSurface(pf::render::InstalledSectorSheet const* sheet,
    std::string const& kind);
// Whether the sheet a caller holds carries a doorframe (overlay) tile
// under this name (#1054).
//
// A separate query rather than a wider one, because the two questions are
// asked for different reasons and neither wants the other's answer. A
// caller deciding whether a Sector type owns its surface asks the surface
// query; a caller deciding whether a framed opening can be drawn asks
// this one. Answering both from one map would make "is this a Sector
// surface" true of a doorframe, and the borrow rule and the swatch strip
// both read that query looking for walls.
bool hasSectorTileOverlay(pf::render::InstalledSectorSheet const* sheet,
    std::string const& name);
// Whether the sheet a caller holds is the New family: a version 2 authored
// set, in which every surface-bearing Sector type wears its own tile.
// False when the handle is null or holds nothing installed, which is the
// safe answer: with no sheet there is no own art to wear.
bool sectorTilesetIsNewFamily(pf::render::InstalledSectorSheet const* sheet);
// How many surface variants the sheet a caller holds declares for one
// Sector type (#1038), which is what an editor sizes a swatch strip from
// rather than assuming a number. 0 when the handle is null or holds
// nothing installed, when the sheet is the version 1 family - which
// declares no families at all - or when the named type declares none.
int sectorSurfaceVariantCount(pf::render::InstalledSectorSheet const* sheet,
    std::string const& kind);
// Which tile one cell of a Sector surface wears (#1039). `column` counts
// World cells from the drawn area's left edge and `level` from its floor
// line, so for a Sector's own area both are Sector-local: column 0 is the
// Sector's leftmost cell and level 0 the cell standing on its floor.
//
// The surface loop asks this for every cell it draws rather than being
// handed one name for the whole area. That is what the seam is for. The
// loop reproduces the floor-anchored crop and the culling the #1037
// contract pins, and a variant is meant to change the picture and nothing
// else - so the question of which tile is asked per cell, where a per-cell
// answer can be added, instead of in the loop, which would then have to
// change again the day a cell got to wear something else.
//
// The answer may also be no tile at all: the empty string means this cell
// draws nothing. That is the one thing a Sector that carries no surface
// tile needs from a loop that owns the anchor, the crop and the culling -
// which is what lets a Facade, whose surface is a flat fill it emitted
// itself, ask for a doorframe on its door cells and nothing anywhere else
// (#1059). It is deliberately not the missing-tile case: a name the atlas
// does not carry is a broken picture and answers in magenta, and an empty
// answer is no picture asked for.
using SectorSurfaceTileResolver = std::function<std::string(
    std::uint32_t column, std::uint32_t level)>;

// Whether any cell of a drawn area survives the per-cell surface loop's
// cull (#1071).
//
// This is the loop's own early-out lifted out so a caller standing in front
// of the loop can ask the same question before it builds anything the
// loop may never be given a cell to use. `renderSector` derives a
// Sector's doorframes before it calls the loop, and that walk is worth
// skipping for a Sector no cell of which will be emitted - a Sector
// scrolled out of view, or a back Sector a recursion reaches through an
// aperture that does not open onto it.
//
// It is deliberately the loop's rule and not a tighter one, and the loop
// calls this rather than keeping its own copy: the whole value of the
// answer is that a caller may skip work only when the loop would not have
// needed it, and two copies of the arithmetic is how that stops being true.
// A true answer is not a promise that a cell is drawn, only that the clip
// leaves something to draw - and nothing is in view when the handle names
// no sheet, because there is then no sheet for a cell to be drawn from
// (#1088).
bool sectorTileSurfaceIsInView(pf::render::InstalledSectorSheet const* sheet,
    WorldDrawList const* drawList, Vec2 minimum, Vec2 maximum,
    float zoom = 1.0f);

// The tileset helpers cross to the command stream on the shared drawing
// types (#997), so a caller hands them pf::render::Vec2.
//
// No draw helper here takes a colour. A tile is drawn as its artwork paints
// it: nothing is multiplied into the pixels on the way to the screen, so
// every difference a picture has to make - a darker variant, a different
// hue - is a different tile rather than the same tile drawn differently.
//
// Draws a Sector's surface as one tile per World cell: the area is cut
// into the cells it covers and every cell is resolved, drawn and cropped on
// its own. `minimum` and `maximum` are the drawn area's screen corners in
// the renderer's orientation, with `maximum.y` the floor line and
// `minimum.y` the ceiling.
//
// Rows stack upward from the floor line and columns rightward from the
// left edge, one cell each. Only the top row is ever shorter than a cell,
// and it is anchored on its own bottom edge and cropped at its top at one
// artwork pixel to one screen pixel - never stretched into the partial
// rect. No cell that lies wholly outside the draw list's clip rectangle is
// emitted, and the clip never moves the anchor or changes which tile a cell
// wears. A cell the clip cuts through is emitted at its full World cell and
// sampling its whole tile, for the scissor to crop: the crop lands on the
// clip, not on the geometry or the sample, which is what keeps the visible
// band at one artwork pixel to one screen pixel. That includes the bottom
// row of a Sector whose floor line sits below the clip's bottom edge - the
// row that is nearly all on screen and was skipped entirely until #1048.
//
// The sheet drawn is the one handed in, and every tile question the loop
// asks - which name a cell wears, whether the sheet carries it - is asked
// of that sheet and of no other (#1088).
//
// Returns false when the handle names no installed sheet, which is the
// caller's cue to fall back to a plain fill. Returns true when the
// surface was drawn, including when a cell resolved to a name the sheet
// does not carry and drew the missing-tile magenta for that cell alone,
// and including when a cell resolved to no tile at all and drew nothing
// (#1059).
bool drawSectorTileSurfacePerCell(pf::render::InstalledSectorSheet const* sheet,
    WorldDrawList* drawList, Vec2 minimum, Vec2 maximum, float zoom,
    SectorSurfaceTileResolver const& resolveTile);

// The same per-cell loop with one name answered for every cell, which is
// what a Sector with no per-cell artwork resolves to (#1039). The sheet
// the name is drawn from is the one the caller holds (#1088).
bool drawSectorTileSurface(pf::render::InstalledSectorSheet const* sheet,
    std::string const& kind, WorldDrawList* drawList, Vec2 minimum,
    Vec2 maximum, float zoom = 1.0f);
// Frames one whole tile into an arbitrary screen rect (#1041).
//
// This is the swatch draw, not the World draw. The surface path above cuts
// its area into World cells, anchors the grid on the area's floor line and
// crops whatever stands above the ceiling, so it needs a cell size, a zoom
// and a floor to be anchored on. A swatch has none of those: it wants the
// whole tile inside the box it was handed, whatever that box's size or
// aspect. One tile in, one image out - no cell grid is walked, so a swatch
// cannot come out as a partial repeat of its own tile, and no zoom or floor
// line has any say in what it shows.
//
// Returns false when the handle names no installed sheet or the named tile
// is not in it. Unlike the per-cell surface path it draws no missing-art
// magenta for such a tile: a swatch is a choice offered to an author, and
// a choice with no artwork behind it should not be offered at all rather
// than drawn in the colour that means broken. A rect with no area emits no
// command and still counts as framed, because the tile was there.
bool drawSectorTilePreview(pf::render::InstalledSectorSheet const* sheet,
    std::string const& kind, WorldDrawList* drawList, Vec2 minimum,
    Vec2 maximum);
// One boundary strip of the sheet the caller holds (#1088). Returns false
// when the handle names no installed sheet, when the sheet carries no
// strip under that name, or when it has no dimensions to divide by.
bool drawSectorTileBoundary(pf::render::InstalledSectorSheet const* sheet,
    char const* kind, WorldDrawList* drawList, Vec2 minimum, Vec2 maximum);

// No ImDrawList-taking form: a check that wants these on a live ImGui draw
// list records a command vector and replays it from the headless harness
// (#1000). Nothing ImGui is named here: the tileset crossing used to carry
// an ImGui texture id, and the shared renderer has no reason to know that
// type exists (#1003).
