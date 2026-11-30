#!/usr/bin/env python3
"""The generator reads the sheet and the tileset pairing out of the
manifest, not out of the TileSet (#1141).

The TileSet used to carry an `image:` field naming the sheet PNG, and the
generator checked that file. The application never read it: it loads the
`Image` record the atlas's `ImageSet` depends on. So the check verified
the file the TileSet claimed rather than the file that gets loaded, and
the two could disagree with nothing saying so. The field is gone and the
generator now walks the manifest instead:

    atlas -> `ImageSet` -> `Image` dependency -> that record's `location`

and, back down the other edge, the one the author writes by hand:

    atlas <- `ImageSet` dependency <- tileset resource
           -> `Content` dependency -> `TextFile` -> `location`

Every hop is a named failure. A sheet that is not where the manifest
says, a tileset resource that is missing, and a `Content` that points at
some other YAML each stop the generator before the application is ever
run, which is the point of checking at generation time rather than at
draw time.

The generator still emits only the region block. The `TextFile` and
tileset records this walks are the author's, and `--write` leaves them
alone; that is asserted here too, because a generator that "helpfully"
wrote the records it reads would be a generator an author cannot correct.
"""

from __future__ import annotations

import contextlib
import io
import pathlib
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import atlas_new  # noqa: E402
from PIL import Image  # noqa: E402
from generate_agent_atlas_new import SPEC as AGENT  # noqa: E402
from generate_furniture_atlas_new import SPEC as FURNITURE  # noqa: E402
from generate_object_atlas_new import SPEC as OBJECT  # noqa: E402
from generate_sector_atlas_new import SPEC as SECTOR  # noqa: E402

TILE_WIDTH, TILE_HEIGHT = 128, 320
SHEET = (2 * TILE_WIDTH, TILE_HEIGHT)

ATLAS = "TestAtlas"
IMAGE_RESOURCE = "TestAtlasImage"
CONTENT_RESOURCE = "TestTilesetYaml"
TILESET_RESOURCE = "TestAtlasTiles"
TILESET_FILE = "test.tileset.yaml"
TEST_SCRIPT = "generate_test_atlas_new.py"

failures: list[str] = []


def check(condition: bool, message: str) -> None:
    if not condition:
        failures.append(message)


def refused(fn, expectation: str) -> str:
    """The refusal text for a fixture the rule must not accept."""
    try:
        fn()
    except SystemExit as exit_:
        text = str(exit_.code)
        check(text != "", f"{expectation}: the refusal carried no message")
        return text
    raise SystemExit(f"FAIL: {expectation}: the fixture was accepted")


@contextlib.contextmanager
def patched_manifest(path: pathlib.Path):
    """Point the generator's manifest at a temp file for the block.

    Every read the generator makes - the sheet resolution, the wiring
    check, the region comparison - goes through `atlas_new.MANIFEST`, so
    redirecting that one global redirects the whole generator.
    """
    saved = atlas_new.MANIFEST
    atlas_new.MANIFEST = path
    try:
        yield
    finally:
        atlas_new.MANIFEST = saved


def tileset_yaml() -> str:
    """A conforming two-tile version 2 tileset that names no sheet."""
    return "\n".join([
        "version: 2",
        f"size: [{SHEET[0]}, {SHEET[1]}]",
        f"tile_size: [{TILE_WIDTH}, {TILE_HEIGHT}]",
        "sprites:",
        "  hatch:",
        "    cell: [0, 0]",
        f"    content: [0, 0, {TILE_WIDTH}, {TILE_HEIGHT}]",
        "    offset: [0.0, 0.0]",
        "    drawn_size: [1.0, 1.0]",
        "  panel:",
        "    cell: [1, 0]",
        f"    content: [0, 0, {TILE_WIDTH}, {TILE_HEIGHT}]",
        "    offset: [0.0, 0.0]",
        "    drawn_size: [1.0, 1.0]",
    ]) + "\n"


