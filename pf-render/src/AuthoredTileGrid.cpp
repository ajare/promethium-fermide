#include "AuthoredTileGrid.h"

#include <cctype>
#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
// Reads one required pair of World-unit numbers out of a tileset node. A
// field the file never wrote, or one that is not a finite number, is a
// refusal rather than a default: an offset that quietly became zero would
// put artwork where no author said it goes.
pf::render::Vec2 requirePair(YAML::Node const& node, std::string const& tile,
    std::string const& tileNoun, char const* field)
{
    auto const value = node[field];
    if (!value.IsSequence() || value.size() != 2)
        throw std::runtime_error(tileNoun + " '" + tile + "' is missing its "
            + std::string(field) + " pair");
    double first{}, second{};
    try { first = value[0].as<double>(); second = value[1].as<double>(); }
    catch (YAML::Exception const&)
    {
        throw std::runtime_error(tileNoun + " '" + tile + "' " + field
            + " must be two numbers");
    }
    if (!std::isfinite(first) || !std::isfinite(second))
        throw std::runtime_error(tileNoun + " '" + tile + "' " + field
            + " must be finite");
    return { static_cast<float>(first), static_cast<float>(second) };
}

// The base a `-Vn` name inherits from: everything before the `-V`, when the
// name has that shape at all. `-V` followed by digits and nothing else is
// the whole of the shape; a name that merely resembles it - `door-V1x`,
// `door-V` - is nobody's variant and is read as the ordinary sprite it is.
//
// The base is read off the name rather than declared by a key because the
// inheritance is a fact about the family, and the name is the one place the
// author and the reader already agree on which sprite belongs to which
// (#1127).
std::optional<std::string> variantBaseOf(std::string const& name)
{
    auto const mark = name.rfind("-V");
    if (mark == std::string::npos || mark + 2 >= name.size()) return std::nullopt;
    for (auto it = name.begin() + mark + 2; it != name.end(); ++it)
        if (!std::isdigit(static_cast<unsigned char>(*it))) return std::nullopt;
    return name.substr(0, mark);
}

// One sprite read off the authored map, held with its geometry still
// relative to its own cell.
//
// The content rectangle stays relative rather than being folded into an
// absolute region on the way out because a variant takes its base's content
// and stands it on the variant's *own* cell. Content that had already been
// anchored to the base's cell could not move with the variant, and the cell
// is the one thing a variant authors. Nothing downstream un-relativises it
// either: the drawn rectangle is the `ImageSet` manifest's, resolved at
// build time and never recomputed here (#1128).
struct AuthoredSprite
{
    std::string name;
    int column{}, row{};
    YAML::Node node;
    // The base this sprite names with a `-Vn` suffix, when the map speaks the
    // variant vocabulary and the name carries that shape.
    std::optional<std::string> base{};
    // The `variants: N` the author wrote, when they wrote one.
    std::optional<int> declaredCount{};
    SectorTileRegion content{};
    pf::render::Vec2 offset{ 0.0f, 0.0f };
    pf::render::Vec2 drawnSize{ 0.0f, 0.0f };
};

// Reads the `variants` key one base sprite states. Since #1127 that key is
// a count and nothing more: it names no cells and no direction, and the
// family it describes is read off the authored `-Vn` names rather than
// expanded from it. All this establishes is that the key was allowed here,
// that it says a whole number, and that it agrees with the names the sheet
// actually carries - which is the half of the #1038 guarantee that survives
// positions being authored freely: an author who says three and draws two is
// told, rather than shipping a swatch strip with a hole in it.
int readDeclaredCount(YAML::Node const& sprite, std::string const& name,
    std::string const& tileNoun, AuthoredVariantFamilies variantFamilies)
{
    auto const declared = sprite["variants"];
    if (variantFamilies == AuthoredVariantFamilies::Refused)
        throw std::runtime_error(tileNoun + " '" + name + "' declares `variants`, "
            "which this format does not speak; the key belongs on a base "
            "sprite of a format that has variant families");
    int count{};
    try { count = declared.as<int>(); }
    catch (YAML::Exception const&)
    {
        throw std::runtime_error(tileNoun + " '" + name + "' variants must be a "
            "whole number");
    }
    if (count < 0)
        throw std::runtime_error(tileNoun + " '" + name + "' variants must not be "
            "negative");
    return count;
}

