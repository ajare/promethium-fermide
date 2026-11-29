#include "WorldRenderStack.h"
#include "WorldRenderSlotAllocator.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <GL/glew.h>

#include <mpp/Camera.h>
#include <mpp/ClipRectangle.h>
#include <mpp/Colour.h>
#include <mpp/Logger.h>
#include <mpp/RenderSystem.h>
#include <mpp/RenderTexture.h>
#include <mpp/ResourceManager.h>
#include <mpp/Scene.h>
#include <mpp/helper/LineBatchDataProvider.h>
#include <mpp/helper/LineBatchRenderer.h>
#include <mpp/helper/TriangleBatchDataProvider.h>
#include <mpp/helper/TriangleBatchRenderer.h>
#include <mpp/mesh/VertexTypeSpecification.h>

#include <willpower/application/resourcesystem/DirectoryResourceLocation.h>
#include <willpower/application/resourcesystem/ImageResource.h>
#include <willpower/application/resourcesystem/ImageSetResource.h>
#include <willpower/application/resourcesystem/ResourceManager.h>
#include <willpower/common/Logger.h>
#include <yaml-cpp/yaml.h>

#include "core/ManifestCatalogResolver.h"
#include "core/WorldDocument.h"
#include "AtlasInstall.h"
#include "ObjectTileset.h"
#include "SectorSheetHoldings.h"
#include "SectorTileset.h"
#include "TilesetResources.h"
#include "WorldDrawList.h"
#include "WorldDrawSegments.h"

namespace resources = wp::application::resourcesystem;
namespace
{
	using Float = mpp::mesh::DataTypeFloat;
	using Byte = mpp::mesh::DataTypeUnsignedByte;
	using pf::render::RedShift;
	using pf::render::GreenShift;
	using pf::render::BlueShift;
	using pf::render::AlphaShift;

	// The `same()` helpers that used to sit here went with the segment
	// builder to `WorldDrawSegments.cpp`, which is the only place the
	// equality of two recorded clips is asked (#1089).

	mpp::Colour colour(PackedColourValue value)
	{
		return {
			static_cast<float>((value >> RedShift) & 0xff) / 255.0f,
			static_cast<float>((value >> GreenShift) & 0xff) / 255.0f,
			static_cast<float>((value >> BlueShift) & 0xff) / 255.0f,
			static_cast<float>((value >> AlphaShift) & 0xff) / 255.0f
		};
	}

	void bytes(PackedColourValue value, uint8_t& red, uint8_t& green, uint8_t& blue,
		uint8_t& alpha)
	{
		red = static_cast<uint8_t>((value >> RedShift) & 0xff);
		green = static_cast<uint8_t>((value >> GreenShift) & 0xff);
		blue = static_cast<uint8_t>((value >> BlueShift) & 0xff);
		alpha = static_cast<uint8_t>((value >> AlphaShift) & 0xff);
	}

	// Thick lines stay native line primitives (ADR 0010). The requested width
	// is clamped to what the driver advertises rather than being turned into
	// filled geometry, so a line remains a line at every width.
	void setNativeLineWidth(mpp::RenderSystem const& renderSystem, float width)
	{
		auto const& range = renderSystem.getCaps().aliasedLineWidthRange;
		glLineWidth(std::clamp(width, range[0], range[1]));
	}

	class TriangleProvider final
		: public mpp::helper::TriangleBatch2DDataProvider<Float, Float, Byte>
	{
	public:
		void set(std::vector<WorldDrawList::Triangle> triangles, Vec2 origin)
		{
			mTriangles = std::move(triangles);
			mOrigin = origin;
			setNumPrimitives(mTriangles.size());
		}

		void position(uint32_t, uint32_t index, float& x0, float& y0,
			float& x1, float& y1, float& x2, float& y2) override
		{
			auto const& triangle = mTriangles.at(index);
			auto transform = [this](Vec2 point)
			{
				// MPP's 2D vertex shader converts top-left-origin screen Y to
				// OpenGL coordinates. Supplying an already-inverted Y flips the
				// complete canvas a second time.
				return Vec2{ point.x - mOrigin.x, point.y - mOrigin.y };
			};
			auto const a = transform(triangle.positions[0]);
			auto const b = transform(triangle.positions[1]);
			auto const c = transform(triangle.positions[2]);
			x0 = a.x; y0 = a.y;
			x1 = b.x; y1 = b.y;
			x2 = c.x; y2 = c.y;
		}

		void texcoords(uint32_t, uint32_t index, float& u0, float& v0,
			float& u1, float& v1, float& u2, float& v2) override
		{
			auto const& uv = mTriangles.at(index).texcoords;
			u0 = uv[0].x; v0 = 1.0f - uv[0].y;
			u1 = uv[1].x; v1 = 1.0f - uv[1].y;
			u2 = uv[2].x; v2 = 1.0f - uv[2].y;
		}

		void colour(uint32_t, uint32_t index, uint8_t& red, uint8_t& green,
			uint8_t& blue, uint8_t& alpha) override
		{
			bytes(mTriangles.at(index).colour, red, green, blue, alpha);
		}

		mpp::Colour diffuse(uint32_t) override { return mpp::Colour::White; }

		void getBounds(glm::vec3& minimum, glm::vec3& maximum) override
		{
			minimum = { 0.0f, 0.0f, 0.0f };
			maximum = { 0.0f, 0.0f, 0.0f };
		}

	private:
		std::vector<WorldDrawList::Triangle> mTriangles;
		Vec2 mOrigin{};
	};

	class LineProvider final
		: public mpp::helper::LineBatchDataProvider<Float, Byte>
	{
	public:
		void set(std::vector<WorldDrawList::Line> lines, Vec2 origin)
		{
			mLines = std::move(lines);
			mOrigin = origin;
			setNumPrimitives(mLines.size());
		}

		void position(uint32_t index, float& x0, float& y0,
			float& x1, float& y1) override
		{
			auto const& line = mLines.at(index);
			x0 = line.from.x - mOrigin.x;
			y0 = line.from.y - mOrigin.y;
			x1 = line.to.x - mOrigin.x;
			y1 = line.to.y - mOrigin.y;
		}

		void colour(uint32_t index, uint8_t& red, uint8_t& green,
			uint8_t& blue, uint8_t& alpha) override
		{
			bytes(mLines.at(index).colour, red, green, blue, alpha);
		}

		mpp::Colour diffuse() override { return mpp::Colour::White; }

		void getBounds(glm::vec3& minimum, glm::vec3& maximum) override
		{
			minimum = { 0.0f, 0.0f, 0.0f };
			maximum = { 0.0f, 0.0f, 0.0f };
		}

	private:
		std::vector<WorldDrawList::Line> mLines;
		Vec2 mOrigin{};
	};

