#include "JoltTestSupport.h"

#include <AudioSystem/Acoustics/AcousticsWorldModule.h>
#include <Core/Physics/SurfaceResource.h>
#include <Foundation/Time/Stopwatch.h>
#include <JoltPlugin/Shapes/JoltShapeCylinderComponent.h>

using namespace JoltTest;

/// \file
/// PLASM-117: the engine's computed occlusion (plAudioAcousticsWorldModule) against real Jolt geometry. The listener is fixed by the
/// module's test override and the paths are read back with GetSourcePath, so no audio system or middleware is needed.

namespace
{
  constexpr plAudioSystemDataID kSource = 1;
  const plVec3 kSourcePos(0, 0, 1);
  const plVec3 kListenerPos(10, 0, 1);

  float DbToGain(float fDb) { return plMath::Pow(10.0f, fDb / 20.0f); }
  float GainToDb(float fGain) { return 20.0f * plMath::Log10(plMath::Max(fGain, 1e-9f)); }

  /// A surface with the Concrete acoustic preset, created once and kept for the run.
  plSurfaceResourceHandle GetConcrete(float out_fLossDb[3])
  {
    plSurfaceResourceDescriptor desc;
    desc.m_AcousticPreset = plSurfaceAcousticPreset::Concrete;
    desc.GetAcousticLossDb(out_fLossDb);

    plSurfaceResourceHandle hSurface = plResourceManager::GetExistingResource<plSurfaceResource>("JoltTest/AcousticConcrete");
    if (!hSurface.IsValid())
      hSurface = plResourceManager::CreateResource<plSurfaceResource>("JoltTest/AcousticConcrete", std::move(desc));
    return hSurface;
  }

  /// A Jolt world with the acoustics module, the listener at kListenerPos and one tracked source at kSourcePos.
  class AcousticScene
  {
  public:
    AcousticScene()
    {
      m_hConcrete = GetConcrete(m_fConcreteDb);

      PL_LOCK(m_World.GetWorld().GetWriteMarker());
      m_pAcoustics = m_World.GetWorld().GetOrCreateModule<plAudioAcousticsWorldModule>();
      m_pAcoustics->SetListenerOverride(true, kListenerPos);
      m_pAcoustics->SetPathSinkOverride(plMakeDelegate(&AcousticScene::OnPath, this));
    }

    ~AcousticScene()
    {
      PL_LOCK(m_World.GetWorld().GetWriteMarker());
      m_pAcoustics->SetPathSinkOverride({});
    }

    plGameObject* AddSource(plAudioSystemDataID uiId, const plVec3& vPosition)
    {
      plGameObject* pObject = m_World.CreateObject(vPosition);
      PL_LOCK(m_World.GetWorld().GetWriteMarker());
      m_pAcoustics->AddSource(uiId, pObject->GetHandle(), plAudioSystemSoundObstructionType::MultipleRay, 0);
      return pObject;
    }

    /// A static concrete box.
    plGameObject* AddWall(const plVec3& vCenter, const plVec3& vHalfExtents)
    {
      plGameObject* pObject = m_World.CreateObject(vCenter);
      PL_LOCK(m_World.GetWorld().GetWriteMarker());

      plJoltStaticActorComponent* pActor = nullptr;
      plJoltStaticActorComponent::CreateComponent(pObject, pActor);
      pActor->m_hSurface = m_hConcrete;

      plJoltShapeBoxComponent* pBox = nullptr;
      plJoltShapeBoxComponent::CreateComponent(pObject, pBox);
      pBox->SetHalfExtents(vHalfExtents);
      return pObject;
    }

    /// A static concrete cylinder standing upright.
    plGameObject* AddPillar(const plVec3& vCenter, float fRadius, float fHeight)
    {
      plGameObject* pObject = m_World.CreateObject(vCenter);
      PL_LOCK(m_World.GetWorld().GetWriteMarker());

      plJoltStaticActorComponent* pActor = nullptr;
      plJoltStaticActorComponent::CreateComponent(pObject, pActor);
      pActor->m_hSurface = m_hConcrete;

      plJoltShapeCylinderComponent* pCylinder = nullptr;
      plJoltShapeCylinderComponent::CreateComponent(pObject, pCylinder);
      pCylinder->SetRadius(fRadius);
      pCylinder->SetHeight(fHeight);
      return pObject;
    }

