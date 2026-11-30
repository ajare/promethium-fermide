# Smoke migration ownership manifest

Final Linux ownership snapshot after #305/#306 (parent #278). Each current
smoke-check source below has exactly one compilation/execution owner; all
assertions inside it belong to that owner. `module-owned` names an independent
smoke target and `retained standalone` names one of the four pre-existing direct
checks. The compatibility executable owns no smoke checks. Historical migration
sections retain their contemporary wording, including transitional `legacy-owned`
and “returns 2” descriptions; those are not current invocations. Future changes
must update the authoritative table and remove the old source **and invocation**
when transferring ownership.

## Current exactly-once ownership (#306)

This table is the authoritative current inventory. The `smoke-ownership-audit`
CTest compares it with every check translation unit and its explicit CMake owner;
configuration fails on duplicate module source ownership, and the audit fails on
any missing, stale, duplicate, or mismatched manifest row. Runner, state, harness,
support, tool, compatibility, and compile-only sources are listed separately below
because they do not own smoke-check execution.

Validation lanes do not change scenario ownership: each direct module remains
its sole functional owner. CLI/isolation contracts reuse exhaustive inventories;
contract/probe invocations are not new scenario owners. See
[validation lanes](smoke-validation-lanes.md).

<!-- current-ownership-begin -->
| Current check source | Ownership | Target |
| --- | --- | --- |
| `smoke/agent/DoorClearance.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/FacadeDoorClearance.cpp` | A tall Door set into a Facade clears exactly as a tall Door set into a Room does (#1060): the same standing-height fit swept across the tolerance band on both sides of the opening answers the same way in both walls, the crossing-mode selection for a live Agent agrees at every floor from Standing through Crouching and Crawling to refusal, traversal admission agrees at the same floors, the two fixtures place and size their openings identically so no difference can hide in the geometry, and the sweep is shown to cross the fit and reach more than one mode so the agreement is not vacuous | `pf-smoke-agent` |
| `smoke/agent/BulkheadCrawling.cpp` | module-owned | `pf-smoke-agent` |
| `OccupantPackingChecks.cpp` | retained standalone | `pf-occupant-packing-checks` |
| `AgentGroupRegistryChecks.cpp` | retained standalone | `pf-agent-group-registry-checks` |
| `AgentTypeCatalogChecks.cpp` | retained standalone | `pf-agent-type-catalog-checks` |
| `MarkerStoreChecks.cpp` | retained standalone | `pf-marker-store-checks` |
| `TraversalResourceRegistryChecks.cpp` | retained standalone | `pf-traversal-resource-registry-checks` |
| `PermissionRequirementStoreChecks.cpp` | retained standalone | `pf-permission-requirement-store-checks` |
| `PlacementValidatorChecks.cpp` | retained standalone | `pf-placement-validator-checks` |
| `RegistryBindingChecks.cpp` | retained standalone | `pf-registry-binding-checks` |
| `AgentPropertyDescriptorChecks.cpp` | retained standalone | `pf-agent-property-descriptor-checks` |
| `SectorTilesetChecks.cpp` | retained standalone | `pf-sector-tileset-checks` |
| `SimulationStepTimingChecks.cpp` | retained standalone | `pf-simulation-step-timing-checks` |
| `WorldRenderSlotChecks.cpp` | retained standalone | `pf-world-render-slot-checks` |
| `smoke/world/Furniture.cpp` | module-owned | `pf-smoke-world` |
| `smoke/persistence/Furniture.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/Furniture.cpp` | module-owned | `pf-smoke-render` |
| `smoke/editor/Furniture.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/MarkerActions.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/Activation.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/ActivationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/AgentTypes.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/NoneUsage.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/RemoteIntegration.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/AgentTypeEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/MobilityProfileEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/Colour.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/ColourEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/Group.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupAssignment.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupAssignmentEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupClipboardEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupCount.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupCountEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupDelete.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupDeleteEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupIdAllocation.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupIdAllocationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupTopology.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupTopologyEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/Height.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/HeightEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/Identity.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/IndividualProperties.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/WalkSpeed.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/WalkSpeedEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/Assignment.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/AssignmentEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/DeleteEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/PortabilityEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/Registry.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RegistryEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/RuntimeAuthorization.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeCallbacks.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeContainment.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeCoroutines.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeDeterminism.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeFailures.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeInstances.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeMovement.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimePreflight.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeScale.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeScheduling.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/SchemaReconciliationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/Workflow.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/WorkflowEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/Background.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/DoorPanel.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/SectorFloorDepthPanel.cpp` | The Sector selection panel's Floor depth row and the Layers table's read-only Floor offset column, driven through the authoring seam the row writes through and the header its sentences live in (#1104): the follow wording covers all eleven Sector types and names the type followed, a Sector with no override reads as following its type and says the value that type carries now rather than the one last looked at, breaking away writes the followed value as the Sector's own and survives a later type change by moving only the type half of the sentence, Reset deletes the entry instead of writing zero so the row reads as following again, the input refuses a value outside one Level either way on the same band the core write refuses, the effective readout shows the Layer's accumulated offset and the Sector's own depth beside their sum, the Layers table shows each Layer's accumulated pixels which is the number the renderer lifts by, break-away, edit and reset are each one undo step, a refused or no-op row write spends no step, the row reads the same for the types that take their own panels, breaking away from a type that sits at zero writes a real override the author can then edit and that holds when the type later moves, and that zero break-away, its edit and its reset are each one undo step with no phantom step between them (#1112), and the Room and Corridor split (#1116): the one resolver that answers what a Sector follows and what it is worth agrees with what the World itself resolves for every Sector in the World and labels the Corridor onto the rung it is actually on, the Controls table draws Room and Corridor in place of the single Location row with the Room row writing the `Location` type default and the Corridor row writing the corridor rung and every type the split did not touch keeping its own row under its own name, the Corridor row shows the `Location` default rather than a bare zero when the rung is unset and says so in its hint while a rung pinned at zero is reported as pinned rather than as an absence, a selected Corridor's follow text names the corridor default instead of "Location" once the author has given Corridors a depth of their own while the Room's sentence is left untouched by it, breaking away on a Corridor seeds the override from the corridor default rather than from the Room's value, and Reset returns a Corridor to the corridor default or to `Location` when the rung is unset and never to a bare zero | `pf-smoke-editor` |
| `smoke/editor/Facade.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/History.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/Isolation.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/Palette.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/WorldArtworkPanel.cpp` | The World artwork panel's four bound reads on a fresh World: the canonical atlases shown, an unmodified document, the runtime agreeing, and a repointed atlas moving its own slot and no other | `pf-smoke-editor` |
| `smoke/editor/ArtworkSlotChoices.cpp` | What each Artwork panel slot offers, read off the slot model in `editor/include/ArtworkSlots.h`: every slot's label names a tileset and no label names an image set; the Sector slot is bound to `SectorTileset` and the Objects, Furniture and Agent slots to `ObjectTileset`, and no slot is bound to the `ImageSet` or `Image` type the panel used to list for all four; the names each type resolves to in the shipped manifest are all of that shape, with no sheet, raw image or cross-family tileset in any slot's list and the two tileset families disjoint; the selection each slot holds is one of the options that slot lists, on a fresh World and after a themed repoint in both families, and is never a sheet name; and the panel's own source builds exactly four combos, each labelled by `artworkSlotLabel` and filled by `applicationResourceNames(artworkSlotResourceType(...))`, with no string the Artwork section shows naming an image set (#1138) | `pf-smoke-editor` |
| `smoke/editor/SectorVariantStrip.cpp` | The palette's variant sub-strip: base plus exactly the declared variants, the count read from the tileset's per-kind query, no swatch without its tile, no strip for a tool that paints no surface, pick-and-move selection, swatch artwork with the tile name overlaid, and the strip's tray geometry | `pf-smoke-editor` |
| `smoke/editor/SurfacePaint.cpp` | Painting a variant onto a single cell: the swatch pick switching the tool into surface-paint and deselecting it back to create, a matching cell recording the variant and the real surface pass drawing it, the base swatch removing the entry entirely, wrong-type and outside-the-Sector refusals, one undo step per click, an accepted click that changes nothing - the base on a cell with no entry, a repaint of the variant the cell already wears - spending no snapshot, leaving no undo step and leaving the document unmodified while still reading as accepted rather than refused to the hover (#1051), and create mode unaffected | `pf-smoke-editor` |
| `smoke/editor/SurfacePaintDrag.cpp` | Drag-painting a run of cells: the swept block painted cell for cell, the whole run as one undo step, wrong-type cells skipped with their reason resolved before any write, a run with nothing paintable spending no snapshot, a paintable run that changed nothing spending no snapshot either and a run that changes some cells and not others still being exactly one undo step (#1051), a one-cell run agreeing with the single-cell paint, a run crossing two Sectors of its type, the base swatch clearing a whole run, the block clipped to the World, and a run with no swatch picked being no run at all | `pf-smoke-editor` |
| `smoke/render/SectorTilePreview.cpp` | The single-tile Sector preview draw: one tile framed into an arbitrary rect, whole-tile sampling, a variant framing its own row, and refusal with nothing drawn when there is no tile | `pf-smoke-render` |
| `smoke/metrics/Metrics.cpp` | module-owned | `pf-smoke-metrics` |
| `smoke/permissions/Access.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/AccessEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/permissions/Adherence.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/AdherenceEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/permissions/DestinationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/permissions/Destinations.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/InteractionGeometry.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/InteractionMobility.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/LandingAdherence.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/LandingAdherenceEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/permissions/Locations.cpp` | static Location authorization (#273) | `pf-smoke-permissions` |
| `smoke/permissions/LocationLifecycle.cpp` | Location requirement lifecycle (#275) | `pf-smoke-permissions` |
| `smoke/permissions/LocationLifecycleEditor.cpp` | Location history and permission deletion UI (#275) | `pf-smoke-editor` |
| `smoke/permissions/LocationChanges.cpp` | changing Location authorization (#274) | `pf-smoke-permissions` |
| `smoke/permissions/LocationOccupancy.cpp` | unauthorized occupancy/placement (#276) | `pf-smoke-permissions` |
| `smoke/permissions/LocationPlacementEditor.cpp` | authored placement/drop/relocation (#276) | `pf-smoke-editor` |
| `smoke/permissions/LocationsEditor.cpp` | Location Selection/history (#273) | `pf-smoke-editor` |
| `smoke/permissions/Preflight.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/Refusal.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/persistence/AgentRestoration.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/BrokenDoors.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/DeepLayerReplay.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/DocumentPaths.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/DocumentSaves.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/DomainReplay.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/SectorSurfaceVariants.cpp` | Sector surface variant entries on the construction record (#1040): round trip through save and reload with the entries intact, a World that never used variants writes no field, a pre-schema-70 document loads as no variants recorded, a variant field below its own schema version is refused, the entries survive the rebuild a structural edit performs, an entry outside the Sector's own grid and a duplicate entry for one cell are refused, a `variant: 0` is refused at load for every record type that can carry one - in YAML and in the binary form - with a message naming the column and level, no loaded cell answers variant 0, and the authoring seam's own refusal of variant 0 is unchanged so the two seams agree (#1049), a record that draws no tiled surface refuses entries, entries land on the transport Sector their own record created rather than a neighbour, and the World document differs by nothing but the variant block - no change to traversal, capacity or ends | `pf-smoke-persistence` |
| `smoke/persistence/DoorDocuments.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/Formats.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/Layers.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/LiftDocuments.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/MalformedInput.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/RecentDocuments.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/Restoration.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/ShuttleDocuments.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/TransactionalWrites.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/WorldDocuments.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/AgentPaths.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/FontMetrics.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/DoorButtons.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/DoorOpenApart.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/DoorOpenLeft.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/DoorOpenRight.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/DrawOrder.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/FacadeDrawOrder.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/Facades.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/Lifetime.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/SerializationRendering.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/Transports.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/ViewportCulling.cpp` | The band every render pass culls through (#58), and the floor lift that band has now itself followed (#1108): a sub-Level query at the origin does not reach Level 2, a scrolled origin tracks the scrollbar and the full scroll range leaves the topmost Level visible, the Solid pass paints a scrolled-in Sector and nothing of the culled one below, a Layer lifted into the bottom of the editor viewport is fetched and painted where flat it sat out of the band and off the canvas, the same Layer under the shipped game's follow camera at zoom 1 which reaches the same blank band by the opposite arithmetic of carrying the lift into `yOffset`, a negative lift pushed down into the top of the viewport is not missed there because the band is widened to the union of the viewport's band and the lifted one rather than shifted from one edge to the other, the widening loses nothing the flat band fetched at either end across both signs of the lift and several zooms and scrolls which is the one thing a band that shifted instead of widened cannot do, the widened band reaches no further than the lift it was widened by so a Sector off screen stays unfetched, a flat World culls the identical Sector set the pre-lift expression gave across zooms and scroll positions, and the aperture pass culls the front Layer's Sectors by the front Layer's lift where the back Layer's number would drop a plainly visible hole | `pf-smoke-render` |
| `smoke/render/ViewportDragScroll.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/ViewportZoom.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/Walls.cpp` | module-owned | `pf-smoke-render` |
| `smoke/routing/IsolatedSectors.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/LadderForceBridgeRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/LiftRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/Mobility.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/Movement.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/PathSource.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/Planning.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/PlanningEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/routing/PlanningTime.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/PlanningTimeEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/routing/RestoredPaths.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/ShuttleRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/StairRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/ThresholdRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/Workspace.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/DepthContinuity.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/simulation/BrokenDoors.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/BrokenBulkheadDoors.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/CrossingBands.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/DoorQueues.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Doors.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Interactions.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Observation.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Pause.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Scale.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Teardown.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Ticking.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Timing.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Traversal.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/startup/Startup.cpp` | module-owned | `pf-smoke-startup` |
| `smoke/tags/Assignment.cpp` | module-owned | `pf-smoke-agent-tags` |
| `smoke/tags/AssignmentEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/ClipboardEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/CoordinationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/DeleteEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/DocumentSaveEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/MobilityProfile.cpp` | module-owned | `pf-smoke-agent-tags` |
| `smoke/tags/Reconciliation.cpp` | module-owned | `pf-smoke-agent-tags` |
| `smoke/tags/Registry.cpp` | module-owned | `pf-smoke-agent-tags` |
| `smoke/tags/RegistryChangeEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/RegistryEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/ReloadEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/transports/Boarding.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Deletion.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/DoorQueries.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Escalators.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/EscalatorsEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/transports/ForceBridges.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Ladders.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/LayerJourney.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Lifts.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Occupants.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/PlatformLifts.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Shuttles.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Stairs.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/world/BackgroundCascadeDelete.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/BackgroundPaint.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/BackgroundPlacement.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/BackgroundSector.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/Facades.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/FloorsAndWalls.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/LayerDeletion.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/Layers.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/MarkerIdentity.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/ObjectEditing.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/ThresholdLayerOverlap.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/Topology.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/TwoSidedButtons.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/WindowIntoBackground.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/WindowLayers.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/WindowMultiBackground.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/ZeroSizeLocations.cpp` | module-owned | `pf-smoke-world` |
| `smoke/editor/BrokenEscalators.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/persistence/BrokenEscalators.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/BrokenEscalators.cpp` | module-owned | `pf-smoke-render` |
| `smoke/simulation/BrokenEscalators.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/editor/BrokenLifts.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/persistence/BrokenLifts.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/BrokenLifts.cpp` | module-owned | `pf-smoke-render` |
| `smoke/simulation/BrokenLifts.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/editor/BrokenPlatformLifts.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/persistence/BrokenPlatformLifts.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/BrokenPlatformLifts.cpp` | module-owned | `pf-smoke-render` |
| `smoke/simulation/BrokenPlatformLifts.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/editor/BrokenShuttles.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/persistence/BrokenShuttles.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/BrokenShuttles.cpp` | module-owned | `pf-smoke-render` |
| `smoke/simulation/BrokenShuttles.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/editor/BrokenExtensibles.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/persistence/BrokenExtensibles.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/BrokenExtensibles.cpp` | module-owned | `pf-smoke-render` |
| `smoke/simulation/BrokenExtensibles.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Airlocks.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/AirlockCrawling.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/SecurityScanners.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/SecurityScannerCrawling.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/DecontaminationCrawling.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/LiftCrawling.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/ShuttleCrawling.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/MixedCrawling.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/AccessPanels.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/BoothWindows.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Dumbwaiters.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/world/BoothWindows.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/AccessPanels.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/Airlocks.cpp` | module-owned | `pf-smoke-world` |
| `smoke/persistence/BoothWindows.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/WindowframePersistence.cpp` | The windowframe adds nothing to the document (#1075), and a wider window changes that no further (#1076): a World carrying both a 1x1 and a 2x1 Window names no frame in either format, saves, reloads and saves again to byte-identical YAML and binary, and each Window's own glass rect comes back where it was - which is what lets a World saved by a build wearing frames reload in a build that has never heard of them, with nothing to migrate | `pf-smoke-persistence` |
| `smoke/persistence/AccessPanels.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/Airlocks.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/BoothWindows.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/ObjectAtlas.cpp` | Object atlas authored-grid loader checks | `pf-smoke-render` |
| `smoke/render/WalkwayArtwork.cpp` | Walkway artwork offset, atlas install seam and manifest-pair checks | `pf-smoke-render` |
| `smoke/render/FurnitureAtlasNew.cpp` | FurnitureAtlas role-tile registration, multi-cell render, catalogue loader refusals, and the shipped Furniture catalogues paired tile-by-tile with the shipped Furniture atlas | `pf-smoke-render` |
| `smoke/render/SectorAtlasNew.cpp` | SectorAtlas full-cell surface registration, per-type surface resolution, boundary-strip removal and tileset loader refusals | `pf-smoke-render` |
| `smoke/render/SectorSurfaceDrawContract.cpp` | The Sector surface draw contract, pinned before the per-cell variant loop changes this path (#1037): every cell of a no-variant Sector draws its own base tile region and destination rect; the repeat is one tile per World cell, `cellsWide` columns by `levelsHigh` rows, anchored on the Sector's floor line with the tile's floor end on every row's bottom edge; a Room's fractional top level is anchored on its own bottom edge and cropped at the top at one artwork pixel to one screen pixel, never stretched | `pf-smoke-render` |
| `smoke/render/SectorSurfacePerCellResolution.cpp` | The per-cell Sector surface resolution seam (#1039): every cell of the grid resolved exactly once in the Sector-local frame - column from the drawn area's left edge, level from its floor line - each cell drawing the tile it resolved to on its own World cell rect, a different tile changing the picture and not the geometry, and a cell the clip hides entirely never resolved | `pf-smoke-render` |
| `smoke/render/SectorSurfaceBottomClip.cpp` | The clip's bottom edge cutting a Sector row's interior (#1048): the row the cut lands in is emitted at its full World cell sampling its whole tile, under the clip that crops it, so a clip one pixel above the floor line draws the whole bottom row rather than skipping it; the crop lands on the scissor and not on the geometry or the sample, so the visible band keeps one artwork pixel to one screen pixel; a clip bottom exactly on a row boundary and a clip bottom below the whole area are unchanged, a viewport that cuts the top and the bottom at once crops each end its own way, and a variant on the straddling row reaches the screen | `pf-smoke-render` |
| `smoke/render/SectorSurfaceVariants.cpp` | The Sector surface variant draw (#1040): a cell recorded as wearing a variant draws that `-Vn` tile on the rectangle it drew its base on, every cell with no entry draws the base, a recorded variant the installed atlas has no tile for falls back to base silently, a missing base tile still draws the missing-art magenta, the version 1 family draws base on every variant cell while the Sector keeps its entries so repointing back restores the picture, a variant changes the picture and never the geometry, a variant recorded on a Sector that borrows its tile draws the borrowed base and never a variant of the borrowed family - with the control that a Sector owning its tile still draws its own `-Vn` on the same partially-authored sheet, and the same rule on the Dumbwaiter's other borrow (#1050) - and a variant recorded on the row the viewport's bottom edge cuts still draws instead of vanishing (#1048) | `pf-smoke-render` |
| `smoke/render/DoorframeCells.cpp` | The four layers a Door puts over its wall, in order (#1054, #1073): the wall's own tile draws on every cell of a framed wall including the door cells, the space behind draws clipped to the whole doorway aperture rather than to the strip the leaves have vacated, the leaves draw over it under the same clip, and the frame draws last over the wall tile and the leaf edges alike. Pinned per layer and across them: the frame lands on the Door's own cells with the `L0`/`R0` roles by position, for a 1-wide and a 2-wide opening of either height class; the same six tile names draw in a Room, a Corridor and a Facade alike, and no wall-keyed frame name draws anywhere; the frame keeps the floor-anchored grid its wall tile stands on; a frame the installed atlas does not carry draws nothing and never the missing-art magenta, leaving the wall whole; a variant painted on a door cell still draws under the frame with the entry untouched; a removed Door leaves no frame; the back wall of a threshold takes none; adjacent doors each frame their own cells and stay inside their own openings; a scaled Door wears its frame with the wall under it, so the mismatched hole shows wall rather than the viewport straight through (#1062 retired); the Facade's own tile still spans every cell with the frame landing over it and neither narrowed nor punched (#1059); the frame draws as its own raw artwork whatever wall it moulds; and the frame follows the wall through the solid pass while staying out of the wireframe pass | `pf-smoke-render` |
| `smoke/render/WindowframeCells.cpp` | The four layers a Window puts over its wall, in order (#1075): the wall's own tile draws on every cell of a framed wall including the window cell, the space behind draws clipped to the aperture the Window pushes, the glass draws from the Objects atlas, and the frame draws last over all three. Pinned per layer and across them: the frame lands on the Window's own cell as `windowframe-SS` and stays inside it; the frame keeps the floor-anchored grid its wall tile stands on and stays pinned to the wall as the canvas scrolls; the frame is trimmed at the ceiling of a Room standing 0.9 of a cell tall, so no moulding stands above the ceiling it is moulding; a variant painted on the window cell still draws under the frame with the entry untouched; a removed Window leaves no frame; the back Sector of the Layer pair wears none; the same tile draws in a Room, a Corridor and a Facade alike and no wall-keyed frame name draws anywhere; the Facade's own tile still spans every cell with the frame over it and neither narrowed nor punched; the frame draws as its own raw artwork whatever wall it moulds and follows the wall through the solid pass while staying out of the wireframe pass; a BoothWindow wears no windowframe, with the hatch's own art asserted so the exclusion cannot pass by reading an empty pass as success; a frame the installed atlas does not carry draws nothing and never the missing-art magenta; adjacent Windows each frame their own cells; a 2-wide single-level Window wears `windowframe-SL` on its left cell and `windowframe-SR` on its right and nothing outside the span, a 3-wide one adds `windowframe-SM` in the middle, and the wide frame quads meet on the cell boundary rather than straddling it; a wide opening's glass crosses the seam between its cells so the aperture is continuous, with the frame starting and ending at the span's end insets; two 2-wide Windows side by side each frame their own four cells with no frame of either lying over the other's glass; the frame is drawn last over the wall tile, the space behind and the glass on *every* cell of the wider span and lands on the same cell rect as the wall tile beneath it; a 2-wide opening draws the same two tiles in a Room, a Corridor and a Facade alike; a 2-level single-column Window wears `windowframe-BS` on its bottom cell and `windowframe-TS` on its top and nothing outside the span, a 3-level one puts `windowframe-MS` - jambs only, no head and no sill - between them bottom to top, and the tall frame quads meet on each level boundary rather than straddling it; a tall opening's glass crosses every level boundary inside its span, the bottom frame cell reaches the wall's floor line with the glass standing 0.2 of a level above it, and the column tiles from floor to head with no gap and no overlap; the tall frame is cut back to the ceiling on its head cell alone while the two levels under it keep their whole cells; a 3-level opening draws the same three tiles in a Room, a Corridor and a Facade alike; a 2x2 Window wears `windowframe-BL`/`BR` across its bottom row and `windowframe-TL`/`TR` across its top, each corner the corner tile and not the edge tile of one of the two axes it combines; a 3x3 Window frames its whole edge - corners, `TM` head, `BM` sill, `ML`/`MR` jambs - on all eight cells and nothing outside them; the all-middle cell of a 3x3 asks for no tile and emits nothing, with the wall's own tile asserted underneath so the absence is moulding and not wall; that empty answer is the same answer a missing tile gets - no tile asked for, nothing emitted, no missing-art magenta in either case, and the wall left whole; every frame of a cornered span is drawn last over the wall tile, the space behind and the glass on every one of the span's cells; the corner frame is cut back to the ceiling across the whole top row of a Room standing 0.9 of a cell tall while the levels under it keep their whole cells; a 2x2 opening draws the same four names in a Room, a Corridor and a Facade alike and no drawn frame name carries a wall; a Window on a back Layer seen through a clear Window in front wears its own frame down the aperture recursion, asserted on the far Window's own cell with the tile its own 1x1 span calls for - which disagrees with the wide-middle tile the near opening wears on that same column - clipped to the near aperture and drawn over the far wall's own tile, with nothing framing the near opening's end cells from down the aperture; and the derived name carries the opening's role and nothing else - no wall, no glass style, no Window State | `pf-smoke-render` |
| `smoke/render/AgentAtlasNew.cpp` | AgentAtlas appearance-keyed tile registration, shared and generic fallback rows, raw unmodulated sprite artwork whether or not the Agent is selected, and over-wide Pose cell resolution | `pf-smoke-render` |
| `smoke/render/BulkheadAndPanelArtwork.cpp` | Bulkhead Door straddling slab and state-synced open progress, Access panel authored-geometry draw and leaf retraction, Force Bridge primitive-line and loader refusal | `pf-smoke-render` |
| `smoke/render/ObjectArtworkNew.cpp` | ObjectAtlas Door, Window, Booth Window, Button and Marker registration, open-fraction leaf crop with no squash on all four styles, fully-open leaf suppression, Booth Window shutter translation behind a stationary clipped frame, Button state and raw Marker artwork | `pf-smoke-render` |
| `smoke/render/ObjectAtlasContract.cpp` | The Objects atlas contract a World's selection is checked against at load: shipped set passes, every drawn tile required, expected extents composed from the domain constants, missing tile refused, mismatched drawn size refused with both values, mismatched render offset refused, every problem reported at once, version 1 ObjectAtlas exempt | `pf-smoke-render` |
| `smoke/render/VehicleArtworkNew.cpp` | ObjectAtlas Lift car, Platform lift and Shuttle carriage registration, Shuttle carriage composed from role tiles at two, three and four cells wide with the middle reused, carriage connector drawn at the seam rather than a cell position, Platform lift sprite following the live slab over the shaft, Lift car filling its cell and tracking the car, pre-convention sets keeping their own carriage art | `pf-smoke-render` |
| `smoke/render/TransportDoorLeaves.cpp` | Landing Door leaf family resolved by transport ownership rather than by the wall it sits in, Lift landing wearing `door-lift-L0`/`door-lift-R0` behind a Corridor or a Room wall, two-cell Lift landing joining its leaf cells across their shared edge, Shuttle hatch wearing `door-shuttle-L0` with no right-hand leaf in the family, ordinary Doors keeping the ordinary family, every shipped Lift and Shuttle landing rendering its own leaf, pulling the Objects atlas out tripping the missing-art fallback | `pf-smoke-render` |
| `smoke/render/TallDoorLeaves.cpp` | Tall Door leaves (#1058): a tall ordinary Door resolving to `door-tall-L0` and, two cells wide, the joined `door-tall-L0`/`door-tall-R0` pair, the taller aperture clipping every leaf in all four opening styles with a closed tall leaf covering the whole taller aperture rather than leaving dead wall above the panel, OpenUp travel scaling with the tall aperture so the leaf keeps the regular Door's vertical speed over a proportionally longer open/close, regular Doors keeping the ordinary pair, aperture and timing, transport landings keeping their own leaves with their height forced Tall, a tall Door set into a Facade rendering the same tall family a tall Room Door does with a regular Facade Door as the control, and every shipped tall Door rendering from the tall family | `pf-smoke-render` |
| `smoke/render/UnplannedDoorStyle.cpp` | The Door leaf plan's default and its refusal (#1068): an opening style with no plan arm refused rather than drawn, the refusal naming the style it refused and arriving before the Door records a single command, so no clip built from an unwritten reveal can ever reach a frame, a closed Door of every style drawing no back Sector because an empty reveal stops the reveal draw, and every planned style still drawing its leaves and its vacated strip so the refusal never reaches a style that has a plan | `pf-smoke-render` |
| `smoke/render/AtlasInstallPath.cpp` | The atlas install path driven against the shipped manifest through a real resource manager: every registered `ImageSet` installs, installed pixel regions equal the manifest's, installed offset/drawn size equal the authored tileset's, installed atlas dimensions equal the PNG's, the installed region is the `ImageSet`'s and not the tileset's own, a region escaping the image is refused before the install, a manifest tile the tileset never defines is refused and reaches the slot diagnostic, the four viewport atlases match their tilesets name-for-name, the four viewport slots install through the render stack's own pass and read back through renderer surfaces, a missing atlas leaves its slot empty and reported, a bad Objects atlas refuses a mandatory install, every shipped Agent Pose tile resolves in the installed Agent atlas, every shipped Furniture catalogue tile resolves in the installed Furniture atlas, installed Sector sheets are held keyed by atlas name and resolve there with no render context, the draw path draws the Sector sheet installed last while the registry still resolves the other, a Sector draw helper draws the sheet it is handed rather than the one on the draw path, a refused Sector sheet install replaces its entry and reports through the diagnostic shape, a recorded Sector triangle keeps the Sector family and carries a sheet identity that resolves to the installed sheet with no graphics context, two installed sheets drawn into one stream under one clip at one rect become two segments with distinct resolvable identities where the one-sheet control stays one segment, and each sheet keeps its own batch when the order moves and when one sheet repeats later in the frame, and every Sector triangle recorded across a multi-Layer frame names the registry's drawn sheet, so no Layer can point anywhere else (#1122) | `pf-smoke-render` |
| `smoke/render/TilesetLoaders.cpp` | The authored tileset loaders take text as well as a path: the text form reads what the file form reads for sector and object alike, version 1 content parses through the text form, both forms refuse the same way, the file form names its file and the text form names nothing, and the text form names the source it is given (#1131) | `pf-smoke-render` |
| `smoke/render/SectorTilesetResource.cpp` | The Sector TileSet as a resource, driven through a real resource manager over a directory staged from the shipped manifest: asking for `SectorAtlasTiles` returns a `SectorTilesetResource` of the type the manifest declares and carrying no source of its own, its parsed tiles match the authored YAML read independently of it, its `Content` dependency holds the shipped tileset text and its `ImageSet` dependency resolves to the Sector sheet, with the content file deleted the tileset rebuilds to exactly what it was because it opens no file of its own, and a tileset record wired without its `Content` dependency is refused by name (#1132) | `pf-smoke-render` |
| `smoke/render/ObjectTilesetResource.cpp` | The three object-shaped TileSets as resources, and the type boundary between them, driven through a real resource manager over a directory staged from the shipped manifest: `ObjectAtlasTiles`, `AgentAtlasTiles` and `FurnitureAtlasTiles` each resolve as an `ObjectTileset` of the type the manifest declares and carry no source of their own, their `Content` dependency holds the shipped authored text byte for byte, what each parsed matches an independent parse of that same file tile by tile and semantic by semantic, and each `ImageSet` dependency resolves to the sheet the manifest pairs it with and `objectSheetOf()` reaches the same one; an `ObjectTileset` cannot fill the Sector slot and a `SectorTileset` cannot fill an object slot, both refused by type rather than by a field comparison, with the refusal naming the resource at fault and the type it actually is; and a right-type `ObjectTileset` whose Door leaf is authored at the wrong drawn size is still refused by the Objects contract through the mandatory install path, naming the tile and carrying both the declared and the expected extent (#1134) | `pf-smoke-render` |
| `smoke/render/CustomThemeTilesets.cpp` | The three custom-theme atlases as tileset resources, and the one text file two of them read, driven through a real resource manager over a directory staged from the shipped manifest: `StationAtlasTiles`, `StationFurnitureAtlasTiles` and `DoctorFemale1AtlasTiles` each resolve as the tileset type their kind calls for and carry no source of their own, with their `Content` text and their `ImageSet` pairing intact; the two themed object tilesets' `Content` dependencies are the same instance in memory rather than two `TextFile`s holding equal text, the manager holds exactly one resource named `ObjectsTilesetYaml`, and the sharing does not merge the tilesets or move either off its own sheet; the version 1 authored format keeps its meaning under the new types - the sector set is the Old family with its seven surfaces, four boundary strips and no variant families, and the object set declares no render semantics of its own - each matching an independent parse of the same shipped file; each themed atlas installs into the slot that names it and draws every region its sheet declares at the pixels the manifest gives; and each of the four viewport slots switches between its default atlas and a themed atlas and back through the application's own install pass with no diagnostic either way and the newly installed sheet the one that draws (#1135) | `pf-smoke-render` |
| `smoke/render/ArtworkSlotSwitching.cpp` | Whether every option each Artwork panel slot lists actually lands in the slot that lists it, driven through the application's own `AtlasInstaller` pass over a directory staged from the shipped manifest: the type filter each slot uses resolves to exactly that type's declared names and carries no sheet, raw image or cross-family tileset, and the sector and object filters are disjoint; every sector tileset the Sector slot lists installs with no diagnostic and leaves the drawn sheet answering for exactly the regions its sheet declares that its own authored content authors; every object tileset installs into both the Agent and the Furniture slot with no diagnostic and is then the only sheet either slot answers for; and the Objects slot accepts the set that carries its door, lift and shuttle geometry while refusing the four that do not with the contract's own words naming a missing tile, leaving none of the refused sheet installed rather than the tiles that happened to match (#1138) | `pf-smoke-render` |
| `smoke/render/DependencyRefresh.cpp` | The dependency-driven refresh walk, driven through a real resource manager over records staged from the shipped manifest and through graphs built by hand: a shipped tileset chain refreshes deepest first with every resource refreshed strictly after everything its own declared list reaches, and its text, its image and its parsed tiles are each observably re-read rather than kept; the walk follows the declared dependency list rather than any order of resource kinds, on chains of a type the walk has never seen at depths from one to thirteen; a dependency two paths reach is refreshed once and a resource the pass has already read is not read again, including across a second call that shares the caller's set; two sheets cut from one image refresh that image once while each sheet is still rebuilt and the images they were repointed away from are never touched; and a cycle is refused with the whole cycle named rather than followed into a recursion that never ends, with nothing refreshed on the way out (#1136) | `pf-smoke-render` |
| `smoke/render/AccessPanels.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/Airlocks.cpp` | module-owned | `pf-smoke-render` |
| `smoke/editor/BoothWindows.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/AccessPanels.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/PoseEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/persistence/AgentPoses.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/AgentPoses.cpp` | module-owned | `pf-smoke-render` |
| `smoke/routing/SeatOccupancy.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/simulation/Furniture.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/MarkerActions.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/editor/Airlocks.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/world/SecurityScanners.cpp` | module-owned | `pf-smoke-world` |
| `smoke/persistence/SecurityScanners.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/SecurityScanners.cpp` | module-owned | `pf-smoke-render` |
| `smoke/editor/SecurityScanners.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/world/ScaledDoors.cpp` | Scaled Regular Door world checks | `pf-smoke-world` |
| `smoke/render/ScaledDoors.cpp` | Scaled Regular Door render checks | `pf-smoke-render` |
| `smoke/editor/ScaledDoors.cpp` | Scaled Regular Door editor checks | `pf-smoke-editor` |
| `smoke/world/RoomHeightScale.cpp` | Room height scale world checks | `pf-smoke-world` |
| `smoke/world/SectorSurfaceVariants.cpp` | Sector surface variant carry-through across Location edits: a Room or Corridor move carries its entries unchanged, every resize is asserted against the World cell each entry names rather than the local key that stores it, growing left or upward keeps each entry on its World cell and re-keys the local values, shrinking from the left, the bottom, the right and the top drops the entries whose cell is gone rather than clamping or wrapping them inward, the bound is asked one cell outside each of the four edges, a resize that overlaps nothing drops every entry and announces the full loss, the plan announces exactly what the edit drops, and the entries survive save and reload across an anchor-moving resize - while a Facade or Background holds none across its edits, and an accepted write that changes nothing leaves the World's own modified flag where it was so a press that authored nothing does not mark the document unsaved (#1051) | `pf-smoke-world` |
| `smoke/world/TransitSurfaceVariants.cpp` | Sector surface variant carry-through across the four vertical Transit edits: a Lift, Ladder, Stairwell or Staircase move carries its entries unchanged, every case is asserted against the World cell each entry names, a Lift grows without losing an entry, a shortened shaft, Ladder run or Stairwell drops the entries above the new ceiling, a raised floor line drops the entries below it and re-keys the survivors rather than sliding them down, a narrowed shaft or shortened flight drops the entries outside the new width at either end, a resize clear of its own footprint drops everything, nothing clamps into a surviving cell, each plan announces what it drops, and every edit round-trips through save and reload | `pf-smoke-world` |
| `smoke/world/HorizontalTransitSurfaceVariants.cpp` | Sector surface variant carry-through across the four horizontal Transit edits: a Shuttle move carries its entries unchanged, every case is asserted against the World cell each entry names, a shortened track drops the entries beyond the new end at either end of it, a widened track costs nothing, a chamber width change is a relocation that leaves none of the old cells behind and so loses every entry it wore, nothing clamps into a surviving cell, the Shuttle plan announces what it drops, and every edit round-trips through save and reload | `pf-smoke-world` |
| `smoke/persistence/RoomHeightScaleDocuments.cpp` | Room height scale persistence checks | `pf-smoke-persistence` |
| `smoke/simulation/RoomHeights.cpp` | Room height pose checks | `pf-smoke-simulation` |
| `smoke/editor/RoomHeightScale.cpp` | Room height scale editor checks | `pf-smoke-editor` |
| `smoke/simulation/DeviceActivation.cpp` | Device activation and supersession boundary checks | `pf-smoke-simulation` |
| `smoke/agent/PlayerAccessPanels.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/PlayerAirlocks.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/PlayerBoothWindows.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/PlayerBulkheadPoses.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/PlayerButtons.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/PlayerChambers.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/PlayerControl.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/PlayerControlEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/PlayerPoses.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/PlayerTransports.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/QueuedPressLookup.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/editor/TransportStopNames.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/persistence/TransportStopNames.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/simulation/UsablePointResolution.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/world/PhysicalControlLookup.cpp` | module-owned | `pf-smoke-world` |
| `smoke/game-runtime/Ownership.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-runtime/Ticking.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-runtime/Lifecycle.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-runtime/Observation.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-runtime/RenderView.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-runtime/ResourceReads.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-runtime/SharedLibrary.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-runtime/PlayerInput.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-runtime/ConstReadSurface.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-runtime/ReadSurface.cpp` | module-owned | `pf-smoke-game-runtime` |
| `smoke/game-authoring/Wrapping.cpp` | module-owned | `pf-smoke-game-authoring` |
| `smoke/game-authoring/MutationThroughRuntime.cpp` | module-owned | `pf-smoke-game-authoring` |
| `smoke/game-authoring/SharedLibrary.cpp` | module-owned | `pf-smoke-game-authoring` |
| `smoke/game-authoring/AuthoringTopology.cpp` | module-owned | `pf-smoke-game-authoring` |
| `smoke/game-authoring/UndoRedo.cpp` | module-owned | `pf-smoke-game-authoring` |
| `smoke/game-authoring/ResourceBinding.cpp` | module-owned | `pf-smoke-game-authoring` |
| `smoke/game-authoring/Persistence.cpp` | module-owned | `pf-smoke-game-authoring` |
| `smoke/game-authoring/Boundary.cpp` | module-owned | `pf-smoke-game-authoring` |
| `smoke/editor-preview/Document.cpp` | module-owned | `pf-smoke-editor-preview` |
| `smoke/editor-preview/Preview.cpp` | module-owned | `pf-smoke-editor-preview` |
| `smoke/editor-preview/Boundary.cpp` | module-owned | `pf-smoke-editor-preview` |
| `smoke/editor-preview/AuthoringRoute.cpp` | module-owned | `pf-smoke-editor-preview` |
| `smoke/editor-preview/HistorySeam.cpp` | module-owned | `pf-smoke-editor-preview` |
| `smoke/editor-preview/PreviewControls.cpp` | module-owned | `pf-smoke-editor-preview` |
| `smoke/world/FloorDepth.cpp` | What the World says about floor depth (#1101): absence is zero so every World written before the field existed draws as it drew, an index outside the World answers zero, one Sector's depth lifts every Layer behind it, depths accumulate backwards, the deepest Sector in front wins rather than the sum so the picture never depends on how many Rooms were authored in a row, a shallower Sector behind a deeper one does not lower the lift, negative depths push the Layers behind down and opposing depths cancel and cross, an empty Layer contributes nothing so the staircase walks over a gap without a special case, the single step and the whole staircase agree, the staircase follows the World with no invalidation, and setting zero pins the Sector with a real override that clearing then deletes rather than leaving behind, the two no longer being one write (#1112), and the corridor rung (#1115): a corridor depth moves every Corridor and leaves every Room on its `Location` type, a Corridor with no rung follows `Location` exactly as it did before the field existed with the fall-through checked at both the unset and the set end of the type, the rung reaches every Corridor and no other Sector type including the Facade that is not a room either, a Sector's own override beats the rung and stays put when the rung moves under it, the Layer staircase accumulates from the corridor depth when the deepest floor in front is a Corridor, a Corridor on the rung does not outrank a deeper Room because the contribution of a Layer is still its deepest floor, a zero rung holds Corridors still while Rooms lift and is reported as set rather than as an absence, clearing the rung puts Corridors back on their type which is not where a zero left it, a rung outside the one-Level band is refused with the Corridor named, and re-asking the same rung changes nothing | `pf-smoke-world` |
| `smoke/persistence/FloorDepth.cpp` | Floor depth round-trips through save and reload (#1101, #1112): every Sector keeps its own signed depth across the round trip, sparseness holds so a World nobody lifted writes no `floorDepth` field at all, a Sector pinned to zero keeps writing its zero and comes back from the document still pinned rather than silently back on a type that lifts it, a zero override held against a lifted type default round-trips through YAML and binary with both opinions intact, clearing is the only act that takes the field back off, a zero override survives the rebuild a structural edit performs, a schema 71 document carrying a `floorDepth` field is refused, and a document claiming schema 73 while carrying a zero depth is refused because the pre-74 writer never emitted one, and the band on the way in (#1111): a hand-edited `floorDepth: 5000` loads as +320 and `-5000` as -320 with the override still present and the Layer behind drawing by the clamped number rather than the typed one, in-band values load exactly as typed at both extremes so the clamp is the identity where it is meant to be silent, a clamped World saves back out at the band edge instead of carrying the mistyped value forward and its loaded value is one the write path accepts so the two ends of the document agree on where the band sits, and a hand-edited zero loads as a real override that saves back out rather than being taken in and then dropped, and the corridor rung on the wire (#1115): the rung round-trips through YAML and binary positive and negative with the Corridor answering it and the Room still answering its type, a zero rung is stored and comes back as the zero rather than as an absence so the save never silently turns 'Corridors hold still' into 'Corridors follow Location', a World with no rung writes no `corridorFloorDepth` field at all and clearing takes the field back off, a schema 74 document with no field loads with every Corridor following `Location` as it did before the rung existed and no migration pass, a schema 74 document carrying the field is refused because the pre-75 writer never emitted one, a hand-edited rung outside the band loads clamped to one Level either way and saves back out clamped, and the rung survives the rebuild every structural edit performs | `pf-smoke-persistence` |
| `smoke/game-authoring/FloorDepth.cpp` | Floor depth through the authoring seam (#1101): setting a depth is one undo step and does not take two, clearing a depth is one undo step, a negative depth undoes and redoes, rewriting the same depth is not a step, clearing an unset depth is not a step, an out-of-band depth is refused and leaves no trace with the refusal saying which Sector and what band, and an index outside the World is refused, and the corridor rung through the seam (#1115): setting the rung is one undo step that undo takes all the way back to no rung rather than to zero, redo puts the authored value back, clearing the rung is one undo step that restores the cleared value and not a zero that would hold every Corridor still, an out-of-band rung is refused and leaves no undo step and no rung with the refusal naming the Corridor, and rewriting the zero the rung already carries is not a step and does not drop it | `pf-smoke-game-authoring` |
| `smoke/world/FloorDepthTypeDefaults.cpp` | The author's per-Sector-type floor depth scheme (#1103): a type with no entry has no opinion and reads as zero, the table covers all eleven Sector types and every row's name round-trips, one type default moves the effective depth of every Sector following it and of no other type, two type defaults read side by side, the Layer staircase follows the type map through the same single sum, the deepest effective floor still wins, an overridden Sector stays put when its type moves and reports its override, clearing one override puts that Sector back on its type, the staircase uses the override rather than the type, setting a type to zero removes its entry, clearing is setting zero, re-asking the same depth changes nothing, the one-Level band is refused with the type named, a refused write leaves the scheme as it was, and every one of the eleven types takes its own depth | `pf-smoke-world` |
| `smoke/persistence/FloorDepthTypeDefaults.cpp` | The per-Sector-type floor depth map saved, loaded, and surviving the rebuild (#1103): a type default round-trips through YAML and binary, a negative default comes back negative, all eleven types round-trip together, an empty map writes no field at all, a cleared type round-trips as no entry rather than as the depth it used to carry, a partially cleared map keeps the surviving row, the schema 73 boundary holds both ways so a pre-feature document loads flat and a schema 72 document carrying the map is refused, a malformed map is refused whole rather than half-loaded, a type default changes nothing else in the document, and the band on the way in (#1111): a hand-edited `depth: 9000` loads as +320 and every Sector following the type answers the clamped number, in-band defaults load exactly as typed at both extremes, a clamped map saves back inside the band with a loaded value the write accepts, and a stored zero entry is refused where deleting the row says the same thing - the pair that makes the type map's zero collapse and the Sector's zero-keeps coherent rather than contradictory | `pf-smoke-persistence` |
| `smoke/game-authoring/FloorDepthTypeDefaults.cpp` | The per-Sector-type floor depth scheme through the authoring seam (#1103): setting a type default is one undo step and does not take two, clearing a type default is one undo step that puts the cleared depth back, a negative type default undoes and redoes, a refused write leaves no undo step, re-asking the same type default is not a step, the type's history does not touch a Sector that overrides it, undoing an override puts the Sector back on its type, and two type defaults undo independently | `pf-smoke-game-authoring` |
| `smoke/render/FloorDepthLift.cpp` | The render-side lift a floor depth produces (#1101, #1102): a depth of 48 lifts the Layer behind by 48 screen pixels, the Layer carrying the depth does not move, a flat World records the stream it recorded before, the lift scales with zoom, `renderWorld` installs the staircase for the frame and recomputes it per frame rather than caching it, a negative depth pushes the Layer behind down, the Sector's own floor-and-ceiling clip moves with the shifted Sector, the selection highlight moves with the selected Sector, and the wireframe-behind overlay shifts with its own Layer | `pf-smoke-render` |
| `smoke/render/FloorDepthAttached.cpp` | A shifted Sector keeps its whole self attached (#1102): its Door records at the shifted position, its Windows and BoothWindow record at the shifted position, its transit geometry, its physical controls and its Furniture record at the shifted position, the aperture stays at its authored screen position regardless of the back Layer's offset, a back Layer shifted clear of an aperture records nothing inside it so the void shows through, and nested aperture recursion draws each deeper Sector under that Sector's own Layer offset | `pf-smoke-render` |
| `smoke/render/FloorDepthPicking.cpp` | The editor stays aimed at what it draws (#1105): the cursor inverts through the same Layer lift the renderer adds and lands on the Sector the shifted picture shows, the stale unlifted mapping lands one Level off that Sector so the checks are not vacuous, a flat World picks bit-identically to the mapping from before the lift term, the pick is zoom-invariant because the lift scales the same way on both sides, the lift belongs to the viewed Layer rather than to the Sector under the cursor, the view Layer is clamped into the World the same way the draw pass clamps it, the grid does not move with the Layer, and the player transport selector does not move with the Layer | `pf-smoke-render` |
| `smoke/render/FloorDepthWorldClip.cpp` | The editor's World clip and scroll range follow the lifted picture (#1109): a lifted Room at the World's top edge draws its full count under the widened clip where the unlifted clip cut it, a pushed-down Layer is not cut at the World's bottom either, the widened box is measured against the unlifted clip so the check cannot pass vacuously once the fixture stops crossing the edge, the grid stays exactly on the unlifted World extent under the widened clip, the scroll range reaches both extremes of the shifted picture while keeping its resting position so adding a depth never jumps the author's view, a pushed picture that still fits is given a bar anyway, a flat World keeps the old scroll arithmetic whole, and the slack is zero for a flat World and scales with zoom | `pf-smoke-render` |
| `smoke/render/FloorDepthGraphOverlay.cpp` | The Graph overlay rides the lift of the Layer it hangs from (#1110): every point the overlay records - vertices, edges and mount triangles alike - sits the full lift up the screen from where a flat World put it, the mount triangle for where a Ladder joins the floor moves the same distance as its own Vertex rather than floating off that floor, the overlay still lifts when driven the way the editor drives it from outside `renderWorld` with the World passed as a parameter and no render scope installed so the fix cannot pass by reading an unwound frame, a flat World draws the overlay exactly as it drew before, the lift is screen pixels so it scales with zoom while the stored depth stays put, a negative depth pushes the overlay down by the same magnitude, and the front Layer's overlay never moves because the front Layer is never lifted | `pf-smoke-render` |
| `smoke/resources/DependencyList.cpp` | A resource's dependency list read against the manifest the application ships (#1130): every `ImageSet` staged from `resources/Resources.yaml` enumerates exactly the dependencies its manifest entry declares, in declaration order, each resolving to the resource its `ref` names and to the same object its by-id accessor returns; the list is the resource's own container and its own elements across calls rather than a copy handed out per call, and what it enumerates is the instance the resource manager holds; two composites staged over one shared sheet enumerate that sheet as one and the same object, so a dependency-driven walk that deduplicates by pointer visits a shared sheet once rather than once per consumer. The declared side is read out of the shipped YAML independently of the manager that reads the same file, so a manifest edit moves the expectation along with it | `pf-smoke-resources` |
<!-- current-ownership-end -->
Simulation Observation was migrated in #280. Its stable registered check
is `simulation/observation`; its old path was
`headless/src/SimulationObservationSmokeChecks.cpp`. It is no longer compiled
or invoked by the legacy aggregate. CTest executes it only as `smoke-simulation`.
#281 migrates `WallRenderSmokeChecks.cpp` to `smoke/render/Walls.cpp`, registered
as `render/walls`. Neither the legacy aggregate nor `--render-checks` invokes
it anymore; its domain CTest owner is `smoke-render`. Agent Path rendering moved
in #291, Shuttle rendering in #292, and remaining Render checks in #294.

#284 migrates the core-only Layer, Sector, Background, Window, Facade,
zero-sized Location, and threshold-layer topology groups to `smoke/world`, with
stable registrations under `smoke-world`. The editor-dependent Background and
Facade panel checks migrated to Editor in #295;
renderer-dependent Facade checks migrated in #294. The legacy aggregate and `--render-checks` no longer
invoke the migrated core Window checks.

#285 migrates all eight Agent activation/Agent group sources into `smoke/agent`,
plus `worldOwnsTypedEntitiesAndInvalidatesHandles` and the Agent ID type assertion
from `SmokeScenario.cpp`. Each of the 101 former named checks is registered
individually, plus `identity`: 53 registrations in `pf-smoke-agent` (core) and
49 in `pf-smoke-agent-editor` (editor). Checks that assert panel labels, undo
history, or clipboard behavior belong to the editor tier, including scenarios
that combine those assertions with World API assertions. Core translation units
contain none of those dependencies. All old sources, declarations, and calls
were removed; neither tier calls the legacy aggregate.

#286 migrates the Colour, Walk speed, Height, and individual-property sources
into the existing Agent tiers as 18 individually selectable checks: 10 core
registrations and eight editor registrations. Registry, World, precedence, and
persistence assertions are core-owned unless a scenario also uses production
editor history, Selection-panel text, or real CPU-side rendering; those mixed
scenarios are editor-owned as coherent checks. The four old sources, declarations,
and calls were removed from the legacy aggregate.

#287 migrates all ten `AgentTag*SmokeChecks.cpp` sources into `smoke/tags`:
13 individually selectable core checks in `pf-smoke-agent-tags` and 38 Editor
checks in `pf-smoke-agent-tags-editor`. Registry and assignment sources are split
by dependency; coherent scenarios that assert panel eligibility, document history,
clipboard, reload, or coordinated save workflows belong to Editor. Every original
assertion is retained, including multi-World and external-registry assertions.
Temporary fixtures use distinct subdirectories of the invocation's unique Context
root. The legacy aggregate and `--coordinated-document-checks` no longer execute
any migrated tag checks. #288 also removes the remaining behaviour portability
owner from that legacy selection.

#288 migrates six Agent behaviour authoring sources into `smoke/behaviours`:
12 individually selectable core checks in `pf-smoke-behaviours` and 14 editor
checks in `pf-smoke-behaviours-editor`. Registry, assignment, and Workflow are
physically split by dependency. Portability, coordinated deletion, schema
reconciliation, and scenarios asserting document history or panels use the editor
tier. All 243 original assertion call sites are preserved. Temporary packages
live below Context-owned invocation roots; each fixture gets its own directory.
The old sources, declarations, and calls are removed. The now-empty
`coordinated-document-checks` CTest entry is removed; its legacy CLI selection
returns 2 with directions to the independent editor modules rather than silently
running unrelated checks.

#289 completes runtime ownership in `pf-smoke-behaviours`: the oversized
`AgentBehaviourRuntimeSmokeChecks.cpp` is split into ten responsibility-based
translation units below, registering all 26 original invocations independently
(38 core checks total). Route-loss versions are selectable as
`routeLossAndTopologyLifecycleV1` and `routeLossAndTopologyLifecycleV2` originally;
#528's v3 fixture migration replaces these with `routeLossAndTopologyLifecycle`
and `routeLossAndTopologyLifecycleReplay`. Preflight, containment and teardown
selectors likewise use resume/close terminology after that migration. Determinism, callbacks, scheduling,
failure containment, and scale assertions are retained. Runtime package files use
Context-owned directories and bundled sources use Context fixture lookup. The old
source, declaration, aggregate call, and dedicated call are removed. The empty
`agent-behaviours` CTest entry is retired; `--agent-behaviour-checks` returns 2 with
directions to the independent modules.

#290 migrates all seven Access permission, Permission adherence, transport landing
adherence, Interaction point mobility/geometry, Door preflight, and threshold
refusal sources into `smoke/permissions`. There are 88 selectable core checks in
`pf-smoke-permissions` and nine Editor checks in `pf-smoke-permissions-editor`.
The former Access runner's calls into adherence suites are now explicit peer
registrations. Transport kinds and landing/destination change variants each have
stable selectors. Core journeys set tag properties through the registry API;
registry-history and Selection assertions are independent Editor peers for all
three transport kinds. Mixed destination authoring/history/persistence scenarios
remain coherent Editor checks. All 549 original assertion call sites are retained.
The old sources, declarations, calls, and `access-permissions` CTest entry are
removed; `--access-permission-checks` returns 2 with migration guidance. Inline Interaction scenarios subsequently migrate in #298 below; the
compile-only API contract remains legacy-owned for its separate follow-up ticket.

#291 migrates all seven Route planning, planning-time property, movement-command,
Mobility profile, restored Path, isolated-Sector pathing, and Agent Path rendering
sources. `pf-smoke-routing` owns 40 individual core registrations;
`pf-smoke-routing-editor` owns nine coherent scenarios asserting clipboard,
Selection presentation, or document/registry history. `pf-smoke-render` owns
`agentPaths`, including Path lines and planning/queue badges. All 347 original
assertion call sites are retained; the Lift cancellation determinism assertion is
instantiated independently for each of its four original boundary values.
Restoration files live in per-check directories below the Context temporary root.
No check reads fixtures from the working directory. The old sources, declarations,
and invocations are removed, including the dedicated restored-Path invocation.
The two empty planning CTest entries are retired; `--route-planning-checks`,
`--route-planning-time-checks`, and `--restored-path-checks` return 2 with guidance.
Route-cost, workspace, and scale checks subsequently migrate in #293 below;
remaining inline checks migrate in #298 below.

#293 migrates the six workspace and perceived route-cost sources into 31
individual Routing registrations (71 core registrations in total). Context resolves
all checked-in World fixtures; no source-location or working-directory lookup
remains. Original workloads, reference oracles, Path digests, and all 241 assertion
call sites remain in their new owners, including explicit tool assertions.
The restoration benchmark and World export command now have standalone tool
entry points under `headless/src/tools/` (#303).
The population workload/assertions compile once in `pf-routing-population-support`,
shared by Routing and the export tool; smoke does not export, sample memory, or
report benchmark timings. Legacy aggregate calls and suite declarations are removed;
`--routing-scale-checks` and `--shuttle-route-checks` return 2 with migration guidance.

#292 migrates 26 inline Transit/transport scenarios from `SmokeScenario.cpp`
into Stairs, Occupants, PlatformLifts, Lifts, and Shuttles, retaining byte-identical
scenario bodies and their timing limits. Escalator walking, onboard Agent deletion
(including the climbing lease case), and Shuttle Door queries each retain their
named scenarios and assertions. `pf-smoke-transports` owns 41 individual checks;
the coherent Escalator property/history workflow belongs to the independently
buildable `pf-smoke-transports-editor`. The two Shuttle Door rendering scenarios
belong to Render (`carriageDoors`, `carriageImages`). The former standalone sources,
declarations, and aggregate/render invocations are removed.

Four full/reduced Lift boarding/crossing checks resolve the checked-in World via
Context. Their sole domain CTest owner is now `smoke-transports`; the two legacy
regression CTest entries are removed. `support/LiftBoarding.cpp` compiles shared
assertions once in `pf-lift-boarding-support`; the legacy file-driven reproduction
wrappers remain outside the module interface until their dedicated tool ticket.
Permission/adherence checks migrated in #290 and movement checks migrated in #291
keep those owners. Route costs remain legacy-owned for #293.

The legacy aggregate is not yet a compatibility orchestrator; converting it is
follow-up work. Other overlapping legacy CTest selections are unchanged.

Paths in the table are relative to `headless/src/`.

#294 completes Render with 78 stable registrations. Ten legacy sources move to
`smoke/render`: draw order (including Window/Background composition), three Door
opening styles, Facade rendering/order, viewport culling/drag/zoom, and render
lifetime. Named scenarios and Door width/open-state variants are individually
selectable; the four existing Wall, Agent Path and Shuttle selectors stay stable.
A new lifetime regression verifies scoped context restoration on success/failure.

Only `backButtonRendersAsOutlineOnly` moves from the mixed two-sided Door Button
source; core authoring, persistence and traversal checks remain legacy-owned.
All 366 original assertion call sites across affected sources remain in their
respective owners. Legacy Render/viewport declarations, calls and CTest entries
are removed; those CLI switches return 2 with migration guidance pending the
separate compatibility-dispatch ticket. Existing standalone Render-slot/tileset
executables and Editor-owned checks retain their owners.

#295 consolidates all six extracted Editor tiers into `pf-smoke-editor` and
migrates the remaining Background, Facade, Door panel, palette and Document
history checks. There are 164 explicit registrations, including a new shared-state
isolation regression. Earlier migration descriptions above record the former tiers; the table below
is their historical migration mapping. The #306 table at the top is the current
ownership authority. Selectors now prefix
scenario names with `agent/`, `tags/`, `behaviours/`, `permissions/`, `routing/`,
`transports/`, `background/`, `facade/`, `doorpanel/`, `palette/`, or `history/`.
No migrated Editor source or invocation remains in the legacy aggregate.
All Editor checks share scoped CPU ImGui and UI-state cleanup. Core module
source lists and dependency tiers are unchanged.

| Check source | Ownership | Target |
| --- | --- | --- |
| `smoke/editor/Isolation.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/permissions/Access.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/Destinations.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/DestinationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/permissions/AccessEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/Identity.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/Activation.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/ActivationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/Registry.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/Assignment.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/Workflow.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RegistryEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/AssignmentEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/PortabilityEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/DeleteEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/SchemaReconciliationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/WorkflowEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/behaviours/RuntimePreflight.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeContainment.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeInstances.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeMovement.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeCallbacks.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeScheduling.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeFailures.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeDeterminism.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeScale.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/behaviours/RuntimeAuthorization.cpp` | module-owned | `pf-smoke-behaviours` |
| `smoke/agent/Colour.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/ColourEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupAssignment.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupAssignmentEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupClipboardEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupCount.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupCountEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupDelete.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupDeleteEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupIdAllocation.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupIdAllocationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/Group.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/GroupTopology.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/GroupTopologyEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/Height.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/HeightEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/IndividualProperties.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/render/AgentPaths.cpp` | module-owned | `pf-smoke-render` |
| `smoke/tags/Assignment.cpp` | module-owned | `pf-smoke-agent-tags` |
| `smoke/tags/AssignmentEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/ClipboardEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/CoordinationEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/DeleteEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/DocumentSaveEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/MobilityProfile.cpp` | module-owned | `pf-smoke-agent-tags` |
| `smoke/tags/Reconciliation.cpp` | module-owned | `pf-smoke-agent-tags` |
| `smoke/tags/RegistryChangeEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/Registry.cpp` | module-owned | `pf-smoke-agent-tags` |
| `smoke/tags/RegistryEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/tags/ReloadEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/agent/WalkSpeed.cpp` | module-owned | `pf-smoke-agent` |
| `smoke/agent/WalkSpeedEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/world/BackgroundCascadeDelete.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/BackgroundPaint.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/BackgroundPlacement.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/BackgroundSector.cpp` | module-owned | `pf-smoke-world` |
| `smoke/editor/Background.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/editor/History.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/render/DoorOpenApart.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/DoorOpenLeft.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/DoorOpenRight.cpp` | module-owned | `pf-smoke-render` |
| `smoke/editor/DoorPanel.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/permissions/Preflight.cpp` | module-owned | `pf-smoke-permissions` |
| `DoorTwoSidedButtonSmokeChecks.cpp` (core only) | `world/TwoSidedButtons.cpp` (#305) | `pf-smoke-world` |
| `smoke/render/DoorButtons.cpp` | module-owned | `pf-smoke-render` |
| `smoke/world/Layers.cpp` | module-owned | `pf-smoke-world` |
| `smoke/transports/Escalators.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/EscalatorsEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/transports/Stairs.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Occupants.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/PlatformLifts.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Lifts.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/Shuttles.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/render/FacadeDrawOrder.cpp` | module-owned | `pf-smoke-render` |
| `smoke/editor/Facade.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/render/Facades.cpp` | module-owned | `pf-smoke-render` |
| `smoke/world/Facades.cpp` | module-owned | `pf-smoke-world` |
| `smoke/startup/Startup.cpp` | module-owned | `pf-smoke-startup` (GUI-enabled builds) |
| `smoke/permissions/InteractionMobility.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/InteractionGeometry.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/routing/IsolatedSectors.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/LadderForceBridgeRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/transports/Boarding.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/routing/LiftRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `MarkerIdentitySmokeChecks.cpp` | `world/MarkerIdentity.cpp` (#305) | `pf-smoke-world` |
| `smoke/metrics/Metrics.cpp` | module-owned | `pf-smoke-metrics` |
| `smoke/routing/Mobility.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/Movement.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/simulation/Timing.cpp` | module-owned | `pf-smoke-simulation` |
| `OccupantPackingChecks.cpp` | module-owned (retained standalone) | `pf-occupant-packing-checks` |
| `smoke/transports/Deletion.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/editor/Palette.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/routing/Workspace.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/DepthContinuity.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/simulation/Pause.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/permissions/Adherence.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/AdherenceEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/render/DrawOrder.cpp` | module-owned | `pf-smoke-render` |
| `smoke/routing/RestoredPaths.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/Planning.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/PlanningEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/routing/PlanningTime.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/routing/PlanningTimeEditor.cpp` | module-owned | `pf-smoke-editor` |
| `SectorTilesetChecks.cpp` | module-owned (retained standalone) | `pf-sector-tileset-checks` |
| `SerializationSmokeChecks.cpp` | removed; all scenarios mapped under #282/#296/#297 below | — |
| `smoke/persistence/{WorldDocuments,AgentRestoration,Layers,DomainReplay,DoorDocuments,LiftDocuments,ShuttleDocuments,DeepLayerReplay,Restoration}.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/render/SerializationRendering.cpp` | module-owned | `pf-smoke-render` |
| `smoke/persistence/Formats.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/TransactionalWrites.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/DocumentPaths.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/DocumentSaves.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/MalformedInput.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/persistence/RecentDocuments.cpp` | module-owned | `pf-smoke-persistence` |
| `smoke/transports/DoorQueries.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/render/Transports.cpp` | module-owned | `pf-smoke-render` |
| `smoke/routing/ShuttleRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `SimulationStepTimingChecks.cpp` | module-owned (retained standalone) | `pf-simulation-step-timing-checks` |
| `smoke/routing/StairRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/world/ThresholdLayerOverlap.cpp` | module-owned | `pf-smoke-world` |
| `smoke/permissions/Refusal.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/routing/ThresholdRouteCost.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/permissions/LandingAdherence.cpp` | module-owned | `pf-smoke-permissions` |
| `smoke/permissions/LandingAdherenceEditor.cpp` | module-owned | `pf-smoke-editor` |
| `smoke/render/ViewportCulling.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/ViewportDragScroll.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/ViewportZoom.cpp` | module-owned | `pf-smoke-render` |
| `smoke/render/Walls.cpp` | module-owned | `pf-smoke-render` |
| `smoke/world/WindowIntoBackground.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/WindowLayers.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/WindowMultiBackground.cpp` | module-owned | `pf-smoke-world` |
| `smoke/render/Lifetime.cpp` | module-owned | `pf-smoke-render` |
| `WorldRenderSlotChecks.cpp` | module-owned (retained standalone) | `pf-world-render-slot-checks` |
| `smoke/simulation/Teardown.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/world/ZeroSizeLocations.cpp` | module-owned | `pf-smoke-world` |
| `SmokeScenario.cpp` | dispatch/platform helpers only; no product scenarios | `promethium-fermide-headless` |
| `smoke/world/ObjectEditing.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/FloorsAndWalls.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/Topology.cpp` | module-owned | `pf-smoke-world` |
| `smoke/world/LayerDeletion.cpp` | module-owned | `pf-smoke-world` |
| `smoke/routing/PathSource.cpp` | module-owned | `pf-smoke-routing` |
| `smoke/simulation/Ticking.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Traversal.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Interactions.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Doors.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/DoorQueues.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/CrossingBands.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/simulation/Scale.cpp` | module-owned | `pf-smoke-simulation` |
| `smoke/transports/Ladders.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/ForceBridges.cpp` | module-owned | `pf-smoke-transports` |
| `smoke/transports/LayerJourney.cpp` | module-owned | `pf-smoke-transports` |
| `InteractionApiCompileCheck.cpp` (compile-only contract) | compile-contract-owned | `pf-interaction-api-compile-contract` (`pf-compile-contracts`) |
| `smoke/simulation/Observation.cpp` | module-owned | `pf-smoke-simulation` |

## Persistence pilot extraction (#282)

The following functions moved out of `SerializationSmokeChecks.cpp` into
`smoke/persistence/Formats.cpp`; their definitions and legacy runner calls were
removed together. Existing assertions are unchanged; only temporary-path setup,
cleanup ownership, function signatures, and the assertion helper changed.

| Original function | Persistence check |
| --- | --- |
| `stringYamlRoundTripsPrimitiveValues` | `yaml-primitives` |
| `binarySerializerHonoursTheSerializerContract` | `binary-contract` |
| `fileYamlRoundTrips` | `yaml-file` |
| `transactionalWriterPreservesOpaqueBytes` | `transactional-bytes` |
| `worldDocumentsUseTheirExactSuffixFormat` | `world-document-formats` |
| `malformedValuesAndInvalidUsageThrowUsefulErrors` | `yaml-errors` |

`checked-in-world` is additional fixture-resolution coverage using
`resources/Office.world.yaml`. #296 further splits these pilot groups as described
below. #297 completes the remaining World restoration, compatibility and domain
migration; neither legacy entry point executes migrated checks.

## Persistence infrastructure extraction (#296)

Ten more functions leave `SerializationSmokeChecks.cpp`, including their legacy
runner calls. All 43 original `require` call sites remain; recent-document path
expectations now use the Context root instead of literal `/tmp` filenames.

| Original function | Persistence check | Source |
| --- | --- | --- |
| `lateWriteFailurePreservesThePreviousSaveFile` | `transactional-late-failure` | `TransactionalWrites.cpp` |
| `saveNeverTouchesAPredictableTemporaryPath` | `transactional-predictable-path` | `TransactionalWrites.cpp` |
| `saveThroughSymlinkUpdatesItsTarget` | `transactional-symlink-target` | `TransactionalWrites.cpp` |
| `saveNeverFollowsASymlinkedTemporaryPath` | `transactional-symlink-temp` | `TransactionalWrites.cpp` |
| `savePreservesExistingFilePermissions` | `transactional-permissions` | `TransactionalWrites.cpp` |
| `concurrentSavesCommitOnlyCompleteDocuments` | `transactional-concurrent` | `TransactionalWrites.cpp` |
| `failedSavePreservesUnsavedChangesState` | `save-dirty-state` | `DocumentSaves.cpp` |
| `serializableTracksModificationState` | `serializable-modification-state` | `DocumentSaves.cpp` |
| `recentFilesPersistAcrossStartup` | `recent-documents-restart` | `RecentDocuments.cpp` |
| `missingRecentFilesCanBeRemovedPersistently` | `recent-documents-missing` | `RecentDocuments.cpp` |

The existing pilot selectors remain, without duplicate registrations:
`transactional-bytes` moves to `TransactionalWrites.cpp`, `yaml-errors` to
`MalformedInput.cpp`, and `world-document-formats` to `DocumentSaves.cpp`.
The latter's suffix, Save As and base-path assertions are extracted once into
`DocumentPaths.cpp` as `document-paths`. Primitive YAML, binary contract (including
invalid binary envelopes/types), YAML file and fixture checks stay in `Formats.cpp`.
This gives 18 selectable checks. The three POSIX-only symlink/permission checks
remain listed on Windows and report an explicit capability skip there.

All writes and recent-document references use Context-owned absolute temporary
paths; fixture reads use `Context::fixture()`. No check changes the working
directory or opens a UI/dialog. `WriteFailure.h` scopes fault-injection reset even
when a check throws. `RecentFiles` is reused from the existing production core;
no editor dependency or duplicate production compilation is introduced.

Verification: full Release build, 81 CTest entries sequentially and at `-j 8`,
fresh GUI-disabled Persistence-only build, and Debug/high-analysis Persistence
and affected legacy tests pass. The contract selects every check from an empty
external directory and runs eight full invocations concurrently. Source comparison
retains all 734 `require` call sites across the original legacy suite and pilot
(normalizing only recent-document paths), with one definition and registration
for each of the ten transferred functions. #297's World/domain migration is not
part of this change.

## Complete World-document Persistence (#297)

All 63 remaining legacy serialization functions are removed with their runner.
The following 61 core scenarios keep their function names as Persistence selectors.
Sources below are under `smoke/persistence`; together with the #282/#296 tables,
this accounts for every former serialization scenario once.

| Original function / Persistence selector | Source |
| --- | --- |
| `worldRoundTripsAuthoredStateAndAgents` | `WorldDocuments.cpp` |
| `legacyWorldYamlStillLoads` | `WorldDocuments.cpp` |
| `legacyVersion3WorldYamlStillLoadsWithDefaultLayers` | `WorldDocuments.cpp` |
| `version4WorldYamlStillLoads` | `WorldDocuments.cpp` |
| `layerFieldsAcceptLegacyNamesAndIndices` | `WorldDocuments.cpp` |
| `agentRestoreRejectsMalformedPositions` | `AgentRestoration.cpp` |
| `agentRestoreRejectsBackgroundAndUnreachableDestination` | `AgentRestoration.cpp` |
| `worldLayerNamesRoundTrip` | `Layers.cpp` |
| `addedLayersAppendToTheBackAndRoundTrip` | `Layers.cpp` |
| `layerCountIsCappedAtCoreMaxLayers` | `Layers.cpp` |
| `oversizedWorldDimensionsAreRefusedBeforeCellAccess` | `Layers.cpp` |
| `levelsHaveNamesLimitsAndCascadingDeletion` | `Layers.cpp` |
| `deletingAMiddleLayerCompactsTheLayersAboveIt` | `Layers.cpp` |
| `deletingTheFrontLayerRemovesTransitsOneLayerBehind` | `Layers.cpp` |
| `layerDeletionPreservesAuthoredRecordDependencies` | `Layers.cpp` |
| `layerDeletionKeepsAtLeastTwoLayers` | `Layers.cpp` |
| `locationEditsArePlannedAndAppliedAtomically` | `DomainReplay.cpp` |
| `editedShuttleRoundTripsWithoutSchemaChanges` | `DomainReplay.cpp` |
| `physicalControlsPreferDistinctWallPositions` | `DomainReplay.cpp` |
| `platformLiftStopDurationRoundTrips` | `DomainReplay.cpp` |
| `enclosedLiftsSupportMultiLevelRooms` | `DomainReplay.cpp` |
| `stopDerivingAddLiftRejectsInvalidLayerIndex` | `DomainReplay.cpp` |
| `stairwellSectorsAreCanvasSelectable` | `DomainReplay.cpp` |
| `staircasesConnectAdjacentCorridorsAndRoundTrip` | `DomainReplay.cpp` |
| `laddersCanBeValidatedEditedAndDeleted` | `DomainReplay.cpp` |
| `stairwellsCanBeValidatedEditedAndDeleted` | `DomainReplay.cpp` |
| `stairwellEditsReplayLocationsBeforeTransits` | `DomainReplay.cpp` |
| `stairwellEditsReplayWalkwaysBeforeTransits` | `DomainReplay.cpp` |
| `ladderEditsReplayLocationsBeforeTransits` | `DomainReplay.cpp` |
| `staircaseEditsReplayLocationsBeforeTransits` | `DomainReplay.cpp` |
| `bulkheadDoorsSupportIndependentObjectEditing` | `DoorDocuments.cpp` |
| `doorOpeningStyleIsAuthoredPersistedAndLegacyDefaulted` | `DoorDocuments.cpp` |
| `doorHeightPersistsAndIsLimitedToRooms` | `DoorDocuments.cpp` |
| `doorOpenLeftPersistsThroughEveryEditorPath` | `DoorDocuments.cpp` |
| `doorOpenRightPersistsThroughEveryEditorPath` | `DoorDocuments.cpp` |
| `doorOpenApartPersistsThroughEveryEditorPath` | `DoorDocuments.cpp` |
| `liftDoorsDefaultToOpenApartWhileOtherDoorsKeepOpenUp` | `DoorDocuments.cpp` |
| `doorStyleMapsAdvanceTheSchemaVersionAndLegacySixStillLoads` | `DoorDocuments.cpp` |
| `liftStopDoorStyleOverridesArePerStopAndPersist` | `LiftDocuments.cpp` |
| `liftCreationStopDoorStylesAreAuthoredAndPersist` | `LiftDocuments.cpp` |
| `liftShortStopDoorStyleVectorEditPreservesEarlierOverrides` | `LiftDocuments.cpp` |
| `liftCarKeepsItsShaftRelativeLevelWhenExtendedDownward` | `LiftDocuments.cpp` |
| `liftDoorStylesFollowStopsWhenTheLiftMovesOrResizes` | `LiftDocuments.cpp` |
| `liftDoorStylesReconcileWhenStopsChange` | `LiftDocuments.cpp` |
| `shuttleDoorStyleOverridesAreIndividualAndPersist` | `ShuttleDocuments.cpp` |
| `shuttleDoorStylesSurviveShuttleMovement` | `ShuttleDocuments.cpp` |
| `shuttleDoorStylesReconcileWhenStopsChange` | `ShuttleDocuments.cpp` |
| `shuttleDoorStylesReconcileWhenCarriageAndDoorLayoutChanges` | `ShuttleDocuments.cpp` |
| `shuttleVehicleEditsRejectZeroValuedFields` | `ShuttleDocuments.cpp` |
| `layerHelperApiIsConsistentWithLayerCount` | `DeepLayerReplay.cpp` |
| `graphConstructionWalksEveryAdjacentLayerPair` | `DeepLayerReplay.cpp` |
| `thresholdsAndTransitsPairTheirOwnAdjacentLayerPair` | `DeepLayerReplay.cpp` |
| `doorAndWindowRemovalWorksOnDeepLayerPairs` | `DeepLayerReplay.cpp` |
| `shuttleDoorCandidatesAreFoundOnTheShuttleLayer` | `DeepLayerReplay.cpp` |
| `candidateReplayIncludesAllLayers` | `DeepLayerReplay.cpp` |
| `liftEditsUseTheLiftsOwnLayer` | `DeepLayerReplay.cpp` |
| `shuttleEditsUseTheShuttlesOwnLayer` | `DeepLayerReplay.cpp` |
| `shuttleDeletionRemovesWindowsOverTheShuttleItself` | `DeepLayerReplay.cpp` |
| `ladderEditsUseTheLaddersOwnLayer` | `DeepLayerReplay.cpp` |
| `stairwellEditsUseTheStairwellsOwnLayer` | `DeepLayerReplay.cpp` |
| `staircaseEditsReturnTheStaircaseOwnLayer` | `DeepLayerReplay.cpp` |

Three rows have explicitly split ownership, with no assertion duplication:
`stairwellSectorsAreCanvasSelectable`,
`staircasesConnectAdjacentCorridorsAndRoundTrip`, and
`laddersCanBeValidatedEditedAndDeleted` retain their core geometry/replay assertions
above. Their leading canvas/render-policy assertions live in
`smoke/render/SerializationRendering.cpp`, registered under the original name
plus `Rendering`. The two entirely rendering-only former scenarios
`onlyTheSelectedLayerIsDrawn` and
`transitsOnTheLayerBehindAreOnlyDrawnThroughApertures` live in that same Render
source under their original selectors. This preserves all 646 legacy assertion
call sites exactly once while keeping Persistence free of editor/render headers.

The former `restoration-checks` CTest workload (five cycles) is now
`persistence/restorationPreservesStatePathsAndLifetimes`, registered through
`smoke/persistence/Restoration.cpp`. Its nine assertions compile once in
`support/Restoration.cpp`, retaining public document-load/reset, registry,
snapshot, serialization, and weak-reference seams. The explicit benchmark in
`tools/RestorationBenchmark.cpp` reuses that workload with optional timing/memory output; it is
not separately registered as smoke coverage. The `serialization-checks` and
`restoration-checks` CTest entries are removed, and `--serialization-checks`
returns 2 with migration guidance rather than silently succeeding.

Coordinated documents remain exclusively in their already-migrated Editor sources
(`tags/CoordinationEditor.cpp`, registry-change/history/save workflows,
and Behaviour portability/reconciliation). #297 does not duplicate or replace
those public API checks. See #287/#288 and the Editor ownership entries above.
Persistence has 80 registrations; Render has 83. Both contract tests enumerate
every selector and run eight concurrent full invocations from an empty external
working directory. The complete Release CTest run also verifies the unchanged
coordinated-document checks.

## Central scenario decomposition (#298)

All 56 remaining product scenarios leave `SmokeScenario.cpp`, with 60 explicit
registrations in their owning modules. Source paths below are relative to
`smoke/`. A selector is the original function name unless variants are listed.
Every original scenario is mapped exactly once here; helpers are not extra checks.

World owns structural authoring, Floor/Wall edits, topology rebuild and Layer
deletion/compaction. Routing owns inferred Path-source selection. Transports owns
Ladder and Force Bridge authoring/admission/leases and the three-Layer Lift journey.
Simulation owns fixed ticks, phases, ordinary traversal, Interaction outcomes,
Door/Bulkhead/Window coordination, queue and crossing-band behavior, and scale.
Determinism assertions stay with the scenario whose outcome they compare, rather
than becoming a central scenario library. Existing Persistence scenarios and
serialization/replay assertions retain their owners unchanged.

| Original scenario | Owner/source | Selector variants (otherwise original name) |
| --- | --- | --- |
| `markerPlacementEnforcesPaletteCoreRules` | `world/ObjectEditing.cpp` (`pf-smoke-world`) | — |
| `corridorDoorPlacementEnforcesPaletteRules` | `world/ObjectEditing.cpp` (`pf-smoke-world`) | — |
| `objectMoveValidatesAndRebuildsOnceCommitted` | `world/ObjectEditing.cpp` (`pf-smoke-world`) | — |
| `windowResizeUsesWindowPlacementRules` | `world/ObjectEditing.cpp` (`pf-smoke-world`) | — |
| `doorResizeRespectsDoorPlacementRules` | `world/ObjectEditing.cpp` (`pf-smoke-world`) | — |
| `sharedLocationWallsCanBeOpenedAndRestored` | `world/FloorsAndWalls.cpp` (`pf-smoke-world`) | — |
| `walkwayEditingEnforcesPlacementMovementAndOccupancyRules` | `world/FloorsAndWalls.cpp` (`pf-smoke-world`) | — |
| `deletingWalkwayPreservesUnrelatedRoomDoor` | `world/FloorsAndWalls.cpp` (`pf-smoke-world`) | — |
| `pausedTopologyRebuildIsAtomicAndCleansOwnership` | `world/Topology.cpp` (`pf-smoke-world`) | — |
| `traversalGeometryPolicyIsWorldOwned` | `world/Topology.cpp` (`pf-smoke-world`) | — |
| `runMiddleLayerDeletion` | `world/LayerDeletion.cpp` (`pf-smoke-world`) | — |
| `inferredPathSourceDoesNotMakeAgentDoubleBack` | `routing/PathSource.cpp` (`pf-smoke-routing`) | — |
| `accumulatedRenderTimeAdvancesWholeTicksOnly` | `simulation/Ticking.cpp` (`pf-smoke-simulation`) | — |
| `runOrdinaryPathScenario` | `simulation/Ticking.cpp` (`pf-smoke-simulation`) | — |
| `ordinaryTraversalCommitsOnlyAtDestination` | `simulation/Traversal.cpp` (`pf-smoke-simulation`) | — |
| `deniedTraversalCannotBeCrossed` | `simulation/Traversal.cpp` (`pf-smoke-simulation`) | — |
| `cancellationReleasesPermitWithoutCommitting` | `simulation/Traversal.cpp` (`pf-smoke-simulation`) | — |
| `typedLightingInteractionCoalescesAndCancelsByRequester` | `simulation/Interactions.cpp` (`pf-smoke-simulation`) | — |
| `repeatedInteractionsRetireTerminalRecords` | `simulation/Interactions.cpp` (`pf-smoke-simulation`) | — |
| `interactionBindingAggregationIsMeaningful` | `simulation/Interactions.cpp` (`pf-smoke-simulation`) | — |
| `singleAgentDoorJourney` | `simulation/Doors.cpp` (`pf-smoke-simulation`) | `singleAgentDoorJourneyManual`, `singleAgentDoorJourneyAutomatic` |
| `automaticBulkheadSensesNearbyNonTraveller` | `simulation/Doors.cpp` (`pf-smoke-simulation`) | — |
| `bulkheadAndWindowThresholdsUseTraversalResources` | `simulation/Doors.cpp` (`pf-smoke-simulation`) | — |
| `agentsPressUpcomingDoorButtonsWhilePassing` | `simulation/Doors.cpp` (`pf-smoke-simulation`) | — |
| `remoteDoorUsesOnePhysicalOperatorAndSharedOperation` | `simulation/Doors.cpp` (`pf-smoke-simulation`) | — |
| `remoteDoorWithoutReachableControlIsUnavailable` | `simulation/Doors.cpp` (`pf-smoke-simulation`) | — |
| `wideDoorLanesAndGracefulDisableAreSafe` | `simulation/Doors.cpp` (`pf-smoke-simulation`) | — |
| `doorLeasesAndSensorObservationsPreventUnsafeClosure` | `simulation/Doors.cpp` (`pf-smoke-simulation`) | — |
| `unavailableDoorRejectsTraversal` | `simulation/Doors.cpp` (`pf-smoke-simulation`) | — |
| `fairDoorQueuesServeBothSidesInStableOrder` | `simulation/DoorQueues.cpp` (`pf-smoke-simulation`) | — |
| `queueChainsFollowWithoutCompressing` | `simulation/DoorQueues.cpp` (`pf-smoke-simulation`) | `queueChainsFollowWithoutCompressingDefaultLeft`, `queueChainsFollowWithoutCompressingDefaultRight`, `queueChainsFollowWithoutCompressingWideLeft`, `queueChainsFollowWithoutCompressingWideRight` |
| `overflowingQueueAlwaysHasWalkableTailTargets` | `simulation/DoorQueues.cpp` (`pf-smoke-simulation`) | — |
| `queuePositionsPreferObjectProximityThenAgentProximity` | `simulation/DoorQueues.cpp` (`pf-smoke-simulation`) | — |
| `doorQueueRequestsBeforeOccupiedTail` | `simulation/DoorQueues.cpp` (`pf-smoke-simulation`) | — |
| `queuedCancellationReleasesAndAdvancesPositions` | `simulation/DoorQueues.cpp` (`pf-smoke-simulation`) | — |
| `resilientWaitingRetainsPriorityAndExpiresPermits` | `simulation/DoorQueues.cpp` (`pf-smoke-simulation`) | — |
| `doorCrossingBandPredicateShape` | `simulation/CrossingBands.cpp` (`pf-smoke-simulation`) | — |
| `doorVertexCarriesCrossingWidth` | `simulation/CrossingBands.cpp` (`pf-smoke-simulation`) | — |
| `crossingWidthGrantsHeadOfQueueBeforeCentre` | `simulation/CrossingBands.cpp` (`pf-smoke-simulation`) | — |
| `narrowDoorBandArrivalGrantsAtCentreTolerance` | `simulation/CrossingBands.cpp` (`pf-smoke-simulation`) | — |
| `bandArrivalCrossesWideDoorFromStandingPosition` | `simulation/CrossingBands.cpp` (`pf-smoke-simulation`) | — |
| `bandArrivalComposesWithEarlyStopForContendedDoor` | `simulation/CrossingBands.cpp` (`pf-smoke-simulation`) | — |
| `bandArrivalLeavesNonCrossingAgentsUnaffected` | `simulation/CrossingBands.cpp` (`pf-smoke-simulation`) | — |
| `runScaledWorld` | `simulation/Scale.cpp` (`pf-smoke-simulation`) | — |
| `roomLadderEditingCalculatesAndMaintainsWalkwayEndpoints` | `transports/Ladders.cpp` (`pf-smoke-transports`) | — |
| `finiteCapacityLadderSerializesAdmissionAndClimbsAtConfiguredSpeed` | `transports/Ladders.cpp` (`pf-smoke-transports`) | — |
| `ladderQueuePositionsPreferAgentApproachSide` | `transports/Ladders.cpp` (`pf-smoke-transports`) | — |
| `ladderAdmissionsMaintainPhysicalSpacing` | `transports/Ladders.cpp` (`pf-smoke-transports`) | — |
| `extensibleLadderUsesDesiredStateAndLeases` | `transports/Ladders.cpp` (`pf-smoke-transports`) | — |
| `directionalLadderBoundsBatchesAndPreventsOpposingAdmission` | `transports/Ladders.cpp` (`pf-smoke-transports`) | — |
| `forceBridgeObjectEditingIsAtomic` | `transports/ForceBridges.cpp` (`pf-smoke-transports`) | — |
| `forceBridgeWalkwayDeletionUpdatesItsDestination` | `transports/ForceBridges.cpp` (`pf-smoke-transports`) | — |
| `forceBridgePreparationUsesNearControl` | `transports/ForceBridges.cpp` (`pf-smoke-transports`) | — |
| `extendedForceBridgeAllowsConcurrentTwoWayTraffic` | `transports/ForceBridges.cpp` (`pf-smoke-transports`) | — |
| `extensibleForceBridgeCompletesThroughPhysicalControl` | `transports/ForceBridges.cpp` (`pf-smoke-transports`) | — |
| `runThreeLayerTransitJourney` | `transports/LayerJourney.cpp` (`pf-smoke-transports`) | — |

The queue-chain variants retain both separations (default and 0.8) and both
approach directions, each with repeated trace comparison. A failed queue assertion
now throws through the harness instead of returning `false` (exit status zero)
from the old `main`. Each check boundary reports failure and continues its module.
The 500-Agent/32-resource/60-tick workload still compares metrics-disabled and
metrics-enabled event/snapshot digests, followed by the 1,000-Agent stretch case.
Only informational wall-clock/working-set sampling and printed digest reports are
removed; no elapsed-time threshold or product assertion changes.

`support/PathFixture.h` constructs the same two-node Path for World, Simulation
and Transports; `support/SimulationTrace.h` retains the exact snapshot/event
canonicalization used by Layer deletion, the deep Transit journey and ordinary
Path determinism. These are narrow shared mechanics, not scenario registrations
or World builders. `simulation/InteractionResults.h` locally shares terminal-event
observation between Interaction and Door safety checks. Builders, assertions and
scenario-specific trace types remain in their owning translation units.

World now has 22 checks, Routing 72, Transports 53, and Simulation 37.
Their public CLI contracts enumerate every selector and run each from an empty
external directory; Simulation also gains eight concurrent full invocations.
The central runner retains only dispatch to unmigrated suites/tools and platform
memory/process helpers. It no longer defines or invokes any extracted scenario;
compatibility orchestration, tool separation, remaining standalone source
migrations and compile-only target work are deliberately not part of #298.

## Complete Simulation lifecycle migration (#299)

The three remaining legacy Simulation suites move into the core-only
`pf-smoke-simulation` module as 18 explicit registrations. Together with the 37
existing checks, Simulation now owns 55 stable selectors.

| Former legacy group | Module source | Selectable checks |
| --- | --- | ---: |
| Pause position, retained Furniture depth and topology edits | `smoke/simulation/Pause.cpp` | 7 |
| Non-finite and boundary timing | `smoke/simulation/Timing.cpp` | 9 |
| World teardown and topology replacement | `smoke/simulation/Teardown.cpp` | 4 |

Pause registers Path clearing, both ordinary walking states, Staircase traversal,
and Stairwell traversal independently. Timing registers each Door/transport/API/
replay validation family and both valid-boundary groups independently. Teardown
registers built and unbuilt World destruction, Door threshold ownership, and stale
Graph replacement independently. All original assertions remain in their moved
or shared bodies; the stable `observation` group and existing repeated-run
Simulation determinism assertions remain owned by the same module.

`NonFiniteTimingSmokeChecks.cpp`, `WorldTeardownSmokeChecks.cpp`, and their legacy
aggregate calls are removed. Pause-position assertions compile once in
`support/PausePosition.cpp`; the five Simulation registrations are their sole
smoke owner, while the explicit legacy reproduction command reuses the support
without becoming another smoke execution path. The old teardown CLI selection
returns migration guidance. `SimulationStepTimingChecks.cpp` remains an independent standalone check for
#302 and is not consolidated solely for naming consistency. Along with
`OccupantPackingChecks.cpp`, `WorldRenderSlotChecks.cpp`, and
`SectorTilesetChecks.cpp`, it keeps a direct executable target while receiving the
shared C++20, warning, elevated-analysis, timeout, and labelled CTest policy.

The exact 55-selector contract executes every check independently and performs
eight simultaneous complete invocations from an empty external directory.
Simulation links only smoke support, pause support, production core, YAML, and Lua;
there are no Editor, renderer, ImGui, HTTP, graphics, dialog, or interactive-input
dependencies.

## Metrics smoke module (#300)

The formatting, endpoint, concurrent scrape, lifecycle, resource-label and
cardinality assertions from `MetricsChecks.cpp` move together to
`smoke/metrics/Metrics.cpp`, registered as `metrics` in `pf-smoke-metrics`.
Their assertion expressions and observable HTTP expectations are unchanged.
The module is the sole smoke owner and links HTTP support explicitly; the old
aggregate source, call, and `metrics-smoke` CTest entry are removed.

`smoke-metrics-contract` verifies listing, focused selection, misuse, external
working-directory cleanliness, and eight concurrent runs using ephemeral
loopback ports. CTest owns direct execution through `smoke-metrics`, labelled
`smoke;metrics;http`, with a 30-second timeout. The metrics service now lives in
`tools/MetricsServer.cpp`, built independently as `pf-metrics-server` (#303);
it is not a smoke registration.

## Graphics Startup smoke module (#301)

The graphics-initialization subprocess check moves from
`GraphicsStartupSmokeChecks.cpp` to `smoke/startup/Startup.cpp`, registered as
`graphicsInitializationFailure` in `pf-smoke-startup`. The module launches the
required `editor` product with an unavailable SDL video driver and accepts only a
normal non-zero exit. A signal, Windows abort/crash code, timeout, launch failure,
zero exit, or missing/non-executable child product fails the check; required
products never become skips.

The target and its two CTest entries exist only with `PF_BUILD_GUI=ON`, preventing
impossible registration where the optional GUI capability is disabled. The target
depends on `editor`, embeds its built path for direct execution, and permits an
explicit `PF_GUI_EXECUTABLE` override for the missing-product contract. Both tests
are labelled for GUI graphics subprocess behavior and use `RUN_SERIAL` because the
child writes the production startup log. The old `graphics-startup-failure` entry
and aggregate source ownership are removed; `--graphics-startup-smoke` returns 2
with migration guidance.

## Support and non-smoke code

- `smoke/editor/Main.cpp`: the sole cross-domain Editor registry. The former
  domain `EditorMain.cpp` files are removed. `editor/State.cpp` scopes shared UI
  state and CPU ImGui; domain `EditorState.h` files alias that common boundary.
- `smoke/tests/EditorContract.cmake`: exact inventory, every selection, misuse,
  empty working directory and eight concurrent full invocations; owned by
  `smoke-editor-contract` (`harness;editor`).
- `smoke/{agent,tags,behaviours,permissions,routing}/Main.cpp`: core registries.
  `Checks.h` files declare registrations. Domain temporary-directory and runtime
  fixture helpers remain local, with Context-owned storage.
- Agent, Tags, Behaviours, Permissions and Routing contract scripts now test only
  their core runners (`harness;core`); Editor coverage has one contract owner.
- `src/DocumentEdit.cpp`, `src/AgentGroupsPanel.cpp`,
  `src/AgentGroupAssignmentPanel.cpp`, and `src/AgentClipboard.cpp`: production
  seams compiled once in `pf-agent-editing`, shared by the GUI, remaining legacy
  checks, and cross-domain Editor module. `src/DoorPanel.cpp` now also compiles
  in this shared library rather than separately in each consumer. Not smoke sources.

- `RenderGuiStubs.cpp` and `support/ImGuiContext.cpp`: reusable CPU-only support,
  compiled by `pf-headless-render-support`, not independent checks.
- `smoke/world/Main.cpp`: explicit World registry, not extra coverage.
- `smoke/tests/WorldContract.cmake`: World CLI and arbitrary-working-directory
  contract (`harness;core`, not smoke coverage).
- `smoke/persistence/Main.cpp`: explicit Persistence registry, not extra coverage.
- `smoke/tests/PersistenceContract.cmake`: Persistence CLI, external working
  directory, and concurrent invocation contract (`harness;core`, not smoke).
- `smoke/render/Main.cpp`: explicit Render registry, not extra coverage.
- `smoke/render/State.cpp` and `Checks.h`: module-local per-registration UI,
  selection, tileset and CPU ImGui isolation, not extra domain coverage.
- `smoke/tests/RenderContract.cmake`: public Render CLI contract and no-output-file
  verification, executed by `smoke-render-contract` (harness, not smoke coverage).
- `smoke/startup/Main.cpp` and `Checks.h`: the GUI-capability-gated Startup registry.
- `smoke/tests/StartupContract.cmake`: Startup CLI, controlled child failure, and
  required-child failure contract; owned by serialized `smoke-startup-contract`.
- `smoke/simulation/Main.cpp`: explicit Simulation registry, not extra coverage.
- `smoke/support/Smoke.cpp`: harness mechanics only, owned by `pf-smoke-support`.
- `smoke/tests/Probe.cpp`: synthetic harness contract checks, owned by
  `pf-smoke-harness-probe`; CTest owns their execution through
  `smoke-harness-contract`, not as domain smoke coverage.
- `smoke/transports/Main.cpp` and `Checks.h`: explicit core registry;
  `EscalatorFixture.h`: module-local fixture shared by core and editor tiers.
- `smoke/tests/TransportsContract.cmake`: exact registries, individual selection,
  CLI misuse, empty working directory, and eight concurrent core invocations;
  owned by `smoke-transports-contract` (`harness;core`).
- `support/LiftBoarding.cpp`: shared assertion helpers compiled once by
  `pf-lift-boarding-support`, not an additional CTest execution owner.
- `support/PausePosition.cpp`: shared pause-position assertion/reproduction
  mechanics compiled once by `pf-pause-position-support`. Simulation owns their
  only smoke registrations; `tools/PausePositionRepro.cpp` reuses the mechanics
  for the standalone minimal and file-backed diagnostic (#304).
- `support/LiftBoarding.cpp`: shared Lift assertion/reproduction mechanics
  compiled once by `pf-lift-boarding-support`. Transports owns the smoke
  registrations; `tools/LiftRepro.cpp` owns the standalone crossing and boarding
  diagnostic contract (#304). No Lift repro source is compiled by a smoke runner.
- `tools/RestorationBenchmark.cpp`, `tools/GenerateRoutingWorld.cpp`,
  `tools/MetricsServer.cpp`, `tools/LiftRepro.cpp`, and
  `tools/PausePositionRepro.cpp` own independent executables (#303/#304), with no
  smoke-check linkage. Legacy selections return 2 with migration guidance.
  `headless-tools-contract` verifies their [command contracts](headless-tools.md).
- `support/Restoration.cpp`: shared public load/reset workload and assertions,
  compiled once by `pf-restoration-support`. Persistence owns smoke execution;
  `tools/RestorationBenchmark.cpp` reuses it only for the explicit reporting benchmark.
- `support/RoutingPopulation.cpp`: shared deterministic population workload and
  assertions, compiled once by `pf-routing-population-support`. Only explicit
  tools enable its export and timing/memory reporting; no extra CTest owner.
- `scripts/generate_new_world.cpp` and `scripts/tests/world_generator_cli.cmake`
  remain with the existing `pf-generate-world` target and generator CTest entries.
  Vendored dependency tests are outside this migration.
- `InteractionApiCompileCheck.cpp`: an object-only public API contract owned by
  `pf-interaction-api-compile-contract`; `pf-compile-contracts` includes it in the
  default build, so a violated static assertion fails compilation without a
  runnable smoke owner.
- `GameOnlyLinkContract.cpp` (#967): an object-only link contract owned by
  `pf-game-only-link-contract`, also in `pf-compile-contracts`. It is compiled
  against `pf-game-runtime` alone — no `PF_INCLUDE_DIR`, no authoring — so its
  static assertions and its `__has_include` guard prove that a game linking only
  the runtime cannot reach a mutable `World` or even find the authoring header.
- `SimulationStepTimingChecks.cpp`, `OccupantPackingChecks.cpp`,
  `WorldRenderSlotChecks.cpp`, and `SectorTilesetChecks.cpp`: retained direct,
  headless standalone executables. Their CTest labels include `smoke;standalone`
  plus `core` or `render`; they use the same warnings and elevated analysis as
  modular smoke targets.

This is source-level ownership, not a promised future taxonomy: mixed dependency
sources still need splitting before their follow-up domain migrations.

#475 adds `standingDoorClearance` and `standingDoorWorldJourneys`, both owned by
`smoke/agent/Height.cpp` in `pf-smoke-agent`; no source ownership migration.
