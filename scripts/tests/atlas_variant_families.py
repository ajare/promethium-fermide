#!/usr/bin/env python3
"""Every atlas tile position is authored, and both readers read it (#1127).

One authored tileset is read twice: by the C++ grid loader, which fills the
installed atlas, and by this generator, which writes the sheet and the
`ImageSet` block the manifest declares. The install pairs from the manifest
inward, so a tile the generator left out of the manifest is a tile nothing
installs, and one the generator emitted but the loader refused is a
manifest the application will not load. Both readers have to run off the
same rule.

Since #1127 that rule is "the file says where everything is". No count is
expanded into a coordinate anywhere, in either reader. What is left to get
wrong is therefore placement and inheritance: which cell a sprite claims,
and whether a variant carries the picture of the base it names. Every case
below is one of those two, plus the refusals that keep an author from
writing a sheet whose two halves disagree.
"""

from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import atlas_new  # noqa: E402
from generate_agent_atlas_new import SPEC as AGENT  # noqa: E402
from generate_furniture_atlas_new import SPEC as FURNITURE  # noqa: E402
from generate_object_atlas_new import SPEC as OBJECT  # noqa: E402
from generate_sector_atlas_new import SPEC as SECTOR  # noqa: E402

TILE_WIDTH, TILE_HEIGHT = 128, 320


def check(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"FAIL: {message}")


def refused(fn, expectation: str) -> str:
    """The refusal text for a fixture the rule must not accept."""
    try:
        fn()
    except SystemExit as refusal:
        text = str(refusal)
        check(text != "", f"{expectation}: the refusal carried no message")
        return text
    raise SystemExit(f"FAIL: {expectation}: the fixture was accepted")


def sheet(rows: int, sprites: dict, columns: int = 4) -> dict:
    """An invented `columns`-wide sheet, `rows` deep, holding `sprites`.

    No `image` key: the sheet a tileset authors is declared by the
    manifest, not the tileset, and the generator refuses one that names it
    (#1141).
    """
    return {
        "version": 2,
        "size": [columns * TILE_WIDTH, rows * TILE_HEIGHT],
        "tile_size": [TILE_WIDTH, TILE_HEIGHT],
        "sprites": sprites,
    }


def base(column: int = 1, row: int = 0, variants=None) -> dict:
    """One authored sprite with render semantics no variant may change."""
    sprite = {
        "cell": [column, row],
        "content": [4, 8, 100, 200],
        "offset": [0.0, -0.075],
        "drawn_size": [1.0, 0.075],
    }
    if variants is not None:
        sprite["variants"] = variants
    return sprite


def variant(column: int, row: int, **extra) -> dict:
    """One authored variant: a cell, and whatever else the author added."""
    return {"cell": [column, row], **extra}


# Every `New` atlas speaks the variant vocabulary now. The object-shaped
# ones had to, because the loader that fills their slots reads families
# there: a sheet that refused what its own loader accepts would write a
# manifest with the variant names missing, and the install would never
# reach them.
for spec in (OBJECT, AGENT, FURNITURE, SECTOR):
    check(spec.variant_families,
          f"{spec.atlas} does not speak variant families")

# A family is read off the authored `-Vn` sprites, each standing on the
# cell its own sprite authored. Nothing here runs downward or across from
# the base: the base sits at [2,0] and its variants sit wherever the file
# put them, which is the whole of what #1127 changed.
fixture = sheet(4, {
    "door": base(column=2, row=0, variants=3),
    "door-V1": variant(0, 3),
    "door-V2": variant(3, 1),
    "door-V3": variant(1, 1),
})
sprites = atlas_new.all_sprites(OBJECT, fixture)
check(set(sprites) == {"door", "door-V1", "door-V2", "door-V3"},
      f"a family of three did not read as three authored tiles: "
      f"{sorted(sprites)}")
for name in ("door-V1", "door-V2", "door-V3"):
    for field in ("content", "offset", "drawn_size"):
        check(sprites[name][field] == fixture["sprites"]["door"][field],
              f"{name} did not inherit its base's `{field}`")
check(sprites["door-V1"]["cell"] == [0, 3]
      and sprites["door-V3"]["cell"] == [1, 1],
      "an authored variant was moved off the cell it authored")
