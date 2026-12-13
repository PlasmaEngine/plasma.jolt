#include "JoltTestSupport.h"
#include <GameEngine/Physics/WeightCategory.h>
#include <JoltPlugin/Vehicles/JoltMotorcycleComponent.h>
#include <JoltPlugin/Vehicles/JoltTrackedVehicleComponent.h>
#include <JoltPlugin/Vehicles/JoltVehicleWheelComponent.h>
#include <TestFramework/Utilities/TestLogInterface.h>

using namespace JoltTest;

// The motorcycle and the tracked vehicle. The wheeled car has its own tests in JoltVehicleTests.cpp.

namespace
{
  template <typename T>
  T* FindVehicleComponent(World& world, const plComponentHandle& hComponent)
  {
    const plWorld& constWorld = world.GetWorld();
    const T* pComponent = nullptr;
    constWorld.TryGetComponent(hComponent, pComponent);
    return const_cast<T*>(pComponent);
  }

  /// Adds a dynamic chassis box and returns its object. Needs no lock.
  plGameObject* AddChassis(World& world, const plVec3& vPosition, float fMass, const plVec3& vHalfExtents, const plVec3& vCenterOfMass)
  {
    plGameObject* pChassis = world.CreateObject(vPosition);

    PL_LOCK(world.GetWorld().GetWriteMarker());

    plJoltDynamicActorComponent* pActor = nullptr;
    plJoltDynamicActorComponent::CreateComponent(pChassis, pActor);
    pActor->m_uiWeightCategory = plWeightCategoryConfig::CustomMassKey;
    pActor->m_fWeightMass = fMass;
    pActor->m_fLinearDamping = 0.0f;
    pActor->m_fAngularDamping = 0.05f;
    pActor->m_vCenterOfMass = vCenterOfMass;
    pActor->SetUseCustomCoM(true);

    plJoltShapeBoxComponent* pBox = nullptr;
    plJoltShapeBoxComponent::CreateComponent(pChassis, pBox);
    pBox->SetHalfExtents(vHalfExtents);

    return pChassis;
  }

  /// Adds a wheel object under the chassis. Needs the write marker.
  plJoltVehicleWheelComponent* AddWheel(World& world, plGameObject* pChassis, const plVec3& vLocalPosition, float fRadius)
  {
    plGameObjectDesc wheelDesc;
    wheelDesc.m_bDynamic = true;
    wheelDesc.m_hParent = pChassis->GetHandle();
    wheelDesc.m_LocalPosition = vLocalPosition;

    plGameObject* pWheelObj = nullptr;
    world.GetWorld().CreateObject(wheelDesc, pWheelObj);

    plJoltVehicleWheelComponent* pWheel = nullptr;
    plJoltVehicleWheelComponent::CreateComponent(pWheelObj, pWheel);
    pWheel->m_fRadius = fRadius;
    return pWheel;
  }

