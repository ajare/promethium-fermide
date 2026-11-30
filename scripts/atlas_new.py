#!/usr/bin/env python3
"""Shared generation for the `New` atlas sets (#1014, #1016).

Every `New` atlas is authored once, as a version 2 tileset YAML file. This
module turns that one authored file into the two artifacts the application
consumes:

  * the packed placeholder PNG, written where the manifest says that
    atlas's sheet lives, at the sheet size the tileset states, and
  * the `ImageSet` pixel-region block the application manifest declares
    for that atlas.

The `ImageSet` stays the runtime pixel-region contract ADR 0010 names; what
it no longer is is hand-maintained. The generator checks the committed
manifest against the tileset on every run, so a drift fails the build
rather than showing up as artwork in the wrong place.

Where the sheet PNG lives is the manifest's fact and not the tileset's
(#1141). The generator follows the atlas's `ImageSet` to its `Image`
record and reads that record's `location`, so the file it verifies is the
file the application loads rather than the file the tileset claimed. The
same walk runs backwards for the wiring check: the atlas must have a
`SectorTileset` or `ObjectTileset` resource paired to it, and that
resource's `Content` must be the very tileset being generated. A pairing
that is missing or mispointed fails here, before the application is ever
run.

Each atlas gets its own generated block in the manifest, marked with the
tileset it was generated from, so several atlases can be generated into one
manifest without colliding. The region block is all the generator writes:
the `TextFile` and tileset records the walk above reads are the author's,
and regenerating never touches them.

Modes:
  --check   verify the PNG, the manifest block and the tileset wiring all
            match the tileset (the default, and what CI runs)
  --write   regenerate the PNG and rewrite the generated block in
            resources/Resources.yaml

Requires Pillow and PyYAML.
"""

from __future__ import annotations

import argparse
import os.path
import pathlib
import sys
from dataclasses import dataclass

import yaml
from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "resources/Resources.yaml"
END = "# END GENERATED"


@dataclass(frozen=True)
class AtlasSpec:
    """One `New` atlas: the resource it fills, the tileset that authors it,
    and the script that generates it (named in the generated block so the
    block says where it came from)."""

    atlas: str
    tileset: str
    script: str
    # Placeholder art for a full-cell sheet is unreadable without the tile
    # name on it; a sheet of small tiles does not have room for one.
    label_tiles: bool = False
    # Whether this atlas's format speaks the variant vocabulary at all.
    # Where it does not, a `variants` key is refused and a `-Vn` name is an
    # ordinary name. Where it does, a `-Vn` sprite is a variant of the base
    # its name names, and a base may state `variants: N` as a count that
    # has to agree with the `-Vn` sprites that exist - a count that declares
    # no placement, because every placement is authored (#1127).
    variant_families: bool = False

    @property
    def tileset_path(self) -> pathlib.Path:
        return ROOT / self.tileset

    @property
    def begin_marker(self) -> str:
        return (f"# GENERATED from {self.tileset} by scripts/{self.script}. "
                "Do not hand-edit.")


# The placeholder slab steps one shade darker per sheet row, so the row a
# tile landed in reads off the sheet itself. That is what makes a variant
# that derived into the wrong row visible as artwork rather than only as a
# diff (#1038). Row 0 keeps the shade the placeholder has always used, so
# the base strip looks the same as it did before families existed.
ROW_SHADE_STEP = 40


def slab_shades(row: int) -> tuple[tuple[int, ...], tuple[int, ...]]:
    """The placeholder slab body and edge for one sheet row, one step darker
    than the row above it. One palette for every tile: a tile's look is its
    artwork, and the placeholder has no second colour for anything to
    select."""
    body_base = (150, 160, 176)
    edge_base = (110, 120, 138)
    step = ROW_SHADE_STEP * row
    body = tuple(max(16, channel - step) for channel in body_base) + (255,)
    edge = tuple(max(8, channel - step) for channel in edge_base) + (255,)
    return body, edge