def regions() -> list[tuple[str, int, int, int, int]]:
    """The two regions the fixture authors, in the order the block emits."""
    return sorted([
        ("hatch", 0, 0, TILE_WIDTH, TILE_HEIGHT),
        ("panel", TILE_WIDTH, 0, TILE_WIDTH, TILE_HEIGHT),
    ])


def image_record(*, name: str = IMAGE_RESOURCE, location: str = "sheet.png",
                type_: str = atlas_new.IMAGE_TYPE,
                location_written: bool = True) -> str:
    lines = [f'    - type: "{type_}"', f'      name: "{name}"']
    if location_written:
        lines.append(f'      location: "{location}"')
    return "\n".join(lines)


def image_set_record(*, atlas: str = ATLAS, image_ref: str | None = IMAGE_RESOURCE,
                     type_: str = atlas_new.IMAGE_SET_TYPE,
                     entries: list[tuple[str, int, int, int, int]] | None = None,
                     begin: str | None = None) -> str:
    lines = [f'    - type: "{type_}"', f'      name: "{atlas}"']
    if image_ref is not None:
        lines += [
            "      DependentResources:",
            "        DependentResource:",
            f'          id: "{atlas_new.IMAGE_DEPENDENCY}"',
            f'          ref: "{image_ref}"',
        ]
    lines += [
        "      Definitions:",
        "        Definition:",
        "          Images:",
        "            Image:",
    ]
    if begin is not None:
        # The marker the generator matches on, which carries the TileSet's
        # own path string; only the `--write` fixture needs a block that
        # can be rewritten.
        lines.append(f"              {begin}")
    for name, x, y, width, height in (regions() if entries is None else entries):
        lines.append(f'              - {{ name: "{name}", x: "{x}", y: "{y}", '
                     f'width: "{width}", height: "{height}" }}')
    lines.append(f"              {atlas_new.END}")
    return "\n".join(lines)


def text_file_record(*, name: str = CONTENT_RESOURCE,
                    location: str | None = TILESET_FILE,
                    type_: str = atlas_new.TEXT_FILE_TYPE) -> str:
    lines = [f'    - type: "{type_}"', f'      name: "{name}"']
    if location is not None:
        lines.append(f'      location: "{location}"')
    return "\n".join(lines)


def tileset_resource_record(*, name: str = TILESET_RESOURCE,
                           type_: str = "ObjectTileset",
                           content_ref: str | None = CONTENT_RESOURCE,
                           image_set_ref: str | None = ATLAS) -> str:
    lines = [f'    - type: "{type_}"', f'      name: "{name}"']
    deps = []
    if content_ref is not None:
        deps.append(f'          - {{ id: "{atlas_new.CONTENT_DEPENDENCY}", '
                   f'ref: "{content_ref}" }}')
    if image_set_ref is not None:
        deps.append(f'          - {{ id: "{atlas_new.IMAGE_SET_DEPENDENCY}", '
                   f'ref: "{image_set_ref}" }}')
    if deps:
        lines += ["      DependentResources:", "        DependentResource:"] + deps
    return "\n".join(lines)


def manifest_text(*records: str) -> str:
    return "Resources:\n  Resource:\n" + "\n".join(records) + "\n"


def shipped_shape() -> str:
    """The whole chain, spelled the way `resources/Resources.yaml` spells it."""
    return manifest_text(image_record(), image_set_record(), text_file_record(),
                        tileset_resource_record())


def spec_for(tileset_path: pathlib.Path) -> atlas_new.AtlasSpec:
    """A generator spec pointed at a temp tileset. `AtlasSpec.tileset_path`
    resolves an absolute path to itself, so the whole generator runs
    against the temp tree."""
    return atlas_new.AtlasSpec(
        atlas=ATLAS,
        tileset=str(tileset_path),
        script=TEST_SCRIPT,
    )


