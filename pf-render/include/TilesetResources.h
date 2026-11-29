#pragma once

#include <map>
#include <string>

#include <willpower/application/resourcesystem/Resource.h>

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