# The key belongs on the base that stated the family. A variant carrying
# one would read as a family under a family.
check("variants" not in sprites["door-V2"],
      "door-V2 carries a `variants` key of its own")

# The regions the manifest declares are the authored cells, not a rule's
# output: `door-V2` at cell [3,1] resolves to that cell plus its inherited
# content offset.
regions = {name: rest for name, *rest
           in atlas_new.resolve_regions(OBJECT, fixture)}
check(regions["door-V2"] == [3 * TILE_WIDTH + 4, 1 * TILE_HEIGHT + 8, 100, 200],
      f"door-V2 resolved away from the cell it authored: {regions['door-V2']}")

# And they reach the generated manifest block, which is the half the
# application actually reads.
block = atlas_new.manifest_block(OBJECT, atlas_new.resolve_regions(OBJECT, fixture))
check(any('- { name: "door-V3"' in line for line in block),
      "the generated manifest block carries no authored variant")
check(block[-1] == atlas_new.END,
      "the generated manifest block lost its end marker")

# The whole of the point: move a tile and the picture moves with it, with
# nothing else about it changing and no program touched. The same family is
# read twice, differing only in the cell `door-V2` authors, and the only
# thing that moves is where `door-V2` resolves and paints.
moved = sheet(4, {k: dict(v) for k, v in fixture["sprites"].items()})
moved["sprites"]["door-V2"]["cell"] = [0, 0]
moved_regions = {name: rest for name, *rest
                 in atlas_new.resolve_regions(OBJECT, moved)}
check(moved_regions["door-V2"] == [4, 8, 100, 200],
      f"moving door-V2 to [0,0] did not move its region: "
      f"{moved_regions['door-V2']}")
for name in ("door", "door-V1", "door-V3"):
    check(moved_regions[name] == regions[name],
          f"moving door-V2 moved {name} as well, which no authored cell of "
          f"its own asked for")
moved_sheet = atlas_new.render_placeholder(OBJECT, moved)
check(moved_sheet.getpixel((64, 160))[3] == 255,
      "the cell door-V2 moved to is empty on the regenerated sheet")
check(moved_sheet.getpixel((3 * TILE_WIDTH + 64, 1 * TILE_HEIGHT + 160))[3] == 0,
      "the cell door-V2 left behind is still painted on the regenerated sheet")

# The sheet itself is emitted for the authored variants too, not only the
# manifest: the cell a variant was authored on is painted, and the cells
# nothing was placed in stay transparent.
placeholder = atlas_new.render_placeholder(OBJECT, fixture)
check(placeholder.size == (4 * TILE_WIDTH, 4 * TILE_HEIGHT),
      f"the placeholder sheet is not the size the tileset states: "
      f"{placeholder.size}")
landed = placeholder.getpixel((3 * TILE_WIDTH + 64, 1 * TILE_HEIGHT + 160))
check(landed[3] == 255,
      "the cell door-V2 was authored in is empty on the generated sheet")
vacant = placeholder.getpixel((2 * TILE_WIDTH + 64, 3 * TILE_HEIGHT + 160))
check(vacant[3] == 0,
      "a cell no tile was placed in came back painted on the generated sheet")

# A variant that re-declares the geometry it inherits is refused, in every
# shape it could take. This is the thing inheritance exists to prevent: a
# variant that authors its own `drawn_size` draws at a size its base never
# had, and the two stop being pictures of one thing.
for field in ("content", "offset", "drawn_size", "placeholder", "hole"):
    text = refused(lambda field=field: atlas_new.all_sprites(OBJECT, sheet(4, {
        "door": base(column=0, row=0, variants=1),
        "door-V1": variant(1, 0, **{field: [1, 2, 3, 4] if field in
                                    ("content", "placeholder", "hole")
                                    else [0.5, 0.5]}),
    })), f"a variant authoring `{field}`")
    check("door-V1" in text and "does not own" in text,
          f"a variant authoring `{field}` was refused without naming the "
          f"sprite and the key: {text}")