def run_generator(mode: str, spec: atlas_new.AtlasSpec) -> tuple[int, str]:
    """The generator exactly as CI and the author run it. The manifest it
    reads is whatever the enclosing `patched_manifest` points at."""
    saved_argv = sys.argv
    out, err = io.StringIO(), io.StringIO()
    try:
        sys.argv = ["generate_test_atlas_new.py", mode]
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = atlas_new.run(spec)
    except SystemExit as exit_:
        code = exit_.code if isinstance(exit_.code, int) else 1
        if isinstance(exit_.code, str):
            err.write(exit_.code)
    finally:
        sys.argv = saved_argv
    return code, out.getvalue() + err.getvalue()


def build_tree(root: pathlib.Path, *, manifest: str,
              image_location: str = "sheet.png",
              paint: bool = True) -> tuple[atlas_new.AtlasSpec, pathlib.Path]:
    """A temp tree holding the tileset, the manifest, and - when `paint`
    says so - a sheet of the size the tileset states at `image_location`."""
    tileset_path = root / TILESET_FILE
    tileset_path.write_text(tileset_yaml(), encoding="utf-8")
    manifest_path = root / "Resources.yaml"
    manifest_path.write_text(manifest, encoding="utf-8")
    spec = spec_for(tileset_path)
    if paint:
        target = manifest_path.parent / image_location
        target.parent.mkdir(parents=True, exist_ok=True)
        atlas_new.render_placeholder(spec, atlas_new.load_tileset(spec)).save(
            target)
    return spec, manifest_path


# --- The sheet comes from the manifest -------------------------------------
#
# The tileset is `test.tileset.yaml` and the sheet is `sheet.png`: nothing
# links the two by name, so a passing check could only have got the path
# from the manifest's `Image` record.
with tempfile.TemporaryDirectory(prefix="pf-tileset-wiring-") as tmp:
    root = pathlib.Path(tmp)
    spec, manifest = build_tree(root, manifest=shipped_shape())
    with patched_manifest(manifest):
        code, output = run_generator("--check", spec)
        check(code == 0, f"the wired fixture failed its check (exit {code}): "
                        f"{output.strip()}")
        name, path = atlas_new.sheet_image(spec, atlas_new.load_manifest())
        check(name == IMAGE_RESOURCE and path == root / "sheet.png",
              f"the generator resolved the sheet to '{name}' at {path}, "
              f"expected '{IMAGE_RESOURCE}' at {root / 'sheet.png'}")

        # The same tileset and the same sheet bytes, a different declared
        # home. The check follows the manifest and still passes; a
        # generator still reading the tileset would be looking for a file
        # that is not there.
        (root / "artwork").mkdir()
        (root / "sheet.png").rename(root / "artwork" / "elsewhere.png")
        manifest.write_text(manifest_text(
            image_record(location="artwork/elsewhere.png"),
            image_set_record(), text_file_record(),
            tileset_resource_record()), encoding="utf-8")
        code, output = run_generator("--check", spec)
        check(code == 0,
              f"the check did not follow the manifest's new `Image` location "
              f"(exit {code}): {output.strip()}")
        check(atlas_new.sheet_image(spec, atlas_new.load_manifest())[1]
              == root / "artwork" / "elsewhere.png",
              "the generator resolved a sheet other than the one the manifest "
              "names")

        # The size check runs on that resolved file. A sheet of another
        # size under the declared path fails, and says which file and both
        # sizes.
        Image.new("RGBA", (TILE_WIDTH, TILE_HEIGHT), (0, 0, 255, 255)).save(
            root / "artwork" / "elsewhere.png")
        code, output = run_generator("--check", spec)
        check(code != 0,
              "a manifest-resolved sheet of the wrong size passed the check")
        check(f"{SHEET[0]}x{SHEET[1]}" in output
              and f"{TILE_WIDTH}x{TILE_HEIGHT}" in output,
              f"the size failure did not state both sizes: {output.strip()}")
        check("elsewhere.png" in output,
              f"the size failure did not name the manifest-resolved file: "
              f"{output.strip()}")

        # And a declared sheet that is simply not there fails by name
        # rather than being skipped.
        (root / "artwork" / "elsewhere.png").unlink()
        code, output = run_generator("--check", spec)
        check(code != 0, "a missing manifest-resolved sheet passed the check")
        check("missing" in output,
              f"the missing-sheet failure did not say the sheet is missing: "
              f"{output.strip()}")