def placeholder_slab(spec: AtlasSpec, name: str,
                     sprite: dict) -> tuple[tuple[int, ...], tuple[int, ...]]:
    """The body and edge colours one tile's placeholder slab is drawn with.

    A tile that declares `placeholder` gets that RGBA as its body and the
    same colour darkened as its edge, so the tile's bounds still read on
    the sheet at whatever alpha the art will be drawn at. A glass tile is
    the case this exists for: the whole difference between clear, frosted
    and tinted is in the alpha, and a sheet that drew all three as an
    opaque slab would show none of it (#1079).

    This is a statement about the placeholder picture and nothing else. It
    is not a render semantic: the renderer multiplies no colour into a
    tile on the way to the screen, so the declared RGBA reaches the sheet
    and stops there. Every other tile keeps the row-shaded slab.
    """
    declared = sprite.get("placeholder")
    if declared is None:
        return slab_shades(sprite["cell"][1])
    if not isinstance(declared, list) or len(declared) != 4 \
            or not all(isinstance(v, int) and not isinstance(v, bool) for v in declared):
        raise SystemExit(f"{spec.tileset}: '{name}' `placeholder` must be "
                        "[red, green, blue, alpha] as whole numbers 0..255")
    if any(v < 0 or v > 255 for v in declared):
        raise SystemExit(f"{spec.tileset}: '{name}' `placeholder` channels must "
                        "be 0..255")
    red, green, blue, alpha = declared
    body = (red, green, blue, alpha)
    edge = tuple(max(0, channel - 48) for channel in (red, green, blue)) + (alpha,)
    return body, edge


def load_tileset(spec: AtlasSpec) -> dict:
    path = spec.tileset_path
    with path.open(encoding="utf-8") as stream:
        tileset = yaml.safe_load(stream)
    if not isinstance(tileset, dict) or tileset.get("version") != 2:
        raise SystemExit(f"{path}: expected a version 2 authored tileset")
    # The tileset names no sheet. It used to, and the generator checked the
    # file the tileset pointed at - which was never the file the
    # application loaded, because the application loads the one the
    # manifest's `Image` record names. A field here could only agree with
    # that by luck, and disagree by accident, so it is refused rather than
    # ignored: an author who leaves one behind gets told where the sheet
    # is actually declared (#1141).
    if "image" in tileset:
        raise SystemExit(
            f"{path}: `image` is not a TileSet field. The sheet this atlas "
            f"draws from is declared by the manifest's '{spec.atlas}' "
            "`ImageSet` -> `Image` record, which is the file the application "
            "loads; a second statement of it here is one that can drift.")
    width, height = tileset["size"]
    tile_width, tile_height = tileset["tile_size"]
    if width % tile_width or height % tile_height:
        raise SystemExit(f"{path}: the authored grid leaves a remainder in the image")
    return tileset


def variant_base(name: str) -> str | None:
    """The base a `-Vn` name inherits from, or None when it is nobody's variant.

    `-V` followed by digits and nothing else is the whole of the shape; a
    name that merely resembles it - `door-V1x`, `door-V` - is read as the
    ordinary sprite name it is. The base is read off the name rather than
    declared by a key because the name is the one place the author and the
    reader already agree on which sprite belongs to which (#1127).
    """
    mark = name.rfind("-V")
    if mark == -1:
        return None
    tail = name[mark + 2:]
    if not tail or any(c not in "0123456789" for c in tail):
        return None
    return name[:mark]