	// One run of the stream that draws as one batch. The type lives in
	// `WorldDrawSegments.h` with the split and the slot plan that go with it
	// (#1089); this class keeps the GPU objects a segment becomes.
	using Segment = pf::render::DrawSegment;

	class WorldRenderStack
	{
		struct Slot
		{
			Segment::Kind kind{};
			WorldDrawList::Texture texture{ WorldDrawList::Texture::None };
			// The Sector sheet this batch binds, for a Sector batch; empty
			// for every other kind. Recorded at creation, because the batch
			// is created against the sheet its first segment came from and
			// the allocator only ever hands this slot segments that name the
			// same sheet (#1089).
			std::string sectorSheet{};
			std::shared_ptr<TriangleProvider> triangles;
			std::shared_ptr<LineProvider> lines;
			std::shared_ptr<mpp::helper::TriangleBatch2DRenderer<Float, Float, Byte>> triangleRenderer;
			std::shared_ptr<mpp::helper::LineBatchRenderer<Float, Byte>> lineRenderer;
			mpp::SceneModel2dPtr sceneModel;
		};

	public:
		WorldRenderStack(std::filesystem::path const& resourceDirectory,
			std::size_t width, std::size_t height,
			std::function<void(resources::ResourceManager&)> const& registerResourceTypes)
		{
			// Keep diagnostics in the build tree regardless of the launch directory.
			std::filesystem::path const logDirectory(PF_RENDER_LOG_DIR);
			std::filesystem::create_directories(logDirectory);
			mMppLogger = std::make_unique<mpp::Logger>();
			if (!mMppLogger->initialise(
				(logDirectory / "promethium-fermide-mpp.log").string(),
				mpp::Logger::Level::Debug))
				throw std::runtime_error("Could not initialise the MPP logger");
			mWpLogger = std::make_unique<wp::Logger>();
			mWpLogger->open((logDirectory / "promethium-fermide-resources.html").string());

			mOwnedRenderSystem = std::make_unique<mpp::RenderSystem>(width, height,
				mMppLogger.get());
			mOwnedRenderResources = std::make_unique<mpp::ResourceManager>(
				mOwnedRenderSystem.get(), mMppLogger.get());
			mOwnedRenderSystem->createCoreResources(mOwnedRenderResources.get());
			mOwnedResources = std::make_unique<resources::ResourceManager>(
				mOwnedRenderSystem.get(), mOwnedRenderResources.get(), nullptr,
				mWpLogger.get());
			mRenderSystem = mOwnedRenderSystem.get();
			mRenderResources = mOwnedRenderResources.get();
			mResources = mOwnedResources.get();
			// The application's Resource subclasses are declared above this
			// module, so the host installs them here - before the manifest is
			// scanned, because the manifest names the types it declares.
			registerResourceTypes(*mResources);
			mResources->addResourceLocationFactory("Directory",
				[logger = mWpLogger.get()](std::string const& location,
					std::string const& definition)
				{
					return new resources::DirectoryResourceLocation(
						logger, location, definition);
				});
			mResources->addResourceLocation("Directory", resourceDirectory.string(),
				"Resources.yaml");
			mResources->scanLocations();
			mCatalogResolver = std::make_shared<core::ManifestCatalogResolver>(
				resourceDirectory / "Resources.yaml");
			core::setCatalogResourceResolver(mCatalogResolver);

			mAtlases.sector = requireTileset(mAtlases.sectorName);
			// All four slots take up a tileset now, and each takes up the one its
			// own slot names rather than a sheet named here (#1134). The pixel
			// sheets come along as each tileset's `ImageSet` dependency.
			mAtlases.objects = requireObjectTileset(mAtlases.objectName);
			mAtlases.agent = requireObjectTileset(mAtlases.agentName);
			mAtlases.furniture = requireObjectTileset(mAtlases.furnitureName);
			installAtlasDefinitions(/*objectsAreMandatory=*/ true);

			mScene = mRenderSystem->createScene("Default");
			mScene->load();
			mScene->setClearColour({ 0.08f, 0.08f, 0.08f, 1.0f });
		}

		// A host-bound stack (#1002). The host's render system, resource
		// managers and scene are borrowed, never owned: nothing here creates,
		// resizes or destroys them, and no second render system is made to go
		// beside the host's. The atlases are installed from the manager the host
		// already scanned, so the shared renderer draws with the same artwork
		// the host loaded rather than a second copy of it.
		//
		// Only `ObjectAtlas` is mandatory here. The game tolerates a missing or
		// foreign Sector, Agent or Furniture atlas - its Map load treats an
		// invalid artwork selection as recoverable - so those three are installed
		// through the same tolerant path a later `selectWorld*ImageSet` takes,
		// and a failure lands in the diagnostic and draws magenta.
		explicit WorldRenderStack(WorldRenderStackHost const& host)
			: mHostBound(true)
			, mRenderSystem(&host.renderSystem)
			, mRenderResources(&host.renderResources)
			, mResources(&host.resources)
			, mScene(host.scene)
		{
			mAtlases.objects = requireObjectTileset(mAtlases.objectName);
			installOptionalAtlas(mAtlases.sector, mAtlases.sectorName,
				mAtlases.sectorDiagnostic,
				[this](std::string const& n) { return requireTileset(n); });
			installOptionalAtlas(mAtlases.agent, mAtlases.agentName,
				mAtlases.agentDiagnostic,
				[this](std::string const& n) { return requireObjectTileset(n); });
			installOptionalAtlas(mAtlases.furniture, mAtlases.furnitureName,
				mAtlases.furnitureDiagnostic,
				[this](std::string const& n) { return requireObjectTileset(n); });
			installAtlasDefinitions(/*objectsAreMandatory=*/ true);
		}