# --- The tileset pairing is checked ---------------------------------------
#
# Each row is one broken hop of the hand-written wiring, and the reason
# the generator has to give for it.
WIRING_CASES = [
    # tag, the records the manifest holds, the phrase the failure must say
    ("no-tileset-record",
     lambda: manifest_text(image_record(), image_set_record(),
                          text_file_record()),
     "no `SectorTileset` or `ObjectTileset` resource names the 'TestAtlas'"),
    ("tileset-points-at-another-sheet",
     lambda: manifest_text(
         image_record(), image_set_record(), text_file_record(),
         tileset_resource_record(image_set_ref="SomeOtherAtlas")),
     "no `SectorTileset` or `ObjectTileset` resource names the 'TestAtlas'"),
    ("tileset-is-not-a-tileset",
     lambda: manifest_text(
         image_record(), image_set_record(), text_file_record(),
         tileset_resource_record(type_="FurnitureCatalogue")),
     "no `SectorTileset` or `ObjectTileset` resource names the 'TestAtlas'"),
    ("tileset-with-no-content",
     lambda: manifest_text(image_record(), image_set_record(), text_file_record(),
                          tileset_resource_record(content_ref=None)),
     "declares no `Content` dependency"),
    ("content-not-registered",
     lambda: manifest_text(image_record(), image_set_record(), text_file_record(),
                          tileset_resource_record(content_ref="NowhereYaml")),
     "registers no such resource"),
    ("content-is-not-a-text-file",
     lambda: manifest_text(image_record(), image_set_record(),
                          text_file_record(type_="LuaScript"),
                          tileset_resource_record()),
     "resolves to `LuaScript`, not a `TextFile`"),
    ("content-has-no-location",
     lambda: manifest_text(image_record(), image_set_record(),
                          text_file_record(location=None),
                          tileset_resource_record()),
     "declares no `location`"),
    ("content-points-at-another-file",
     lambda: manifest_text(image_record(), image_set_record(),
                          text_file_record(location="textures/other.tileset.yaml"),
                          tileset_resource_record()),
     "is not the TileSet this generator is authoring"),
    ("two-tilesets-one-sheet",
     lambda: manifest_text(
         image_record(), image_set_record(), text_file_record(),
         tileset_resource_record(),
         tileset_resource_record(name="OtherAtlasTiles")),
     "each name the 'TestAtlas' `ImageSet`"),
]

for tag, records, reason in WIRING_CASES:
    with tempfile.TemporaryDirectory(prefix=f"pf-tileset-wiring-{tag}-") as tmp:
        root = pathlib.Path(tmp)
        spec, manifest = build_tree(root, manifest=records())
        with patched_manifest(manifest):
            code, output = run_generator("--check", spec)
            check(code != 0,
                  f"{tag}: a broken wiring passed the generator's check "
                  f"(exit {code}): {output.strip()}")
            check(reason in output,
                  f"{tag}: the failure did not give the named reason "
                  f"'{reason}': {output.strip()}")
            check(ATLAS in output,
                  f"{tag}: the failure did not name the atlas: "
                  f"{output.strip()}")