def authored_sprites(spec: AtlasSpec, tileset: dict) -> dict:
    """Every sprite the sheet holds, with each variant's picture read off its base.

    Each sprite - base or variant - authors its own `cell`, and nothing here
    turns a count into a coordinate (#1127). What a variant inherits is the
    picture: its base's content rectangle, render offset, drawn size and
    placeholder colour, stood on the variant's own cell. That is the whole
    of the difference between a base and its variant - the same picture,
    somewhere else on the sheet - and it is why moving a tile is an edit to
    that tile's `cell` and to nothing else.

    A variant authors `cell` and nothing else. Every other key it writes
    re-declares the geometry it inherits, which is exactly what inheritance
    exists to prevent: a variant that authored its own `drawn_size` would
    draw at a size its base never had, and the two would stop being pictures
    of one thing. Refusing the key is louder than ignoring it, and ignoring
    it is what an author would not notice.

    A declared `variants: N` is checked against the authored `-Vn` sprites
    rather than expanded into them, so the statement is constrained to agree
    with the pictures and nothing about where those pictures sit is
    constrained by it.
    """
    declared = tileset["sprites"]
    bases: dict[str, dict] = {}
    for name, sprite in declared.items():
        if spec.variant_families and variant_base(name) is not None:
            continue
        bases[name] = sprite
    if spec.variant_families:
        for name, sprite in bases.items():
            if "variants" not in sprite:
                continue
            count = sprite["variants"]
            if isinstance(count, bool) or not isinstance(count, int):
                raise SystemExit(f"{spec.tileset}: sprite '{name}' `variants` "
                                "must be a whole number")
            if count < 0:
                raise SystemExit(f"{spec.tileset}: sprite '{name}' `variants` "
                                "must not be negative")
            actual = sum(1 for other in declared if variant_base(other) == name)
            if count != actual:
                raise SystemExit(f"{spec.tileset}: sprite '{name}' declares "
                                f"{count} variants and the sheet authors "
                                f"{actual}; the count states the family the "
                                "file draws, so the two have to agree")
    sprites = dict(bases)
    for name, sprite in declared.items():
        if not spec.variant_families:
            break
        base = variant_base(name)
        if base is None:
            continue
        if variant_base(base) is not None:
            raise SystemExit(f"{spec.tileset}: sprite '{name}' is a variant of "
                            f"'{base}', which is itself a variant of "
                            f"'{variant_base(base)}'; a family is one level deep")
        if base not in bases:
            raise SystemExit(f"{spec.tileset}: sprite '{name}' is a variant of "
                            f"'{base}', which this sheet does not author; a "
                            "`-Vn` sprite inherits its geometry from the base its "
                            "own name names")
        extra = sorted(key for key in sprite if key != "cell")
        if extra:
            raise SystemExit(f"{spec.tileset}: variant '{name}' authors "
                            + ", ".join(f"`{key}`" for key in extra)
                            + ", which a variant does not own: a `-Vn` sprite "
                              "inherits its content, render offset, drawn size "
                              f"and placeholder from its base '{base}' and "
                              "authors only its `cell`")
        inherited = {key: value for key, value in bases[base].items()
                     if key != "variants"}
        inherited["cell"] = list(sprite["cell"])
        sprites[name] = inherited
    return sprites


def resolve_regions(spec: AtlasSpec,
                   tileset: dict) -> list[tuple[str, int, int, int, int]]:
    """Every tile's region in image pixels: its cell plus its content offset.

    Variant families are expanded first, so the regions the manifest
    declares are the whole sheet's and not just the base sprites'. Overlays
    are included with them: they are tiles of the same sheet and the same
    `ImageSet`, whatever else separates what they draw (#1054).
    """
    tile_width, tile_height = tileset["tile_size"]
    regions = []
    for name, sprite in all_sprites(spec, tileset).items():
        column, row = sprite["cell"]
        x, y, width, height = sprite["content"]
        regions.append((name, column * tile_width + x, row * tile_height + y,
                       width, height))
    return sorted(regions)


def overlay_sprites(spec: AtlasSpec, tileset: dict) -> dict:
    """The `overlays` map: tiles the atlas carries that are not surfaces.

    A doorframe is the tile a door cell wears instead of its wall's surface
    tile. It lives beside the surfaces rather than among them so the query
    that answers "is this a Sector surface" keeps answering that question
    and does not answer yes for a frame (#1054). Everything else about the
    tile is authored the same way: a cell, a content rectangle, and the
    render semantics it draws with.

    An overlay declares no variant family. A surface's variants are
    different pictures of the same thing an author picks; a frame is not
    picked at all, it is derived from the wall the Door sits in, so a
    family of frames is a choice nobody can make. The key is refused rather
    than ignored, which is the same reason the version 1 formats refuse it.

    A `-Vn` name is *not* refused here, and that is deliberate. The shape
    used to be reserved because the `sprites` map of this same file derived
    tiles under it, and an overlay wearing it read as a family nothing made.
    Since #1127 nothing derives, so the shape reserves nothing: with no
    family behind it, `-Vn` is an ordinary name and the tile draws what it
    authors. The C++ loader reads the overlay map the same way - as a map
    that speaks no variant vocabulary - so the two readers still agree.
    """
    overlays = tileset.get("overlays")
    if overlays is None:
        return {}
    if not isinstance(overlays, dict):
        raise SystemExit(f"{spec.tileset}: `overlays` must be a map of tile "
                        "definitions, each authored like a sprite")
    for name, sprite in overlays.items():
        if not isinstance(sprite, dict):
            raise SystemExit(f"{spec.tileset}: overlay '{name}' is not a tile "
                            "definition")
        if "variants" in sprite:
            raise SystemExit(f"{spec.tileset}: overlay '{name}' declares "
                            "`variants`, which an overlay does not have; a "
                            "doorframe is derived from the wall it frames and "
                            "has no family of pictures to pick from")
    return overlays


