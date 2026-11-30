#pragma once

#include <map>
#include <memory>
#include <set>
#include <string>

#include <willpower/application/resourcesystem/Resource.h>

#include "ObjectTileset.h"
#include "SectorTileset.h"

namespace wp::application::resourcesystem
{
	class ResourceManager;
	class ImageSetResource;
}

namespace pf::render
{
	// The names a tileset resource's manifest record is written with. They
	// are the contract between the manifest and the class, so they are said
	// once here rather than once in the manifest, once in the class and once
	// in every check that reads either.
	//
	// The manifest spells them as strings and this header names the same
	// strings; nothing forces the two to agree at compile time, which is why
	// a check reads the shipped manifest and asserts the resource arrives
	// with these dependencies under these ids (#1132).
	inline constexpr char const* kSectorTilesetType{ "SectorTileset" };
	// The object-shaped sibling (#1134). The Objects, Agent and Furniture
	// slots draw from a resource of this type; the Sector slot draws from
	// `SectorTileset` and nothing else accepts it.
	inline constexpr char const* kObjectTilesetType{ "ObjectTileset" };
	inline constexpr char const* kTilesetContentDependency{ "Content" };
	inline constexpr char const* kTilesetImageSetDependency{ "ImageSet" };

	// The pixel sheet a Sector slot resource draws from (#1133).
	//
	// A `SectorTileset` answers with the `ImageSet` its manifest pairs it
	// with under the `ImageSet` dependency. The tileset names the sheet and
	// does not own it, so this looks the dependency up rather than handing
	// back a copy: the sheet stays one resource with one decoded image,
	// however many things ask about it.
	//
	// A null answer means the resource handed in is not a `SectorTileset`,
	// or declares no `ImageSet`, or declares one that resolves to nothing.
	// That is the caller's cue to report the pairing as broken, not to
	// guess at a sheet.
	std::shared_ptr<wp::application::resourcesystem::ImageSetResource>
		sectorSheetOf(
			std::shared_ptr<wp::application::resourcesystem::Resource> const& slot);

	// The Sector TileSet as a resource (spec #1129, this step #1132).
	//
	// A tileset used to be a file the renderer opened. It is now a thing the
	// resource manager knows about: it is listed, it is typed, it can be
	// depended on, and it is handed its own content rather than going out
	// to fetch it.
	//
	// It is composite, and being composite is the whole design. The record
	// that declares it names no file of its own; it names two dependencies.
	// `Content` is a `TextFile` holding the authored tileset YAML, and
	// `ImageSet` is the pixel sheet those semantics are drawn from. The
	// manager reads the text, the tileset parses what it was handed, and no
	// part of this class touches a filesystem path. That is what makes a
	// reload of the text a reload of the tileset, and what makes the
	// pairing between a tileset and its sheet a dependency the resource
	// manager enforces instead of a registry file hoping for the best.
	//
	// The two dependencies are not symmetric here. `Content` is read at
	// create time because the tileset cannot exist without parsing something.
	// `ImageSet` is not: which pixels a tileset is paired with says nothing
	// about whether the tileset is well formed, and the check that needs
	// both - that the tileset's regions fit the sheet - belongs to the
	// install, where the sheet is actually in hand (#1133). This class
	// carries the dependency and reads nothing from it.
	//
	// The type carries the sector/object distinction rather than a `kind`
	// field, so a sector tileset wired into an object slot is a failed cast
	// at the install rather than a string compared too late (#1134).
	class SectorTilesetResource final : public wp::application::resourcesystem::Resource
	{
	public:
		SectorTilesetResource(std::string const& name, std::string const& namesp,
			std::string const& source, std::map<std::string, std::string> const& tags,
			wp::application::resourcesystem::ResourceLocation* location);

		// The authored tileset as this resource parsed it. Valid from the end
		// of create() to the start of destroy(); before create() it is the
		// empty set, which is how "not read yet" looks from outside, and is
		// never a half-parsed anything because a refusal leaves nothing behind.
		AuthoredSectorTileset const& tileset() const { return mTileset; }

	private:
		void create(wp::application::resourcesystem::DataStreamPtr data,
			wp::application::resourcesystem::ResourceManager* manager) override;
		void destroy() override;

		AuthoredSectorTileset mTileset;
	};