# The other half of the same walk: a sheet whose own hops are broken.
SHEET_CASES = [
    ("no-image-set",
     lambda: manifest_text(image_record(), text_file_record(),
                          tileset_resource_record()),
     f"no '{ATLAS}' resource is registered"),
    ("image-set-wrong-type",
     lambda: manifest_text(image_record(),
                          image_set_record(type_=atlas_new.TEXT_FILE_TYPE),
                          text_file_record(), tileset_resource_record()),
     "not the `ImageSet` this generator fills"),
    ("no-image-dependency",
     lambda: manifest_text(image_record(), image_set_record(image_ref=None),
                          text_file_record(), tileset_resource_record()),
     "declares no `Image` dependency"),
    ("image-not-registered",
     lambda: manifest_text(image_record(name="OtherImage"), image_set_record(),
                          text_file_record(), tileset_resource_record()),
     "registers no such resource"),
    ("image-wrong-type",
     lambda: manifest_text(image_record(type_=atlas_new.TEXT_FILE_TYPE),
                          image_set_record(), text_file_record(),
                          tileset_resource_record()),
     "not the `Image` the 'TestAtlas' `ImageSet` depends on"),
    ("image-has-no-location",
     lambda: manifest_text(
         image_record(location_written=False), image_set_record(),
         text_file_record(), tileset_resource_record()),
     "declares no `location`"),
]

for tag, records, reason in SHEET_CASES:
    with tempfile.TemporaryDirectory(prefix=f"pf-tileset-wiring-{tag}-") as tmp:
        root = pathlib.Path(tmp)
        spec, manifest = build_tree(root, manifest=records(), paint=False)
        with patched_manifest(manifest):
            text = refused(
                lambda: atlas_new.sheet_image(spec, atlas_new.load_manifest()),
                f"{tag}: the broken sheet hop")
            check(reason in text,
                  f"{tag}: the refusal did not give the named reason "
                  f"'{reason}': {text}")
            code, output = run_generator("--check", spec)
            check(code != 0,
                  f"{tag}: `--check` got past a sheet that cannot be resolved "
                  f"(exit {code}): {output.strip()}")

# --- The TileSet names no sheet ------------------------------------------
#
# The field is gone from the format, and a file that still carries it is
# refused rather than quietly ignored: an author who left one behind gets
# told where the sheet is actually declared.
with tempfile.TemporaryDirectory(prefix="pf-tileset-wiring-image-field-") as tmp:
    root = pathlib.Path(tmp)
    tileset_path = root / TILESET_FILE
    tileset_path.write_text(tileset_yaml().replace(
        "version: 2\n", "version: 2\nimage: invented.png\n"), encoding="utf-8")
    text = refused(lambda: atlas_new.load_tileset(spec_for(tileset_path)),
                  "a tileset still carrying `image:`")
    check("`image` is not a TileSet field" in text,
          f"a tileset carrying `image:` was refused without naming the field: "
          f"{text}")
    check(ATLAS in text and "`Image`" in text,
          f"the refusal did not say where the sheet is declared instead: {text}")

