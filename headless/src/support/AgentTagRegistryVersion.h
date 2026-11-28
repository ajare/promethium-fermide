#pragma once

#include <cstdint>
#include <string>

#include "core/AgentTagRegistry.h"

// One place for the checks to name the Agent tag registry schema version.
//
// The current version lives in `core::AgentTagRegistrySchemaVersion`. Checks read
// it through the helpers below rather than spelling out a literal version line,
// so bumping the schema moves one number in core instead of every file that
// rewrites a registry document, and a missed site cannot leave a check quietly
// asserting a version the writer no longer emits.
namespace smoke
{
	// The version line exactly as this build's registry writer emits it.
	inline std::string currentTagRegistryVersionLine()
	{
		return "version: " + std::to_string(core::AgentTagRegistrySchemaVersion);
	}

	// A version line for a named schema version.
	inline std::string tagRegistryVersionLine(std::uint32_t version)
	{
		return "version: " + std::to_string(version);
	}

	// The first version beyond this build's reader cap. A check that proves the
	// reader refuses a document from the future derives it here rather than
	// hard-coding the next number.
	inline constexpr std::uint32_t nextAgentTagRegistrySchemaVersion =
		core::AgentTagRegistrySchemaVersion + 1;

	// Rewrites this build's version line to `to`, leaving everything else in the
	// document alone. Returns false when the document carried no current version
	// line, so the caller can report what it was actually looking for.
	inline bool rewriteTagRegistryVersion(std::string& yaml, std::uint32_t to)
	{
		auto const line = currentTagRegistryVersionLine();
		auto const at = yaml.find(line);
		if (at == std::string::npos) return false;
		yaml.replace(at, line.size(), tagRegistryVersionLine(to));
		return true;
	}
}