		~WorldRenderStack()
		{
			// Anything the host registered against the resource manager has to
			// go before the manager does, and every GPU object here has to go
			// before the OpenGL context does. This order is the guarantee.
			if (!mHostBound)
			{
				core::setCatalogResourceResolver({});
				mCatalogResolver.reset();
			}
			for (auto& slot : mSlots) remove(slot);
			mSlots.clear();
			if (!mHostBound && mScene)
			{
				mScene->unload();
				mScene.reset();
			}
			for (auto& target : mTargets) target.reset();
			mFontAtlas.reset();
			// Every Sector sheet this stack took up for a Layer binding or a
			// recorded batch goes here, on the way to the manager that handed
			// them out (#1089, #1097).
			mSectorSheets.releaseAll(*mResources);
			// The acquisitions this stack made are released either way: that is
			// balanced against the acquire, not against who owns the manager.
			if (mAtlases.sector) mResources->releaseResource(mAtlases.sector);
			if (mAtlases.objects) mResources->releaseResource(mAtlases.objects);
			if (mAtlases.furniture) mResources->releaseResource(mAtlases.furniture);
			if (mAtlases.agent) mResources->releaseResource(mAtlases.agent);
			clearSectorTileset();
			clearObjectTileset();
			clearAgentTileset();
			clearFurnitureTileset();
			if (mHostBound)
			{
				// The host tears its own stack down, in its own order, before its
				// OpenGL context goes. Dropping the borrowed pointers here is all
				// this side may do.
				mScene.reset();
				mResources = nullptr;
				mRenderResources = nullptr;
				mRenderSystem = nullptr;
				return;
			}
			mOwnedResources.reset();
			if (mOwnedRenderSystem) mOwnedRenderSystem->destroyCoreResources();
			mOwnedRenderResources.reset();
			mOwnedRenderSystem.reset();
			mWpLogger.reset();
			mMppLogger.reset();
		}

		OffscreenTargetId render(WorldDrawList const& commandList, Vec2 origin,
			Vec2 size, WorldCanvas canvas)
		{
			auto const width = static_cast<std::size_t>(std::max(1.0f, std::ceil(size.x)));
			auto const height = static_cast<std::size_t>(std::max(1.0f, std::ceil(size.y)));
			auto& target = mTargets[static_cast<std::size_t>(canvas)];
			ensureTarget(target, width, height, canvas);
			auto segments = pf::render::buildDrawSegments(commandList);
			prepareSlots(segments, origin);

			mRenderSystem->pushRenderTarget(target);
			mRenderSystem->setViewport(0, 0, width, height);
			mRenderSystem->clearScreen(mScene->getClearColour());
			mRenderSystem->setProjection2dOrthographic();
			mRenderSystem->resetTransform();

			for (std::size_t index = 0; index < segments.size(); ++index)
			{
				auto const& segment = segments[index];
				auto const clip = targetClip(segment.clip, origin,
					static_cast<int>(width), static_cast<int>(height));
				// MPP treats an empty scissor as no active clip. Do not submit
				// commands whose CPU-side clip intersection has no area; a closed
				// Door's zero-height aperture must not repaint over its leaf.
				if (clip.width == 0 || clip.height == 0) continue;
				mRenderSystem->pushClipRectangle(clip);
				if (segment.kind == Segment::Kind::Text)
				{
					for (auto const& text : segment.texts)
						mRenderSystem->renderText(text.value,
							static_cast<int>(text.position.x - origin.x),
							static_cast<int>(text.position.y - origin.y),
							colour(text.colour));
				}
				else
				{
					if (segment.kind == Segment::Kind::Lines)
						setNativeLineWidth(*mRenderSystem, segment.lineWidth);
					mSlots[mSegmentSlots[index]].sceneModel->render({});
					mRenderSystem->flushVertexBuffers();
				}
				mRenderSystem->popClipRectangle();
			}
			setNativeLineWidth(*mRenderSystem, 1.0f);
			mRenderSystem->popRenderTarget();

			return static_cast<std::uint64_t>(
				static_cast<mpp::RenderTexture*>(target.get())->getId());
		}

		// The host reads its catalogue through the manager this stack created;
		// it never owns a second one.
		resources::ResourceManager& resources() { return *mResources; }

		bool hostBound() const { return mHostBound; }

		// Draws a recorded stream into whatever target the host has bound
		// (#1002). The host's own presentation - the window, its viewport and
		// its clear - is left alone; this pushes the orthographic World
		// transform, submits the batches in command order under each segment's
		// aperture, and restores the matrices it pushed.
		void renderToHostTarget(WorldDrawList const& commandList, Vec2 origin,
			Vec2 size)
		{
			auto const width = static_cast<int>(std::max(1.0f, std::ceil(size.x)));
			auto const height = static_cast<int>(std::max(1.0f, std::ceil(size.y)));
			auto segments = pf::render::buildDrawSegments(commandList);
			prepareSlots(segments, origin);

			mRenderSystem->pushProjectionMatrix();
			mRenderSystem->pushModelMatrix();
			mRenderSystem->setProjection2dOrthographic();
			mRenderSystem->resetTransform();
			auto const restore = [&] {
				mRenderSystem->popModelMatrix();
				mRenderSystem->popProjectionMatrix();
				setNativeLineWidth(*mRenderSystem, 1.0f);
				for (auto& slot : mSlots)
					if (slot.sceneModel) slot.sceneModel->setVisible(false);
			};
			try
			{
				for (std::size_t index = 0; index < segments.size(); ++index)
				{
					auto const& segment = segments[index];
					auto const clip = targetClip(segment.clip, origin, width, height);
					if (clip.width == 0 || clip.height == 0) continue;
					mRenderSystem->pushClipRectangle(clip);
					try
					{
						if (segment.kind == Segment::Kind::Text)
						{
							for (auto const& text : segment.texts)
								mRenderSystem->renderText(text.value,
									static_cast<int>(text.position.x - origin.x),
									static_cast<int>(text.position.y - origin.y),
									colour(text.colour));
						}
						else
						{
							if (segment.kind == Segment::Kind::Lines)
								setNativeLineWidth(*mRenderSystem, segment.lineWidth);
							mSlots[mSegmentSlots[index]].sceneModel->render({});
							mRenderSystem->flushVertexBuffers();
						}
					}
					catch (...) { mRenderSystem->popClipRectangle(); throw; }
					mRenderSystem->popClipRectangle();
				}
			}
			catch (...) { restore(); throw; }
			restore();
		}