  /// The yaw of the chassis around +Z, in degrees. Positive is a turn to the right (towards +Y).
  float YawDegrees(World& world, const plGameObjectHandle& hChassis)
  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    plGameObject* pChassis = nullptr;
    world.GetWorld().TryGetObject(hChassis, pChassis);
    const plVec3 vForward = pChassis->GetGlobalDirForwards();
    return plAngle::MakeFromRadian(plMath::ATan2(vForward.y, vForward.x).GetRadian()).GetDegree();
  }

  float UpDot(World& world, const plGameObjectHandle& hChassis)
  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    plGameObject* pChassis = nullptr;
    world.GetWorld().TryGetObject(hChassis, pChassis);
    return pChassis->GetGlobalDirUp().Dot(plVec3(0, 0, 1));
  }

  //////////////////////////////////////////////////////////////////////////

  constexpr float s_fBikeWheelX = 0.75f;
  constexpr float s_fBikeWheelZ = -0.3f;
  constexpr float s_fBikeWheelRadius = 0.31f;

  /// A 240 kg motorcycle tuned like a road bike: 150 Nm up to 10000 RPM and six gears.
  struct TestBike
  {
    TestBike(World& world, const plVec3& vPosition)
      : m_World(world)
    {
      plGameObject* pChassis = AddChassis(world, vPosition, 240.0f, plVec3(0.8f, 0.2f, 0.3f), plVec3(0, 0, -0.1f));
      m_hChassis = pChassis->GetHandle();

      PL_LOCK(world.GetWorld().GetWriteMarker());

      plJoltMotorcycleComponent* pBike = nullptr;
      plJoltMotorcycleComponent::CreateComponent(pChassis, pBike);
      pBike->m_fMaxTorque = 150.0f;
      pBike->m_fMinRPM = 1000.0f;
      pBike->m_fMaxRPM = 10000.0f;
      pBike->m_fShiftUpRPM = 8000.0f;
      pBike->m_fShiftDownRPM = 2000.0f;
      pBike->m_fClutchStrength = 2.0f;
      pBike->m_GearRatios.Clear();
      for (float fRatio : {2.27f, 1.63f, 1.3f, 1.09f, 0.96f, 0.88f})
        pBike->m_GearRatios.PushBack(fRatio);
      pBike->m_ReverseGearRatios.Clear();
      pBike->m_ReverseGearRatios.PushBack(-4.0f);
      pBike->m_fDifferentialRatio = 1.93f * 40.0f / 16.0f;
      m_hVehicle = pBike->GetHandle();

      plJoltVehicleWheelComponent* pFront = AddWheel(world, pChassis, plVec3(s_fBikeWheelX, 0, s_fBikeWheelZ), s_fBikeWheelRadius);
      pFront->m_fWidth = 0.05f;
      pFront->m_MaxSteerAngle = plAngle::MakeFromDegree(30.0f);
      pFront->m_bDriven = false;
      pFront->m_fBrakeTorque = 500.0f;

      plJoltVehicleWheelComponent* pRear = AddWheel(world, pChassis, plVec3(-s_fBikeWheelX, 0, s_fBikeWheelZ), s_fBikeWheelRadius);
      pRear->m_fWidth = 0.05f;
      pRear->m_bDriven = true;
      pRear->m_fBrakeTorque = 250.0f;
    }

    plJoltMotorcycleComponent* Vehicle() { return FindVehicleComponent<plJoltMotorcycleComponent>(m_World, m_hVehicle); }

    void Drive(float fForward, float fRight, float fBrake)
    {
      PL_LOCK(m_World.GetWorld().GetWriteMarker());
      Vehicle()->SetDriverInput(fForward, fRight, fBrake, 0.0f);
    }

    World& m_World;
    plGameObjectHandle m_hChassis;
    plComponentHandle m_hVehicle;
  };

  //////////////////////////////////////////////////////////////////////////

  constexpr plUInt32 s_uiTankWheelsPerSide = 6;
  constexpr float s_fTankWheelY = 1.4f;
  constexpr float s_fTankWheelZ = -0.6f;
  constexpr float s_fTankWheelRadius = 0.3f;

  /// A 4000 kg tank with six road wheels per side. The engine and gearbox keep the tracked controller's defaults apart from the
  /// gear ratios, which the wheeled defaults would otherwise set.
  struct TestTank
  {
    TestTank(World& world, const plVec3& vPosition, bool bRightSide = true)
      : m_World(world)
    {
      plGameObject* pChassis = AddChassis(world, vPosition, 4000.0f, plVec3(3.0f, 1.6f, 0.5f), plVec3(0, 0, -0.3f));
      m_hChassis = pChassis->GetHandle();

      PL_LOCK(world.GetWorld().GetWriteMarker());

      plJoltTrackedVehicleComponent* pTank = nullptr;
      plJoltTrackedVehicleComponent::CreateComponent(pChassis, pTank);
      pTank->m_GearRatios.Clear();
      for (float fRatio : {4.0f, 3.0f, 2.0f, 1.0f})
        pTank->m_GearRatios.PushBack(fRatio);
      pTank->m_ReverseGearRatios.Clear();
      pTank->m_ReverseGearRatios.PushBack(-1.0f);
      pTank->m_fDifferentialRatio = 6.0f;
      m_hVehicle = pTank->GetHandle();

      for (plUInt32 i = 0; i < s_uiTankWheelsPerSide; ++i)
      {
        const float fX = 2.5f - i * (5.0f / (s_uiTankWheelsPerSide - 1));

        AddWheel(world, pChassis, plVec3(fX, -s_fTankWheelY, s_fTankWheelZ), s_fTankWheelRadius);

        if (bRightSide)
          AddWheel(world, pChassis, plVec3(fX, s_fTankWheelY, s_fTankWheelZ), s_fTankWheelRadius);
      }
    }

    plJoltTrackedVehicleComponent* Vehicle() { return FindVehicleComponent<plJoltTrackedVehicleComponent>(m_World, m_hVehicle); }

    void Drive(float fForward, float fRight, float fBrake)
    {
      PL_LOCK(m_World.GetWorld().GetWriteMarker());
      Vehicle()->SetDriverInput(fForward, fRight, fBrake, 0.0f);
    }

    World& m_World;
    plGameObjectHandle m_hChassis;
    plComponentHandle m_hVehicle;
  };
} // namespace