def all_sprites(spec: AtlasSpec, tileset: dict) -> dict:
    """Every tile the sheet holds: each authored sprite and each overlay.

    One map, because the sheet and the `ImageSet` are one thing. A name in
    both maps is refused rather than resolved by precedence: two tiles in
    one atlas under one name means whichever the loader happens to find, and
    a frame drawing as a surface, or the other way round, is not a thing an
    author should be able to author.

    The cell each tile claims is checked across the whole sheet, because
    every tile now authors its own placement (#1127). A cell outside the
    declared sheet resolves to nothing, and two tiles reaching for one cell
    draw over each other with nothing in the artwork to say which won. The
    cross-map half of that became possible only when overlays and surfaces
    could be placed independently of each other, so it is refused here,
    where both maps are in front of the check - the shared loader can only
    check one map against itself.
    """
    tiles = authored_sprites(spec, tileset)
    for name, sprite in overlay_sprites(spec, tileset).items():
        if name in tiles:
            raise SystemExit(f"{spec.tileset}: '{name}' is authored in both "
                            "`sprites` and `overlays`; a tile is one kind or "
                            "the other")
        tiles[name] = sprite
    # Where the format speaks the variant vocabulary, every cell is a tile's
    # own. A cell outside the declared sheet resolves to nothing, and two
    # tiles reaching for one cell draw over each other with nothing in the
    # artwork to say which won. The cross-map half of that became possible
    # only when overlays and surfaces could be placed independently of each
    # other, so it is checked here, where both maps are in front of the
    # check - the shared loader can only check one map against itself.
    #
    # A format that speaks no vocabulary is not checked, because the
    # version 1 object sheet shares cells on purpose: its role-name aliases
    # point at the same slot as the tile they alias (#1029), and a sheet
    # that refused the sharing could not alias anything. The C++ loader
    # gates the same way, so the two readers still agree (#1127).
    if not spec.variant_families:
        return tiles
    columns = tileset["size"][0] // tileset["tile_size"][0]
    rows = tileset["size"][1] // tileset["tile_size"][1]
    claimed: dict[tuple[int, int], str] = {}
    for name, sprite in tiles.items():
        column, row = sprite["cell"]
        if column < 0 or row < 0 or column >= columns or row >= rows:
            raise SystemExit(f"{spec.tileset}: tile '{name}' is placed at cell "
                            f"{column}, {row}, outside the declared sheet of "
                            f"{columns} x {rows} cells")
        clash = claimed.get((column, row))
        if clash is not None:
            raise SystemExit(f"{spec.tileset}: tile '{name}' is placed at cell "
                            f"{column}, {row}, which '{clash}' already occupies; "
                            "two tiles in one cell draw over each other")
        claimed[(column, row)] = name
    return tiles


def hole_rect(spec: AtlasSpec, tileset: dict, name: str,
              sprite: dict) -> tuple[int, int, int, int] | None:
    """The transparent hole an overlay declares, checked against its own cell.

    The hole is stated in image pixels from the sprite's cell top-left. It
    has to sit inside the content the sprite authored: a hole that ran
    outside the cell would punch a neighbour's artwork, and one that filled
    the whole cell would leave nothing to draw.
    """
    hole = sprite.get("hole")
    if hole is None:
        return None
    if not isinstance(hole, list) or len(hole) != 4 \
            or not all(isinstance(v, int) and not isinstance(v, bool) for v in hole):
        raise SystemExit(f"{spec.tileset}: '{name}' `hole` must be "
                        "[x, y, width, height] in image pixels")
    x, y, width, height = hole
    grid_width, grid_height = tileset["tile_size"]
    content_x, content_y, content_w, content_h = sprite["content"]
    if width <= 0 or height <= 0:
        raise SystemExit(f"{spec.tileset}: '{name}' `hole` must have a positive "
                        "size")
    if x < 0 or y < 0 or x + width > grid_width or y + height > grid_height:
        raise SystemExit(f"{spec.tileset}: '{name}' `hole` runs outside its cell")
    if x < content_x or y < content_y or x + width > content_x + content_w \
            or y + height > content_y + content_h:
        raise SystemExit(f"{spec.tileset}: '{name}' `hole` runs outside the "
                        "content it was authored inside")
    return (x, y, width, height)