    /// A runtime triangle mesh collider in concrete.
    void AddMesh(const plVec3& vPosition, plDynamicArray<plVec3>&& vertices, plDynamicArray<plUInt32>&& indices)
    {
      plGameObject* pObject = m_World.CreateObject(vPosition);
      PL_LOCK(m_World.GetWorld().GetWriteMarker());

      plPhysicsWorldModuleInterface::TriangleMeshColliderData data;
      data.m_Vertices = std::move(vertices);
      data.m_Indices = std::move(indices);
      data.m_Surfaces.PushBack(m_hConcrete);
      data.m_TriangleMaterials.SetCount(data.m_Indices.GetCount() / 3, 0);
      m_World.GetJolt().CreateTriangleMeshCollider(pObject, data);
    }

    /// The path last computed for the source, after letting the module run for a second (several updates, so the visibility
    /// estimate has converged).
    plAudioAcousticPath Settle(plAudioSystemDataID uiId = kSource)
    {
      m_World.Step(60);

      plAudioAcousticPath path;
      PL_LOCK(m_World.GetWorld().GetReadMarker());
      Check(m_pAcoustics->GetSourcePath(uiId, path), "the source has a computed path");
      return path;
    }

    void OnPath(plAudioSystemDataID, const plAudioAcousticPath&) { ++m_uiPathsSent; }

    World m_World;
    plAudioAcousticsWorldModule* m_pAcoustics = nullptr;
    plSurfaceResourceHandle m_hConcrete;
    float m_fConcreteDb[3] = {};
    plUInt32 m_uiPathsSent = 0;
  };

  /// Checks that the path goes through the given number of concrete crossings and finds no way round.
  void CheckCrossings(const AcousticScene& scene, const plAudioAcousticPath& path, float fCrossings, const char* szWhat)
  {
    plStringBuilder sMessage;
    sMessage.SetFormat("{}: no way round", szWhat);
    Check(path.HasFlag(plAudioAcousticPathFlags::NoWayRound), sMessage);

    for (plUInt32 b = 0; b < 3; ++b)
    {
      const float fExpected = plMath::Min(fCrossings * scene.m_fConcreteDb[b], 60.0f);
      sMessage.SetFormat("{}: band {} loss in dB", szWhat, b);
      CheckNear(-GainToDb(path.m_fAcousticGain[b]), fExpected, 0.1f, sMessage);
    }

    plTestFramework::Output(plTestOutput::Message, "AudioOcclusion %s: %.2f / %.2f / %.2f dB, flags 0x%x", szWhat, -GainToDb(path.m_fAcousticGain[0]),
      -GainToDb(path.m_fAcousticGain[1]), -GainToDb(path.m_fAcousticGain[2]), path.m_uiFlags);
  }

  /// The eight corners and twelve outward-facing triangles of a box.
  void MakeBoxMesh(const plVec3& vHalf, plDynamicArray<plVec3>& out_vertices, plDynamicArray<plUInt32>& out_indices)
  {
    for (plUInt32 i = 0; i < 8; ++i)
      out_vertices.PushBack(plVec3((i & 1) ? vHalf.x : -vHalf.x, (i & 2) ? vHalf.y : -vHalf.y, (i & 4) ? vHalf.z : -vHalf.z));

    const plUInt32 faces[6][4] = {{0, 2, 6, 4}, {1, 5, 7, 3}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 6, 7, 5}};
    for (const auto& f : faces)
    {
      out_indices.PushBack(f[0]);
      out_indices.PushBack(f[1]);
      out_indices.PushBack(f[2]);
      out_indices.PushBack(f[0]);
      out_indices.PushBack(f[2]);
      out_indices.PushBack(f[3]);
    }
  }
} // namespace

PL_CREATE_SIMPLE_TEST_GROUP(AudioOcclusion);

