#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <willpower/application/resourcesystem/Resource.h>

#include "Application.h"

namespace pf::application {
class Map;

// Controller owns this guard; ResourceManager outlives Controller's states.
// Children borrow it through StateTransitionData::userData.
class PF_APPLICATION_API MapResources final {
  // One atlas this guard holds: the name it was asked for, and the resource
  // taken up under it. The name travels with the resource because the load
  // step deduplicates by name - one sheet named twice is one acquisition -
  // and a held list that cannot say which sheet each entry is cannot be
  // checked against the World that named it.
  struct HeldAtlas {
    std::string name;
    wp::application::resourcesystem::ResourcePtr atlas;
  };

  wp::application::resourcesystem::ResourceManager& mManager;
  wp::Logger* mLogger;
  std::shared_ptr<Map> mMap;
  // The atlases taken up so far, in acquisition order. The World's four
  // atlas selections are a list rather than four fixed slots because they
  // are four names the World chose, not four names the guard knows, and a
  // World may name the same resource for more than one of them. The Sector
  // sheet comes first, so the reverse walk in unload() puts it down last -
  // the surface every Layer of the World draws, and the last thing still
  // standing when the World comes down.
  std::vector<HeldAtlas> mAtlases;
  // The tilesets taken up beside the sheets they describe, in acquisition
  // order.
  //
  // A composite resource acquires what it depends on the moment the
  // manifest is scanned, long before any Map exists. A SectorTileset that
  // names the Sector sheet therefore holds that sheet from scan onward,
  // and a MapUnload on its own could never put it down: the release would
  // leave the scan-time reference standing and the sheet would stay loaded
  // with the World gone. This guard takes the same acquisition the tileset
  // got at scan time and hands it back with the rest of the map's artwork,
  // so the sheet's lifetime keeps following the Map and not the manifest
  // (#1132).
  std::vector<wp::application::resourcesystem::ResourcePtr> mTilesets;

  bool holdsAtlas(std::string const& name) const;
  bool holdsTileset(wp::application::resourcesystem::ResourcePtr const& tileset) const;
  // Takes up every tileset that draws from this sheet, so that the pin the
  // manifest scan put on it has an owner that can give it back.
  void holdTilesetsFor(wp::application::resourcesystem::ResourcePtr const& sheet);
  void releaseTilesets();
  void reportUnusable(std::string const& name, std::string const& reason) const;

public:
  explicit MapResources(wp::application::resourcesystem::ResourceManager& manager,
                        wp::Logger* logger = nullptr);
  ~MapResources();
  MapResources(MapResources const&) = delete;
  MapResources& operator=(MapResources const&) = delete;

  Map* getMap() const { return mMap.get(); }

  // The atlas names held right now, in the order they were taken up. A
  // name asked for twice appears once: the guard acquires it once and
  // releases it once.
  std::vector<std::string> getAtlasNames() const;

  void scan();
  // Run graphics-dependent post work after the World has finished loading.
  // Any post-work failure rolls back the entire MapLoad acquisition.
  void load(std::function<void()> postFunction = {});
  void loadAtlases();
  void unload();
};

}  // namespace pf::application