	// The pixel sheet an object-shaped slot resource draws from (#1134).
	//
	// The same question `sectorSheetOf()` answers, asked of the other tileset
	// type: which `ImageSet` does this tileset's manifest pair it with. A
	// null answer means the resource handed in is not an `ObjectTileset`,
	// declares no `ImageSet`, or declares one that resolves to nothing.
	//
	// It is a separate function rather than one that takes either type
	// because the answer must not be available to a tileset of the wrong
	// shape. Handing the Sector slot's sheet to an object install is exactly
	// the mispairing this ticket exists to make impossible, and one function
	// that would have answered for both types is one function that could.
	std::shared_ptr<wp::application::resourcesystem::ImageSetResource>
		objectSheetOf(
			std::shared_ptr<wp::application::resourcesystem::Resource> const& slot);

	// Re-reads one tileset and everything it is made of, deepest first, in
	// the order a refresh has to happen in (#1134).
	//
	// The order is not arbitrary and it is the whole of what this function
	// is for. The `Image` is the resource holding the decoded file, so it
	// goes before the `ImageSet` that points at it: refreshing only the set
	// would re-read the region definitions and leave the pixels exactly as
	// they were. The `Content` `TextFile` goes before the tileset that
	// parses it, because the tileset re-parses whatever its content is
	// holding at the moment it is created, and refreshing the tileset over a
	// stale text resource would re-parse the bytes that were already there
	// and call the reload a success.
	//
	// `refreshed` is the set of resources the caller's pass has already
	// refreshed, keyed by resource identity. Each resource is refreshed at
	// most once across the pass, which is what lets several tilesets cut
	// from one `Image` share the read instead of decoding the same file
	// once per tileset. Every resource this touches is added to the set,
	// including the tileset itself.
	//
	// The tileset's declared dependency list is not walked; both
	// dependencies are known here because a tileset declares exactly two,
	// which is also why a tileset that grew a third would have to have the
	// list below grown with it. `refreshWithDependencies()` (#1136) is the
	// generic walk that reads the declared list instead of knowing it, and
	// #1137 moves this call over to it; this function exists until then
	// because the reload seam still drives the tileset-shaped version.
	//
	// Throws when `tileset` is neither tileset type, or names no sheet, or
	// names a sheet with no decoded image behind it.
	void refreshTilesetChain(
		wp::application::resourcesystem::ResourceManager& manager,
		std::shared_ptr<wp::application::resourcesystem::Resource> const& tileset,
		std::set<wp::application::resourcesystem::Resource*>& refreshed);

	// The object-shaped TileSet as a resource (#1134, spec #1129).
	//
	// Built the way `SectorTilesetResource` is built and for the same
	// reasons: composite, two dependencies, no file of its own, the parse
	// done by the loader that owns every refusal. What differs is which
	// loader it calls and what it holds afterwards - an `AuthoredObjectTileset`
	// carries drawn sizes and render offsets per tile where the sector set
	// carries surfaces, overlays and boundary strips.
	//
	// The three object-shaped viewport slots - Objects, Agent and Furniture -
	// each name one of these. They are one type rather than three because the
	// renderer asks all three the same question of their artwork and gets the
	// same answer shape; what distinguishes them is which sheet each is
	// paired with, which is a fact about the manifest, not about the class.
	//
	// The type is the whole of the sector/object distinction. A sector
	// tileset pointed at an object slot fails the cast at the install, and
	// an object tileset pointed at the Sector slot fails the same way seen
	// from the other side. Nothing compares a `kind` field to decide, and
	// there is no `kind` field to compare: content says what it is by which
	// type the manifest declares it.
	class ObjectTilesetResource final : public wp::application::resourcesystem::Resource
	{
	public:
		ObjectTilesetResource(std::string const& name, std::string const& namesp,
			std::string const& source, std::map<std::string, std::string> const& tags,
			wp::application::resourcesystem::ResourceLocation* location);

		// The authored tileset as this resource parsed it. Same lifetime as
		// the sector resource's: empty before create(), full after it, empty
		// again after destroy().
		AuthoredObjectTileset const& tileset() const { return mTileset; }

	private:
		void create(wp::application::resourcesystem::DataStreamPtr data,
			wp::application::resourcesystem::ResourceManager* manager) override;
		void destroy() override;

		AuthoredObjectTileset mTileset;
	};

	// Registers the tileset resource types with a resource manager. The
	// application's own `registerApplicationResourceTypes()` calls this
	// beside the project's other resource types (#1132).
	//
	// It is a separate entry point rather than a class in the application's
	// resource module because the tileset resource belongs with the code
	// that consumes it. pf-render does not link the application's resource
	// module and must not start; the render module owns the class, and the
	// application owns the decision to register it.
	void registerTilesetResourceTypes(wp::application::resourcesystem::ResourceManager& manager);
}
