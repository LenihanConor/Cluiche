#pragma once
////////////////////////////////////////////////////////////////////////////////
// InspectorDataSourceBase.h
//
// Strategy base classes for IInspectorDataSource. Each base handles the
// "when to fire" logic; derived classes implement "what to send."
//
// Four strategies:
//   ChangeDetectedSourceBase — broadcasts when CollectAndHash() produces a
//     new hash, or when subscriber count changes (forces initial send).
//
//   PeriodicSourceBase — calls AccumulateSample() every tick, broadcasts
//     BuildPayload() every periodSec, then calls Reset().
//
//   EventDrivenSourceBase — derived class calls Push(payload) when an event
//     occurs; base handles optional rate limiting.
////////////////////////////////////////////////////////////////////////////////
#include "DiaDebugServer/IInspectorDataSource.h"

namespace Dia { namespace DebugServer {

//-----------------------------------------------------------------------------
// ChangeDetectedSourceBase
//-----------------------------------------------------------------------------
class ChangeDetectedSourceBase : public IInspectorDataSource
{
public:
    void Activate(IInspectorPublishSink* sink) override
    {
        mSink = sink;
        mLastHash = 0;
        mLastSubCount = -1;
    }

    void Tick(float /*deltaTime*/, int connectionCount, int subscriptionCount) override
    {
        if (!mSink || connectionCount == 0) return;

        if (subscriptionCount != mLastSubCount)
        {
            mForceResend  = true;
            mLastSubCount = subscriptionCount;
        }

        Json::Value payload;
        unsigned int hash = CollectAndHash(payload);
        if (!mForceResend && hash == mLastHash) return;
        mForceResend = false;
        mLastHash    = hash;

        Broadcast(payload);
    }

    void Deactivate() override { mSink = nullptr; }

protected:
    // Return a hash of current state and populate payload. Called every tick
    // when connections > 0. Payload is only sent when hash differs.
    virtual unsigned int CollectAndHash(Json::Value& payload) = 0;

    void Broadcast(const Json::Value& payload)
    {
        if (mSink)
            mSink->Publish(GetTopic(), payload, PublishMode::kLatest);
    }

    static unsigned int HashCombine(unsigned int hash, unsigned int value)
    {
        return hash ^ (value + 0x9e3779b9 + (hash << 6) + (hash >> 2));
    }

private:
    IInspectorPublishSink* mSink = nullptr;
    unsigned int  mLastHash     = 0;
    int           mLastSubCount = -1;
    bool          mForceResend  = false;
};

//-----------------------------------------------------------------------------
// PeriodicSourceBase
//-----------------------------------------------------------------------------
class PeriodicSourceBase : public IInspectorDataSource
{
public:
    void Activate(IInspectorPublishSink* sink) override
    {
        mSink = sink;
        mAccSec = 0.0f;
        Reset();
    }

    void Tick(float deltaTime, int connectionCount, int /*subscriptionCount*/) override
    {
        if (!mSink) return;

        if (connectionCount > 0)
            AccumulateSample(deltaTime);

        mAccSec += deltaTime;
        if (mAccSec >= GetPolicy().periodSec)
        {
            mAccSec = 0.0f;
            if (connectionCount > 0)
            {
                Json::Value payload = BuildPayload();
                mSink->Publish(GetTopic(), payload, PublishMode::kLatest);
            }
            Reset();
        }
    }

    void Deactivate() override { mSink = nullptr; }

protected:
    virtual void       AccumulateSample(float deltaTime) = 0;
    virtual Json::Value BuildPayload() = 0;
    virtual void       Reset() = 0;

private:
    IInspectorPublishSink* mSink = nullptr;
    float        mAccSec = 0.0f;
};

//-----------------------------------------------------------------------------
// EventDrivenSourceBase
//-----------------------------------------------------------------------------
class EventDrivenSourceBase : public IInspectorDataSource
{
public:
    void Activate(IInspectorPublishSink* sink) override
    {
        mSink = sink;
        mWindowEventsCount = 0;
        mWindowAccSec = 0.0f;
    }

    void Tick(float deltaTime, int /*connectionCount*/, int /*subscriptionCount*/) override
    {
        if (!mSink) return;
        const int maxPerWindow = GetPolicy().maxEventsPerWindow;
        if (maxPerWindow > 0)
        {
            mWindowAccSec += deltaTime;
            if (mWindowAccSec >= GetPolicy().rateLimitWindowSec)
            {
                mWindowAccSec      = 0.0f;
                mWindowEventsCount = 0;
            }
        }
    }

    void Deactivate() override { mSink = nullptr; }

protected:
    IInspectorPublishSink* GetSink() const { return mSink; }

    void Push(const Json::Value& payload)
    {
        if (!mSink) return;
        const int maxPerWindow = GetPolicy().maxEventsPerWindow;
        if (maxPerWindow > 0 && mWindowEventsCount >= maxPerWindow) return;
        ++mWindowEventsCount;
        mSink->Publish(GetTopic(), payload, PublishMode::kOrdered);
    }

private:
    IInspectorPublishSink* mSink = nullptr;
    int          mWindowEventsCount = 0;
    float        mWindowAccSec      = 0.0f;
};

}} // namespace Dia::DebugServer