//////////////////////////////////////////////////////////////////////////

/// 1. The motorcycle balances on its two wheels: it stands upright at rest, rides straight, and leans into a turn the way it steers.
/// Its narrow chassis has a roll inertia (about 13 kg m^2) that the default lean damping would make Jolt throw over within a few
/// frames, so this also covers the damping limit.
static void TestMotorcycleBalances()
{
  World world;
  world.AddStaticBox(plVec3(0, 0, -0.5f), plVec3(400, 400, 0.5f));
  TestBike bike(world, plVec3(0, 0, -s_fBikeWheelZ + s_fBikeWheelRadius));
  world.StepSeconds(2.0f);

  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    plJoltMotorcycleComponent* pBike = bike.Vehicle();
    Check(pBike->IsVehicleCreated(), "the motorcycle exists");
    Check(pBike->GetWheelCount() == 2, "the motorcycle has two wheels");
    Check(pBike->IsWheelInContact(0) && pBike->IsWheelInContact(1), "both wheels touch the floor");
  }

  Check(UpDot(world, bike.m_hChassis) > plMath::Cos(plAngle::MakeFromDegree(5.0f)), "at rest the motorcycle stands upright within 5 degrees");

  // Straight ahead.
  const plVec3 vStart = world.GetPosition(bike.m_hChassis);
  bike.Drive(0.6f, 0, 0);
  world.StepSeconds(4.0f);

  const plVec3 vStraight = world.GetPosition(bike.m_hChassis);
  float fSpeed = 0.0f;
  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    fSpeed = bike.Vehicle()->GetSpeed();
  }

  plTestFramework::Output(plTestOutput::Message, "Motorcycle after 4 s: %.2f m/s, %.2f m forward, %.2f m sideways", fSpeed, vStraight.x - vStart.x, vStraight.y - vStart.y);
  Check(fSpeed > 5.0f, "the motorcycle accelerates past 5 m/s");
  Check(vStraight.x - vStart.x > 10.0f, "the motorcycle rides forward");
  Check(UpDot(world, bike.m_hChassis) > plMath::Cos(plAngle::MakeFromDegree(10.0f)), "riding straight, the motorcycle stays upright within 10 degrees");

  // Turn right: the motorcycle yaws right and leans right, and stays up.
  const float fYawBefore = YawDegrees(world, bike.m_hChassis);
  bike.Drive(0.3f, 0.5f, 0);

  float fMaxLean = 0.0f;
  float fMinUp = 1.0f;
  for (plUInt32 i = 0; i < 2 * 60; ++i)
  {
    world.Step(1);
    fMinUp = plMath::Min(fMinUp, UpDot(world, bike.m_hChassis));
    PL_LOCK(world.GetWorld().GetReadMarker());
    fMaxLean = plMath::Max(fMaxLean, bike.Vehicle()->GetLeanAngleDegrees());
  }

  const float fYawChange = YawDegrees(world, bike.m_hChassis) - fYawBefore;
  plTestFramework::Output(plTestOutput::Message, "Motorcycle turning right for 2 s: yaw %.1f deg, max lean %.1f deg, up dot %.3f", fYawChange, fMaxLean, fMinUp);

  Check(fYawChange > 10.0f, "steering right turns the motorcycle to the right");
  Check(fMaxLean > 3.0f, "the motorcycle leans into the right turn");
  Check(fMaxLean < 46.0f, "the lean stays within the maximum lean angle");
  Check(fMinUp > plMath::Cos(plAngle::MakeFromDegree(60.0f)), "the motorcycle does not fall over in the turn");
}