		// The four atlas selections, each one a call to the shared selection
		// shape below with its own slot and its own install.
		//
		// What each installs is the slot that changed and nothing else (#1035).
		// Until here a selection ended in the four-slot install pass, which
		// re-read every authored tileset behind the three atlases nobody had
		// touched; each of those reads went back to the registry on disk with
		// it. The other three slots keep whatever the last install put in them,
		// which is what the canvas draws.
		std::string selectSectorImageSet(std::string const& name)
		{
			// The Sector slot takes up a `SectorTileset`, not the pixel sheet,
			// and the sheet comes out of that resource's `ImageSet`
			// dependency (#1133). The selection shape is the other three's;
			// only the kind taken up differs.
			return selectImageSet(mAtlases.sectorName, mAtlases.sector,
				mAtlases.sectorDiagnostic, name,
				[this] { installSectorSlotArtwork(); },
				[this](std::string const& n) { return requireTileset(n); });
		}

		std::string selectAgentImageSet(std::string const& name)
		{
			return selectImageSet(mAtlases.agentName, mAtlases.agent,
				mAtlases.agentDiagnostic, name,
				[this] { installAgentSlotArtwork(); },
				[this](std::string const& n) { return requireObjectTileset(n); });
		}

		std::string selectFurnitureImageSet(std::string const& name)
		{
			return selectImageSet(mAtlases.furnitureName, mAtlases.furniture,
				mAtlases.furnitureDiagnostic, name,
				[this] { installFurnitureSlotArtwork(); },
				[this](std::string const& n) { return requireObjectTileset(n); });
		}

		// The fourth atlas selection (#1022). Unlike the other three, a bad
		// Objects atlas is not merely an absent picture: the object renderer
		// draws its Doors, Windows, Lifts and Shuttles at the extents this
		// atlas declares, so a wrong selection is refused rather than drawn.
		// The refusal lands in the diagnostic the same way an unloadable set
		// does, leaving the slot empty and magenta rather than misaligned.
		std::string selectObjectImageSet(std::string const& name)
		{
			return selectImageSet(mAtlases.objectName, mAtlases.objects,
				mAtlases.objectDiagnostic, name,
				[this] { installObjectSlotArtwork(); },
				[this](std::string const& n) { return requireObjectTileset(n); });
		}

		// Reloads the artwork this stack draws from, off disk, definitions
		// and images both.
		//
		// The Sector sheets are walked out of the keyed registry rather than
		// out of this stack's own maps (#1093). The registry is what says
		// which Sector sheets are installed - the World's own sheet and any
		// sheet a recorded Sector batch bound itself to - while
		// `mSectorSheets` records only what this stack took up and `mAtlases`
		// only the one sheet the Sector slot carries. A reload that stopped
		// at either of those left the rest serving the pixels they were first
		// read with, which is what the alongside install (#1091) made visible
		// and this has to keep up with.
		//
		// This is a refresh, not a teardown, and the shared `Image` is why it
		// has to be. The Objects, Agent and Furniture slots all reference
		// `ObjectAtlasImage` at once, and the resource graph holds its own
		// acquisitions on top of those. A reload built on release-and-destroy
		// could therefore never reach the ones that matter most: the ref-count
		// says the sheet is in use, the ref-count is right, and so the destroy
		// refuses it. A refresh says something different - the resource is
		// going back to the state it is already in, only read again - so the
		// ref-count has nothing to object to, and every holder keeps the same
		// resource object it had before. The refresh still goes unload, destroy,
		// create, load, and the destroy is the load-bearing step: a create on a
		// resource still flagged as created returns early, so without it the
		// file is never read again.
		//
		// Both halves get refreshed. The `Image` is the resource that holds the
		// decoded PNG, so refreshing only the `ImageSet` would re-read the
		// definitions and leave the pixels exactly as they were. The image goes
		// first, so the set is re-read over a sheet that is already current.
		//
		// The render slots are deliberately left standing. A refresh keeps the
		// MPP texture the same object with new pixels behind it, so the batches
		// already holding it draw the new sheet without being torn down and
		// rebuilt - which is just as well, since that churn was never what a
		// reload needed.
		//
		// One sheet's failure is that sheet's own. The walk names it and moves
		// on, and a sheet that failed is not replaced on the way past. The
		// slot keeps the diagnostic, so the panel still reports the sheet
		// that could not be re-read, and that sheet keeps the artwork it had
		// rather than being swapped for the empty one a refused *selection*
		// stores - which is what would blank what had been drawing (#1095).
		// A sheet that was never installed at all still paints magenta; that
		// is the shape the empty sheet is for, and a reload does not create it.
		std::string reloadImageSets()
		{
			std::vector<std::string> failures;

			// A Sector slot that came up empty - a start-up that could not
			// take the set up - has no resource behind the name the walk is
			// about to re-read. Take it up here the way a start-up would, so a
			// reload can fix what the start-up could not.
			if (!mAtlases.sector)
			{
				mAtlases.sectorDiagnostic.clear();
				try { mAtlases.sector = requireTileset(mAtlases.sectorName); }
				catch (std::exception const& error)
				{
					mAtlases.sectorDiagnostic = error.what();
				}
			}

			// Every installed Sector sheet, keyed name by keyed name. The walk
			// re-parses the atlas-set registry on its way in, so every install
			// below - these sheets here and the three object-shaped slots after
			// them - reads that registry off disk rather than the copy this
			// stack has been installing from.
			auto const sector = pf::render::reloadSectorSheets(*mResources,
				mAtlasInstaller);
			for (auto const& sheet : sector.sheets)
			{
				if (sheet.diagnostic.empty()) continue;
				failures.push_back(sheet.diagnostic);
			}
			// The slot's own diagnostic follows the sheet the slot carries, so
			// the Artwork panel keeps reporting it and the slot keeps painting
			// magenta if that is the sheet that failed. A sheet the walk never
			// reached is a sheet nothing was changed for, and there is nothing
			// here to write over the slot's record of it.
			if (auto const* sheet = sector.find(mAtlases.sectorName))
				mAtlases.sectorDiagnostic = sheet->diagnostic;
			// The three object-shaped slots. They are not Sector sheets and so
			// are not in that registry: each is one tileset, held by the slot
			// that draws it. Since #1134 each of them is refreshed the same way
			// a Sector sheet is - through its own dependency chain, deepest
			// first - because the resource holding the decoded PNG is no
			// longer the one the slot carries: it sits behind the tileset's
			// `ImageSet` dependency, two steps down from what the slot names.
			// One `refreshed` set is shared across the whole pass, so the
			// sheets that cut from one `Image` cost one read between them.
			std::set<resources::Resource*> refreshed;
			struct ReloadableSlot
			{
				char const* label;
				std::string* name;
				resources::ResourcePtr* resource;
				std::string* diagnostic;
				void (WorldRenderStack::*install)();
			};
			std::vector<ReloadableSlot> const slots{
				{ "Objects", &mAtlases.objectName, &mAtlases.objects,
					&mAtlases.objectDiagnostic,
					&WorldRenderStack::installObjectSlotArtwork },
				{ "Agent", &mAtlases.agentName, &mAtlases.agent,
					&mAtlases.agentDiagnostic,
					&WorldRenderStack::installAgentSlotArtwork },
				{ "Furniture", &mAtlases.furnitureName, &mAtlases.furniture,
					&mAtlases.furnitureDiagnostic,
					&WorldRenderStack::installFurnitureSlotArtwork } };

			for (auto const& slot : slots)
			{
				slot.diagnostic->clear();
				try
				{
					if (!*slot.resource)
					{
						// Nothing there to refresh; take it up the way a
						// start-up would.
						*slot.resource = requireObjectTileset(*slot.name);
					}
					else
					{
						pf::render::refreshTilesetChain(*mResources, *slot.resource,
							refreshed);
					}
				}
				catch (std::exception const& error)
				{
					*slot.diagnostic = error.what();
				}
				(this->*(slot.install))();
				if (!slot.diagnostic->empty())
					failures.push_back(std::string(slot.label) + ": "
						+ *slot.diagnostic);
			}

			std::string joined;
			for (auto const& failure : failures)
			{
				if (!joined.empty()) joined += "\n";
				joined += failure;
			}
			return joined;
		}

