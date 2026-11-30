#pragma once

// The Artwork panel's four viewport slots: what each one is called, and the
// one resource type each may be filled from (#1138).
//
// The panel used to offer every `ImageSet` in the manifest to all four
// slots, which asked the author to know - on every click - that the Sector
// slot wants a sector tileset and the other three want an object tileset.
// A World could be pointed at an object sheet for its Sector and would only
// find out from a refusal after the choice was made. The type the slot lists
// now does that filtering, so the wrong shape is not in the list to click:
// the Sector slot lists `SectorTileset` resources and the Objects,
// Furniture and Agent slots list `ObjectTileset` resources.
//
// The refusal code still exists behind the list. A manifest that names a
// sector tileset for an object slot, or a programmatic install that hands
// one over, is still refused by the cast in the install path (#1134); what
// the list removes is the *click* that used to be the only way to find out.
//
// The labels say what is being chosen rather than what it is cut from. A
// slot names a tileset - the thing that says what the picture means - and
// not the `ImageSet` of pixels beneath it, which the author does not pick
// and which the tileset names for itself as its own dependency (#1133,
// #1134).
//
// The four slots and their two facts live in a header rather than beside the
// widgets for the same reason the floor depth wording does: what the author
// is *offered* is the user-visible half of the feature, and a check that
// cannot reach it can only prove the World's state. The editor draws these
// strings and filters these lists; the headless editor check asserts them.

#include <array>
#include <string>

#include "TilesetResources.h"

namespace editor
{
	// The four viewport artwork slots, in the order the panel draws them.
	enum class ArtworkSlot
	{
		Sector,
		Objects,
		Furniture,
		Agent,
	};

	// Every slot, in panel order. The panel draws one combo per entry and a
	// check walks the same list, so a fifth slot cannot be added to one and
	// missed by the other.
	inline constexpr std::array<ArtworkSlot, 4> kArtworkSlots {
		ArtworkSlot::Sector, ArtworkSlot::Objects, ArtworkSlot::Furniture,
		ArtworkSlot::Agent };

	// The slot's own word, as it leads every sentence about it.
	inline char const* artworkSlotName(ArtworkSlot slot)
	{
		switch (slot)
		{
		case ArtworkSlot::Sector: return "Sector";
		case ArtworkSlot::Objects: return "Objects";
		case ArtworkSlot::Furniture: return "Furniture";
		case ArtworkSlot::Agent: return "Agent";
		}
		return "Artwork";
	}

	// The one resource type whose declared names this slot lists.
	//
	// This is the whole of the shape rule. The Sector slot takes a
	// `SectorTileset` - surfaces, boundary strips and overlays - and the
	// three object-shaped slots take an `ObjectTileset` - drawn sizes and
	// render offsets. Nothing else is offered anywhere, and the two types
	// are distinct resource types rather than one type with a `kind` field,
	// which is what makes a cross-slot choice a failed cast in the install
	// rather than a comparison somebody has to remember to run.
	inline char const* artworkSlotResourceType(ArtworkSlot slot)
	{
		return slot == ArtworkSlot::Sector ? pf::render::kSectorTilesetType
			: pf::render::kObjectTilesetType;
	}

	// The label the combo shows: the thing being chosen, named as a tileset.
	inline std::string artworkSlotLabel(ArtworkSlot slot)
	{
		return std::string { artworkSlotName(slot) } + " Tileset";
	}

	// What the panel says when the tileset a slot holds cannot be drawn.
	//
	// The slot is named in its own words so a report about four slots that
	// all failed says which four, and the renderer's reason follows
	// unchanged: the reason is the renderer's to write and the panel adds
	// no wording of its own to it (#1034).
	inline std::string artworkSlotUnavailableText(ArtworkSlot slot,
		std::string const& diagnostic)
	{
		return artworkSlotLabel(slot) + " unavailable: " + diagnostic;
	}
}
