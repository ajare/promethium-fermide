// The TileSets as resources (#1132, #1134, spec #1129).
//
// The sector set came first and the object-shaped set was built beside it
// on the same shape, so everything below said first about `SectorTileset`
// is said again about `ObjectTileset` by the same code paths.
//
// There are two interesting things this file does, and one of them is the
// absence of the third.
//
// The first is where the bytes come from. `create()` is handed a data
// stream by the manager and refuses it: a tileset record declares no file,
// so there is nothing for the manager to have read on its behalf, and a
// resource that could be fed content two ways is a resource with two
// answers to where it came from. The text arrives through the `Content`
// dependency, which the manager has already created by the time this runs.
//
// The second is that the parse is not this class's work. `AuthoredSector-
// Tileset::loadFromText()` is the loader - the same one a check reads the
// authored file through, and the one that owns every refusal (#1131). What
// this class adds to a refusal is a name: the resource's own, passed as
// the loader's `source`, because the resource is the thing that read the
// text and is therefore the thing an author should be told to go and look
// at.
//
// The third thing is the one that is missing. Nothing here opens a file.
// Not for the tileset, not for the sheet, not to check that something
// exists first. The renderer used to open the tileset file itself, which
// is why the resource manager could not see it, list it, reload it or type
// it. A resource that reads its own bytes is a resource that has stepped
// back outside the system that exists to hand it bytes, so the absence is
// the point and is checked for as one (#1132).

#include "TilesetResources.h"

#include <memory>
#include <set>
#include <stdexcept>
#include <utility>

#include <willpower/application/resourcesystem/ResourceManager.h>
#include <willpower/application/resourcesystem/ResourceExceptions.h>
#include <willpower/application/resourcesystem/ResourceFactory.h>
#include <willpower/application/resourcesystem/TextFileResource.h>
#include <willpower/application/resourcesystem/ImageResource.h>
#include <willpower/application/resourcesystem/ImageSetResource.h>

namespace pf::render
{
	namespace
	{
		namespace resources = wp::application::resourcesystem;

		// The manifest type name to class binding. One template, one line of
		// registration per type, and nothing held by the factory but the
		// name it was registered under - the same shape every other project
		// resource uses.
		template <typename ResourceType>
		class Factory final : public resources::ResourceFactory
		{
		public:
			explicit Factory(std::string type) : ResourceFactory(std::move(type)) {}

			resources::Resource* createResource(std::string const& name,
				std::string const& namesp, std::string const& source,
				std::map<std::string, std::string> const& tags,
				resources::ResourceLocation* location) override
			{
				return new ResourceType(name, namesp, source, tags, location);
			}
		};
	}

	SectorTilesetResource::SectorTilesetResource(std::string const& name,
		std::string const& namesp, std::string const& source,
		std::map<std::string, std::string> const& tags,
		resources::ResourceLocation* location)
		: Resource(name, namesp, kSectorTilesetType, source, tags, location)
	{
	}

	void SectorTilesetResource::create(resources::DataStreamPtr data,
		resources::ResourceManager*)
	{
		// Composite, and checked as composite. The manager forces a
		// composite record's source empty, so a stream reaching here means
		// the record grew a `location` while still declaring dependencies,
		// and the content it carries is content this resource was not told
		// to read. Refused rather than ignored: an ignored stream is a second
		// source of truth that nobody has to notice in order to be wrong.
		if (data)
			throw resources::ResourceException(this,
				"is composite and was handed a data stream; its text comes from "
				"its `Content` dependency and from nowhere else");

		if (!hasDependentResource(kTilesetContentDependency))
			throw resources::ResourceException(this,
				"has no `Content` text dependency, so it has nothing to parse");

		auto content = std::dynamic_pointer_cast<resources::TextFileResource>(
			getDependentResource(kTilesetContentDependency));
		if (!content)
			throw resources::ResourceException(this,
				"its `Content` dependency is not a `TextFile`");

		// The loader validates. Unsupported version, bad dimensions, a tile
		// outside the sheet, a version 2 file that declares boundary strips:
		// all of them throw here, and the throw propagates out through the
		// acquire/create/load pair the caller is standing in, which is the
		// same recoverable path a throwing image decode already takes. No
		// validity flag and no error accessor are added for it, because the
		// refusal is not this resource's to remember.
		//
		// `getQualifiedName()` is passed as the loader's source so a refusal
		// names the resource the author declared rather than a file the text
		// never came from.
		mTileset = AuthoredSectorTileset::loadFromText(content->getText(),
			getQualifiedName());
	}

	void SectorTilesetResource::destroy()
	{
		// Back to the empty set, so a destroyed resource holds no tiles
		// rather than the last ones it read. A caller that reaches a
		// destroyed tileset should find nothing, not something stale that
		// looks like it loaded.
		mTileset = AuthoredSectorTileset{};
	}

