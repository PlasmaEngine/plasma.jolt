#pragma once

#include <Foundation/Profiling/FrameMetrics.h>
#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>

/// Opt in once per session. Submit from one selected source on the frame thread.
struct plJoltFrameMetrics
{
  static plUInt64 RegisterWork()
  {
    using Unit = plFrameMetrics::Unit;
    using View = plFrameMetrics::View;
    static const char* const rows[] = {"Selected world"};
    static const plFrameMetrics::Column columns[] = {
      {"Steps", Unit::Count, View::Chart},
      {"Simulated time", Unit::Milliseconds, View::Chart},
      {"Queued contact messages", Unit::Count, View::Chart}};
    return plFrameMetrics::Register("plasma.jolt.work", 1, "Solver work per fetch", "Scope", rows, columns, false);
  }

  static plUInt64 Register()
  {
    using Unit = plFrameMetrics::Unit;
    using View = plFrameMetrics::View;
    static const char* const rows[] = {"Selected world"};
    static const plFrameMetrics::Column columns[] = {
      {"Bodies", Unit::Count, View::Chart},
      {"Active rigid", Unit::Count, View::Chart},
      {"Active soft", Unit::Count, View::Chart}};

    return plFrameMetrics::Register("plasma.jolt.bodies", 1, "Body activity", "Scope", rows, columns, false);
  }

  static bool Submit(plUInt64 uiHandle, const JPH::PhysicsSystem& system)
  {
    // Call after FetchResults. Inactive bodies include statics and are not a sleeping count.
    const float values[] = {
      static_cast<float>(system.GetNumBodies()),
      static_cast<float>(system.GetNumActiveBodies(JPH::EBodyType::RigidBody)),
      static_cast<float>(system.GetNumActiveBodies(JPH::EBodyType::SoftBody))};

    return plFrameMetrics::Snapshot(uiHandle, values);
  }
};
