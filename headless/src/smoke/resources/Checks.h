#pragma once

#include "Smoke.h"

#include <vector>

namespace resources_smoke
{
	// The read-only dependency list #1130 put on `Resource`, checked against
	// the manifest the application actually ships.
	void registerDependencyList(std::vector<smoke::Check>& checks);
}