PL_CREATE_SIMPLE_TEST(AudioOcclusion, ClearLine)
{
  AcousticScene scene;
  scene.AddSource(kSource, kSourcePos);
  scene.AddWall(plVec3(5, 20, 1), plVec3(0.15f, 5, 5)); // beside the line

  const plAudioAcousticPath path = scene.Settle();
  Check(path.HasFlag(plAudioAcousticPathFlags::LineClear), "a wall beside the line does not block it");
  Check(path.IsOpen(), "the clear path is open");

  // a sound on an object with its own collider (a 1 m crate around the source) is not occluded by it
  AcousticScene crate;
  crate.AddSource(kSource, kSourcePos);
  crate.AddWall(kSourcePos, plVec3(0.5f));
  Check(crate.Settle().HasFlag(plAudioAcousticPathFlags::LineClear), "the source's own collider does not occlude it");
}

PL_CREATE_SIMPLE_TEST(AudioOcclusion, BoxWalls)
{
  {
    AcousticScene scene;
    scene.AddSource(kSource, kSourcePos);
    scene.AddWall(plVec3(5, 0, 1), plVec3(0.15f, 50, 50));
    CheckCrossings(scene, scene.Settle(), 1.0f, "one box wall");
  }
  {
    AcousticScene scene;
    scene.AddSource(kSource, kSourcePos);
    scene.AddWall(plVec3(3, 0, 1), plVec3(0.15f, 50, 50));
    scene.AddWall(plVec3(7, 0, 1), plVec3(0.15f, 50, 50));
    CheckCrossings(scene, scene.Settle(), 2.0f, "two box walls");
  }
  {
    // a 2 m thick wall is still one crossing: entry and exit of one body pair up
    AcousticScene scene;
    scene.AddSource(kSource, kSourcePos);
    scene.AddWall(plVec3(5, 0, 1), plVec3(1.0f, 50, 50));
    CheckCrossings(scene, scene.Settle(), 1.0f, "thick box wall");
  }
}

PL_CREATE_SIMPLE_TEST(AudioOcclusion, ConvexPillar)
{
  {
    // too wide for the edge probes (1.5 m beside the middle) to get round: one crossing
    AcousticScene scene;
    scene.AddSource(kSource, kSourcePos);
    scene.AddPillar(plVec3(5, 0, 1), 3.0f, 100.0f);
    CheckCrossings(scene, scene.Settle(), 1.0f, "wide cylinder");
  }
  {
    // a thin pillar: the probes find the way round, so the sound is obstructed, not occluded
    AcousticScene scene;
    scene.AddSource(kSource, kSourcePos);
    scene.AddPillar(plVec3(5, 0, 1), 0.4f, 100.0f);
    const plAudioAcousticPath path = scene.Settle();

    Check(path.HasFlag(plAudioAcousticPathFlags::EdgePath), "the thin pillar is passed round its edge");
    CheckNear(path.m_fAcousticGain[plAudioAcousticBand::Mid], 1.0f, 1e-4f, "nothing is occluded");
    Check(path.m_fDirectGain[plAudioAcousticBand::Mid] < 1.0f, "the direct sound is obstructed");
    Check(path.m_fDirectGain[plAudioAcousticBand::High] < path.m_fDirectGain[plAudioAcousticBand::Low], "diffraction takes more high than low");
    Check(!path.m_vApparentPosition.IsEqual(kSourcePos, 0.1f), "the sound appears to come from beside the pillar");

    plTestFramework::Output(plTestOutput::Message, "AudioOcclusion thin pillar: direct %.2f / %.2f / %.2f dB, obstruction %.2f", GainToDb(path.m_fDirectGain[0]),
      GainToDb(path.m_fDirectGain[1]), GainToDb(path.m_fDirectGain[2]), path.m_fObstruction);
  }
}

