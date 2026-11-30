#pragma once

#include <memory>
#include <set>

#include <willpower/application/resourcesystem/ResourceCallback.h>

namespace wp::application::resourcesystem
{
	class ResourceManager;
	class Resource;
}

namespace pf::render
{
	// Refreshes a resource and everything its declared dependency list
	// reaches, deepest first, each resource refreshed at most once across
	// the pass (#1136, spec #1129).
	//
	// The manager's own `refreshResource` re-reads the one resource it is
	// handed and deliberately nothing else; its create and load paths do
	// recurse into dependencies, so the asymmetry is not an oversight but
	// a choice made for every resource type in every application built on
	// that SDK. Changing it there would change reload semantics that this
	// project does not own, so the cascade lives here instead, driven by
	// the dependency list every resource already carries.
	//
	// The walk is depth-first and post-order: a resource is refreshed only
	// after every resource its list reaches has been refreshed. That is the
	// whole reason for the order. A tileset re-parses whatever its `Content`
	// text resource is holding at the moment it is created, so refreshing
	// the tileset over a text resource that has not been re-read would
	// re-parse the bytes that were already there and call the reload a
	// success. Deepest first means every resource is rebuilt over content
	// that has already been read again.
	//
	// The walk reads `getDependentResources()` rather than knowing any
	// resource kind. It has no list of tilesets, sheets, images and text
	// files in it and no order imposed on those names; a resource that
	// grows a third dependency, or a resource type this module has never
	// heard of, is walked with no change to this function. That is the
	// property that makes a stale resource behind an unwalked dependency
	// impossible to introduce by editing a manifest, which is what a
	// hand-ordered list guarantees the opposite of.
	//
	// `refreshed` is the caller's record of what the pass has refreshed,
	// keyed by resource identity rather than by name. Two resources that
	// reach one dependency - two sheets cut from one image, two tilesets
	// reading one text file - share the read instead of each taking it,
	// because the shared node is already in the set by the time the second
	// path arrives at it. Passing one set across several calls to this
	// function makes the dedup span the whole of those calls; that is how
	// a reload of four slots costs one decode of an image two of them
	// share. Every resource the walk refreshes is added to the set, the
	// root included, and only once its own refresh has returned: a resource
	// whose refresh threw is left out (#1145). The set outlives the call and
	// later paths act on what it says, so a resource recorded in it is a
	// resource this pass really re-read. Recording a failed one would make
	// every later path that shares it skip the read it never had and pair
	// against content from before the failure; leaving it out makes the next
	// path through retry it, and fail again in the open if it is still
	// broken. A resource refreshed successfully earlier in the pass is still
	// skipped, so the shared-read-once guarantee is untouched by a failure
	// somewhere else in the graph.
	//
	// `observer`, when given, is handed to each `refreshResource` call and
	// so sees the manager's own lifecycle transitions for each resource as
	// it is refreshed. It is the manager's existing observation seam rather
	// than a new one, and it is what lets a caller see which resources were
	// actually refreshed and in what order instead of taking the walk's
	// word for it.
	//
	// Throws when `root` is null, when the list reaches a null resource, or
	// when the dependency graph contains a cycle. The cycle case is refused
	// rather than followed: the walk recurses, and a resource reachable
	// from itself is a recursion that never bottoms out. The manifest path
	// cannot produce one - the manager refuses cyclic dependencies when it
	// instantiates records - but a resource registered programmatically
	// can, and a reload that hangs is worse than a reload that reports.
	void refreshWithDependencies(
		wp::application::resourcesystem::ResourceManager& manager,
		std::shared_ptr<wp::application::resourcesystem::Resource> const& root,
		std::set<wp::application::resourcesystem::Resource*>& refreshed,
		wp::application::resourcesystem::ResourceCallback const& observer = nullptr);
}
