#include "Modules/EntityInspectorModule.h"

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaEntityInspector/EntityInspectSerializer.h>
#include <DiaEntity/DebugDataTypes.h>
#include <DiaAPI/CommandRegistry/ValueParam.h>
#include <DiaEntity/Domain.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>


namespace Cluiche { namespace AppFlow {

const Dia::Core::StringCRC EntityInspectorModule::kTypeId("EntityInspectorModule");

EntityInspectorModule::EntityInspectorModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{}

EntityInspectorModule::~EntityInspectorModule() = default;

void EntityInspectorModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    mPublishWriter.Connect(app);
}

Dia::ApplicationFlow::StartResult EntityInspectorModule::DoStart()
{
    DIA_LOG_INFO("Application", "EntityInspectorModule::DoStart");

    RegisterHandlers();

    return Dia::ApplicationFlow::StartResult::kReady;
}

void EntityInspectorModule::DoUpdate(const Dia::SimTime::SimTimeContext& /*ctx*/)
{
    DIA_TRACE_ZONE("EntityInspectorModule::DoUpdate", Dia::Observation::Trace::Category::kNone);

    ++mSlowPollCounter;
    if (mSlowPollCounter >= kSlowPollInterval)
    {
        mSlowPollCounter = 0;
        PushInspect(0);
    }
}

Dia::ApplicationFlow::StopResult EntityInspectorModule::DoStop()
{
    DIA_LOG_INFO("Application", "EntityInspectorModule::DoStop");
    UnregisterHandlers();
    return Dia::ApplicationFlow::StopResult::kDone;
}

void EntityInspectorModule::PushInspect(uint32_t /*selectedId*/)
{
    DIA_TRACE_ZONE("EntityInspectorModule::PushInspect", Dia::Observation::Trace::Category::kNone);
    auto* entityMod = mEntityRef.Get();
    if (!entityMod)
    {
        DIA_LOG_WARNING("Application", "EntityInspectorModule::PushInspect — mEntityRef is null, skipping");
        return;
    }

    auto& inspectable = entityMod->GetInspectable();
    auto& domain = entityMod->GetDomain();

    Dia::Core::Containers::DynamicArrayC<Dia::Entity::Entity, Dia::Entity::kMaxEntitiesPerDomain> allEntities;
    inspectable.GetAllEntities(allEntities);

    if (allEntities.Size() == 0)
    {
        DIA_LOG_WARNING("Application", "EntityInspectorModule::PushInspect — 0 entities alive, skipping");
        return;
    }

    Dia::Core::Containers::DynamicArrayC<Dia::EntityInspector::EntityDebugInfo, Dia::Entity::kMaxEntitiesPerDomain> infos;
    for (uint32_t i = 0; i < allEntities.Size(); ++i)
    {
        Dia::EntityInspector::EntityDebugInfo info;
        info.entity    = allEntities[i];
        info.debugName = domain.GetDebugName(allEntities[i]);
        infos.Add(info);
    }

    ++mFrameCounter;
    InspectorPublishEvent evt;
    evt.topic = Dia::Entity::DebugDataType::kEntityInspect;
    evt.payload  = Dia::EntityInspector::SerializeInspectPayload(
        inspectable, &infos[0], infos.Size(), mFrameCounter);

    DIA_LOG_INFO("Application", "EntityInspectorModule::PushInspect — frame=%llu entities=%u payloadNull=%d",
        mFrameCounter, infos.Size(), evt.payload.isNull() ? 1 : 0);
    mPublishSink.Publish(evt.topic, evt.payload, evt.mode);
}

void EntityInspectorModule::RegisterHandlers()
{
    // Sim-hosted (Sim-Registered Queries): QueryRegistry belongs to Main and refuses registration from SimPU.
    SimQueryHostModule* host = mSimQueryHostRef.Get();
    if (!host)
    {
        DIA_LOG_WARNING("Application", "EntityInspectorModule: no SimQueryHostModule - entity.inspect_request not registered");
    }
    else
    {
        Dia::DebugServer::SimHelpInfo help;
        help.meta.description = "Full inspect payload (components and fields) for one live entity, by index";
        help.meta.category    = "entity";
        help.meta.owner       = "EntityInspectorModule";
        mQueryRegistered = host->RegisterQuery(
            "entity.inspect_request", help,
            [this](const Json::Value& args) -> Json::Value
            {
                // Sim-hosted replies must be JSON objects: "nothing to report" is {} (a null reply is a handler failure).
                DIA_TRACE_ZONE("entity.inspect_request", Dia::Observation::Trace::Category::kNone);
                auto* entityMod = mEntityRef.Get();
                if (!entityMod) return Json::Value(Json::objectValue);

                if (!args.isMember("index"))
                    return Json::Value(Json::objectValue);

                const uint32_t idx = static_cast<uint32_t>(args["index"].asInt());
                Dia::Entity::Entity entity = entityMod->GetDomain().GetAliveEntity(idx);
                if (!entity.IsValid()) return Json::Value(Json::objectValue);

                return Dia::EntityInspector::SerializeEntityInspect(
                    entityMod->GetInspectable(), entity);
            });
        if (!mQueryRegistered)
            DIA_LOG_ERROR("Application", "EntityInspectorModule: entity.inspect_request registration rejected by SimQueryHost");

        {
            static const Dia::API::ValueParam kWriteParams[] = {
                { "index",        "int",    true, "Entity index" },
                { "componentCrc", "int",    true, "CRC of the component type" },
                { "field",        "string", true, "Field name" },
                { "value",        "string", true, "New value (any JSON value)" },
            };
            Dia::DebugServer::SimHelpInfo writeHelp;
            writeHelp.meta.description = "Write a field value on a live entity component (editor only)";
            writeHelp.meta.category    = "debug";
            writeHelp.meta.owner       = "EntityInspectorModule";
            writeHelp.meta.params      = kWriteParams;
            writeHelp.meta.paramCount  = 4;
            writeHelp.meta.effect = Dia::API::CommandEffect::kControl;
            mWriteRegistered = host->RegisterCommand("entity.write_field", writeHelp,
                [this](const Json::Value& params) -> Json::Value
            {
                DIA_TRACE_ZONE("entity.write_field", Dia::Observation::Trace::Category::kNone);
                auto* entityMod = mEntityRef.Get();
                if (!entityMod) { Json::Value e; e["error"] = "entity module unavailable"; return e; }

                if (!params.isMember("index") || !params.isMember("componentCrc")
                    || !params.isMember("field") || !params.isMember("value"))
                {
                    Json::Value e; e["error"] = "missing index, componentCrc, field, or value";
                    return e;
                }

                const uint32_t idx    = static_cast<uint32_t>(params["index"].asInt());
                const uint32_t crc    = static_cast<uint32_t>(params["componentCrc"].asUInt());
                const char*    field  = params["field"].asCString();
                const Json::Value& val = params["value"];

                Dia::Entity::Entity entity = entityMod->GetDomain().GetAliveEntity(idx);
                if (!entity.IsValid()) { Json::Value e; e["error"] = "entity not alive"; return e; }

                Dia::Core::StringCRC componentTypeId;
                static_cast<Dia::Core::CRC&>(componentTypeId) = crc;

                if (!entityMod->GetInspectable().WriteField(entity, componentTypeId, field, val))
                {
                    Json::Value e; e["error"] = "WriteField failed";
                    DIA_LOG_WARNING("Application", "entity.write_field: WriteField failed for field '%s'", field);
                    return e;
                }

                Json::Value ok; ok["success"] = true;
                return ok;
            });
        }

        {
            static const Dia::API::ValueParam kFindParams[] = {
                { "name", "string", true, "Entity debug name" },
            };
            Dia::DebugServer::SimHelpInfo findHelp;
            findHelp.meta.description = "Find a live entity by debug name (O(N) scan)";
            findHelp.meta.category    = "debug";
            findHelp.meta.owner       = "EntityInspectorModule";
            findHelp.meta.params      = kFindParams;
            findHelp.meta.paramCount  = 1;
            mFindRegistered = host->RegisterQuery("entity.find_by_name", findHelp,
                [this](const Json::Value& params) -> Json::Value
            {
                auto* entityMod = mEntityRef.Get();
                if (!entityMod) { Json::Value r; r["index"] = -1; return r; }

                if (!params.isMember("name")) { Json::Value r; r["index"] = -1; return r; }
                const char* searchName = params["name"].asCString();

                auto& domain = entityMod->GetDomain();
                Dia::Core::Containers::DynamicArrayC<Dia::Entity::Entity, Dia::Entity::kMaxEntitiesPerDomain> entities;
                entityMod->GetInspectable().GetAllEntities(entities);

                for (uint32_t i = 0; i < entities.Size(); ++i)
                {
                    const char* dbgName = domain.GetDebugName(entities[i]);
                    if (dbgName && strcmp(dbgName, searchName) == 0)
                    {
                        Json::Value r;
                        r["index"] = static_cast<int>(entities[i].GetIndex());
                        r["gen"]   = static_cast<int>(entities[i].GetGeneration());
                        return r;
                    }
                }

                Json::Value r; r["index"] = -1;
                return r;
            });
        }
    }
}

void EntityInspectorModule::UnregisterHandlers()
{
    DIA_LOG_INFO("Application", "EntityInspectorModule::UnregisterHandlers");
    // Stage-scoped: remove the sim-hosted names registered in RegisterHandlers so the
    // next stage entry can register them again (duplicates are rejected).
    if (SimQueryHostModule* host = mSimQueryHostRef.Get())
    {
        if (mQueryRegistered) host->UnregisterQuery("entity.inspect_request");
        if (mWriteRegistered) host->UnregisterQuery("entity.write_field");
        if (mFindRegistered)  host->UnregisterQuery("entity.find_by_name");
    }
    mQueryRegistered = false;
    mWriteRegistered = false;
    mFindRegistered  = false;
}

} } // namespace Cluiche::AppFlow

namespace { using EntityInspectorModule_ = Cluiche::AppFlow::EntityInspectorModule; }
DIA_MODULE(EntityInspectorModule_);
DIA_DESCRIBE(EntityInspectorModule_::kTypeId,
    "Pushes entity.inspect payloads to the debug server; registers entity.write_field and entity.find_by_name commands");

#endif // DIA_DEBUG
