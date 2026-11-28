#pragma once

#include <cstdint>
#include <string>

#include "core/WorldDocument.h"

// One place for the checks to name the World schema version.
//
// The current version lives in `core::WorldSchemaVersion`. Checks read it through
// the helpers below rather than spelling out a literal version line, so bumping
// the schema moves one number in core instead of twenty files, and a missed site
// cannot leave a check quietly asserting a version the writer no longer emits.
//
// Per-feature minimums stay explicit literals in the reader. Those pin a
// historical floor ("this field requires version N or later") and must not move
// when the current version moves.
namespace smoke
{
	// The version line exactly as this build's World writer emits it. Checks that
	// assert "the document I just wrote carries the current version" match on
	// this, and checks that locate the version line in order to rewrite it match
	// on this too.
	inline std::string currentWorldVersionLine()
	{
		return "version: " + std::to_string(core::WorldSchemaVersion);
	}

	// A version line for a named schema version, for checks that hand the reader
	// a document from elsewhere in the version history.
	inline std::string worldVersionLine(std::uint32_t version)
	{
		return "version: " + std::to_string(version);
	}

	// The first version beyond this build's reader cap. A check that proves the
	// reader refuses a document from the future derives it here rather than
	// hard-coding the next number, which is what keeps that check honest when
	// the current version moves.
	inline constexpr std::uint32_t nextWorldSchemaVersion = core::WorldSchemaVersion + 1;

	// Rewrites this build's version line to `to`, leaving everything else in the
	// document alone. Returns false when the document carried no current version
	// line, so the caller can report what it was actually looking for.
	inline bool rewriteWorldVersion(std::string& yaml, std::uint32_t to)
	{
		auto const line = currentWorldVersionLine();
		auto const at = yaml.find(line);
		if (at == std::string::npos) return false;
		yaml.replace(at, line.size(), worldVersionLine(to));
		return true;
	}
}
