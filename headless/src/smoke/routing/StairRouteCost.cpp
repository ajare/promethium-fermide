#include "Checks.h"
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <vector>

#include "core/Agent.h"
#include "core/AgentTagRegistryDocument.h"
#include "core/Edge.h"
#include "core/Graph.h"
#include "core/Marker.h"
#include "core/Path.h"
#include "core/RouteCost.h"
#include "core/Vertex.h"
#include "core/World.h"

namespace
{
	void require(bool value, char const* message)
	{
		if (!value) throw std::runtime_error(message);
	}


	std::shared_ptr<const core::Vertex> markerVertex(
		std::shared_ptr<const core::Graph> const& graph, uint64_t markerId)
	{
		for (auto const& vertex : graph->getVertices())
		{
			auto marker = std::dynamic_pointer_cast<core::Marker>(vertex->getObject());
			if (marker && marker->getId().value == markerId) return vertex;
		}
		return {};
	}

}


namespace routing_smoke
{
	void registerStairRouteCost(std::vector<smoke::Check>& checks)
	{
	}
}