/// 2. The tank drives straight on both tracks, turns on the spot with no throttle, and reports its track speeds.
static void TestTrackedVehicleDrivesAndPivots()
{
  World world;
  world.AddStaticBox(plVec3(0, 0, -0.5f), plVec3(400, 400, 0.5f));
  TestTank tank(world, plVec3(0, 0, -s_fTankWheelZ + s_fTankWheelRadius));
  world.StepSeconds(2.0f);

  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    Check(tank.Vehicle()->IsVehicleCreated(), "the tank exists");
    Check(tank.Vehicle()->GetWheelCount() == 2 * s_uiTankWheelsPerSide, "the tank has all its road wheels");
  }

  // Straight ahead.
  const plVec3 vStart = world.GetPosition(tank.m_hChassis);
  tank.Drive(1.0f, 0, 0);
  world.StepSeconds(4.0f);

  const plVec3 vStraight = world.GetPosition(tank.m_hChassis);
  float fLeft = 0.0f, fRight = 0.0f;
  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    fLeft = tank.Vehicle()->GetLeftTrackSpeed();
    fRight = tank.Vehicle()->GetRightTrackSpeed();
  }

  plTestFramework::Output(plTestOutput::Message, "Tank after 4 s: %.2f m forward, %.2f m sideways, tracks L %.2f R %.2f m/s", vStraight.x - vStart.x, vStraight.y - vStart.y, fLeft, fRight);
  Check(vStraight.x - vStart.x > 3.0f, "the tank drives forward");
  Check(plMath::Abs(vStraight.y - vStart.y) < 0.15f * (vStraight.x - vStart.x), "the tank drives straight");
  Check(fLeft > 0.5f && fRight > 0.5f, "both tracks run forward");
  CheckNear(fLeft, fRight, 0.1f * plMath::Max(fLeft, fRight), "both tracks run at the same speed");

  // Stop.
  tank.Drive(0, 0, 1.0f);
  world.StepSeconds(2.0f);

  // Pivot right with no throttle.
  const plVec3 vPivotStart = world.GetPosition(tank.m_hChassis);
  const float fYawBefore = YawDegrees(world, tank.m_hChassis);
  tank.Drive(0, 1.0f, 0);

  float fMaxLeft = 0.0f, fMinRight = 0.0f;
  for (plUInt32 i = 0; i < 3 * 60; ++i)
  {
    world.Step(1);
    PL_LOCK(world.GetWorld().GetReadMarker());
    fMaxLeft = plMath::Max(fMaxLeft, tank.Vehicle()->GetLeftTrackSpeed());
    fMinRight = plMath::Min(fMinRight, tank.Vehicle()->GetRightTrackSpeed());
  }

  const float fYawChange = YawDegrees(world, tank.m_hChassis) - fYawBefore;
  const float fDrift = (world.GetPosition(tank.m_hChassis) - vPivotStart).GetAsVec2().GetLength();
  plTestFramework::Output(plTestOutput::Message, "Tank pivoting right for 3 s: yaw %.1f deg, drift %.2f m, tracks L up to %.2f R down to %.2f m/s", fYawChange, fDrift, fMaxLeft, fMinRight);

  Check(fYawChange > 20.0f, "steering right with no throttle turns the tank to the right");
  Check(fDrift < 1.5f, "the tank turns on the spot");
  Check(fMaxLeft > 0.1f && fMinRight < -0.1f, "the tracks run in opposite directions");
}

/// 3. A tracked vehicle needs wheels on both sides: with only one track it logs an error and creates nothing.
static void TestTrackedVehicleNeedsBothSides()
{
  plTestLogInterface log;
  plTestLogSystemScope logScope(&log, true);
  log.ExpectMessage("has no wheels on its right side", plLogMsgType::ErrorMsg, 1);

  World world;
  world.AddStaticBox(plVec3(0, 0, -0.5f), plVec3(400, 400, 0.5f));
  TestTank tank(world, plVec3(0, 0, 2.0f), false);
  world.Step(3);

  PL_LOCK(world.GetWorld().GetReadMarker());
  Check(!tank.Vehicle()->IsVehicleCreated(), "a tracked vehicle with wheels on one side only is not created");
}

PL_CREATE_SIMPLE_TEST_GROUP(JoltVehicleTypes);

PL_CREATE_SIMPLE_TEST(JoltVehicleTypes, MotorcycleBalances)
{
  TestMotorcycleBalances();
}

PL_CREATE_SIMPLE_TEST(JoltVehicleTypes, TrackedVehicleDrivesAndPivots)
{
  TestTrackedVehicleDrivesAndPivots();
}

PL_CREATE_SIMPLE_TEST(JoltVehicleTypes, TrackedVehicleNeedsBothSides)
{
  TestTrackedVehicleNeedsBothSides();
}
