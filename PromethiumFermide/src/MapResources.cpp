#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <game/WorldRuntime.h>

#include <willpower/application/resourcesystem/ResourceManager.h>
#include <willpower/application/resourcesystem/ImageSetResource.h>

#include "Map.h"
#include "MapResources.h"

#include "TilesetResources.h"

namespace pf::application {

namespace {

// One sheet the atlas load step was asked to take up.
struct AtlasRequest {
  std::string name;
  // The Objects atlas is the one sheet the game cannot start without: the
  // object renderer draws a World's Doors, Windows, Lifts and Shuttles at
  // the extents that set declares, so a World with no usable Objects atlas
  // is a World that cannot be drawn at all. Every other sheet - the
  // World's Sector, Agent and Furniture atlases - is recoverable: the
  // canvas paints magenta where the art should be and the game plays on.
  bool mandatory{false};
};

// The pixel sheet behind one held atlas resource (#1133, #1134).
//
// All four World-wide slots hold a tileset now, and a tileset holds no
// pixels: it names the sheet it is cut from through its `ImageSet`
// dependency, and this is where that gets read back out. Both tileset
// types answer here because the question this step asks - "what are the
// pixels behind this name" - is the same question of either, and both
// name their sheet the same way. Which slot a given name belongs to is not
// asked here; the install is where a name in the wrong slot is refused.
//
// A bare `ImageSet` still resolves to itself, which is what a name that
// has not been migrated through the tilesets still draws with.
//
// Returns null for a held resource with no sheet behind it - a World
// record, a Furniture catalogue, a tileset declaring no `ImageSet` -
// which is the caller's cue to report rather than to carry on with a
// sheet that is not there.
std::shared_ptr<wp::application::resourcesystem::ImageSetResource>
sheetOf(wp::application::resourcesystem::ResourcePtr const& held) {
  if (auto const set =
          std::dynamic_pointer_cast<wp::application::resourcesystem::ImageSetResource>(
              held))
    return set;
  if (auto const sheet = pf::render::sectorSheetOf(held)) return sheet;
  return pf::render::objectSheetOf(held);
}

}  // namespace

MapResources::MapResources(
    wp::application::resourcesystem::ResourceManager& manager, wp::Logger* logger)
    : mManager(manager), mLogger(logger) {}

MapResources::~MapResources() {
  try {
    unload();
  } catch (std::exception const& error) {
    // ResourceManager remains the final cleanup owner if state teardown fails.
    try { if (mLogger) mLogger->error(error.what()); } catch (...) {}
  } catch (...) {}
}

void MapResources::scan() {
  mManager.scanLocations();
}

void MapResources::load(std::function<void()> postFunction) {
  if (mMap) return;
  auto map = std::dynamic_pointer_cast<Map>(mManager.getResource("World", "World"));
  if (!map) throw std::runtime_error("World/World must be an Application Map");
  map->getDependentResource("World"); // Validate cleanup's dependency before acquisition.
  mManager.acquireResource(map);
  mMap = std::move(map);
  try {
    mManager.createResource(mMap);
    mManager.loadResource(mMap);
    if (!mMap->getRuntime() || !mManager.isResourceLoaded(mMap))
      throw std::runtime_error("World/World did not finish loading");
    if (postFunction) postFunction();
  } catch (...) {
    unload();
    throw;
  }
}

bool MapResources::holdsAtlas(std::string const& name) const {
  for (auto const& held : mAtlases)
    if (held.name == name) return true;
  return false;
}

bool MapResources::holdsTileset(
    wp::application::resourcesystem::ResourcePtr const& tileset) const {
  for (auto const& held : mTilesets)
    if (held == tileset) return true;
  return false;
}

void MapResources::holdTilesetsFor(wp::application::resourcesystem::ResourcePtr const& sheet) {
  // A tileset resource is composite, and the manager gives a composite
  // resource its dependencies the moment the manifest is scanned. That
  // acquisition has no owner that ever gives it back, so a SectorTileset
  // naming the Sector sheet keeps that sheet loaded from scan until the
  // manager dies - which is not what a World that has finished with its
  // artwork asked for (#1132).
  //
  // This guard answers for the pin by holding it too. Releasing the
  // tileset releases the sheet it pins, so the sheet goes down with the
  // Map exactly as it did before the tileset existed. Only the sheet this
  // guard has actually taken up is covered: a tileset describing some
  // other sheet is nobody's business here, and keeps its own pin.
  //
  // It runs per sheet rather than once at the end of the load step, so a
  // load that fails partway - a mandatory Objects atlas that never came
  // up - still leaves the sheets that did come up answered for on the
  // rollback that follows.
  //
  // Both tileset types are walked. Since #1134 the three object-shaped
  // slots hold `ObjectTileset`s, and each of those pins its sheet from
  // scan time exactly as a `SectorTileset` pins its own, so the guard has
  // to answer for both or the Object, Agent and Furniture sheets stay up
  // after the Map has finished with them.
  for (auto const& type : {pf::render::kSectorTilesetType,
                          pf::render::kObjectTilesetType}) {
    for (auto const& tileset : mManager.getResourcesByType(type)) {
      if (holdsTileset(tileset)) continue;
      if (tileset->getDependentResource(pf::render::kTilesetImageSetDependency) != sheet) continue;
      mManager.acquireResource(tileset);
      mTilesets.push_back(tileset);
    }
  }
}

void MapResources::releaseTilesets() {
  // Given back before the sheets, so the release walks the pin off the
  // sheet while the guard still holds its own acquisition of that sheet
  // and can release it second-hand a moment later.
  for (auto it = mTilesets.rbegin(); it != mTilesets.rend(); ++it) {
    if (!*it) continue;
    // Moved out before anything can throw, so a release that fails cannot
    // leave the same acquisition standing to be released a second time.
    auto tileset = std::move(*it);
    mManager.releaseResource(tileset);
  }
  mTilesets.clear();
}

void MapResources::reportUnusable(std::string const& name,
                                 std::string const& reason) const {
  // A sheet the game could not take up paints magenta where its art should
  // be: visible, but silent about why. The four World-wide slots get a
  // report from the render pass every frame; the load step runs before any
  // frame exists, so this is where a sheet that never came up at all says
  // what went wrong. A recovery nobody is told about is indistinguishable
  // from a sheet that was never asked for.
  if (mLogger) mLogger->error("Atlas '" + name + "' " + reason);
}

std::vector<std::string> MapResources::getAtlasNames() const {
  std::vector<std::string> names;
  names.reserve(mAtlases.size());
  for (auto const& held : mAtlases) names.push_back(held.name);
  return names;
}

void MapResources::loadAtlases() {
  if (!mMap || !mManager.isResourceLoaded(mMap))
    throw std::runtime_error("Atlas post work requires a loaded Map");
  auto const& world = mMap->getRuntime()->world();

  // Every sheet this World draws from, in the order they are taken up.
  //
  // The four World-wide atlas selections are the whole list. Every Layer
  // draws the World's own Sector sheet, so the walk asks the World for
  // nothing per Layer and there is no Layer override to put ahead of the
  // viewport atlases (#1121).
  //
  // A name is asked for once however many places name it, and a name that
  // is also a World-wide slot is held under the stricter of the two rules:
  // the Objects atlas does not stop being mandatory because something
  // named it first.
  std::vector<AtlasRequest> requests;
  auto const ask = [&requests](std::string const& name, bool mandatory) {
    for (auto& existing : requests) {
      if (existing.name != name) continue;
      existing.mandatory = existing.mandatory || mandatory;
      return;
    }
    requests.push_back({name, mandatory});
  };

  ask(world.sectorImageSetResourceName(), false);
  ask(world.objectImageSetResourceName(), true);
  ask(world.agentImageSetResourceName(), false);
  ask(world.furnitureImageSetResourceName(), false);

  for (auto const& request : requests) {
    if (holdsAtlas(request.name)) continue;
    wp::application::resourcesystem::ResourcePtr atlas;
    try {
      atlas = mManager.getResource(request.name);
    } catch (std::exception const& error) {
      if (request.mandatory) throw;
      reportUnusable(request.name, "could not be resolved: " + std::string(error.what()));
      continue;
    }
    // The kind test is on the sheet, not on the held resource, because the
    // two are not the same thing for a tileset-shaped slot: what it holds
    // is a tileset and what this step needs pixels behind is its `ImageSet`
    // (#1133, #1134). A held resource with no sheet behind it - a World
    // record, a Furniture catalogue, a tileset declaring no `ImageSet` -
    // is the same recoverable refusal it always was.
    auto const sheet = atlas ? sheetOf(atlas) : nullptr;
    if (!sheet) {
      // Explicit invalid artwork is recoverable.
      if (request.mandatory)
        throw std::runtime_error(
            "Application atlas must be an ImageSet or a tileset naming one");
      reportUnusable(request.name,
          "is neither an Image set nor a tileset naming an Image set");
      continue;
    }
    sheet->getImage(); // Validate cleanup's dependency before acquisition.
    mManager.acquireResource(atlas);
    mAtlases.push_back({request.name, atlas});
    // Answer for the tileset's scan-time pin as soon as the sheet is up,
    // so a rollback from here on can put the sheet down (#1132).
    holdTilesetsFor(sheet);
    try {
      mManager.createResource(atlas);
      mManager.loadResource(atlas);
      if (!mManager.isResourceLoaded(atlas) || !mManager.isResourceLoaded(sheet)
          || !mManager.isResourceLoaded(sheet->getImage()))
        throw std::runtime_error("Application atlas did not finish loading");
    } catch (std::exception const& error) {
      if (request.mandatory) throw;
      // Reported before the release, so a release that itself throws still
      // leaves the reason on the record. The entry stays standing until the
      // release is through, so a throwing release leaves the acquisition
      // where unload() can find it rather than orphaning it.
      reportUnusable(request.name, "did not finish loading: " + std::string(error.what()));
      mManager.releaseResource(atlas);
      mAtlases.pop_back();
    }
  }
}

void MapResources::unload() {
  releaseTilesets();
  for (auto it = mAtlases.rbegin(); it != mAtlases.rend(); ++it) {
    if (!it->atlas) continue;
    // Moved out before anything can throw, so a release that fails cannot
    // leave the same acquisition standing to be released a second time.
    auto atlas = std::move(it->atlas);
    // The pixels live in the sheet, which for the Sector slot is not the
    // held resource but the `ImageSet` the held tileset names (#1133).
    auto const sheet = sheetOf(atlas);
    auto image = sheet ? sheet->getImage() : nullptr;
    mManager.releaseResource(atlas);
    // Dependent first: the tileset is the thing that names the sheet, so it
    // goes before the sheet it names, and the sheet before the `Image` it
    // cuts its regions from. A held `ImageSet` is its own sheet, so the
    // guard below keeps it from being destroyed twice over.
    if (!mManager.isResourceLoaded(atlas)) mManager.destroyResources({atlas});
    // Only destroyed when no other holder is left standing: a sheet the
    // editor or another consumer still holds outlives this guard.
    if (sheet && sheet != atlas && !mManager.isResourceLoaded(sheet))
      mManager.destroyResources({sheet});
    if (image && !mManager.isResourceLoaded(image)) mManager.destroyResources({image});
  }
  mAtlases.clear();
  if (!mMap) return;
  auto map = std::move(mMap); // Release our acquisition exactly once.
  auto source = map->getDependentResource("World");
  mManager.releaseResource(map);
  // Respect any other consumer's acquisition. With no other owner, destroy
  // created data as well as unloading: the next run must deserialize afresh.
  if (!mManager.isResourceLoaded(map)) {
    map->clearWorldResource();
    mManager.destroyResources({map});
  }
  if (!mManager.isResourceLoaded(source)) mManager.destroyResources({source});
}

}  // namespace pf::application