def render_placeholder(spec: AtlasSpec, tileset: dict) -> Image.Image:
    """Placeholder artwork at the stated dimensions: a light slab per tile.

    Tintable tiles are drawn in grayscale so a vertex tint multiplies into
    them faithfully; the real sheets replace this file without changing any
    of the geometry recorded in the tileset. Every tile - base or derived
    variant - is labelled with its own name, and the slab steps one shade
    darker per sheet row, so the sheet reads as the family structure it is.

    A tile that declares a `hole` has it punched out transparent after
    every slab and label is drawn. That is the whole of what makes a
    doorframe placeholder read as a frame rather than as a wall: the
    opening is exactly where the tile says it is, and nothing is painted
    behind it (#1054).
    """
    width, height = tileset["size"]
    tile_width, tile_height = tileset["tile_size"]
    sprites = all_sprites(spec, tileset)
    sheet = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    draw = ImageDraw.Draw(sheet)
    for name, x, y, region_width, region_height in resolve_regions(spec, tileset):
        sprite = sprites[name]
        body, edge = placeholder_slab(spec, name, sprite)
        draw.rectangle([x, y, x + region_width - 1, y + region_height - 1],
                       fill=body)
        draw.rectangle([x, y, x + region_width - 1, min(y + 1, y + region_height - 1)],
                       fill=edge)
        if spec.label_tiles:
            # The label goes on the cell, not on the content. A tile that
            # fills its cell - which every other labelled sheet is made of -
            # reads the same either way, and a tile that does not leaves its
            # cell's own space free to be written on. Labelling the content
            # instead puts a long name on top of the neighbouring tile's
            # art, which is the one thing a sheet should never do.
            column, row = sprite["cell"]
            draw.text((column * tile_width + 6, row * tile_height + 6), name,
                     fill=(52, 58, 70, 255))
    # Punching happens in its own pass, after every slab and label, so a
    # hole cannot be painted back over by a tile drawn after it and a label
    # cannot survive inside an opening meant to show the space behind the
    # wall.
    for name, _, _, _, _ in resolve_regions(spec, tileset):
        hole = hole_rect(spec, tileset, name, sprites[name])
        if hole is None:
            continue
        hx, hy, hw, hh = hole
        column, row = sprites[name]["cell"]
        draw.rectangle([column * tile_width + hx, row * tile_height + hy,
                       column * tile_width + hx + hw - 1,
                       row * tile_height + hy + hh - 1],
                       fill=(0, 0, 0, 0))
    return sheet


def manifest_block(spec: AtlasSpec,
                  regions: list[tuple[str, int, int, int, int]]) -> list[str]:
    lines = [spec.begin_marker]
    for name, x, y, width, height in regions:
        lines.append(f'- {{ name: "{name}", x: "{x}", y: "{y}", '
                    f'width: "{width}", height: "{height}" }}')
    lines.append(END)
    return lines


def manifest_entries(manifest: dict, atlas: str) -> list[dict]:
    for resource in manifest["Resources"]["Resource"]:
        if not isinstance(resource, dict) or resource.get("name") != atlas:
            continue
        images = resource["Definitions"]["Definition"]["Images"]["Image"]
        return [{key: str(entry[key]) for key in ("name", "x", "y", "width", "height")}
                for entry in images]
    raise SystemExit(f"{MANIFEST}: no {atlas} ImageSet is registered")


# The manifest's own vocabulary for the walk this generator runs. These
# are the strings `pf-render/include/TilesetResources.h` hands the
# resource manager, restated here because the generator reads the
# manifest as text and links against nothing.
IMAGE_TYPE = "Image"
IMAGE_SET_TYPE = "ImageSet"
TEXT_FILE_TYPE = "TextFile"
TILESET_TYPES = ("SectorTileset", "ObjectTileset")
IMAGE_DEPENDENCY = "Image"
IMAGE_SET_DEPENDENCY = "ImageSet"
CONTENT_DEPENDENCY = "Content"


