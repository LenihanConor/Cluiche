#include "Modules/TestStages/RenderTarget3DTestStageModule.h"

#include "Modules/KernelModule.h"
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaAutomation/AutomationService.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaCore/Time/TimeAbsolute.h>
#include <DiaMaths/Core/Angle.h>
#include <DiaMaths/Matrix/Matrix44.h>
#include <DiaMaths/Vector/Vector2D.h>
#include <DiaMaths/Vector/Vector3D.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaGraphics3D/Light.h>
#include <DiaGraphics3D/Mesh3DDrawCommand.h>
#include <DiaGraphics3D/Mesh3DFrameData.h>
#include <DiaGraphics/Misc/RGBA.h>
#include <DiaMesh3D/Primitives/UnitCube.h>

#include <cstdio>

namespace CluicheTest {

const Dia::Core::StringCRC RenderTarget3DTestStageModule::kTypeId("RenderTarget3DTestStageModule");

RenderTarget3DTestStageModule::RenderTarget3DTestStageModule(const Dia::Core::StringCRC& instanceId)
    : TestStageModuleBase(instanceId)
{}

bool RenderTarget3DTestStageModule::AreDependenciesReady()
{
    return mMeshHandlerService.IsAvailable();
}

Dia::Core::StringCRC RenderTarget3DTestStageModule::GetStageName() const
{
    return Dia::Core::StringCRC("RenderTarget3DTestStage");
}

const Dia::Core::StringCRC* RenderTarget3DTestStageModule::GetCheckpointNames(unsigned int& outCount) const
{
    static const Dia::Core::StringCRC names[] = {
        Dia::Core::StringCRC("test.render_target3d.passed")
    };
    outCount = 1;
    return names;
}

void RenderTarget3DTestStageModule::OnStart(Dia::Automation::AutomationService* service)
{
    mOutcome.store(0);
    std::snprintf(mSummary, sizeof(mSummary), "pending");

    Dia::Mesh3D::Mesh3DAsset* cube = Dia::Mesh3D::Primitives::CreateUnitCube(Dia::Core::StringCRC("unit_cube"));
    mMeshHandlerService.Get().RegisterMesh(cube);   // the handler owns it now

    service->RegisterCheckpoint(this, Dia::Core::StringCRC("test.render_target3d.passed"),
        [this]() -> Dia::Automation::CheckpointResult {
            const int o = mOutcome.load();
            return { o == 1, o == 1 ? "render-side checks passed" : (o == 2 ? "render-side check failed" : "pending"),
                     o == 1 ? 1.0f : 0.0f };
        });
}

void RenderTarget3DTestStageModule::OnUpdate(float /*deltaTime*/)
{
    mFrame.Clear();

    const RenderTarget3DResult* look = mResultInput.FetchLatest();
    const float aspect = static_cast<float>(Cluiche::AppFlow::KernelModule::GetWindowWidth()) / static_cast<float>(Cluiche::AppFlow::KernelModule::GetWindowHeight());

    if (look && look->heightfieldScene)
    {
        // Heightfield scene (Feature E): the render half draws the mesh into the opaque view; this half only
        // supplies the camera. No cube, no UI rectangle.
        static_cast<Dia::Graphics3D::Mesh3DFrameData&>(mFrame).SetCamera(look->heightfieldHorizon ? MakeHeightfieldHorizonCamera(aspect) : MakeHeightfieldSceneCamera(aspect));
        // SceneRenderModule only takes the 3D path (and so Canvas3D::ProcessFrame, which gives the opaque view this
        // camera) when the frame has at least one mesh draw. A zero-scale cube draws nothing.
        Dia::Graphics3D::Mesh3DDrawCommand none;
        none.meshId               = Dia::Core::StringCRC("unit_cube");
        none.materialId           = Dia::Core::StringCRC("default_3d");
        none.transform            = Dia::Maths::Matrix44::FromScale(0.0f);
        none.skinningPaletteIndex = 0;
        none.layer                = 0;
        mFrame.RequestDrawMesh(none);
        mRenderOutput.Write(mFrame, Dia::Core::TimeAbsolute::Zero());
        return;
    }

    // Fixed camera on the cube's front face; the front face is one flat-lit colour so probes inside it are stable.
    Dia::Graphics3D::Camera3D camera;
    camera.SetView(
        Dia::Maths::Vector3D(0.0f, 0.0f, -5.0f),
        Dia::Maths::Vector3D(0.0f, 0.0f,  0.0f),
        Dia::Maths::Vector3D(0.0f, 1.0f,  0.0f));
    camera.SetPerspective(Dia::Maths::Angle::FromDegrees(60.0f), aspect, 0.1f, 1000.0f);
    static_cast<Dia::Graphics3D::Mesh3DFrameData&>(mFrame).SetCamera(camera);

    // altLook (set by the render half while the scene present is off): bright ambient, no directional light.
    const bool altLook = look && look->altLook;

    Dia::Graphics3D::AmbientLight ambient;
    ambient.colour    = Dia::Graphics::RGBA(230, 230, 217, 255);
    ambient.intensity = altLook ? 1.0f : 0.6f;
    mFrame.SetAmbientLight(ambient);

    Dia::Graphics3D::DirectionalLight light;
    light.direction = Dia::Maths::Vector3D(0.0f, 0.0f, 1.0f).AsNormal();
    light.colour    = Dia::Graphics::RGBA(255, 245, 210, 255);
    light.intensity = altLook ? 0.0f : 0.8f;
    mFrame.AddDirectionalLight(light);

    // Unit cube scaled x2 at the origin: its front face spans roughly +-156 px around the canvas centre.
    Dia::Graphics3D::Mesh3DDrawCommand cmd;
    cmd.meshId               = Dia::Core::StringCRC("unit_cube");
    cmd.materialId           = Dia::Core::StringCRC("default_3d");
    cmd.transform            = Dia::Maths::Matrix44::FromScale(2.0f);
    cmd.skinningPaletteIndex = 0;
    cmd.layer                = 0;
    mFrame.RequestDrawMesh(cmd);

    // "UI": an opaque magenta debug 2D rectangle (view 5) over the cube centre. +-30 px, so the mesh
    // probe at centre + 100 px is mesh-only and the canvas centre is UI-over-mesh.
    mFrame.RequestDrawRect(Dia::Maths::Vector2D(-30.0f, -30.0f), Dia::Maths::Vector2D(30.0f, 30.0f),
        Dia::Graphics::RGBA(255, 0, 255, 255), Dia::Graphics::RGBA(255, 0, 255, 255));

    mRenderOutput.Write(mFrame, Dia::Core::TimeAbsolute::Zero());

    if (!IsResolved())
    {
        const RenderTarget3DResult* r = look;
        if (r && r->finished)
        {
            std::snprintf(mSummary, sizeof(mSummary),
                "redirect=%d noPresent=%d resize=%d bytes=%d after=%d resizes=%u",
                r->redirectOk, r->noPresentOk, r->resizeOk, r->bytesOk, r->afterOk, r->resizes);
            DIA_LOG_INFO("CluicheTest", "RenderTarget3DTestStage: render-side result: %s failed=%d", mSummary, r->failed);
            if (r->failed)
            {
                mOutcome.store(2);
                ReportFailed();
            }
            else
            {
                mOutcome.store(1);
                ReportPassed();
            }
        }
    }
}

void RenderTarget3DTestStageModule::OnStop()
{
    mFrame.Clear();
    mRenderOutput.Write(mFrame, Dia::Core::TimeAbsolute::Zero());
}

void RenderTarget3DTestStageModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    TestStageModuleBase::OnConnectStreams(app);
    mRenderOutput.Connect(app);
    mResultInput.Connect(app);
    mMeshHandlerService.Connect(app);
}

} // namespace CluicheTest

namespace { using RenderTarget3DTestStageModule_ = CluicheTest::RenderTarget3DTestStageModule; }
DIA_MODULE(RenderTarget3DTestStageModule_);