// A `-Vn` sprite authors its cell and nothing else. Every other key it
// writes is a re-declaration of the geometry it inherits from its base,
// which is exactly the thing inheritance exists to prevent: a variant that
// authors its own `drawn_size` draws at a size its base never had, and the
// two stop being pictures of one thing. Refusing the key is louder than
// ignoring it, and ignoring it is what an author would not notice.
void refuseRedeclaredGeometry(YAML::Node const& sprite, std::string const& name,
    std::string const& base, std::string const& tileNoun)
{
    for (auto const& field : sprite) {
        auto const key = field.first.as<std::string>();
        if (key == "cell") continue;
        throw std::runtime_error(tileNoun + " '" + name + "' authors `" + key
            + "`, which a variant does not own: a `-Vn` sprite inherits its "
            "content, render offset and drawn size from the base its name "
            "names ('" + base + "') and authors only its `cell`");
    }
}
} // namespace

AuthoredTileGrid loadAuthoredTileGrid(YAML::Node const& root,
    bool declaresRenderSemantics, std::string const& tileNoun,
    AuthoredVariantFamilies variantFamilies, std::string const& spritesKey)
{
    AuthoredTileGrid grid;
    grid.width = root["size"][0].as<int>();
    grid.height = root["size"][1].as<int>();
    grid.tileWidth = root["tile_size"][0].as<int>();
    grid.tileHeight = root["tile_size"][1].as<int>();
    int const tw = grid.tileWidth, th = grid.tileHeight;
    // The authored tile grid is how the artist laid the image out; the World
    // cell is how large a World unit is on screen. They are not the same fact,
    // and the renderer stretches a resolved region into whatever destination it
    // is drawn into, so the grid is never compared with the cell. All that is
    // required is that whole authored cells cover the image with no remainder,
    // because a cell coordinate that leaves a remainder resolves to nothing
    // (#1006).
    if (tw <= 0 || th <= 0 || grid.width <= 0 || grid.height <= 0 ||
        grid.width % tw || grid.height % th)
        throw std::runtime_error("An authored tile grid must cover the atlas "
            "image with no remainder");
    auto const sprites = root[spritesKey];
    // Two different files both fail this test, and saying "Missing" about
    // the one where the author wrote the key is the wrong diagnosis. A key
    // the file never wrote hands back a zombie node that throws on any type
    // query, so presence is settled before the type is asked; both it and a
    // key written with no body - a defined Null - are the file declaring no
    // tiles of this kind, which is what `Missing` says. A scalar or a
    // sequence was written as a thing the grid cannot read, and is refused
    // as that (#1066).
    if (!sprites || sprites.IsNull())
        throw std::runtime_error("Missing " + tileNoun + " definitions");
    if (!sprites.IsMap())
        throw std::runtime_error("`" + spritesKey + "` is not a map of "
            + tileNoun + " definitions");
    int const rows = grid.height / th;
    int const columns = grid.width / tw;

    // The content bounds, asked of whichever cell a sprite stands on. A
    // rectangle may overhang into a neighbouring cell - an over-wide Pose
    // does exactly that - but only as far as the image allows, and never
    // vertically, because a cell that overhangs its own row lands on the row
    // below's artwork. Asked per sprite rather than once per base because a
    // variant stands somewhere else and inherits a different amount of room.
    auto const requireContentFits = [&](std::string const& name, int column,
        SectorTileRegion const& r)
    {
        if (r.x < 0 || r.x >= tw || r.y < 0 || r.width <= 0 || r.height <= 0
            || r.height > th || r.width > grid.width
            || column * tw + r.x > grid.width - r.width || r.y > th - r.height)
            throw std::runtime_error(tileNoun + " '" + name
                + "' is outside its cell");
    };

    // Every sprite is read in one pass and placed in a second, because a
    // variant may be authored above its base and still has to inherit from
    // it. Reading geometry in map order would make a variant's picture depend
    // on whether its base had been seen yet, which is the same class of bug
    // the derivation this replaced had to be ordered around - and the fix is
    // the same: read everything, then resolve.
    std::vector<AuthoredSprite> authored;
    // The cell each sprite claims, so a second sprite reaching for an
    // already-claimed cell is refused rather than painted over the first.
    // Two tiles in one cell draw on top of one another and which of them wins
    // is a fact about draw order and nothing about the artwork.
    std::map<std::pair<int, int>, std::string> claimed;

    for (auto const& item : sprites) {
        auto const v = item.second;
        auto const name = item.first.as<std::string>();
        if (!v["cell"].IsSequence() || v["cell"].size() != 2)
            throw std::runtime_error("Invalid " + tileNoun + " rectangle: '"
                + name + "' authors no `cell` pair");
        int const column = v["cell"][0].as<int>(), row = v["cell"][1].as<int>();
        // A cell outside the declared sheet resolves to nothing, and a sheet
        // that quietly stops short of what was authored is the silent failure
        // a refusal is here to avoid.
        if (column < 0 || row < 0 || column >= columns || row >= rows)
            throw std::runtime_error(tileNoun + " '" + name + "' is placed at cell "
                + std::to_string(column) + ", " + std::to_string(row)
                + ", outside the declared sheet of " + std::to_string(columns)
                + " x " + std::to_string(rows) + " cells");
        // Two sprites claiming one cell draw over each other, and which of
        // them wins is a fact about draw order and nothing about the
        // artwork. The refusal is part of the variant vocabulary rather
        // than a rule every map gets: the version 1 object format shares
        // cells on purpose - its role-name aliases point at the same slot
        // as the tile they alias, and a sheet that refused the sharing
        // could not alias anything (#1029). Where the map speaks the
        // vocabulary, every cell is a tile's own (#1127).
        if (variantFamilies == AuthoredVariantFamilies::Declared) {
            if (auto const clash = claimed.find(std::make_pair(column, row));
                clash != claimed.end())
                throw std::runtime_error(tileNoun + " '" + name
                    + "' is placed at cell " + std::to_string(column) + ", "
                    + std::to_string(row) + ", which '" + clash->second
                    + "' already occupies; two tiles in one cell draw over "
                      "each other");
            claimed.emplace(std::make_pair(column, row), name);
        }
        grid.cells.emplace(name, AuthoredCell{ column, row });

        AuthoredSprite sprite;
        sprite.name = name;
        sprite.column = column;
        sprite.row = row;
        sprite.node = v;
        // The variant vocabulary is the whole of what makes a `-Vn` name a
        // variant. Where the map speaks none - the version 1 object format,
        // the sector overlays - the shape means nothing and the name is the
        // ordinary sprite name it always was, so a legacy custom theme keeps
        // a `door-V1` it may already be carrying (#1069).
        if (variantFamilies == AuthoredVariantFamilies::Declared)
            sprite.base = variantBaseOf(name);
        if (auto const declared = v["variants"]; declared.IsDefined()
            && !sprite.base)
            sprite.declaredCount = readDeclaredCount(v, name, tileNoun,
                variantFamilies);
        authored.push_back(std::move(sprite));
    }

    std::map<std::string, AuthoredSprite const*> byName;
    for (auto const& sprite : authored) byName.emplace(sprite.name, &sprite);

    // Pass two: geometry. Bases only, because every variant reads from one.
    for (auto& sprite : authored) {
        if (sprite.base) continue;
        auto const& v = sprite.node;
        if (!v["content"].IsSequence() || v["content"].size() != 4)
            throw std::runtime_error("Invalid " + tileNoun + " rectangle: '"
                + sprite.name + "' authors no `content` rectangle");
        auto const c = v["content"];
        SectorTileRegion const r{ c[0].as<int>(), c[1].as<int>(),
            c[2].as<int>(), c[3].as<int>() };
        requireContentFits(sprite.name, sprite.column, r);
        sprite.content = r;
        if (declaresRenderSemantics)
        {
            sprite.offset = requirePair(v, sprite.name, tileNoun, "offset");
            sprite.drawnSize = requirePair(v, sprite.name, tileNoun, "drawn_size");
            if (sprite.drawnSize.x <= 0.0f || sprite.drawnSize.y <= 0.0f)
                throw std::runtime_error(tileNoun + " '" + sprite.name
                    + "' drawn size must be positive");
            // One World unit of authored art is one authored tile, so a
            // drawn size larger than the image could never be drawn from it.
            if (sprite.drawnSize.x * tw > grid.width + 1e-4
                || sprite.drawnSize.y * th > grid.height + 1e-4)
                throw std::runtime_error(tileNoun + " '" + sprite.name
                    + "' drawn size does not fit the atlas image");
        }
        else
        {
            // A version 1 tileset authors no render semantics. The identity
            // is the format's own: no offset, and a drawn size of whatever
            // the content rectangle measures in World units over the
            // authored grid.
            sprite.drawnSize = { float(r.width) / float(tw),
                float(r.height) / float(th) };
        }
    }

    // How many authored `-Vn` names each base has, counted as the variants
    // are resolved. This - not any declared count - is what `variantCount`
    // answers from, so the editor's swatch strip sizes itself off the
    // pictures that exist rather than off a number that might not (#1127).
    std::map<std::string, int> authoredVariants;

    // Pass three: place every sprite on its own cell, taking a variant's
    // geometry from the base its name names.
    for (auto const& sprite : authored) {
        AuthoredSprite const* geometry = &sprite;
        if (sprite.base) {
            auto const grandparent = variantBaseOf(*sprite.base);
            if (grandparent)
                throw std::runtime_error(tileNoun + " '" + sprite.name
                    + "' is a variant of '" + *sprite.base + "', which is itself a "
                    "variant of '" + *grandparent + "'; a family is one level "
                    "deep");
            auto const base = byName.find(*sprite.base);
            if (base == byName.end())
                throw std::runtime_error(tileNoun + " '" + sprite.name
                    + "' is a variant of '" + *sprite.base + "', which this sheet "
                    "does not author; a `-Vn` sprite inherits its geometry from "
                    "the base its own name names");
            refuseRedeclaredGeometry(sprite.node, sprite.name, *sprite.base,
                tileNoun);
            geometry = base->second;
            // The inherited rectangle gets the variant's own cell, so it
            // gets the variant's own amount of room over the image. A wide
            // picture that fit beside its base does not follow it off the end
            // of the sheet.
            requireContentFits(sprite.name, sprite.column, geometry->content);
            ++authoredVariants[*sprite.base];
        }
        AuthoredTile tile{};
        // This sprite's own cell, with the base's content rectangle measured
        // inside it. That is the whole of the difference between a base and
        // its variant: the same picture, somewhere else on the sheet. Where
        // those pixels are is said nowhere here - the `ImageSet` manifest
        // declares them, once, at build time, and `installAtlasTiles()` is
        // the only place one is chosen (#1128).
        tile.cell = { sprite.column, sprite.row };
        tile.content = geometry->content;
        tile.offset = geometry->offset;
        tile.drawnSize = geometry->drawnSize;
        if (!grid.tiles.emplace(sprite.name, tile).second)
            throw std::runtime_error("Duplicate " + tileNoun);
    }

    // Pass four: the counts. A declared `variants: N` is checked against
    // the authored `-Vn` names rather than expanded into them, so the
    // statement is constrained to agree with the pictures and nothing about
    // where those pictures sit is constrained by it (#1127).
    if (variantFamilies == AuthoredVariantFamilies::Declared) {
        for (auto const& sprite : authored) {
            if (sprite.base) continue;
            auto const found = authoredVariants.find(sprite.name);
            int const actual = found == authoredVariants.end() ? 0 : found->second;
            if (sprite.declaredCount && *sprite.declaredCount != actual)
                throw std::runtime_error(tileNoun + " '" + sprite.name
                    + "' declares " + std::to_string(*sprite.declaredCount)
                    + " variants and the sheet authors " + std::to_string(actual)
                    + "; the count states the family the file draws, so the two "
                    "have to agree");
            if (sprite.declaredCount || actual > 0)
                grid.variantCounts.emplace(sprite.name, actual);
        }
    }
    return grid;
}
