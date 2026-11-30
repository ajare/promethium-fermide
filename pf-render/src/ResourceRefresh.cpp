// The dependency-driven refresh walk (#1136, spec #1129).
//
// Two facts sit behind this file. The first is that a resource knows what
// it is made of: `getDependentResources()` returns the list in the order
// it was declared, and the manager built that list from the manifest, so
// the graph is already in the program before any of this runs. The second
// is that the manager's refresh reads one resource and nothing else.
//
// Put those together and the only thing missing is a walk. This is it.
//
// What is deliberately not here is any knowledge of what the resources
// are. There is no tileset, no sheet, no image and no text file named in
// the walk, and no order asserted between those four names. The order comes
// from the graph: go down the declared list first, refresh on the way back
// up, and the deepest resource in any chain is refreshed before anything
// above it, whatever the chain happens to be made of. A hand-ordered list
// of kinds would have to be edited every time a resource grew a dependency,
// and the failure mode of forgetting that edit is a stale resource that
// reload reported as reloaded.
//
// The dedup is by pointer for the same reason the walk is by list. The
// manager holds one instance per name, so the pointer is a stable
// identity, and two paths that meet at a shared dependency meet at one
// pointer. `#1135` made that sharing real - two themed atlases read one
// `TextFile` - and a reload that walked each path independently would
// read the shared file once per path while still calling itself correct.

#include "ResourceRefresh.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <willpower/application/resourcesystem/Resource.h>
#include <willpower/application/resourcesystem/ResourceManager.h>

namespace pf::render
{
	namespace
	{
		namespace resources = wp::application::resourcesystem;

		// One step of the walk.
		//
		// `open` holds the resources this call is currently inside of, on
		// the way down. It is separate from `refreshed` because the two
		// answer different questions: `refreshed` asks "has this been read
		// again yet", and `open` asks "am I already inside this one". A
		// diamond - two paths to one shared dependency - hits the first
		// question and returns quietly. A cycle hits the second, and there
		// is nothing quiet about it: the deepest resource the walk is
		// looking for does not exist, because the chain never ends.
		//
		// `path` is the same walk as `open`, kept in order so a refusal can
		// say which cycle it found rather than only that one exists. "A cycle
		// exists" is not a thing an author can go and fix; `a -> b -> c -> a`
		// is. The two are pushed and popped together, so the resource being
		// refused is always somewhere on the path.
		void walk(resources::ResourceManager& manager,
			std::shared_ptr<resources::Resource> const& resource,
			std::set<resources::Resource*>& refreshed,
			std::set<resources::Resource*>& open,
			std::vector<std::string>& path,
			resources::ResourceCallback const& observer)
		{
			if (!resource)
				throw std::runtime_error("a resource's dependency list reached a "
					"null resource, so the walk cannot refresh it");

			// Already read by this pass. Checked before the cycle test so a
			// dependency two paths share is a return and not a collision:
			// by the time the second path arrives the shared resource is
			// finished, not open.
			if (refreshed.count(resource.get()) != 0) return;

			auto const name = resource->getQualifiedName();
			if (!open.insert(resource.get()).second)
			{
				auto const cycle = std::find(path.begin(), path.end(), name);
				std::string message;
				for (auto step = cycle; step != path.end(); ++step)
					message += *step + " -> ";
				message += name;
				throw std::runtime_error(message + ": a resource is reachable from "
					"itself through its own dependency list, so there is no deepest "
					"resource for the refresh to start from");
			}

			path.push_back(name);

			// Down first, all the way down, over every dependency the
			// resource declares. This is the only place the walk learns
			// what to visit, and it learns it from the resource.
			for (auto const& dependency : resource->getDependentResources())
				walk(manager, dependency, refreshed, open, path, observer);

			// Up again, and only now is this resource read. Everything it
			// depends on has been refreshed already, so whatever it reads
			// out of them on the way through is current.
			path.pop_back();
			open.erase(resource.get());
			// The read happens first and the record of it second, never the
			// other way round (#1145).
			//
			// `refreshed` is the caller's and outlives this call, so what it
			// says is a claim about the pass that later paths - later in this
			// walk, and later calls made with the same set - act on. Marked
			// before the refresh, a resource whose refresh threw would stay in
			// the set as though it had been read, and every later path reaching
			// it would skip it and pair against whatever that resource was
			// holding before the failed read. The refresh is the only evidence
			// that the read happened, so it is what the record is made from:
			// if `refreshResource` throws, nothing is inserted here, the walk
			// unwinds through its callers without recording them either, and
			// the set is left saying only what this pass actually re-read.
			manager.refreshResource(resource, observer);
			refreshed.insert(resource.get());
		}
	}

	void refreshWithDependencies(resources::ResourceManager& manager,
		std::shared_ptr<resources::Resource> const& root,
		std::set<resources::Resource*>& refreshed,
		resources::ResourceCallback const& observer)
	{
		if (!root)
			throw std::runtime_error("no resource was given to refresh, so there "
				"is nothing for the walk to start from");
		// Both of the walk's own state belongs to one call. They are empty at
		// the start of every walk and hold nothing when the walk is done; only
		// `refreshed` outlives the call, because only it carries a fact about
		// the pass rather than about the recursion.
		std::set<resources::Resource*> open;
		std::vector<std::string> path;
		walk(manager, root, refreshed, open, path, observer);
	}
}