PL_CREATE_SIMPLE_TEST(AudioOcclusion, TriangleMeshes)
{
  {
    // a closed mesh wall: Jolt reports the face towards the ray, the back face is ignored; one crossing either way
    AcousticScene scene;
    scene.AddSource(kSource, kSourcePos);
    plDynamicArray<plVec3> vertices;
    plDynamicArray<plUInt32> indices;
    MakeBoxMesh(plVec3(0.15f, 50, 50), vertices, indices);
    scene.AddMesh(plVec3(5, 0, 1), std::move(vertices), std::move(indices));
    CheckCrossings(scene, scene.Settle(), 1.0f, "closed mesh wall");
  }
  {
    // A single one-sided sheet. The rays ignore back faces (they start with ignore-initial-overlap, so a source inside its own collider
    // is not occluded by it), so the sheet is one crossing seen from its front and lets sound through from behind. Walls modelled
    // with a face towards each side, closed meshes and terrain seen from above are not affected.
    for (bool bFacingSource : {true, false})
    {
      AcousticScene scene;
      scene.AddSource(kSource, kSourcePos);
      plDynamicArray<plVec3> vertices;
      vertices.PushBack(plVec3(0, -50, -50));
      vertices.PushBack(plVec3(0, 50, -50));
      vertices.PushBack(plVec3(0, 50, 50));
      vertices.PushBack(plVec3(0, -50, 50));
      plDynamicArray<plUInt32> indices;
      // this winding faces +x, away from the source
      for (plUInt32 i : {0u, 1u, 2u, 0u, 2u, 3u})
        indices.PushBack(i);
      if (bFacingSource)
      {
        plMath::Swap(indices[1], indices[2]);
        plMath::Swap(indices[4], indices[5]);
      }
      scene.AddMesh(plVec3(5, 0, 1), std::move(vertices), std::move(indices));

      const plAudioAcousticPath path = scene.Settle();
      if (bFacingSource)
        CheckCrossings(scene, path, 1.0f, "mesh sheet facing the source");
      else
        Check(path.HasFlag(plAudioAcousticPathFlags::LineClear), "a one-sided sheet seen from behind lets the sound through");
    }
  }
}

PL_CREATE_SIMPLE_TEST(AudioOcclusion, Heightfield)
{
  // A hill between source and listener, 8 m high. The heightfield is a surface, so a horizontal ray hits its slope facing the source once.
  AcousticScene scene;
  scene.AddSource(kSource, kSourcePos);

  plGameObject* pTerrain = scene.m_World.CreateObject(plVec3::MakeZero());
  {
    PL_LOCK(scene.m_World.GetWorld().GetWriteMarker());

    plPhysicsWorldModuleInterface::HeightfieldColliderData data;
    data.m_vHalfExtents = plVec2(50.0f, 50.0f);
    data.m_uiResolution = 100; // Jolt needs an even sample count
    data.m_Heights.SetCount(data.m_uiResolution * data.m_uiResolution);
    data.m_Surfaces.PushBack(scene.m_hConcrete);
    data.m_MaterialIndices.SetCount((data.m_uiResolution - 1) * (data.m_uiResolution - 1), 0);

    // a ridge at 5 m along both grid axes, so it crosses the line from (0,0) to (10,0) whichever axis the rows run along
    for (plUInt32 j = 0; j < data.m_uiResolution; ++j)
    {
      for (plUInt32 i = 0; i < data.m_uiResolution; ++i)
      {
        const float fSpacing = 100.0f / static_cast<float>(data.m_uiResolution - 1);
        const float u = -50.0f + fSpacing * static_cast<float>(i);
        const float v = -50.0f + fSpacing * static_cast<float>(j);
        const float fRidgeU = 8.0f * plMath::Exp(-plMath::Square((u - 5.0f) / 2.0f));
        const float fRidgeV = 8.0f * plMath::Exp(-plMath::Square((v - 5.0f) / 2.0f));
        data.m_Heights[j * data.m_uiResolution + i] = plMath::Max(fRidgeU, fRidgeV);
      }
    }

    scene.m_World.GetJolt().CreateHeightfieldCollider(pTerrain, "JoltTest/AcousticRidge", data);
  }

  CheckCrossings(scene, scene.Settle(), 1.0f, "heightfield ridge");
}