def load_manifest() -> dict:
    """The manifest this generator reads and writes, parsed once.

    Every check below asks the same parsed document a question. Reading it
    once keeps the checks from disagreeing with each other over a file that
    changed underneath them mid-run.
    """
    with MANIFEST.open(encoding="utf-8") as stream:
        return yaml.safe_load(stream)


def resource_records(manifest: dict) -> list[dict]:
    """Every resource record the manifest registers.

    A record that is not a map is skipped rather than refused. Nothing
    here answers for a name; a malformed record is reported by whichever
    lookup was looking for the name it should have carried, which is the
    place that can say what was wanted.
    """
    resources = manifest.get("Resources") if isinstance(manifest, dict) else None
    entries = resources.get("Resource") if isinstance(resources, dict) else None
    if not isinstance(entries, list):
        raise SystemExit(f"{MANIFEST.name}: declares no `Resources.Resource` "
                        "list of resource records")
    return [entry for entry in entries if isinstance(entry, dict)]


def resource_named(manifest: dict, name: str) -> dict | None:
    """The record registered under `name`, or None when none is."""
    for record in resource_records(manifest):
        if record.get("name") == name:
            return record
    return None


def type_of(record: dict) -> str:
    """A record's declared type, spelled for a message."""
    declared = record.get("type")
    return f"`{declared}`" if isinstance(declared, str) and declared else "<no type>"


def dependencies_of(record: dict) -> dict[str, str]:
    """One record's `DependentResource` entries, as id -> ref.

    The manifest spells one dependency as a bare map and several as a
    list, and PyYAML reads those two spellings as two shapes. Both are
    read here so a dependency is never quietly dropped - a tileset read
    with half its dependencies is a tileset paired with no sheet.
    """
    holder = record.get("DependentResources")
    if not isinstance(holder, dict):
        return {}
    entries = holder.get("DependentResource")
    if isinstance(entries, dict):
        entries = [entries]
    if not isinstance(entries, list):
        return {}
    out: dict[str, str] = {}
    for entry in entries:
        if not isinstance(entry, dict):
            continue
        dependency, ref = entry.get("id"), entry.get("ref")
        if dependency is None or ref is None:
            continue
        out[str(dependency)] = str(ref)
    return out


def sheet_image(spec: AtlasSpec, manifest: dict) -> tuple[str, pathlib.Path]:
    """The sheet this atlas draws from: (its `Image` record name, its path).

    The tileset used to name this file itself, and the generator then
    checked the file the tileset claimed. Following the atlas's `ImageSet`
    to its `Image` record and reading that record's `location` checks the
    file the application will actually load, which is the whole of the
    difference between a check that can drift and one that cannot
    (#1141). Every hop is required: a missing one is a sheet whose pixels
    have no declared home, and saying so here is cheaper than saying it at
    start-up.
    """
    image_set = resource_named(manifest, spec.atlas)
    if image_set is None:
        raise SystemExit(f"{MANIFEST.name}: no '{spec.atlas}' resource is "
                        "registered, so the sheet this generator writes has "
                        "no declared home")
    if image_set.get("type") != IMAGE_SET_TYPE:
        raise SystemExit(f"{MANIFEST.name}: '{spec.atlas}' is registered as "
                        f"{type_of(image_set)}, not the `ImageSet` this "
                        "generator fills")
    image_ref = dependencies_of(image_set).get(IMAGE_DEPENDENCY)
    if image_ref is None:
        raise SystemExit(f"{MANIFEST.name}: the '{spec.atlas}' `ImageSet` "
                        f"declares no `{IMAGE_DEPENDENCY}` dependency, so the "
                        "sheet its regions are cut into is not declared")
    image = resource_named(manifest, image_ref)
    if image is None:
        raise SystemExit(f"{MANIFEST.name}: the '{spec.atlas}' `ImageSet` "
                        f"names '{image_ref}' as its `{IMAGE_DEPENDENCY}`, and "
                        "the manifest registers no such resource")
    if image.get("type") != IMAGE_TYPE:
        raise SystemExit(f"{MANIFEST.name}: '{image_ref}' is registered as "
                        f"{type_of(image)}, not the `Image` the "
                        f"'{spec.atlas}' `ImageSet` depends on")
    location = image.get("location")
    if not isinstance(location, str) or not location:
        raise SystemExit(f"{MANIFEST.name}: the '{image_ref}' `Image` "
                        "declares no `location`, so the sheet PNG cannot be "
                        "found")
    return image_ref, MANIFEST.parent / location