	private:
		// The four slot installs, named so a selection and a reload ask for the
		// same thing and cannot drift apart. Each reads its slot's current name,
		// resource and diagnostic at the moment it is called, which is what
		// lets one install serve a switch to a different set and a reload of
		// the same one.
		void installSectorSlotArtwork()
		{
			mAtlasInstaller.installSectorSlot(mAtlases.sectorName, mAtlases.sector,
				mAtlases.sectorDiagnostic);
		}

		void installObjectSlotArtwork()
		{
			mAtlasInstaller.installObjectSlot(mAtlases.objectName, mAtlases.objects,
				setObjectTileset, mAtlases.objectDiagnostic,
				/*mandatory=*/ false, /*enforceObjectContract=*/ true);
		}

		void installAgentSlotArtwork()
		{
			mAtlasInstaller.installObjectSlot(mAtlases.agentName, mAtlases.agent,
				setAgentTileset, mAtlases.agentDiagnostic,
				/*mandatory=*/ false, /*enforceObjectContract=*/ false);
		}

		void installFurnitureSlotArtwork()
		{
			mAtlasInstaller.installObjectSlot(mAtlases.furnitureName,
				mAtlases.furniture, setFurnitureTileset,
				mAtlases.furnitureDiagnostic, /*mandatory=*/ false,
				/*enforceObjectContract=*/ false);
		}

		// Drops what the slot holds, takes the named set back up, and installs
		// it. This is the atlas *switch*: the old set is released and left
		// created, which is what lets Willpower reuse its decoded pixels and
		// its MPP declaration if it is ever selected again. A reload is not
		// this - see `reloadImageSets`, which has to treat all four slots as
		// one operation because of the shared `Image`.
		template <typename Install, typename Load>
		std::string switchImageSet(std::string const& name,
			resources::ResourcePtr& slotResource, std::string& slotDiagnostic,
			Install const& installSlot, Load const& loadSlot)
		{
			for (auto& slot : mSlots) remove(slot);
			mSlots.clear();
			mSlotAllocator = {};
			slotDiagnostic.clear();
			if (slotResource) mResources->releaseResource(slotResource);
			slotResource.reset();
			try { slotResource = loadSlot(name); }
			catch (std::exception const& error) { slotDiagnostic = error.what(); }
			installSlot();
			return slotDiagnostic;
		}

		// The shape every atlas selection shares: take the named set and
		// install that slot through the reload above. Nothing here reaches for
		// a neighbour slot, which is the whole of #1035 as this class sees it
		// - stated once, so no selection can pick the four-slot pass back up by
		// accident.
		//
		// The unchanged-name short-circuit stays the first thing done: a
		// selection that names what the slot already holds costs nothing. A
		// reload asks for the round trip explicitly, because for it the name
		// not changing is the whole point.
		template <typename Install, typename Load>
		std::string selectImageSet(std::string& slotName,
			resources::ResourcePtr& slotResource, std::string& slotDiagnostic,
			std::string const& name, Install const& installSlot, Load const& loadSlot)
		{
			if (name == slotName) return slotDiagnostic;
			slotName = name;
			return switchImageSet(name, slotResource, slotDiagnostic, installSlot,
				loadSlot);
		}

		// The Sector slot's take-up: one `SectorTileset`, and nothing else
		// (#1133). The pixel sheet is not taken up here as a separate
		// resource - the tileset's `ImageSet` dependency is created and
		// loaded with it, and is what the draw path resolves the pixels out
		// of. A name that is not a `SectorTileset` is refused rather than
		// quietly treated as a sheet, because a slot that would take either
		// is a slot with two answers to what it names.
		resources::ResourcePtr requireTileset(std::string const& name)
		{
			return pf::render::loadSectorTileset(*mResources, name);
		}

		// The take-up for the three object-shaped slots: one `ObjectTileset`,
		// and nothing else (#1134). Same shape as the Sector slot's, and the
		// same reason - the slot names the tileset that says what its tiles
		// mean, and the sheet those tiles are cut from comes along as the
		// tileset's own `ImageSet` dependency. Pointing one of these slots at
		// a `SectorTileset`, or at a bare `ImageSet`, is refused here at the
		// take-up and again at the install by the cast, which is the type
		// mismatch the ticket asks for: there is no field on either resource
		// that could be compared to find the difference.
		resources::ResourcePtr requireObjectTileset(std::string const& name)
		{
			return pf::render::loadObjectTileset(*mResources, name);
		}