PL_CREATE_SIMPLE_TEST(AudioOcclusion, RayCost)
{
  // µs per ray through real Jolt queries, the way the module casts them: every hit along the line, and an any-hit test
  AcousticScene scene;
  for (plUInt32 i = 0; i < 8; ++i)
  {
    scene.AddWall(plVec3(3.0f + 6.0f * i, 0, 2), plVec3(0.15f, 20, 3));
    scene.AddWall(plVec3(0, 3.0f + 6.0f * i, 2), plVec3(20, 0.15f, 3));
  }
  scene.m_World.Step(2);

  plPhysicsQueryParameters params(0, plPhysicsShapeType::Static | plPhysicsShapeType::Dynamic | plPhysicsShapeType::Query);
  params.m_bIgnoreInitialOverlap = true;

  constexpr plUInt32 uiRays = 20000;
  plUInt32 uiHits = 0;
  double fAllUs = 0.0;
  double fAnyUs = 0.0;
  {
    PL_LOCK(scene.m_World.GetWorld().GetReadMarker());
    const plJoltWorldModule& jolt = scene.m_World.GetJolt();

    plPhysicsCastResultArray results;
    plStopwatch watch;
    for (plUInt32 i = 0; i < uiRays; ++i)
    {
      const float a = 0.0003f * i;
      const plVec3 vDir = plVec3(plMath::Cos(plAngle::MakeFromRadian(a)), plMath::Sin(plAngle::MakeFromRadian(a)), 0.02f).GetNormalized();
      results.m_Results.Clear();
      if (jolt.RaycastAll(results, plVec3(-2, -2, 1), vDir, 60.0f, params))
        uiHits += results.m_Results.GetCount();
    }
    fAllUs = watch.GetRunningTotal().GetMicroseconds() / uiRays;

    watch.StopAndReset();
    watch.Resume();
    plPhysicsCastResult result;
    for (plUInt32 i = 0; i < uiRays; ++i)
    {
      const float a = 0.0003f * i;
      const plVec3 vDir = plVec3(plMath::Cos(plAngle::MakeFromRadian(a)), plMath::Sin(plAngle::MakeFromRadian(a)), 0.02f).GetNormalized();
      jolt.Raycast(result, plVec3(-2, -2, 1), vDir, 60.0f, params, plPhysicsHitCollection::Any);
    }
    fAnyUs = watch.GetRunningTotal().GetMicroseconds() / uiRays;
  }

  plTestFramework::Output(plTestOutput::Message, "AudioOcclusion ray cost: RaycastAll %.2f us (%.1f hits per ray), any-hit %.2f us", fAllUs, static_cast<double>(uiHits) / uiRays, fAnyUs);
  Check(uiHits > 0, "the rays hit the walls");
  Check(fAllUs > 0.0 && fAnyUs > 0.0, "the rays were timed");
}