# --- The generator writes the region block and nothing else --------------
#
# The records it reads are the author's. `--write` regenerates the sheet
# and rewrites the block between the markers; every other line of the
# manifest comes back byte for byte.
with tempfile.TemporaryDirectory(prefix="pf-tileset-wiring-write-") as tmp:
    root = pathlib.Path(tmp)
    # A block that is wrong on purpose, so the rewrite has something to do.
    spec = spec_for(root / TILESET_FILE)
    wrong = image_set_record(entries=[("hatch", 0, 0, TILE_WIDTH, TILE_HEIGHT)],
                             begin=spec.begin_marker)
    before = manifest_text(image_record(), wrong, text_file_record(),
                          tileset_resource_record())
    spec, manifest = build_tree(root, manifest=before, paint=False)
    with patched_manifest(manifest):
        code, output = run_generator("--write", spec)
        check(code == 0, f"`--write` failed (exit {code}): {output.strip()}")

        after = manifest.read_text(encoding="utf-8")
        check(len(after.split("\n")) > len(before.split("\n")),
              "`--write` did not grow the block back to the two authored tiles")

        def lines_of(text: str, needle: str) -> list[str]:
            return [line for line in text.split("\n") if needle in line]

        for record in (f'name: "{IMAGE_RESOURCE}"', f'name: "{CONTENT_RESOURCE}"',
                      f'name: "{TILESET_RESOURCE}"'):
            check(lines_of(before, record) == lines_of(after, record),
                  f"`--write` changed the hand-written lines carrying "
                  f"{record}: {lines_of(before, record)} -> "
                  f"{lines_of(after, record)}")
        check(after.count(f'name: "{ATLAS}"') == 1
              and after.count(atlas_new.END) == 1,
              "`--write` duplicated or lost the atlas's own generated block")

        # The sheet landed where the manifest says, at the size the tileset
        # states, and nothing else was written anywhere in the tree.
        written = root / "sheet.png"
        check(written.is_file(),
              "`--write` did not write the sheet at the manifest's `Image` "
              "location")
        with Image.open(written) as sheet:
            check(sheet.size == SHEET,
                  f"`--write` wrote a {sheet.size[0]}x{sheet.size[1]} sheet, "
                  f"the tileset states {SHEET[0]}x{SHEET[1]}")
        strays = sorted(stray.name for stray in root.rglob("*.png")
                       if stray != written)
        check(not strays,
              "`--write` wrote sheets other than the one the manifest names: "
              f"{strays}")
        code, output = run_generator("--check", spec)
        check(code == 0,
              f"the tree `--write` produced does not pass `--check` "
              f"(exit {code}): {output.strip()}")

        # A manifest that declares the sheet inside a directory that does
        # not exist is refused rather than having a place built for it:
        # the generator writes where the application will look, and a
        # directory it invented is a second answer to the same question.
        manifest.write_text(manifest_text(
            image_record(location="nowhere/sheet.png"), image_set_record(),
            text_file_record(), tileset_resource_record()), encoding="utf-8")
        code, output = run_generator("--write", spec)
        check(code != 0,
              f"`--write` got past a sheet location that is no directory "
              f"(exit {code}): {output.strip()}")
        check("does not exist" in output,
              f"the refusal did not say the declared directory is missing: "
              f"{output.strip()}")
        check(not (root / "nowhere").exists(),
              "`--write` built the directory the manifest declared instead of "
              "refusing it")

# The emitted block is regions and markers only: no resource record of any
# kind, which is what keeps the text-resource and tileset entries the
# author's own work.
block = atlas_new.manifest_block(spec_for(pathlib.Path("x.tileset.yaml")),
                               regions())
check(all("- type:" not in line and "DependentResource" not in line
          and "location" not in line for line in block),
      f"the emitted block carries a resource record: {block}")
check(block[0] == spec_for(pathlib.Path("x.tileset.yaml")).begin_marker
      and block[-1] == atlas_new.END,
      "the emitted block lost its begin or end marker")
check(len(block) == len(regions()) + 2,
      f"the emitted block is {len(block)} lines for {len(regions())} regions "
      "plus two markers")

# --- The shipped manifest passes for all four generated atlases ----------
shipped = atlas_new.load_manifest()
for spec in (SECTOR, AGENT, OBJECT, FURNITURE):
    code, output = run_generator("--check", spec)
    check(code == 0,
          f"the shipped manifest fails {spec.atlas}'s check (exit {code}): "
          f"{output.strip()}")
    pairing = atlas_new.tileset_record(spec, shipped)
    content = atlas_new.resource_named(
        shipped,
        atlas_new.dependencies_of(pairing)[atlas_new.CONTENT_DEPENDENCY])
    check(content is not None
          and content.get("location") == atlas_new.authored_location(spec),
          f"{spec.atlas}'s tileset '{pairing.get('name')}' reads "
          f"'{content.get('location') if content else None}', not the "
          f"'{atlas_new.authored_location(spec)}' this generator authors")
    check(atlas_new.sheet_image(spec, shipped)[1].is_file(),
          f"{spec.atlas}'s manifest-resolved sheet is not on disk")

if failures:
    for failure in failures:
        print(f"FAIL: {failure}")
    raise SystemExit(1)

print("PASS: the generator resolves the sheet and the tileset pairing from "
      "the manifest, and fails every broken hop by name")