		// A host-bound atlas the host can live without. A failure leaves the set
		// unset - which installs an empty tileset and paints magenta - and keeps
		// the reason for the caller instead of throwing through the host's
		// start-up.
		template <typename Load>
		void installOptionalAtlas(resources::ResourcePtr& destination,
			std::string const& name, std::string& diagnostic, Load const& loadSlot)
		{
			try { destination = loadSlot(name); }
			catch (std::exception const& error) { diagnostic = error.what(); }
		}

		// Installs the four viewport atlases as the tilesets the producers
		// read, which is what a stack does at start-up. A later selection
		// installs one slot, not this pass (#1035).
		//
		// The install itself is `pf::render::AtlasInstaller`, the one install
		// path every viewport atlas goes through (#1014). It lives outside this
		// class for one reason: this class cannot exist without a live OpenGL
		// context, and the install path needs nothing of the sort - a decoded
		// `ImageSet` on one side, an authored tileset file on the other, and a
		// CPU to pair them. Taking it out of the class is what lets the
		// headless Render check drive the very function the application runs
		// against the shipped manifest, rather than re-implementing the
		// pairing beside it and proving the helper while the caller went
		// untested (#1030).
		//
		// Everything the install needs is in `mAtlases`, which is handed over
		// directly: the four loaded `ImageSet`s, the name each slot is
		// installed under, and the diagnostic each install leaves behind.
		//
		// The installer is a member rather than a call because it caches: the
		// atlas-set registry is parsed once for this stack's lifetime and every
		// install after the first reads the parsed value (#1035).
		void installAtlasDefinitions(bool objectsAreMandatory)
		{
			mAtlasInstaller.installAll(mAtlases, objectsAreMandatory);
		}


		mpp::ResourcePtr texture(WorldDrawList::Texture textureKind,
			std::string const& sectorSheet)
		{
			if (textureKind == WorldDrawList::Texture::None) return {};
			if (textureKind == WorldDrawList::Texture::FontAtlas)
			{
				// A stance-transformed glyph is triangle geometry MPP draws
				// itself, so it needs the atlas sitting behind the UVs the
				// metrics tessellated. The application's text system hands it
				// over through the installed IFontMetrics: the renderer no
				// longer reaches into ImGui to get its pixels (#1000).
				if (!mFontAtlas)
				{
					auto const image = pf::render::requireFontMetrics().atlas();
					if (image.empty())
						throw std::runtime_error("The installed font metrics supplied no "
							"font atlas, so transformed World text has nothing to draw with.");
					mFontAtlas = mRenderSystem->createRenderTexture("world-font-atlas",
						image.width, image.height, 1, false);
					static_cast<mpp::RenderTexture*>(mFontAtlas.get())
						->uploadData(0, image.pixels);
				}
				return std::static_pointer_cast<mpp::RenderTexture>(mFontAtlas);
			}
			// A Sector batch binds the sheet its triangles came from, not the
			// sheet the Sector slot happens to hold (#1089). Every other family
			// has one sheet, so its slot is its texture.
			if (textureKind == WorldDrawList::Texture::SectorAtlas)
				return sectorSheetTexture(sectorSheet);
			// The three object-shaped slots hold a tileset, not a sheet, so the
			// pixels have to be resolved out of the tileset's `ImageSet`
			// dependency before a texture is asked for - the same step the
			// Sector slot goes through, with the other tileset type (#1134).
			return objectPixels(textureKind == WorldDrawList::Texture::AgentAtlas
				? mAtlases.agent
				: textureKind == WorldDrawList::Texture::FurnitureAtlas
					? mAtlases.furniture
					: mAtlases.objects);
		}

		// The pixels behind what one object-shaped slot names (#1134).
		//
		// The slot carries an `ObjectTileset`; the decoded PNG sits behind
		// the `ImageSet` that tileset is paired with. A slot holding nothing,
		// or a tileset paired with nothing, or a sheet with no decoded image,
		// answers with nothing, which is the same "no pixels" the caller
		// already handles for a missing `ImageSet`.
		static mpp::ResourcePtr objectPixels(
			resources::ResourcePtr const& slot)
		{
			auto const sheet = pf::render::objectSheetOf(slot);
			if (!sheet || !sheet->getImage()) return {};
			return sheet->getImage()->getMppResource();
		}

		// The pixels one `ImageSet` is drawn from, or nothing when there is
		// no set or no image behind it.
		static mpp::ResourcePtr imageSetTexture(
			resources::ResourcePtr const& set)
		{
			auto const imageSet = std::dynamic_pointer_cast<
				resources::ImageSetResource>(set);
			if (!imageSet || !imageSet->getImage()) return {};
			return imageSet->getImage()->getMppResource();
		}

		// The pixels behind what a Sector slot or a held Sector sheet names
		// (#1133). What those resources are is a `SectorTileset`, and the
		// pixels live behind the `ImageSet` it is paired with, so the sheet
		// is resolved out of the dependency before the texture is asked
		// for. A resource that is not a tileset, or pairs with nothing, or
		// has no decoded image behind that, answers with nothing - which is
		// the same "no pixels" the caller already handles for a missing
		// `ImageSet`.
		static mpp::ResourcePtr sectorPixels(
			resources::ResourcePtr const& slot)
		{
			auto const sheet = pf::render::sectorSheetOf(slot);
			if (!sheet || !sheet->getImage()) return {};
			return sheet->getImage()->getMppResource();
		}