def authored_location(spec: AtlasSpec) -> str:
    """This tileset's path as a manifest `location`: relative to the
    manifest's own directory, with forward slashes.

    The comparison the wiring check makes is between two `location` strings,
    and a `TextFile` record's location is read relative to the manifest.
    Taking the same reference point here is what makes the two comparable
    without either side guessing at the repository layout.
    """
    return os.path.relpath(spec.tileset_path, MANIFEST.parent).replace(os.sep, "/")


def tileset_record(spec: AtlasSpec, manifest: dict) -> dict:
    """The TileSet resource the manifest pairs with the atlas being written.

    The pairing runs tileset -> sheet; this is the same edge read the other
    way round, because the generator starts from the atlas it fills and
    asks which authored set claims it.
    """
    matches = [record for record in resource_records(manifest)
               if record.get("type") in TILESET_TYPES
               and dependencies_of(record).get(IMAGE_SET_DEPENDENCY) == spec.atlas]
    if not matches:
        raise SystemExit(
            f"{MANIFEST.name}: no `SectorTileset` or `ObjectTileset` resource "
            f"names the '{spec.atlas}' `ImageSet` this generator fills, so "
            f"nothing pairs {authored_location(spec)} with the atlas and the "
            "application would have no render semantics for its tiles")
    if len(matches) > 1:
        names = ", ".join(sorted(f"'{record.get('name')}'" for record in matches))
        raise SystemExit(
            f"{MANIFEST.name}: {names} each name the '{spec.atlas}' `ImageSet`. "
            "One atlas is drawn from one authored TileSet, and which of them "
            "the resource manager pairs is whichever was registered last.")
    return matches[0]


def check_wiring(spec: AtlasSpec, manifest: dict) -> list[str]:
    """The tileset resource exists and points back at the file in use.

    The region block the generator writes and the `Content` the tileset
    reads have to be the same file's output. A tileset paired to the wrong
    YAML installs one file's semantics under another file's pixel regions,
    which draws as artwork in the wrong place and says nothing about
    where the mismatch came from. Every failure here names the resource it
    followed and what it found (#1141).
    """
    try:
        record = tileset_record(spec, manifest)
    except SystemExit as refusal:
        return [str(refusal.code)]
    name = record.get("name")
    content_ref = dependencies_of(record).get(CONTENT_DEPENDENCY)
    if content_ref is None:
        return [f"{MANIFEST.name}: the '{name}' {type_of(record)} paired with "
               f"the '{spec.atlas}' `ImageSet` declares no "
               f"`{CONTENT_DEPENDENCY}` dependency, so the manifest says "
               f"nothing about which authored TileSet carries this sheet's "
               f"render semantics, and this generator cannot check that it "
               f"is '{authored_location(spec)}'"]
    content = resource_named(manifest, content_ref)
    if content is None:
        return [f"{MANIFEST.name}: the '{name}' tileset names '{content_ref}' "
               f"as its `{CONTENT_DEPENDENCY}`, and the manifest registers no "
               "such resource"]
    if content.get("type") != TEXT_FILE_TYPE:
        return [f"{MANIFEST.name}: the '{name}' tileset's "
               f"`{CONTENT_DEPENDENCY}` resolves to {type_of(content)}, not a "
               "`TextFile`, so there is no authored YAML behind it"]
    location = content.get("location")
    expected = authored_location(spec)
    if not isinstance(location, str) or not location:
        return [f"{MANIFEST.name}: the '{content_ref}' `TextFile` behind the "
               f"'{name}' tileset declares no `location`, so the authored "
               "TileSet it carries cannot be found"]
    if location != expected:
        return [f"{MANIFEST.name}: the '{name}' tileset's `{CONTENT_DEPENDENCY}` "
               f"'{content_ref}' reads '{location}', which is not the TileSet "
               f"this generator is authoring ('{expected}'). The atlas would "
               "install one file's render semantics under another file's "
               "pixel regions."]
    return []


