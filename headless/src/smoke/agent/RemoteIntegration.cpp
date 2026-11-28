#include "Checks.h"
#include "MobilityLifecycle.h"
#include "../simulation/InteractionResults.h"
#include "core/AgentTagRegistryDocument.h"
#include "core/AccessPanel.h"
#include "core/Button.h"
#include "core/DoorSectorObject.h"
#include "core/Lift.h"
#include "core/LiftTransit.h"
#include "core/Window.h"
#include <yaml-cpp/yaml.h>
#include <cmath>
#include <fstream>
#include <limits>
#include <set>

namespace
{
	using smoke::require;

	void clean(core::World& world)
	{
		world.advanceTicks(600);
		auto snapshot = world.getSimulationSnapshot();
		require(snapshot.interactionRequests.empty() && snapshot.deviceOperations.empty()
			&& snapshot.traversalRequests.empty() && snapshot.traversalPermits.empty(), "Mixed journey leaked coordination work");
	}

	void remoteMixedControls(smoke::Context const& context)
	{
		// One Sector, two Levels, three physical centres, deliberately different
		// from their approach points. A persisted Local depth must not become range.
		core::World scene("Mixed remote controls", 10, 3);
		auto front = scene.addRoom("Front", 0, 0, 0, 10, 2);
		auto back = scene.addRoom("Back", 1, 0, 0, 10, 2);
		for (unsigned x = 0; x < 10; ++x) scene.addSectorWalkway(back, 1, x);
		auto booth = std::static_pointer_cast<const core::BoothWindow>(scene.addBoothWindow(0, 0, 4).object);
		auto made = scene.addAccessPanel(back, 0, 2);
		auto panel = std::static_pointer_cast<const core::AccessPanelSectorObject>(made.sector->getObject(made.index))->getPanel();
		auto buttonMade = scene.addSectorLightSwitch(back, 7);
		auto button = std::dynamic_pointer_cast<const core::Button>(buttonMade.sector->getObject(buttonMade.index)->_getObject());
		scene.finishBuild(); scene.pauseSimulation();
		auto id = scene.createAgent("Cross-Level remote", back, 1, 4.5f);
		require(scene.setAgentIndividualObjectUsage(id, core::ObjectUsage::RemoteControl)
			&& scene.setAgentIndividualObjectUsageDistance(id, 10.f), "Mixed control authoring failed");
		auto file = context.temporaryRoot() / "controls.world.yaml"; scene.saveTo(file.string());
		auto yaml = YAML::LoadFile(file.string()); yaml["agents"][0]["localDepth"] = 7;
		{ std::ofstream out(file); out << yaml; }
		auto world = core::loadWorldDocument(file);
		require(bool(world), "Mixed controls depth document refused");
		panel = world->lookupAccessPanel(panel->getId()); booth = world->lookupBoothWindow(booth->getDeviceId());
		auto actor = world->lookupAgent(id).entity;
		require(actor->getLocalDepth() == 7, "Authored Local depth lost");
		auto position = actor->getGlobalPosition();
		for (unsigned category = 0; category < 3; ++category)
		{
			auto centre = category == 0 ? panel->getPosition() + panel->getSize() * .5f
				: category == 1 ? booth->getPosition() + booth->getSize() * .5f : button->getPosition() + button->getSize() * .5f;
			auto measured = std::hypot(double(position.x) - centre.x, double(position.y) - centre.y);
			auto range = float(measured);
			if (double(range) < measured) range = std::nextafter(range, std::numeric_limits<float>::infinity());
			auto request = [&] { return category == 0 ? world->requestAccessPanel(panel->getId(), core::AccessPanel::Action::Open, id)
				: world->requestInteraction(category == 1 ? booth->getPanel() : buttonMade.interactionPoint, id); };
			world->pauseSimulation();
			require(world->setAgentIndividualObjectUsageDistance(id, range - .0001f), "Outside range edit failed");
			require(!request(), "Mixed control accepted outside physical centre range");
			require(world->setAgentIndividualObjectUsageDistance(id, range), "Inclusive range edit failed");
			auto accepted = request(); require(bool(accepted), "Same-Sector cross-Level inclusive range refused category=" + std::to_string(category));
			// Loss of mode before execution publishes cancellation for every category.
			require(world->setAgentIndividualObjectUsage(id, core::ObjectUsage::None), "Paused mode edit refused");
			require(simulation_smoke::observedInteractionResult(*world, accepted) == core::InteractionResult::Cancelled,
				"Mixed pending request not cancelled");
			require(!request(), "None acquired an Arms fallback");
			require(world->setAgentIndividualObjectUsage(id, core::ObjectUsage::RemoteControl), "Remote restoration failed");
			accepted = request(); require(bool(accepted), "Remote request after cancellation refused");
			world->resumeSimulation(); world->advanceTicks(180);
			require(simulation_smoke::observedInteractionResult(*world, accepted) == core::InteractionResult::Succeeded,
				"Mixed control did not publish success");
			require(actor->getGlobalPosition() == position && actor->getLocalDepth() == 7, "Remote control approached or changed depth");
		}
		require(panel->getState() == core::AccessPanel::State::Open && booth->getState() == core::Window::State::Open
			&& !world->getSector(back)->areLightsOn(), "Mixed device state mismatch");
		world->pauseSimulation();
		auto outsider = world->createAgent("Other Sector", front, 0, 4.5f);
		require(world->setAgentIndividualObjectUsage(outsider, core::ObjectUsage::RemoteControl)
			&& world->setAgentIndividualObjectUsageDistance(outsider, 100.f), "Outsider authoring failed");
		require(!world->requestAccessPanel(panel->getId(), core::AccessPanel::Action::Close, outsider)
			&& !world->requestInteraction(booth->getPanel(), outsider)
			&& !world->requestInteraction(buttonMade.interactionPoint, outsider), "Mixed controls crossed Sector boundary");
		require(world->setAgentIndividualObjectUsageDistance(id, 10.f)
			&& world->setAgentIndividualRemoteAccessPanels(id, false), "Panel category edit failed");
		require(!world->requestAccessPanel(panel->getId(), core::AccessPanel::Action::Close, id), "Disabled remote panel fell back to Arms");
		require(world->setAgentIndividualRemoteAccessPanels(id, true)
			&& world->setAgentIndividualRemoteBoothWindowShutters(id, false), "Independent shutter category edit failed");
		require(!world->requestInteraction(booth->getPanel(), id), "Disabled remote shutter fell back to Arms");
		auto closePanel = world->requestAccessPanel(panel->getId(), core::AccessPanel::Action::Close, id);
		require(bool(closePanel), "Shutter flag disabled unrelated panel category");
		world->resumeSimulation(); world->advanceTicks(180);
		require(simulation_smoke::observedInteractionResult(*world, closePanel) == core::InteractionResult::Succeeded,
			"Mixed panel Close did not succeed");
		world->pauseSimulation();
		require(world->setAgentIndividualRemoteBoothWindowShutters(id, true), "Shutter restoration failed");
		auto closeShutter = world->requestInteraction(booth->getPanel(), id);
		require(bool(closeShutter), "Mixed shutter Close request failed");
		world->resumeSimulation(); world->advanceTicks(180);
		require(simulation_smoke::observedInteractionResult(*world, closeShutter) == core::InteractionResult::Succeeded,
			"Mixed shutter Close did not succeed");
		auto lights = world->requestInteraction(buttonMade.interactionPoint, id);
		require(bool(lights), "Mixed lights request failed");
		world->advanceTicks(180);
		require(simulation_smoke::observedInteractionResult(*world, lights) == core::InteractionResult::Succeeded
			&& panel->getState() == core::AccessPanel::State::Closed && booth->getState() == core::Window::State::Closed
			&& !world->getSector(back)->areLightsOn() && actor->getGlobalPosition() == position,
			"Mixed closing outcomes or stationary operation changed");
		clean(*world);
	}
}

void agent_smoke::registerRemoteIntegration(std::vector<smoke::Check>& checks)
{
	checks.push_back({"remoteMixedControls", remoteMixedControls});
}