		// The GPU texture one recorded Sector sheet's pixels sit behind
		// (#1089).
		//
		// The sheet the World's Sector slot carries is already acquired,
		// created and loaded by this stack, so it needs no second
		// acquisition: that is the sheet every Sector triangle drew with
		// before a triangle knew which sheet it came from, and it stays the
		// answer when the triangle names it.
		//
		// Any other sheet is taken up here under the name the install keyed
		// it by, and held by this stack for as long as the batches that bind
		// it stand. The batch owns its texture, so the texture cannot go away
		// underneath something still drawing with it.
		//
		// A name that resolves to no installed sheet, or to a sheet whose
		// atlas this stack cannot take up, falls back to the World's selected
		// sheet. That is what every Sector triangle bound before this
		// existed, and a sheet with no pixels behind it is a recoverable
		// artwork fault - the same one a bad atlas selection reports through
		// its slot diagnostic - rather than a reason to hand a batch no
		// texture at all.
		mpp::ResourcePtr sectorSheetTexture(std::string const& identity)
		{
			if (identity.empty() || identity == mAtlases.sectorName)
				return sectorPixels(mAtlases.sector);
			if (auto const held = mSectorSheets.find(identity))
				return sectorPixels(held);
			auto const fallback = sectorPixels(mAtlases.sector);
			if (!pf::render::sectorSheetRegistry().find(identity)) return fallback;
			try
			{
				auto const pixels = sectorPixels(
					mSectorSheets.hold(*mResources, identity));
				if (!pixels)
				{
					// Held and useless. A sheet with no pixels behind it is
					// worse than no sheet at all, because the resolve would
					// keep answering with it every frame from here on; the
					// reference goes straight back and the World's sheet draws.
					mSectorSheets.release(*mResources, { identity });
					return fallback;
				}
				return pixels;
			}
			catch (std::exception const&) { return fallback; }
		}

		void prepareSlots(std::vector<Segment> const& segments, Vec2 origin)
		{
			// The frame plan - which retained batch each segment draws
			// through - is the same function a CPU-only check drives (#1089).
			// It opens the frame on the allocator as it goes, so the frame
			// boundary cannot be forgotten here.
			mSegmentSlots = pf::render::planDrawSlots(segments, mSlotAllocator);
			for (auto& slot : mSlots)
				if (slot.sceneModel) slot.sceneModel->setVisible(false);
			for (std::size_t index = 0; index < segments.size(); ++index)
			{
				auto const& segment = segments[index];
				if (segment.kind == Segment::Kind::Text) continue;
				auto const slotIndex = mSegmentSlots[index];
				if (slotIndex >= mSlots.size()) mSlots.emplace_back();
				auto& slot = mSlots[slotIndex];
				if (!slot.triangleRenderer && !slot.lineRenderer)
				{
					slot.kind = segment.kind;
					slot.texture = segment.texture;
					slot.sectorSheet = segment.sectorSheet;
					create(slot, slotIndex);
				}
				if (slot.triangles)
				{
					slot.triangles->set(segment.triangles, origin);
					slot.triangleRenderer->update();
					slot.sceneModel->setVisible(true);
				}
				else
				{
					slot.lines->set(segment.lines, origin);
					slot.lineRenderer->update();
					slot.sceneModel->setVisible(true);
				}
			}
		}

		void create(Slot& slot, std::size_t order)
		{
			auto const name = "WorldCanvas." + std::to_string(order);
			if (slot.kind == Segment::Kind::Triangles)
			{
				slot.triangles = std::make_shared<TriangleProvider>();
				mpp::helper::TriangleBatchRendererParams options(
					false, false, false, false, false);
				slot.triangleRenderer = std::make_shared<
					mpp::helper::TriangleBatch2DRenderer<Float, Float, Byte>>(
						name, options, slot.triangles,
						texture(slot.texture, slot.sectorSheet),
						mRenderSystem, mRenderResources);
				slot.triangleRenderer->create();
				slot.sceneModel = mScene->add2dBatch(
					slot.triangles, slot.triangleRenderer, static_cast<int>(order));
				slot.sceneModel->getParams()->setModelBlend(true);
			}
			else
			{
				slot.lines = std::make_shared<LineProvider>();
				mpp::helper::LineBatchRendererParams options{ false, true, false };
				slot.lineRenderer = std::make_shared<
					mpp::helper::LineBatchRenderer<Float, Byte>>(
						name, options, slot.lines, mRenderSystem,
						mRenderResources);
				slot.lineRenderer->create();
				slot.sceneModel = mScene->add2dBatch(
					slot.lines, slot.lineRenderer, static_cast<int>(order));
				slot.sceneModel->getParams()->setModelBlend(true);
			}
		}

		void remove(Slot& slot)
		{
			if (slot.sceneModel)
			{
				mScene->remove2dBatch(slot.sceneModel);
				slot.sceneModel.reset();
			}
			slot.triangleRenderer.reset();
			slot.lineRenderer.reset();
			slot.triangles.reset();
			slot.lines.reset();
		}

		void ensureTarget(mpp::RenderTargetPtr& target, std::size_t width,
			std::size_t height, WorldCanvas canvas)
		{
			if (!target)
				target = mRenderSystem->createRenderTexture(
					canvas == WorldCanvas::World ? "WorldCanvas.Target" : "LocationPlan.Target",
					width, height, 1, false);
			else if (target->getWidth() != width || target->getHeight() != height)
				static_cast<mpp::RenderTexture*>(target.get())->resize(width, height);
			mScene->setViewport(0, 0, width, height);
		}

		static mpp::ClipRectangle targetClip(WorldDrawList::ClipRectangle clip,
			Vec2 origin, int width, int height)
		{
			int const left = std::clamp(static_cast<int>(std::floor(
				clip.minimum.x - origin.x)), 0, width);
			int const right = std::clamp(static_cast<int>(std::ceil(
				clip.maximum.x - origin.x)), 0, width);
			int const top = std::clamp(static_cast<int>(std::floor(
				clip.minimum.y - origin.y)), 0, height);
			int const bottom = std::clamp(static_cast<int>(std::ceil(
				clip.maximum.y - origin.y)), 0, height);
			return { left, height - bottom, std::max(0, right - left),
				std::max(0, bottom - top) };
		}