def check_manifest(spec: AtlasSpec, manifest: dict,
                  regions: list[tuple[str, int, int, int, int]]) -> list[str]:
    expected = [{"name": name, "x": str(x), "y": str(y), "width": str(width),
                 "height": str(height)}
                for name, x, y, width, height in regions]
    actual = manifest_entries(manifest, spec.atlas)
    problems = []
    if actual != expected:
        problems.append(
            f"{MANIFEST.name}: {spec.atlas} entries do not match the authored "
            f"tileset\n  expected: {expected}\n  actual:   {actual}\n"
            f"  regenerate with: python3 scripts/{spec.script} --write")
    return problems


def check_image(spec: AtlasSpec, tileset: dict,
               image_path: pathlib.Path) -> list[str]:
    """The manifest-resolved sheet exists and is the size the tileset states.

    The path comes from the manifest, not the tileset, so this is the size
    of the file the application will load being checked against the grid
    the tiles were authored on (#1141).
    """
    if not image_path.is_file():
        return [f"{image_path}: the sheet the manifest points at for the "
                f"'{spec.atlas}' atlas is missing"]
    with Image.open(image_path) as sheet:
        width, height = tileset["size"]
        if sheet.size != (width, height):
            return [f"{image_path}: is {sheet.size[0]}x{sheet.size[1]}, the "
                    f"tileset states {width}x{height}"]
    return []


def write_manifest(spec: AtlasSpec,
                  regions: list[tuple[str, int, int, int, int]]) -> None:
    text = MANIFEST.read_text(encoding="utf-8")
    lines = text.split("\n")
    start = next((i for i, line in enumerate(lines) if spec.begin_marker in line),
                None)
    if start is None:
        raise SystemExit(f"{MANIFEST}: no generated block for {spec.tileset} "
                        "is present to rewrite")
    end = next((i for i in range(start + 1, len(lines)) if END in lines[i]), None)
    if end is None:
        raise SystemExit(f"{MANIFEST}: the {spec.atlas} generated block is "
                        f"missing its `{END}` marker")
    indent = lines[start][:len(lines[start]) - len(lines[start].lstrip())]
    replacement = [indent + line for line in manifest_block(spec, regions)]
    lines[start:end + 1] = replacement
    MANIFEST.write_text("\n".join(lines), encoding="utf-8")


def run(spec: AtlasSpec) -> int:
    parser = argparse.ArgumentParser(
        description=f"Generate the {spec.atlas} sheet and manifest entries.")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true",
                     help="verify the PNG, the manifest block and the tileset "
                     "wiring match the tileset")
    mode.add_argument("--write", action="store_true",
                     help="regenerate the PNG and the manifest's generated block")
    parser.add_argument("--emit", action="store_true",
                       help="print the ImageSet entries and exit")
    arguments = parser.parse_args()

    tileset = load_tileset(spec)
    regions = resolve_regions(spec, tileset)

    if arguments.emit:
        for line in manifest_block(spec, regions):
            print(line)
        return 0

    # The sheet's home is read out of the manifest before anything is
    # written or checked, so both modes act on the file the application
    # loads rather than the file the tileset named (#1141).
    manifest = load_manifest()
    image_name, image_path = sheet_image(spec, manifest)

    if arguments.write:
        if not image_path.parent.is_dir():
            raise SystemExit(
                f"{MANIFEST.name}: the '{image_name}' `Image` declares the "
                f"location '{image_path}', whose directory does not exist. "
                "The generator writes the sheet where the manifest says the "
                "application will look for it, and will not invent a place "
                "for it to live (#1141).")
        sheet = render_placeholder(spec, tileset)
        sheet.save(image_path)
        write_manifest(spec, regions)
        print(f"wrote {image_path} and the {spec.atlas} entries in "
              f"{MANIFEST.name}")
        return 0

    problems = ([*check_wiring(spec, manifest),
                *check_image(spec, tileset, image_path),
                *check_manifest(spec, manifest, regions)])
    for problem in problems:
        print(problem, file=sys.stderr)
    if problems:
        return 1
    print(f"{spec.atlas} matches its authored tileset "
          f"({len(regions)} tiles, sheet '{image_name}' at {image_path})")
    return 0


if __name__ == "__main__":
    raise SystemExit("atlas_new.py is a library; run "
                    "scripts/generate_object_atlas_new.py, "
                    "scripts/generate_furniture_atlas_new.py or "
                    "scripts/generate_sector_atlas_new.py")