PL_CREATE_SIMPLE_TEST(AudioOcclusion, FrameCost)
{
  // 128 sources among walls, the desktop budget (192 rays a frame): the module's time per frame and the rays it casts
  AcousticScene scene;
  for (plUInt32 i = 0; i < 6; ++i)
  {
    scene.AddWall(plVec3(-25.0f + 10.0f * i, 0, 2), plVec3(0.15f, 30, 3));
    scene.AddWall(plVec3(0, -25.0f + 10.0f * i, 2), plVec3(30, 0.15f, 3));
  }
  scene.AddPillar(plVec3(4, 4, 1), 0.5f, 6.0f);

  constexpr plUInt32 uiSources = 128;
  plDynamicArray<plGameObject*> sources;
  for (plUInt32 i = 0; i < uiSources; ++i)
  {
    const float fAngle = 2.39996323f * i;
    const float fRadius = 2.0f + 0.3f * i;
    sources.PushBack(scene.AddSource(100 + i, plVec3(10.0f + fRadius * plMath::Cos(plAngle::MakeFromRadian(fAngle)), fRadius * plMath::Sin(plAngle::MakeFromRadian(fAngle)), 1.5f)));
  }

  scene.m_World.Step(30);

  // a quarter of the sources move every frame, so the scheduler keeps them on the faster rate
  plTime total;
  plTime worst;
  plUInt32 uiRays = 0;
  plUInt32 uiMaxRays = 0;
  plUInt32 uiUpdated = 0;
  constexpr plUInt32 uiFrames = 300;
  for (plUInt32 uiFrame = 0; uiFrame < uiFrames; ++uiFrame)
  {
    {
      PL_LOCK(scene.m_World.GetWorld().GetWriteMarker());
      for (plUInt32 i = 0; i < uiSources; i += 4)
        sources[i]->SetGlobalPosition(sources[i]->GetGlobalPosition() + plVec3(0, 0.05f, 0));
    }
    scene.m_World.Step(1);

    PL_LOCK(scene.m_World.GetWorld().GetReadMarker());
    const plAudioAcousticsWorldModule::Stats& stats = scene.m_pAcoustics->GetStats();
    total += stats.m_Duration;
    worst = plMath::Max(worst, stats.m_Duration);
    uiRays += stats.m_uiRays + stats.m_uiStartRays;
    uiMaxRays = plMath::Max(uiMaxRays, stats.m_uiRays);
    uiUpdated += stats.m_uiUpdatedSources;
  }

  const double fAvgMs = total.GetMilliseconds() / uiFrames;
  const double fUpdatesPerSecond = static_cast<double>(uiUpdated) / uiSources / (uiFrames / scene.m_World.GetFrameRate());
  plTestFramework::Output(plTestOutput::Message, "AudioOcclusion frame cost: %u sources, %.3f ms average, %.3f ms worst, %.1f rays a frame (max %u), %.1f updates per source per second",
    uiSources, fAvgMs, worst.GetMilliseconds(), static_cast<double>(uiRays) / uiFrames, uiMaxRays, fUpdatesPerSecond);

  Check(uiMaxRays <= 192, "never more rays than the budget");
  Check(fUpdatesPerSecond >= 2.0, "every source is updated at least twice a second");

  // the desktop target is 0.35 ms of work a frame across the workers; the module's wall time is at most that
  Check(fAvgMs <= 0.35, "the average frame stays within the desktop budget");
}

PL_CREATE_SIMPLE_TEST(AudioOcclusion, BodiesAddedWhileQuerying)
{
  // Bodies created and deleted every frame while 32 sources are queried on the workers: no assert, no crash, paths keep coming.
  AcousticScene scene;
  scene.AddWall(plVec3(5, 0, 1), plVec3(0.15f, 50, 50));
  for (plUInt32 i = 0; i < 32; ++i)
    scene.AddSource(200 + i, plVec3(0, -8.0f + 0.5f * i, 1));

  plDynamicArray<plGameObjectHandle> spawned;
  for (plUInt32 uiFrame = 0; uiFrame < 180; ++uiFrame)
  {
    plGameObject* pBox = scene.m_World.AddDynamicBox(plVec3(2.0f + 0.01f * (uiFrame % 50), -5.0f + 0.05f * (uiFrame % 200), 4.0f), plVec3(0.2f));
    spawned.PushBack(pBox->GetHandle());

    if (spawned.GetCount() > 20)
    {
      PL_LOCK(scene.m_World.GetWorld().GetWriteMarker());
      scene.m_World.GetWorld().DeleteObjectDelayed(spawned[0]);
      spawned.RemoveAtAndCopy(0);
    }

    scene.m_World.Step(1);
  }

  plUInt32 uiWithPath = 0;
  {
    PL_LOCK(scene.m_World.GetWorld().GetReadMarker());
    for (plUInt32 i = 0; i < 32; ++i)
    {
      plAudioAcousticPath path;
      if (scene.m_pAcoustics->GetSourcePath(200 + i, path) && path.HasFlag(plAudioAcousticPathFlags::NoWayRound))
        ++uiWithPath;
    }
  }

  plTestFramework::Output(plTestOutput::Message, "AudioOcclusion bodies while querying: %u of 32 sources occluded, %u paths sent", uiWithPath, scene.m_uiPathsSent);
  Check(uiWithPath == 32, "every source behind the wall is occluded");
}