		// Everything the stack draws through goes via these three. In the
		// editor-shaped stack they address the owners just beneath them; in a
		// host-bound stack they address the host's objects and the owners stay
		// null, which is what keeps the destructor from tearing down a stack it
		// does not own (#1002).
		bool mHostBound{ false };
		mpp::RenderSystem* mRenderSystem{};
		mpp::ResourceManager* mRenderResources{};
		resources::ResourceManager* mResources{};
		std::unique_ptr<mpp::Logger> mMppLogger;
		std::unique_ptr<wp::Logger> mWpLogger;
		std::unique_ptr<mpp::RenderSystem> mOwnedRenderSystem;
		std::unique_ptr<mpp::ResourceManager> mOwnedRenderResources;
		std::unique_ptr<resources::ResourceManager> mOwnedResources;
		std::shared_ptr<core::ManifestCatalogResolver> mCatalogResolver;
		// The four viewport atlas slots, in the shape the install path works
		// on: which resource each slot is named for, what is loaded behind it,
		// and the diagnostic its last install produced. One struct rather than
		// twelve members because the install works on exactly this value
		// (#1030), so what the application installs and what a headless check
		// installs are the same thing installed the same way. The Objects
		// slot's default is the set every World drew from before the choice
		// existed (#1022).
		pf::render::ViewportAtlasSlots mAtlases;
		// The install path this stack installs through, and the cache that goes
		// with it: the atlas-set registry is parsed once here rather than once
		// per atlas per install (#1035).
		pf::render::AtlasInstaller mAtlasInstaller;
		// Every Sector sheet beyond the one the Sector slot carries that this
		// stack has taken up in order to bind a batch to it (#1089), held
		// under the name it was installed as. The batch owns its texture, so
		// the acquisition outlives every frame that drew with it.
		pf::render::SectorSheetHoldings mSectorSheets;
		mpp::ScenePtr mScene;
		// Both images are composited later by the caller, so neither canvas may
		// overwrite the other's offscreen texture during the same frame.
		mpp::RenderTargetPtr mTargets[2];
		mpp::RenderTargetPtr mFontAtlas;
		std::vector<Slot> mSlots;
		WorldRenderSlotAllocator mSlotAllocator;
		// Draw in command-stream order, independently of pooled batch identity.
		std::vector<std::size_t> mSegmentSlots;
	};

	std::unique_ptr<WorldRenderStack> gStack;

	// What every atlas-selection entry point below reports when there is no
	// render stack to select into. An empty diagnostic means the selection was
	// accepted, so a missing stack has to say so out loud: the Sector and
	// Agent entries used to answer with an empty string here, which a panel
	// cannot tell apart from an atlas that loaded (#1034).
	char const* const kNoRenderStack{"Rendering service is not initialized"};
}

void createWorldRenderStack(std::filesystem::path const& resourceDirectory,
	std::size_t drawableWidth, std::size_t drawableHeight,
	std::function<void(resources::ResourceManager&)> const& registerResourceTypes)
{
	if (gStack) throw std::logic_error("The World render stack already exists");
	gStack = std::make_unique<WorldRenderStack>(resourceDirectory, drawableWidth,
		drawableHeight, registerResourceTypes);
}

void createWorldRenderStack(WorldRenderStackHost const& host)
{
	if (gStack) throw std::logic_error("The World render stack already exists");
	gStack = std::make_unique<WorldRenderStack>(host);
}

void resizeWorldRenderStack(std::size_t, std::size_t)
{
	// Offscreen targets follow the canvas. MPP's window dimensions are used only
	// by presentation pipelines, which this render stack does not use.
}

void destroyWorldRenderStack()
{
	gStack.reset();
}

bool worldRenderStackActive()
{
	return static_cast<bool>(gStack);
}

resources::ResourceManager* worldRenderResourceManager()
{
	return gStack ? &gStack->resources() : nullptr;
}

OffscreenTargetId submitWorldCommands(WorldDrawList const& commands,
	Vec2 canvasPosition, Vec2 canvasSize, WorldCanvas canvas)
{
	if (!gStack) throw std::runtime_error("The World render stack is not initialised");
	if (gStack->hostBound())
		throw std::runtime_error("A host-bound World render stack draws into the host's "
			"target; it owns no offscreen canvas to submit to.");
	return gStack->render(commands, canvasPosition, canvasSize, canvas);
}

void renderWorldCommandsToHostTarget(WorldDrawList const& commands,
	Vec2 canvasPosition, Vec2 canvasSize)
{
	if (!gStack) throw std::runtime_error("The World render stack is not initialised");
	if (!gStack->hostBound())
		throw std::runtime_error("Only a host-bound World render stack draws into the "
			"host's target; an owning stack submits to its own offscreen canvas.");
	gStack->renderToHostTarget(commands, canvasPosition, canvasSize);
}

// The four atlas selections answer with one shape: empty means accepted,
// non-empty means refused with that reason. A missing render stack is a
// refusal, and all four report it with the same message rather than two of
// them going silent (#1034).
std::string selectWorldSectorImageSet(std::string const& name)
{
	if (!gStack) return kNoRenderStack;
	return gStack->selectSectorImageSet(name);
}

std::string selectWorldAgentImageSet(std::string const& name)
{
	if (!gStack) return kNoRenderStack;
	return gStack->selectAgentImageSet(name);
}

std::string selectWorldFurnitureImageSet(std::string const& name)
{
	if (!gStack) return kNoRenderStack;
	return gStack->selectFurnitureImageSet(name);
}

// Installs the World's selected Objects atlas (#1022). Returns the
// diagnostic: empty when the atlas was accepted, and otherwise the reason
// it was refused - which for a set that lacks a required Objects tile, or
// declares a drawn size or render offset the renderer does not draw at,
// names the tile and both values.
std::string selectWorldObjectImageSet(std::string const& name)
{
	if (!gStack) return kNoRenderStack;
	return gStack->selectObjectImageSet(name);
}

// Reloads the four currently-selected viewport atlases from disk, the
// definitions and the images both. Each slot's `ImageSet` and its paired
// `Image` are released, destroyed and taken back through create and load -
// the destroy is what clears Willpower's created flag, and without it the
// create short-circuits and the PNG is never read again - so the texture is
// rebuilt from the file as it is now. Each slot's authored tileset is read
// again and re-paired with the `ImageSet`'s regions, and the atlas-set
// registry is re-parsed rather than served from the cache this stack has
// been installing from.
//
// Returns a diagnostic naming every slot that failed to reload, one per
// line; empty means all four came back. A failed slot keeps its own
// diagnostic as well, so the Artwork panel still reports it and the slot
// draws magenta until it is fixed. With no render stack there is nothing to
// reload, and that is reported the same way a refused selection is (#1034).
std::string reloadWorldArtwork()
{
	if (!gStack) return kNoRenderStack;
	return gStack->reloadImageSets();
}