	void registerTilesetResourceTypes(resources::ResourceManager& manager)
	{
		manager.addResourceFactory(new Factory<SectorTilesetResource>(
			kSectorTilesetType));
		manager.addResourceFactory(new Factory<ObjectTilesetResource>(
			kObjectTilesetType));
	}

	std::shared_ptr<resources::ImageSetResource> sectorSheetOf(
		std::shared_ptr<resources::Resource> const& slot)
	{
		// Typed, not guessed. A resource that is not a `SectorTileset` has no
		// sheet to answer with even if it happens to be an `ImageSet` itself,
		// because the thing being asked is which sheet the tileset is paired
		// with, and only a tileset declares a pairing (#1133).
		auto const tileset = std::dynamic_pointer_cast<SectorTilesetResource>(slot);
		if (!tileset) return nullptr;
		if (!tileset->hasDependentResource(kTilesetImageSetDependency))
			return nullptr;
		return std::dynamic_pointer_cast<resources::ImageSetResource>(
			tileset->getDependentResource(kTilesetImageSetDependency));
	}

	ObjectTilesetResource::ObjectTilesetResource(std::string const& name,
		std::string const& namesp, std::string const& source,
		std::map<std::string, std::string> const& tags,
		resources::ResourceLocation* location)
		: Resource(name, namesp, kObjectTilesetType, source, tags, location)
	{
	}

	void ObjectTilesetResource::create(resources::DataStreamPtr data,
		resources::ResourceManager*)
	{
		// Composite, refused if handed bytes. The rule is the sector one
		// stated again: a record that declares dependencies declares no file,
		// so a stream arriving here means the content came in by a door this
		// resource was not told about (#1134).
		if (data)
			throw resources::ResourceException(this,
				"is composite and was handed a data stream; its text comes from "
				"its `Content` dependency and from nowhere else");

		if (!hasDependentResource(kTilesetContentDependency))
			throw resources::ResourceException(this,
				"has no `Content` text dependency, so it has nothing to parse");

		auto content = std::dynamic_pointer_cast<resources::TextFileResource>(
			getDependentResource(kTilesetContentDependency));
		if (!content)
			throw resources::ResourceException(this,
				"its `Content` dependency is not a `TextFile`");

		// The object loader takes no source name: its refusals name the tile
		// at fault - a cell outside the sheet, two sprites claiming one cell,
		// a drawn size that does not fit the image - and never the file the
		// text was written in. The resource's own name still reaches the
		// author, because `ResourceException` prefixes the message with it.
		mTileset = AuthoredObjectTileset::loadFromText(content->getText());
	}

	void ObjectTilesetResource::destroy()
	{
		mTileset = AuthoredObjectTileset{};
	}

	std::shared_ptr<resources::ImageSetResource> objectSheetOf(
		std::shared_ptr<resources::Resource> const& slot)
	{
		auto const tileset = std::dynamic_pointer_cast<ObjectTilesetResource>(slot);
		if (!tileset) return nullptr;
		if (!tileset->hasDependentResource(kTilesetImageSetDependency))
			return nullptr;
		return std::dynamic_pointer_cast<resources::ImageSetResource>(
			tileset->getDependentResource(kTilesetImageSetDependency));
	}

	void refreshTilesetChain(resources::ResourceManager& manager,
		std::shared_ptr<resources::Resource> const& tileset,
		std::set<resources::Resource*>& refreshed)
	{
		if (!tileset) throw std::runtime_error("no tileset resource to refresh");
		auto const name = tileset->getQualifiedName();
		// Which of the two tileset types this is decides which pairing helper
		// resolves the sheet, and nothing else: from there down the chain is
		// the same four resources in the same order for both (#1134).
		std::shared_ptr<resources::ImageSetResource> sheet;
		if (std::dynamic_pointer_cast<SectorTilesetResource>(tileset))
			sheet = sectorSheetOf(tileset);
		else if (std::dynamic_pointer_cast<ObjectTilesetResource>(tileset))
			sheet = objectSheetOf(tileset);
		else
			throw std::runtime_error(name + " is neither a `SectorTileset` nor an "
				"`ObjectTileset`, so there is no dependency chain to refresh");
		if (!sheet)
			throw std::runtime_error(name + " declares no `ImageSet` dependency, so "
				"its tiles have no pixels to re-read");
		auto const pixels = sheet->getImage();
		if (!pixels)
			throw std::runtime_error(name + " has no Image resource to re-read its "
				"sheet's pixels from");
		// Deepest first: the decoded file, then the set that points at it,
		// then the authored text, then the tileset that parses the text.
		if (refreshed.insert(pixels.get()).second) manager.refreshResource(pixels);
		if (refreshed.insert(sheet.get()).second) manager.refreshResource(sheet);
		auto const content = std::dynamic_pointer_cast<resources::TextFileResource>(
			tileset->getDependentResource(kTilesetContentDependency));
		if (content && refreshed.insert(content.get()).second)
			manager.refreshResource(content);
		if (refreshed.insert(tileset.get()).second) manager.refreshResource(tileset);
	}
}