# A `-Vn` sprite inherits from the base its own name names, so a sheet
# carrying the variant without the base has nothing to inherit from. The
# name is the whole of the link, and a broken one is refused rather than
# drawn from no geometry at all.
text = refused(lambda: atlas_new.all_sprites(OBJECT, sheet(2, {
    "hatch": base(column=0, row=0),
    "door-V1": variant(1, 0),
})), "a variant naming a base the sheet never authored")
check("door-V1" in text and "does not author" in text,
      f"an orphaned variant was refused without saying which base is missing: "
      f"{text}")

# A family is one level deep. `door-V1-V1` would inherit from a sprite that
# is itself a copy, and nothing in the format says what a copy of a copy of
# a picture is a picture of.
text = refused(lambda: atlas_new.all_sprites(OBJECT, sheet(2, {
    "door": base(column=0, row=0),
    "door-V1": variant(1, 0),
    "door-V1-V1": variant(2, 0),
})), "a variant of a variant")
check("door-V1-V1" in text and "one level deep" in text,
      f"a nested family was refused without saying the family depth: {text}")

# `variants: N` is a count, not a placement rule, and the count has to
# agree with the sprites that exist. This is the half of the #1038 guarantee
# that survives positions being authored freely: an author who says three
# and draws two is told, rather than shipping a swatch strip with a hole
# in it.
for authored, stated in ((2, 3), (0, 1), (3, 2)):
    family = {"door": base(column=0, row=0, variants=stated)}
    for step in range(1, authored + 1):
        family[f"door-V{step}"] = variant(step, 1)
    text = refused(lambda family=family: atlas_new.all_sprites(OBJECT,
        sheet(4, family)), f"a declared count of {stated} against {authored} "
        "authored variants")
    check(str(stated) in text and str(authored) in text,
          f"a mismatched `variants` count was refused without naming both "
          f"numbers: {text}")

# A count that agrees is not merely tolerated, it is the author's own
# statement kept as written.
agreed = {"door": base(column=0, row=0, variants=2),
          "door-V1": variant(1, 1), "door-V2": variant(2, 1)}
check(len(atlas_new.all_sprites(OBJECT, sheet(4, agreed))) == 3,
      "a family whose declared count agrees with its authored sprites was "
      "not accepted")

# The count has to be a whole number. A float, a word or a boolean is not
# the author stating a count.
for value in ("two", 1.5, True, [1]):
    text = refused(lambda value=value: atlas_new.all_sprites(OBJECT,
        sheet(4, {"door": base(variants=value)})),
        f"a non-integer `variants` value ({value!r})")
    check("whole number" in text,
          f"a non-integer `variants` was not refused as one ({value!r}): {text}")

text = refused(lambda: atlas_new.all_sprites(OBJECT,
    sheet(4, {"door": base(variants=-1)})), "a negative `variants` count")
check("negative" in text, f"a negative count was not refused as one: {text}")

# Placement is what the author is now responsible for, so placement is what
# gets refused when it is wrong. A cell outside the declared sheet resolves
# to nothing, and the refusal names the cell and the sheet so the fix is
# obvious.
text = refused(lambda: atlas_new.all_sprites(OBJECT, sheet(2, {
    "door": base(column=0, row=0),
    "door-V1": variant(4, 0),
})), "a variant authored outside the declared sheet")
check("door-V1" in text and "outside the declared sheet" in text
      and "4 x 2" in text,
      f"the out-of-sheet refusal does not name the cell and the sheet: {text}")

# Two tiles claiming one cell draw over each other, and which of them wins
# is a fact about draw order and nothing about the artwork. Refused within
# one map...
text = refused(lambda: atlas_new.all_sprites(OBJECT, sheet(2, {
    "door": base(column=1, row=0),
    "door-V1": variant(1, 0),
})), "two sprites claiming one cell")
check("door-V1" in text and "already occupies" in text,
      f"a same-cell collision was refused without naming both tiles: {text}")

# ...and across the two maps that share a sheet, which is the collision an
# author is most likely to make: a frame landing on a surface's cell would
# draw the wall's picture in the doorway (#1054, #1127).
crossed = sheet(2, {"door": base(column=1, row=0)})
crossed["overlays"] = {"doorframe-1r-L0": variant(1, 0)
                      | {"content": [0, 0, 128, 320],
                         "offset": [0.0, 0.0], "drawn_size": [1.0, 1.0]}}
