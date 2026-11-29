#pragma once
#include "AuthoredTileGrid.h"
#include "SectorTileset.h"
#include "TileArtwork.h"
#include <map>
#include <optional>
#include <string>
#include <vector>
// One tile of an object-shaped atlas is the shared artwork type: a pixel
// region plus the render semantics the authored tileset declared for it
// (#1014).
using ObjectSprite = TileArtwork;

// What the authored object tileset loader produces: the sheet's own
// dimensions, every sprite's authored placement and render semantics, and
// no drawn rectangle.
//
// The drawn pixels are the atlas's `ImageSet` resource's to declare, and
// `installAtlasTiles()` is the only place one is chosen (#1128). This is
// the half of the install that reads the authored file; the installed
// `ObjectTileset` below is what the renderer draws. A set that has only
// been loaded has no pixels and draws nothing - which is the point: the
// way to get a drawable object atlas is to install one.
struct AuthoredObjectTileset
{
    int width{}, height{};
    // Every sprite the sheet authors, base and variant alike, with its cell
    // and its content measured inside that cell.
    AuthoredTileMap sprites;
    // How many variants each base sprite declared (#1053). The version 2
    // object format derives a declared family the way the sector format
    // does, and the count is kept beside the sprites rather than counted back
    // off them, so it says what the author stated. A derived `-Vn` sprite is
    // not a base and holds no count of its own; a version 1 set declares no
    // families at all and so holds an empty map.
    std::map<std::string, int> variantCounts;
    // Where each sprite authored itself on the sheet, keyed by name (#1127).
    // Nothing computes these: they are the placement the file states, read
    // straight through, which is what makes moving a tile a data edit.
    std::map<std::string, AuthoredCell> cells;
    // True when the tileset declares its own drawn size and render offset
    // per tile (version 2). A version 1 set derives them from each tile's
    // content rect instead, and so makes no declaration to check (#1022).
    bool declaresRenderSemantics{ false };
    // Parses tileset content that is already in memory. This is the
    // loader; the path-taking form below reads a file and calls it.
    //
    // It takes no source name because its refusals name the tile at fault
    // and never the file it was written in - unlike the sector loader,
    // which carries the file name through its version 2 refusals. Every
    // validation and every message is the one the file form produced.
    static AuthoredObjectTileset loadFromText(std::string const& text);
    // Reads `path` and parses what it holds, delegating to the text form.
    // Kept so every existing caller - including the checks that read
    // authored content independently of the install - is unchanged.
    static AuthoredObjectTileset load(std::filesystem::path const& path);
};

// An installed Objects atlas: the pixel regions the `ImageSet` declares,
// each paired with the render semantics the authored tileset declared under
// the same name. This is what the object renderer draws, and it exists only
// on the far side of an install.
struct ObjectTileset
{
    int width{}, height{};
    std::map<std::string, ObjectSprite> sprites;
    // How many variants each base sprite declared, carried across the
    // install because a paired region says nothing about the base that
    // declared it (#1053).
    std::map<std::string, int> variantCounts;
    bool declaresRenderSemantics{ false };
};

// What the World's object renderer requires of the atlas installed in its
// Objects slot (#1022).
//
// The renderer takes a tile's drawn size and render offset from the tileset
// rather than from a cell-sized quad, so an atlas whose declared values
// disagree with the domain's geometry would place a Door's artwork somewhere
// other than where its collision is. That is a worse failure than no
// artwork at all, so a World's Objects selection is checked rather than
// trusted.
//
// Each expectation is the geometry the renderer draws that tile into. Where
// the domain fixes it, it is composed from core's own constants: the Door
// leaf is the doorway minus its x insets, the Lift car the cell minus the
// car border, the Shuttle cells the car height. Where the renderer draws in
// screen space rather than World units - the Marker icon - or the extent is
// an artwork fact rather than a physical one - the Walkway and Platform lift
// slabs - the expectation is the authored reference extent the shipped set
// declares, which still catches a set that disagrees.
struct ObjectTileExpectation
{
    char const* tileName;
    float drawnWidth;
    float drawnHeight;
    pf::render::Vec2 renderOffset{ 0.0f, 0.0f };
};

// Every tile the object renderer draws from the Objects slot, in the order
// it names them. A tile listed here but absent from the atlas is a refusal.
std::vector<ObjectTileExpectation> const& requiredObjectTiles();

// Empty when `sprites` satisfies the contract for `atlasName`; otherwise a
// multi-line diagnostic naming every tile that is missing, and for each
// mismatch the declared value beside the expected one. The message is
// written to be acted on: it names the tile, the atlas, and what differs.
//
// It reads the installed map: presence is a fact about the pairing, since
// a tile the `ImageSet` never declared was never installed however loudly
// the tileset authored it, while the drawn size and render offset the
// pairing carries come from the tileset unchanged (#1022, #1128).
std::string checkObjectAtlasContract(std::string const& atlasName,
    TileArtworkMap const& sprites);

void setObjectTileset(ObjectTileset tileset, TextureId texture);
void clearObjectTileset();
// Agent artwork is independently selected, even when it shares the image.
void setAgentTileset(ObjectTileset tileset, TextureId texture);
void clearAgentTileset();
// The sprite helpers cross to the command stream on the shared drawing
// types (#997): pf::render::Vec2 for the destination rectangle.
//
// None of them takes a colour. A sprite is drawn as its artwork paints it,
// so a sprite that has to look different is a different sprite.
std::optional<Vec2> agentSpriteSize(char const* name);
bool drawAgentSprite(char const* name, WorldDrawList* list, Vec2 a, Vec2 b);
void setFurnitureTileset(ObjectTileset tileset, TextureId texture);
void clearFurnitureTileset();
std::optional<Vec2> furnitureSpriteSize(char const* name);
bool drawFurnitureSprite(char const* name, WorldDrawList* list, Vec2 a, Vec2 b);
bool hasObjectTileset();
std::optional<Vec2> objectSpriteSize(char const* name);
// The installed render semantics for one object tile: its render offset and
// drawn size in World units. Nullopt when no object atlas is installed or
// the tile is not in it (#1014).
std::optional<TileArtwork> objectTileArtwork(std::string const& name);
// Destination is the object's physical screen bounds, not its padded storage cell.
// Source fractions allow moving door leaves to be cropped without squashing.
bool drawObjectSprite(char const* name, WorldDrawList* list, Vec2 a, Vec2 b,
    Vec2 sourceMin = {0, 0}, Vec2 sourceMax = {1, 1});

// No ImDrawList-taking form: see SectorTileset.h. The headless harness
// records a command vector and replays it (#1000).