text = refused(lambda: atlas_new.all_sprites(OBJECT, crossed),
    "an overlay authored on a sprite's cell")
check("doorframe-1r-L0" in text and "door" in text
      and "already occupies" in text,
      f"the cross-map cell collision was refused without naming both tiles: "
      f"{text}")

# A name merely near the `-Vn` shape is nobody's variant, and is read as
# the ordinary full sprite its author wrote it as.
for plain in ("doorframe-VX", "door-V1x", "door-V", "vault", "V2"):
    check(atlas_new.variant_base(plain) is None,
          f"`{plain}` was read as a variant name")
    tiles = atlas_new.all_sprites(OBJECT, sheet(2, {plain: base(column=0, row=0)}))
    check(plain in tiles and tiles[plain]["content"] == [4, 8, 100, 200],
          f"`{plain}` was not carried as the ordinary sprite it is")
check(atlas_new.variant_base("door-V7") == "door",
      "`door-V7` does not name `door` as its base")
check(atlas_new.variant_base("door-lift-L0-V2") == "door-lift-L0",
      "a variant of a compound-named base does not name its base")

# A format that speaks no variant vocabulary reads a `-Vn` name as an
# ordinary name, and the sprite authors its own geometry like any other.
# Nothing derives there, so no name shape is spoken for and a legacy custom
# theme keeps a `door-V1` it may already be carrying (#1069).
NO_VOCABULARY = atlas_new.AtlasSpec(
    atlas="LegacyTheme", tileset=OBJECT.tileset,
    script="generate_object_atlas_new.py", variant_families=False)
legacy = sheet(2, {"door": base(column=0, row=0), "door-V1": base(column=1, row=0)})
carried = atlas_new.all_sprites(NO_VOCABULARY, legacy)
check(carried["door-V1"]["content"] == [4, 8, 100, 200]
      and carried["door-V1"]["cell"] == [1, 0],
      "a `-Vn` sprite in a format that speaks no variant vocabulary was not "
      "carried as the ordinary sprite it was authored as")

# An overlay declares no family: a frame is derived from the wall the Door
# sits in and has no family of pictures to pick from.
overlay = sheet(2, {"door": base(column=0, row=0)})
overlay["overlays"] = {"doorframe-1r-L0": base(column=1, row=0, variants=2)}
text = refused(lambda: atlas_new.all_sprites(OBJECT, overlay),
    "an overlay declaring `variants`")
check("doorframe-1r-L0" in text, f"the overlay count refusal named no frame: "
      f"{text}")

# A sheet with no families at all is unchanged by the pass - which is why
# flipping the vocabulary flag on the shipped atlases moved nothing.
plain_sheet = sheet(2, {"walkway": base(column=0, row=0)})
check(atlas_new.all_sprites(OBJECT, plain_sheet) == plain_sheet["sprites"],
      "a sheet with no families came back changed by the read")

# The shipped atlases, on their own shipped specs: every `-Vn` tile is
# authored, every family's declared count matches the tiles that exist, and
# no authored variant re-declares the geometry it inherits. This is the
# check that the migration left the atlases in the state the format means.
for spec in (OBJECT, AGENT, FURNITURE, SECTOR):
    shipped = atlas_new.load_tileset(spec)
    read = atlas_new.all_sprites(spec, shipped)
    for name in read:
        base_name = atlas_new.variant_base(name)
        if base_name is None:
            continue
        check(base_name in read,
              f"{spec.atlas}: '{name}' names no base that the sheet authors")
        for field in ("content", "offset", "drawn_size"):
            check(read[name][field] == read[base_name][field],
                  f"{spec.atlas}: '{name}' does not carry its base's "
                  f"`{field}`")
    for name, sprite in shipped["sprites"].items():
        if "variants" not in sprite:
            continue
        actual = sum(1 for other in shipped["sprites"]
                     if atlas_new.variant_base(other) == name)
        check(sprite["variants"] == actual,
              f"{spec.atlas}: '{name}' declares {sprite['variants']} variants "
              f"and the sheet authors {actual}")

print("PASS: every atlas tile position is authored, and both readers read it")
