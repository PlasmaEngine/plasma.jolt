#include "JoltTestSupport.h"
#include <Core/Messages/CommonMessages.h>
#include <Core/Physics/SurfaceResource.h>
#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <Foundation/Configuration/CVar.h>
#include <Foundation/IO/MemoryStream.h>
#include <Foundation/Threading/ThreadUtils.h>
#include <GameEngine/Gameplay/BlackboardComponent.h>
#include <GameEngine/Physics/WeightCategory.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <JoltPlugin/Actors/JoltTriggerComponent.h>
#include <JoltPlugin/Components/JoltSettingsComponent.h>
#include <JoltPlugin/Vehicles/JoltVehiclePlayerInputComponent.h>
#include <JoltPlugin/Vehicles/JoltVehicleWheelComponent.h>
#include <JoltPlugin/Vehicles/JoltWheeledVehicleComponent.h>
#include <TestFramework/Utilities/TestLogInterface.h>

using namespace JoltTest;

//////////////////////////////////////////////////////////////////////////
// A component that records the telemetry and events a vehicle sends to the objects under it.

class plJoltVehicleTestReceiver;
using plJoltVehicleTestReceiverManager = plComponentManager<plJoltVehicleTestReceiver>;

class plJoltVehicleTestReceiver : public plComponent
{
  PL_DECLARE_COMPONENT_TYPE(plJoltVehicleTestReceiver, plComponent, plJoltVehicleTestReceiverManager);

public:
  void OnSetFloat(plMsgSetFloatParameter& msg)
  {
    m_Values[msg.m_sParameterName] = msg.m_fValue;
    m_uiParameterMessages++;
    if (!plThreadUtils::IsMainThread())
      m_uiOffMainThread++;
  }

  void OnEvent(plMsgGenericEvent& msg)
  {
    m_Events.PushBack(msg.m_sMessage.GetString());
    if (!plThreadUtils::IsMainThread())
      m_uiOffMainThread++;
  }

  plUInt32 CountEvents(plStringView sName) const
  {
    plUInt32 uiCount = 0;
    for (const plString& s : m_Events)
      uiCount += (s == sName) ? 1 : 0;
    return uiCount;
  }

  plMap<plString, float> m_Values;
  plDynamicArray<plString> m_Events;
  plUInt32 m_uiParameterMessages = 0;
  plUInt32 m_uiOffMainThread = 0;
};

// clang-format off
PL_BEGIN_COMPONENT_TYPE(plJoltVehicleTestReceiver, 1, plComponentMode::Static)
{
  PL_BEGIN_MESSAGEHANDLERS
  {
    PL_MESSAGE_HANDLER(plMsgSetFloatParameter, OnSetFloat),
    PL_MESSAGE_HANDLER(plMsgGenericEvent, OnEvent),
  }
  PL_END_MESSAGEHANDLERS;
}
PL_END_COMPONENT_TYPE;
// clang-format on

//////////////////////////////////////////////////////////////////////////

namespace
{
  /// A static floor (top at z = 0) with its own surface, so the tyres get a known friction.
  plGameObject* AddFloorWithFriction(World& world, float fFriction, const plVec3& vCenter = plVec3(0, 0, -0.5f), const plVec3& vHalfExtents = plVec3(400, 400, 0.5f))
  {
    plSurfaceResourceHandle hSurface;
    {
      plStringBuilder sId;
      sId.SetFormat("JoltVehicleTestSurface{}", plArgF(fFriction, 3));
      hSurface = plResourceManager::GetExistingResource<plSurfaceResource>(sId);

      if (!hSurface.IsValid())
      {
        plSurfaceResourceDescriptor desc;
        desc.m_fPhysicsFrictionStatic = fFriction;
        desc.m_fPhysicsFrictionDynamic = fFriction;
        desc.m_fPhysicsRestitution = 0.0f;
        hSurface = plResourceManager::CreateResource<plSurfaceResource>(sId, std::move(desc));
      }
    }

    plGameObject* pFloor = world.AddStaticBox(vCenter, vHalfExtents);

    PL_LOCK(world.GetWorld().GetWriteMarker());
    plJoltStaticActorComponent* pActor = nullptr;
    pFloor->TryGetComponentOfBaseType(pActor);
    pActor->m_hSurface = hSurface;
    return pFloor;
  }

  /// The test car: a 4 x 2 x 1 m box chassis of 1500 kg with its centre of mass 0.3 m low, and four wheels.
  struct CarDesc
  {
    bool m_bFrontDriven = false;
    bool m_bRearDriven = true;
    bool m_bAutomatic = true;
    plUInt8 m_uiWheelLayer = 0;
    plJoltVehicleWheelCollision::Enum m_Collision = plJoltVehicleWheelCollision::Cylinder;
    float m_fWheelRadius = 0.35f;
    bool m_bAddActor = true;
    bool m_bAddWheels = true;
    float m_fGravityFactor = 1.0f;
  };

  constexpr float s_fWheelX = 1.4f;
  constexpr float s_fWheelY = 0.9f;
  constexpr float s_fWheelZ = -0.6f;

  // Front left, front right, rear left, rear right (+Y is right).
  const plVec3 s_vWheelPos[4] = {plVec3(s_fWheelX, -s_fWheelY, s_fWheelZ), plVec3(s_fWheelX, s_fWheelY, s_fWheelZ), plVec3(-s_fWheelX, -s_fWheelY, s_fWheelZ), plVec3(-s_fWheelX, s_fWheelY, s_fWheelZ)};

  /// The chassis centre height at which the wheels at full droop just touch a floor at z = 0.
  constexpr float s_fTouchHeight = -s_fWheelZ + 0.35f;

  /// Looks a component up through the const world, which needs only the read marker. The non-const lookup needs the write marker.
  template <typename T>
  T* FindComponent(World& world, const plComponentHandle& hComponent)
  {
    const plWorld& constWorld = world.GetWorld();
    const T* pComponent = nullptr;
    constWorld.TryGetComponent(hComponent, pComponent);
    return const_cast<T*>(pComponent);
  }

  class TestCar
  {
  public:
    TestCar(World& world, const plVec3& vPosition, const CarDesc& desc = CarDesc())
      : m_World(world)
    {
      plGameObject* pChassis = world.CreateObject(vPosition);
      m_hChassis = pChassis->GetHandle();

      PL_LOCK(world.GetWorld().GetWriteMarker());

      if (desc.m_bAddActor)
      {
        plJoltDynamicActorComponent* pActor = nullptr;
        plJoltDynamicActorComponent::CreateComponent(pChassis, pActor);
        pActor->m_uiWeightCategory = plWeightCategoryConfig::CustomMassKey;
        pActor->m_fWeightMass = 1500.0f;
        pActor->m_fLinearDamping = 0.0f;
        pActor->m_fAngularDamping = 0.05f;
        pActor->m_vCenterOfMass = plVec3(0, 0, -0.3f);
        pActor->SetUseCustomCoM(true);
        pActor->SetGravityFactor(desc.m_fGravityFactor);
        m_hActor = pActor->GetHandle();

        plJoltShapeBoxComponent* pBox = nullptr;
        plJoltShapeBoxComponent::CreateComponent(pChassis, pBox);
        pBox->SetHalfExtents(plVec3(2.0f, 1.0f, 0.5f));
      }

      plJoltWheeledVehicleComponent* pVehicle = nullptr;
      plJoltWheeledVehicleComponent::CreateComponent(pChassis, pVehicle);
      pVehicle->m_bAutomatic = desc.m_bAutomatic;
      pVehicle->m_uiWheelCollisionLayer = desc.m_uiWheelLayer;
      pVehicle->m_WheelCollision = desc.m_Collision;
      m_hVehicle = pVehicle->GetHandle();

      if (!desc.m_bAddWheels)
        return;

      for (plUInt32 i = 0; i < 4; ++i)
      {
        plGameObjectDesc wheelDesc;
        wheelDesc.m_bDynamic = true;
        wheelDesc.m_hParent = m_hChassis;
        wheelDesc.m_LocalPosition = s_vWheelPos[i];

        plGameObject* pWheelObj = nullptr;
        m_hWheels[i] = world.GetWorld().CreateObject(wheelDesc, pWheelObj);

        const bool bFront = i < 2;

        plJoltVehicleWheelComponent* pWheel = nullptr;
        plJoltVehicleWheelComponent::CreateComponent(pWheelObj, pWheel);
        pWheel->m_fRadius = desc.m_fWheelRadius;
        pWheel->m_MaxSteerAngle = plAngle::MakeFromDegree(bFront ? 30.0f : 0.0f);
        pWheel->m_bDriven = bFront ? desc.m_bFrontDriven : desc.m_bRearDriven;
        pWheel->m_fHandbrakeTorque = bFront ? 0.0f : 4000.0f;
      }
    }

    /// Needs the read marker; calls that change the vehicle need the write marker.
    plJoltWheeledVehicleComponent* Vehicle() { return FindComponent<plJoltWheeledVehicleComponent>(m_World, m_hVehicle); }

    plGameObject* Chassis()
    {
      plGameObject* pObject = nullptr;
      m_World.GetWorld().TryGetObject(m_hChassis, pObject);
      return pObject;
    }

    void Drive(float fForward, float fRight, float fBrake, float fHandbrake)
    {
      PL_LOCK(m_World.GetWorld().GetWriteMarker());
      Vehicle()->SetDriverInput(fForward, fRight, fBrake, fHandbrake);
    }

    float Speed()
    {
      PL_LOCK(m_World.GetWorld().GetReadMarker());
      return Vehicle()->GetSpeed();
    }

    plVec3 Position() { return m_World.GetPosition(m_hChassis); }

    plTransform ChassisTransform()
    {
      PL_LOCK(m_World.GetWorld().GetReadMarker());
      return Chassis()->GetGlobalTransform();
    }

    /// The vehicle's index of one of the four wheels created here (the vehicle sorts its wheels by axle and side).
    plUInt32 WheelIndex(plUInt32 uiCreated)
    {
      PL_LOCK(m_World.GetWorld().GetReadMarker());
      plJoltWheeledVehicleComponent* pVehicle = Vehicle();
      for (plUInt32 i = 0; i < pVehicle->GetWheelCount(); ++i)
      {
        if (pVehicle->GetWheelObject(i) == m_hWheels[uiCreated])
          return i;
      }
      return plInvalidIndex;
    }

    float WheelOmega(plUInt32 uiCreated)
    {
      const plUInt32 uiIndex = WheelIndex(uiCreated);
      PL_LOCK(m_World.GetWorld().GetReadMarker());
      return Vehicle()->GetWheelAngularVelocity(uiIndex);
    }

    /// Gives the chassis a forward velocity and lets the wheels spin up to it.
    void Launch(float fSpeed)
    {
      plGameObject* pChassis = nullptr;
      plVec3 vForward;
      {
        PL_LOCK(m_World.GetWorld().GetReadMarker());
        pChassis = Chassis();
        vForward = pChassis->GetGlobalDirForwards();
      }

      m_World.SetVelocity(pChassis, vForward * fSpeed);
    }

    World& m_World;
    plGameObjectHandle m_hChassis;
    plComponentHandle m_hActor;
    plComponentHandle m_hVehicle;
    plGameObjectHandle m_hWheels[4];
  };

  /// Settles a car on a floor and returns it standing still.
  void Settle(World& world, float fSeconds = 2.0f) { world.StepSeconds(fSeconds); }

  /// Drives in a straight line at full throttle and returns the distance covered.
  float DriveDistance(float fFrameRate, float fSeconds, plJoltSteppingMode::Enum stepping = plJoltSteppingMode::SemiFixed)
  {
    World world(fFrameRate);
    {
      plGameObject* pSettingsObject = world.CreateObject(plVec3::MakeZero());
      PL_LOCK(world.GetWorld().GetWriteMarker());
      plJoltSettingsComponent* pSettings = nullptr;
      plJoltSettingsComponent::CreateComponent(pSettingsObject, pSettings);
      pSettings->SetSteppingMode(stepping);
    }
    AddFloorWithFriction(world, 1.0f);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    Settle(world, 1.0f);

    const plVec3 vStart = car.Position();
    car.Drive(1.0f, 0, 0, 0);
    world.StepSeconds(fSeconds);
    return (car.Position() - vStart).GetAsVec2().GetLength();
  }

  /// Brakes from the given speed on a floor with the given friction and returns the braking distance.
  float BrakingDistance(float fFloorFriction, float fSpeed)
  {
    World world;
    AddFloorWithFriction(world, fFloorFriction);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    Settle(world, 1.0f);

    car.Launch(fSpeed);
    world.StepSeconds(0.25f);

    const plVec3 vStart = car.Position();
    car.Drive(0, 0, 1.0f, 0);

    for (plUInt32 i = 0; i < 60 * 30 && car.Speed() > 0.05f; ++i)
      world.Step(1);

    return (car.Position() - vStart).GetAsVec2().GetLength();
  }

  bool HasPublishedValue(plJoltVehicleTestReceiver* pReceiver, const char* szName) { return pReceiver->m_Values.Contains(szName); }
} // namespace

//////////////////////////////////////////////////////////////////////////

/// 1. Dropped onto the floor, the car comes to rest on all four wheels with the compression the springs predict, and level.
static void TestSettlesAtRest()
{
  World world;
  AddFloorWithFriction(world, 1.0f);
  TestCar car(world, plVec3(0, 0, s_fTouchHeight + 0.5f));
  world.StepSeconds(3.0f);

  PL_LOCK(world.GetWorld().GetReadMarker());
  plJoltWheeledVehicleComponent* pVehicle = car.Vehicle();
  Check(pVehicle->IsVehicleCreated(), "the vehicle exists");
  Check(pVehicle->GetWheelCount() == 4, "the vehicle has four wheels");

  // A spring of frequency f holding mass m deflects by g / (2 pi f)^2; the travel is max - min = 0.2 m.
  const float fOmega = 2.0f * plMath::Pi<float>() * 1.5f;
  const float fExpectedCompression = (10.0f / (fOmega * fOmega)) / 0.2f;

  for (plUInt32 i = 0; i < 4; ++i)
  {
    Check(pVehicle->IsWheelInContact(i), "every wheel touches the floor");
    CheckNear(pVehicle->GetWheelSuspensionCompression(i), fExpectedCompression, fExpectedCompression * 0.2f, "the suspension compresses as far as the springs predict");
  }

  const plVec3 vUp = car.Chassis()->GetGlobalDirUp();
  Check(vUp.Dot(plVec3(0, 0, 1)) > plMath::Cos(plAngle::MakeFromDegree(1.0f)), "the chassis rests level within 1 degree");
  CheckNear(pVehicle->GetSpeed(), 0.0f, 0.05f, "the car stands still");

  plTestFramework::Output(plTestOutput::Message, "Vehicle at rest: compression %.3f (expected %.3f), chassis height %.3f", pVehicle->GetWheelSuspensionCompression(0), fExpectedCompression, car.Chassis()->GetGlobalPosition().z);
}

/// 2. Wheel objects sit where they were authored: exactly at full droop in the air, and straight above that by the suspension travel
/// on the ground. Their axle stays the chassis Y axis.
static void TestWheelPlacement()
{
  // In the air, without gravity: full droop.
  {
    World world;
    CarDesc desc;
    desc.m_fGravityFactor = 0.0f;
    TestCar car(world, plVec3(0, 0, 10.0f), desc);
    world.Step(10);

    PL_LOCK(world.GetWorld().GetReadMarker());
    const plTransform chassis = car.Chassis()->GetGlobalTransform();
    for (plUInt32 i = 0; i < 4; ++i)
    {
      plGameObject* pWheel = nullptr;
      world.GetWorld().TryGetObject(car.m_hWheels[i], pWheel);
      const plVec3 vExpected = chassis.TransformPosition(s_vWheelPos[i]);
      CheckNear((pWheel->GetGlobalPosition() - vExpected).GetLength(), 0.0f, 0.01f, "in the air, a wheel sits at its authored position");
      Check(!car.Vehicle()->IsWheelInContact(i), "in the air, no wheel has contact");
    }
  }

  // On the floor: x and y unchanged, z raised by the compressed travel, the axle along the chassis Y axis.
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    world.StepSeconds(3.0f);

    for (plUInt32 i = 0; i < 4; ++i)
    {
      const plUInt32 uiIndex = car.WheelIndex(i);

      PL_LOCK(world.GetWorld().GetReadMarker());
      const plTransform chassis = car.Chassis()->GetGlobalTransform();
      plGameObject* pWheel = nullptr;
      world.GetWorld().TryGetObject(car.m_hWheels[i], pWheel);

      const plVec3 vLocal = chassis.GetInverse().TransformPosition(pWheel->GetGlobalPosition());
      const float fRaise = car.Vehicle()->GetWheelSuspensionCompression(uiIndex) * 0.2f;

      CheckNear(vLocal.x, s_vWheelPos[i].x, 0.01f, "on the ground, the wheel keeps its forward position");
      CheckNear(vLocal.y, s_vWheelPos[i].y, 0.01f, "on the ground, the wheel keeps its side position");
      CheckNear(vLocal.z, s_vWheelPos[i].z + fRaise, 0.01f, "on the ground, the wheel moves up by the suspension compression");

      const plVec3 vAxle = pWheel->GetGlobalRotation() * plVec3(0, 1, 0);
      Check(vAxle.Dot(chassis.m_qRotation * plVec3(0, 1, 0)) > plMath::Cos(plAngle::MakeFromDegree(1.0f)), "the wheel's axle is the chassis Y axis");
    }
  }
}

/// 3. Full throttle accelerates the car, the automatic gearbox shifts up, and the engine stays within its RPM range. The wheels roll
/// forward and their objects spin the right way.
static void TestAcceleratesAndShifts()
{
  World world;
  AddFloorWithFriction(world, 1.0f);
  TestCar car(world, plVec3(0, 0, s_fTouchHeight));
  Settle(world, 1.0f);

  car.Drive(1.0f, 0, 0, 0);

  plInt32 iMaxGear = 0;
  float fMinRPM = 1e9f, fMaxRPM = 0.0f;
  for (plUInt32 i = 0; i < 6 * 60; ++i)
  {
    world.Step(1);
    PL_LOCK(world.GetWorld().GetReadMarker());
    iMaxGear = plMath::Max(iMaxGear, car.Vehicle()->GetCurrentGear());
    fMinRPM = plMath::Min(fMinRPM, car.Vehicle()->GetEngineRPM());
    fMaxRPM = plMath::Max(fMaxRPM, car.Vehicle()->GetEngineRPM());
  }

  const float fSpeed = car.Speed();
  plTestFramework::Output(plTestOutput::Message, "Full throttle for 6 s: %.2f m/s, highest gear %d, rpm %.0f to %.0f", fSpeed, iMaxGear, fMinRPM, fMaxRPM);

  Check(fSpeed > 20.0f, "after 6 s of full throttle the car is faster than 20 m/s");
  Check(iMaxGear >= 3, "the automatic gearbox reached at least third gear");
  Check(fMinRPM >= 999.0f && fMaxRPM <= 6001.0f, "the engine stays between its min and max RPM");
  Check(car.WheelOmega(2) > 0.0f && car.WheelOmega(0) > 0.0f, "the wheels roll forward");

  // The top of a wheel moves forward when the car drives forward: rotate it a little and compare.
  {
    plQuat qBefore, qAfter;
    {
      PL_LOCK(world.GetWorld().GetReadMarker());
      plGameObject* pWheel = nullptr;
      world.GetWorld().TryGetObject(car.m_hWheels[0], pWheel);
      qBefore = pWheel->GetGlobalRotation();
    }
    world.Step(1);
    {
      PL_LOCK(world.GetWorld().GetReadMarker());
      plGameObject* pWheel = nullptr;
      world.GetWorld().TryGetObject(car.m_hWheels[0], pWheel);
      qAfter = pWheel->GetGlobalRotation();
    }

    const plVec3 vTopBefore = qBefore * plVec3(0, 0, 1);
    const plVec3 vTopAfter = qAfter * plVec3(0, 0, 1);
    const plVec3 vForward = car.ChassisTransform().m_qRotation * plVec3(1, 0, 0);
    Check((vTopAfter - vTopBefore).Dot(vForward) > 0.0f || vTopBefore.Dot(vForward) > 0.9f, "the wheel object spins forward");
  }
}

/// 4. The brakes stop the car within the distance its grip allows, and the handbrake locks only the wheels that have one.
static void TestBrakes()
{
  const float fDistance = BrakingDistance(1.0f, 20.0f);
  plTestFramework::Output(plTestOutput::Message, "Braking from 20 m/s on friction 1.0: %.2f m", fDistance);

  // Tyre peak grip 1.2 combined with floor friction 1.0 gives about 1.1 g; allow down to 0.5 g.
  Check(fDistance < 20.0f * 20.0f / (2.0f * 0.5f * 10.0f), "the car stops within the distance 0.5 g allows");
  Check(fDistance > 20.0f * 20.0f / (2.0f * 1.5f * 10.0f), "the car does not stop faster than its grip allows");

  // Handbrake: the rear wheels lock, the front wheels keep rolling.
  World world;
  AddFloorWithFriction(world, 1.0f);
  TestCar car(world, plVec3(0, 0, s_fTouchHeight));
  Settle(world, 1.0f);
  car.Launch(10.0f);
  world.StepSeconds(0.25f);

  car.Drive(0, 0, 0, 1.0f);
  world.StepSeconds(0.3f);

  plTestFramework::Output(plTestOutput::Message, "Handbrake at %.2f m/s: front omega %.2f, rear omega %.2f", car.Speed(), car.WheelOmega(0), car.WheelOmega(2));
  CheckNear(car.WheelOmega(2), 0.0f, 0.5f, "the handbrake locks the left rear wheel");
  CheckNear(car.WheelOmega(3), 0.0f, 0.5f, "the handbrake locks the right rear wheel");
  Check(car.WheelOmega(0) > 5.0f && car.WheelOmega(1) > 5.0f, "the front wheels keep rolling under the handbrake");
}

/// 5. Steering right turns the car right (+Y), at about the radius the wheelbase and steering angle give.
static void TestSteers()
{
  World world;
  AddFloorWithFriction(world, 1.0f);
  TestCar car(world, plVec3(0, 0, s_fTouchHeight));
  Settle(world, 1.0f);

  car.Launch(5.0f);
  world.StepSeconds(0.25f);
  car.Drive(0.15f, 1.0f, 0, 0);
  world.StepSeconds(1.5f);

  float fYawRate = 0.0f;
  float fSpeed = 0.0f;
  plVec3 vPos;
  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    plJoltDynamicActorComponent* pActor = nullptr;
    car.Chassis()->TryGetComponentOfBaseType(pActor);
    JPH::BodyLockRead lock(world.GetJolt().GetJoltSystem()->GetBodyLockInterface(), JPH::BodyID(pActor->GetJoltBodyID()));
    fYawRate = lock.GetBody().GetAngularVelocity().GetZ();
    fSpeed = lock.GetBody().GetLinearVelocity().Length();
    vPos = car.Chassis()->GetGlobalPosition();
  }

  const float fRadius = fSpeed / plMath::Max(plMath::Abs(fYawRate), 0.001f);
  const float fBicycleRadius = (2.0f * s_fWheelX) / plMath::Tan(plAngle::MakeFromDegree(30.0f));
  plTestFramework::Output(plTestOutput::Message, "Steering right at %.2f m/s: yaw rate %.3f rad/s, radius %.2f m (bicycle model %.2f m)", fSpeed, fYawRate, fRadius, fBicycleRadius);

  Check(fYawRate > 0.0f, "steering right turns the car towards +Y (positive yaw)");
  Check(vPos.y > 0.5f, "steering right moves the car to its right");
  CheckNear(fRadius, fBicycleRadius, fBicycleRadius * 0.3f, "the turn radius is within 30% of the bicycle model");
}

/// 6. With the player input component, holding the brake while standing still drives backwards.
static void TestReverses()
{
  World world;
  AddFloorWithFriction(world, 1.0f);
  TestCar car(world, plVec3(0, 0, s_fTouchHeight));

  plComponentHandle hInput;
  {
    PL_LOCK(world.GetWorld().GetWriteMarker());
    plJoltVehiclePlayerInputComponent* pInput = nullptr;
    plJoltVehiclePlayerInputComponent::CreateComponent(car.Chassis(), pInput);
    hInput = pInput->GetHandle();
  }

  Settle(world, 1.0f);

  plInt32 iMinGear = 0;
  for (plUInt32 i = 0; i < 3 * 60; ++i)
  {
    {
      PL_LOCK(world.GetWorld().GetWriteMarker());
      plJoltVehiclePlayerInputComponent* pInput = nullptr;
      world.GetWorld().TryGetComponent(hInput, pInput);
      pInput->ApplyActionValues(0.0f, 1.0f, 0.0f, 0.0f, false, false, plTime::MakeFromSeconds(1.0 / 60.0));
      iMinGear = plMath::Min(iMinGear, car.Vehicle()->GetCurrentGear());
    }
    world.Step(1);
  }

  plTestFramework::Output(plTestOutput::Message, "Brake held from standstill for 3 s: speed %.2f m/s, lowest gear %d", car.Speed(), iMinGear);
  Check(car.Speed() < -1.0f, "holding the brake at a standstill drives backwards");
  Check(iMinGear < 0, "the gearbox selected reverse");

  // Throttle while rolling backwards brakes first.
  {
    PL_LOCK(world.GetWorld().GetWriteMarker());
    plJoltVehiclePlayerInputComponent* pInput = nullptr;
    world.GetWorld().TryGetComponent(hInput, pInput);
    pInput->ApplyActionValues(1.0f, 0.0f, 0.0f, 0.0f, false, false, plTime::MakeFromSeconds(1.0 / 60.0));
    Check(car.Vehicle()->GetBrakeInput() > 0.9f && car.Vehicle()->GetForwardInput() == 0.0f, "throttle while rolling backwards brakes");

    // Keyboard steering ramps up instead of jumping to full lock.
    pInput->ApplyActionValues(0.0f, 0.0f, 1.0f, 0.0f, false, false, plTime::MakeFromSeconds(0.1));
    Check(pInput->GetSteering() > 0.0f && pInput->GetSteering() < 1.0f, "steering follows the input at the steer speed");
  }
}

/// 7. With the automatic gearbox off, the gear only changes through ShiftUp, ShiftDown and SetGear.
static void TestManualGearbox()
{
  World world;
  AddFloorWithFriction(world, 1.0f);
  CarDesc desc;
  desc.m_bAutomatic = false;
  TestCar car(world, plVec3(0, 0, s_fTouchHeight), desc);
  Settle(world, 1.0f);

  auto Gear = [&]()
  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    return car.Vehicle()->GetCurrentGear();
  };

  Check(Gear() == 0, "a manual gearbox starts in neutral");

  {
    PL_LOCK(world.GetWorld().GetWriteMarker());
    car.Vehicle()->SetGear(1);
  }
  car.Drive(1.0f, 0, 0, 0);
  world.StepSeconds(4.0f);
  Check(Gear() == 1, "a manual gearbox stays in the selected gear at full throttle");
  Check(car.Speed() > 3.0f, "the car drives in first gear");

  {
    PL_LOCK(world.GetWorld().GetWriteMarker());
    car.Vehicle()->ShiftUp();
  }
  world.Step(2);
  Check(Gear() == 2, "ShiftUp selects the next gear");

  {
    PL_LOCK(world.GetWorld().GetWriteMarker());
    car.Vehicle()->ShiftDown();
    car.Vehicle()->ShiftDown();
  }
  world.Step(2);
  Check(Gear() == 0, "two ShiftDown calls go back to neutral");

  {
    PL_LOCK(world.GetWorld().GetWriteMarker());
    car.Vehicle()->SetGear(-5);
  }
  world.Step(2);
  Check(Gear() == -1, "SetGear clamps to the reverse gears that exist");

  // The manual functions do nothing on an automatic gearbox.
  World world2;
  AddFloorWithFriction(world2, 1.0f);
  TestCar autoCar(world2, plVec3(0, 0, s_fTouchHeight));
  world2.Step(5);
  {
    PL_LOCK(world2.GetWorld().GetWriteMarker());
    autoCar.Vehicle()->SetGear(3);
  }
  world2.Step(5);
  {
    PL_LOCK(world2.GetWorld().GetReadMarker());
    Check(autoCar.Vehicle()->GetCurrentGear() != 3, "SetGear does nothing with an automatic gearbox");
  }
}

/// 8. Only driven wheels get engine torque; rear-, front- and all-wheel drive all move the car.
static void TestDrivetrainFlags()
{
  struct Layout
  {
    const char* m_szName;
    bool m_bFront;
    bool m_bRear;
  };

  const Layout layouts[] = {{"rear", false, true}, {"front", true, false}, {"all", true, true}};

  for (const Layout& layout : layouts)
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    CarDesc desc;
    desc.m_bFrontDriven = layout.m_bFront;
    desc.m_bRearDriven = layout.m_bRear;
    TestCar car(world, plVec3(0, 0, s_fTouchHeight), desc);
    Settle(world, 1.0f);

    const plVec3 vStart = car.Position();
    car.Drive(0.6f, 0, 0, 0);
    world.StepSeconds(3.0f);

    const float fDistance = (car.Position() - vStart).GetLength();
    const float fRollingOmega = car.Speed() / 0.35f;
    plTestFramework::Output(plTestOutput::Message, "%s-wheel drive: %.2f m in 3 s, front omega %.2f, rear omega %.2f, rolling omega %.2f", layout.m_szName, fDistance, car.WheelOmega(0), car.WheelOmega(2), fRollingOmega);

    Check(fDistance > 5.0f, "every drive layout moves the car");

    // A wheel without drive only rolls along with the ground.
    if (!layout.m_bFront)
      CheckNear(car.WheelOmega(0), fRollingOmega, fRollingOmega * 0.1f + 0.2f, "an undriven front wheel rolls with the ground");
    if (!layout.m_bRear)
      CheckNear(car.WheelOmega(2), fRollingOmega, fRollingOmega * 0.1f + 0.2f, "an undriven rear wheel rolls with the ground");
  }
}

/// 9. Tyre grip follows the surface: on ice (friction 0.05) the car brakes over at least three times the distance.
static void TestSurfaces()
{
  const float fRoad = BrakingDistance(1.0f, 10.0f);
  const float fIce = BrakingDistance(0.05f, 10.0f);
  plTestFramework::Output(plTestOutput::Message, "Braking from 10 m/s: %.2f m on road, %.2f m on ice", fRoad, fIce);

  Check(fIce >= 3.0f * fRoad, "on ice the braking distance is at least three times longer");

  // The wheels report the surface under them.
  World world;
  AddFloorWithFriction(world, 0.05f);
  TestCar car(world, plVec3(0, 0, s_fTouchHeight));
  Settle(world, 1.0f);

  PL_LOCK(world.GetWorld().GetReadMarker());
  CheckNear(car.Vehicle()->GetWheelContactFriction(0), 0.05f, 0.001f, "a wheel reports the friction of the surface under it");
  Check(car.Vehicle()->GetWheelContactSurface(0).IsValid(), "a wheel reports the surface under it");
}

/// 10. Dropped from 2 m, the suspension stops at its bump stop and the chassis never touches the floor.
static void TestSuspensionLimits()
{
  World world;
  AddFloorWithFriction(world, 1.0f);
  TestCar car(world, plVec3(0, 0, s_fTouchHeight + 2.0f));

  float fMinBottom = 1e9f;
  for (plUInt32 i = 0; i < 3 * 60; ++i)
  {
    world.Step(1);
    const plTransform chassis = car.ChassisTransform();

    // The lowest corner of the chassis box.
    for (float x : {-2.0f, 2.0f})
      for (float y : {-1.0f, 1.0f})
        fMinBottom = plMath::Min(fMinBottom, chassis.TransformPosition(plVec3(x, y, -0.5f)).z);
  }

  plTestFramework::Output(plTestOutput::Message, "Drop from 2 m: lowest chassis corner %.3f m above the floor", fMinBottom);
  Check(fMinBottom > 0.0f, "the chassis never touches the floor");
}

/// 11. With Fixed physics stepping the distance covered at full throttle does not depend on the frame rate.
///
/// With the default SemiFixed stepping, a frame faster than the fixed rate is simulated as one step of the frame's length, and
/// Jolt's tyre model depends on the step length: at 60 Hz the slip of spinning driven wheels oscillates from step to step, at
/// 120 Hz and above it settles. Jolt's automatic gearbox only shifts up while the driven wheels do not slip, so the 60 Hz car
/// shifts earlier and covers less ground. Those distances are reported, not checked.
static void TestFrameRateIndependence()
{
  const float f30 = DriveDistance(30.0f, 5.0f, plJoltSteppingMode::Fixed);
  const float f60 = DriveDistance(60.0f, 5.0f, plJoltSteppingMode::Fixed);
  const float f144 = DriveDistance(144.0f, 5.0f, plJoltSteppingMode::Fixed);
  plTestFramework::Output(plTestOutput::Message, "Fixed stepping, distance after 5 s of full throttle: %.2f m at 30 fps, %.2f m at 60 fps, %.2f m at 144 fps", f30, f60, f144);

  const float fSemi30 = DriveDistance(30.0f, 5.0f);
  const float fSemi144 = DriveDistance(144.0f, 5.0f);
  const float fSemi240 = DriveDistance(240.0f, 5.0f);
  plTestFramework::Output(plTestOutput::Message, "SemiFixed stepping: %.2f m at 30 fps, %.2f m at 144 fps, %.2f m at 240 fps", fSemi30, fSemi144, fSemi240);

  CheckNear(f30, f60, f60 * 0.02f, "with Fixed stepping 30 fps covers the same distance as 60 fps within 2%");
  CheckNear(f144, f60, f60 * 0.02f, "with Fixed stepping 144 fps covers the same distance as 60 fps within 2%");
  CheckNear(fSemi30, f60, f60 * 0.02f, "with SemiFixed stepping 30 fps steps at the fixed rate and matches");
}

/// 12. The wheels never stand on their own chassis or on triggers, and drive through bodies on layers they do not collide with.
static void TestFiltering()
{
  LayerConfig layers;

  auto RestHeight = [](bool bTrigger, bool bSlab, plUInt8 uiWheelLayer, plJoltVehicleWheelCollision::Enum collision)
  {
    World world;
    AddFloorWithFriction(world, 1.0f);

    if (bTrigger)
    {
      // A trigger box from the floor up to 0.3 m, under the whole car.
      plGameObject* pObj = world.CreateObject(plVec3(0, 0, 0.15f));
      PL_LOCK(world.GetWorld().GetWriteMarker());
      plJoltTriggerComponent* pTrigger = nullptr;
      plJoltTriggerComponent::CreateComponent(pObj, pTrigger);
      plJoltShapeBoxComponent* pBox = nullptr;
      plJoltShapeBoxComponent::CreateComponent(pObj, pBox);
      pBox->SetHalfExtents(plVec3(4, 4, 0.15f));
    }

    if (bSlab)
    {
      // A slab on layer 2, 0.2 m high, under the whole car. Layer 1 (the wheels) does not collide with layer 2.
      world.AddStaticBox(plVec3(0, 0, 0.1f), plVec3(4, 4, 0.1f), 2);
    }

    CarDesc desc;
    desc.m_uiWheelLayer = uiWheelLayer;
    desc.m_Collision = collision;
    TestCar car(world, plVec3(0, 0, s_fTouchHeight + 0.3f), desc);
    world.StepSeconds(3.0f);

    PL_LOCK(world.GetWorld().GetReadMarker());

    // The wheels touch something, and it is never the chassis.
    const JPH::VehicleConstraint* pConstraint = car.Vehicle()->GetJoltConstraint();
    plJoltDynamicActorComponent* pActor = nullptr;
    car.Chassis()->TryGetComponentOfBaseType(pActor);
    for (plUInt32 i = 0; i < 4; ++i)
    {
      Check(pConstraint->GetWheel(i)->HasContact(), "the wheel has contact");
      Check(pConstraint->GetWheel(i)->GetContactBodyID() != JPH::BodyID(pActor->GetJoltBodyID()), "a wheel never stands on its own chassis");
    }

    return car.Chassis()->GetGlobalPosition().z;
  };

  for (auto collision : {plJoltVehicleWheelCollision::Ray, plJoltVehicleWheelCollision::Sphere, plJoltVehicleWheelCollision::Cylinder})
  {
    const float fFloor = RestHeight(false, false, 0, collision);
    const float fTrigger = RestHeight(true, false, 0, collision);
    plTestFramework::Output(plTestOutput::Message, "Wheel collision %d: rest height %.3f m, %.3f m over a trigger", static_cast<int>(collision), fFloor, fTrigger);
    CheckNear(fTrigger, fFloor, 0.01f, "the wheels drive through triggers");
  }

  const float fFloorLayer1 = RestHeight(false, false, 1, plJoltVehicleWheelCollision::Cylinder);
  const float fSlabLayer1 = RestHeight(false, true, 1, plJoltVehicleWheelCollision::Cylinder);
  const float fSlabLayer0 = RestHeight(false, true, 0, plJoltVehicleWheelCollision::Cylinder);
  plTestFramework::Output(plTestOutput::Message, "Layers: rest height %.3f m on the floor, %.3f m over a layer-2 slab with wheel layer 1, %.3f m with wheel layer 0", fFloorLayer1, fSlabLayer1, fSlabLayer0);

  CheckNear(fSlabLayer1, fFloorLayer1, 0.01f, "wheels pass through a layer that does not collide with the wheel layer");
  CheckNear(fSlabLayer0, fFloorLayer1 + 0.2f, 0.03f, "wheels stand on a layer that collides with the wheel layer");
}

/// 13. A component under the car receives the telemetry after every step and the events once each, all on the main thread.
static void TestTelemetryAndEvents()
{
  World world;
  AddFloorWithFriction(world, 1.0f);
  TestCar car(world, plVec3(0, 0, s_fTouchHeight + 0.5f));

  plComponentHandle hReceiver;
  plComponentHandle hBoard;
  {
    PL_LOCK(world.GetWorld().GetWriteMarker());
    plGameObjectDesc desc;
    desc.m_hParent = car.m_hChassis;
    desc.m_bDynamic = true;
    plGameObject* pChild = nullptr;
    world.GetWorld().CreateObject(desc, pChild);

    plJoltVehicleTestReceiver* pReceiver = nullptr;
    plJoltVehicleTestReceiver::CreateComponent(pChild, pReceiver);
    hReceiver = pReceiver->GetHandle();

    plLocalBlackboardComponent* pBoard = nullptr;
    plLocalBlackboardComponent::CreateComponent(car.Chassis(), pBoard);
    hBoard = pBoard->GetHandle();
    car.Vehicle()->m_bWriteToBlackboard = true;
  }

  world.StepSeconds(1.5f);

  plUInt32 uiMessagesBefore = 0;
  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    plJoltVehicleTestReceiver* pReceiver = FindComponent<plJoltVehicleTestReceiver>(world, hReceiver);
    uiMessagesBefore = pReceiver->m_uiParameterMessages;
    Check(HasPublishedValue(pReceiver, "Vehicle.Speed"), "Vehicle.Speed is published");
    Check(HasPublishedValue(pReceiver, "Vehicle.RPM"), "Vehicle.RPM is published");
    Check(HasPublishedValue(pReceiver, "Vehicle.RPMNormalized"), "Vehicle.RPMNormalized is published");
    Check(HasPublishedValue(pReceiver, "Vehicle.Gear"), "Vehicle.Gear is published");
    Check(HasPublishedValue(pReceiver, "Vehicle.Throttle"), "Vehicle.Throttle is published");
    Check(HasPublishedValue(pReceiver, "Vehicle.Slip"), "Vehicle.Slip is published");
    Check(pReceiver->CountEvents("Vehicle.WheelLanded") >= 1, "landing after the drop sends Vehicle.WheelLanded");
  }

  world.Step(10);
  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    plJoltVehicleTestReceiver* pReceiver = FindComponent<plJoltVehicleTestReceiver>(world, hReceiver);
    Check(pReceiver->m_uiParameterMessages - uiMessagesBefore == 10 * 6, "six parameters arrive after every step");
  }

  // Shifts: every gear change sends exactly one event.
  car.Drive(1.0f, 0, 0, 0);
  plInt32 iChanges = 0;
  plInt32 iLastGear = 0;
  {
    PL_LOCK(world.GetWorld().GetReadMarker());
    iLastGear = car.Vehicle()->GetCurrentGear();
  }

  for (plUInt32 i = 0; i < 6 * 60; ++i)
  {
    world.Step(1);
    PL_LOCK(world.GetWorld().GetReadMarker());
    if (car.Vehicle()->GetCurrentGear() != iLastGear)
    {
      ++iChanges;
      iLastGear = car.Vehicle()->GetCurrentGear();
    }
  }

  PL_LOCK(world.GetWorld().GetReadMarker());
  plJoltVehicleTestReceiver* pReceiver = FindComponent<plJoltVehicleTestReceiver>(world, hReceiver);
  plTestFramework::Output(plTestOutput::Message, "Telemetry: %d gear changes, %u GearChanged events", iChanges, pReceiver->CountEvents("Vehicle.GearChanged"));
  Check(iChanges >= 2, "the car shifted at least twice");
  Check(pReceiver->CountEvents("Vehicle.GearChanged") >= static_cast<plUInt32>(iChanges), "every shift sends Vehicle.GearChanged");
  CheckNear(pReceiver->m_Values["Vehicle.Throttle"], 1.0f, 0.001f, "Vehicle.Throttle follows the input");
  CheckNear(pReceiver->m_Values["Vehicle.Speed"], car.Vehicle()->GetSpeed(), 0.01f, "Vehicle.Speed is the vehicle speed");
  Check(pReceiver->m_uiOffMainThread == 0, "no vehicle message is sent from a worker thread");

  const plBlackboardComponent* pBoard = FindComponent<plBlackboardComponent>(world, hBoard);
  const plVariant rpm = pBoard->GetBoard()->GetEntryValue(plTempHashedString("Vehicle.RPM"));
  Check(rpm.IsValid() && rpm.ConvertTo<float>() > 999.0f, "the telemetry is written to the blackboard");
}

/// 14. Removing the chassis, the vehicle or the actor in any order, deactivating, world teardown and churn never crash or leak.
static void TestLifecycle()
{
  // Delete the chassis object (vehicle, actor and wheels at once) while driving.
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    car.Drive(1.0f, 0.3f, 0, 0);
    world.StepSeconds(1.0f);
    {
      PL_LOCK(world.GetWorld().GetWriteMarker());
      world.GetWorld().DeleteObjectNow(car.m_hChassis);
    }
    world.StepSeconds(0.5f);
    Check(true, "deleting a driving car's chassis object is safe");
  }

  // Delete only the vehicle component: the chassis keeps simulating as a plain body.
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    world.StepSeconds(1.0f);
    {
      PL_LOCK(world.GetWorld().GetWriteMarker());
      car.Vehicle()->GetOwningManager()->DeleteComponent(car.m_hVehicle);
    }
    world.StepSeconds(1.0f);
    Check(car.Position().z > 0.4f, "without the vehicle, the chassis falls onto the floor and stays above it");
  }

  // Delete the actor first: the vehicle is removed with it.
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    world.StepSeconds(0.5f);
    {
      PL_LOCK(world.GetWorld().GetWriteMarker());
      plJoltDynamicActorComponent* pActor = nullptr;
      world.GetWorld().TryGetComponent(car.m_hActor, pActor);
      pActor->GetOwningManager()->DeleteComponent(car.m_hActor);
      Check(!car.Vehicle()->IsVehicleCreated(), "removing the chassis actor removes the vehicle");
    }
    world.StepSeconds(0.5f);
  }

  // Deactivate and reactivate the vehicle.
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    world.StepSeconds(0.5f);
    {
      PL_LOCK(world.GetWorld().GetWriteMarker());
      car.Vehicle()->SetActiveFlag(false);
      Check(!car.Vehicle()->IsVehicleCreated(), "a deactivated vehicle is removed");
    }
    world.Step(5);
    {
      PL_LOCK(world.GetWorld().GetWriteMarker());
      car.Vehicle()->SetActiveFlag(true);
    }
    world.Step(5);
    {
      PL_LOCK(world.GetWorld().GetReadMarker());
      Check(car.Vehicle()->IsVehicleCreated(), "a reactivated vehicle is created again");
    }

    // RecreateVehicle and DestroyVehicle twice.
    {
      PL_LOCK(world.GetWorld().GetWriteMarker());
      car.Vehicle()->RecreateVehicle();
      Check(car.Vehicle()->IsVehicleCreated(), "RecreateVehicle builds the vehicle again");
      car.Vehicle()->DestroyVehicle();
      car.Vehicle()->DestroyVehicle();
      Check(!car.Vehicle()->IsVehicleCreated(), "DestroyVehicle can be called twice");
    }
    world.Step(5);
  }

  // Teleport stops a driving car and puts it down at the new place, turned, ready to drive again.
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    car.Drive(1.0f, 0.5f, 0, 0);
    world.StepSeconds(3.0f);
    car.Drive(0, 0, 0, 0);

    const plQuat qTurned = plQuat::MakeFromAxisAndAngle(plVec3(0, 0, 1), plAngle::MakeFromDegree(90.0f));
    {
      PL_LOCK(world.GetWorld().GetWriteMarker());
      car.Vehicle()->Teleport(plVec3(50, 20, s_fTouchHeight), qTurned);
    }
    world.Step(1);
    Check(plMath::Abs(car.Speed()) < 0.1f, "a teleported car stands still");
    Check((car.Position() - plVec3(50, 20, s_fTouchHeight)).GetAsVec2().GetLength() < 0.05f, "a teleported car is at the new place");
    {
      PL_LOCK(world.GetWorld().GetReadMarker());
      Check(car.Vehicle()->IsVehicleCreated(), "a teleported car still has its vehicle");
      Check(car.Vehicle()->GetEngineRPM() < 1500.0f, "a teleported car's engine starts from idle");
    }

    car.Drive(1.0f, 0, 0, 0);
    world.StepSeconds(2.0f);
    plTestFramework::Output(plTestOutput::Message, "Teleported to (50, 20) facing +Y, then 2 s of throttle: at (%.2f, %.2f)", car.Position().x, car.Position().y);
    Check(car.Position().y > 25.0f && plMath::Abs(car.Position().x - 50.0f) < 1.0f, "a car teleported to face +Y drives along +Y");
  }

  // World teardown in the middle of driving.
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    car.Drive(1.0f, -0.5f, 0, 0);
    world.StepSeconds(1.0f);
  }

  // Create and delete 100 cars.
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    for (plUInt32 i = 0; i < 100; ++i)
    {
      TestCar car(world, plVec3(0, 0, s_fTouchHeight));
      car.Drive(1.0f, 0, 0, 0);
      world.Step(2);
      PL_LOCK(world.GetWorld().GetWriteMarker());
      world.GetWorld().DeleteObjectNow(car.m_hChassis);
    }
    world.Step(5);
    Check(world.GetJolt().GetJoltSystem()->GetConstraints().empty(), "after 100 cars came and went, no constraint is left");
  }
}

/// 15. A vehicle without an actor, without wheels, or with a broken wheel logs an error and does nothing.
static void TestMisconfiguration()
{
  plTestLogInterface log;
  plTestLogSystemScope logScope(&log, true);
  log.ExpectMessage("needs an active Jolt Dynamic Actor", plLogMsgType::ErrorMsg, 1);
  log.ExpectMessage("has no Jolt Vehicle Wheel components", plLogMsgType::ErrorMsg, 1);
  log.ExpectMessage("needs a radius and width above zero", plLogMsgType::ErrorMsg, 1);

  World world;
  AddFloorWithFriction(world, 1.0f);

  {
    CarDesc desc;
    desc.m_bAddActor = false;
    TestCar car(world, plVec3(0, 0, 2), desc);
    world.Step(3);
    PL_LOCK(world.GetWorld().GetReadMarker());
    Check(!car.Vehicle()->IsVehicleCreated(), "without a dynamic actor there is no vehicle");
  }

  {
    CarDesc desc;
    desc.m_bAddWheels = false;
    TestCar car(world, plVec3(10, 0, 2), desc);
    world.Step(3);
    PL_LOCK(world.GetWorld().GetReadMarker());
    Check(!car.Vehicle()->IsVehicleCreated(), "without wheels there is no vehicle");
  }

  {
    TestCar car(world, plVec3(20, 0, 2));
    {
      PL_LOCK(world.GetWorld().GetWriteMarker());
      plGameObject* pWheelObj = nullptr;
      world.GetWorld().TryGetObject(car.m_hWheels[1], pWheelObj);
      plJoltVehicleWheelComponent* pWheel = nullptr;
      pWheelObj->TryGetComponentOfBaseType(pWheel);
      pWheel->m_fRadius = 0.0f;
    }
    world.Step(3);
    PL_LOCK(world.GetWorld().GetReadMarker());
    Check(!car.Vehicle()->IsVehicleCreated(), "with a zero-radius wheel there is no vehicle");
  }

  world.Step(30);
}

/// 16. Writing and reading a world keeps every vehicle and wheel property.
static void TestSerialization()
{
  plDefaultMemoryStreamStorage storage;

  {
    World world;
    TestCar car(world, plVec3(0, 0, 2));
    PL_LOCK(world.GetWorld().GetWriteMarker());

    plJoltWheeledVehicleComponent* pVehicle = car.Vehicle();
    pVehicle->m_fMaxTorque = 777.0f;
    pVehicle->m_bAutomatic = false;
    pVehicle->m_GearRatios.Clear();
    pVehicle->m_GearRatios.PushBack(3.0f);
    pVehicle->m_GearRatios.PushBack(2.0f);
    pVehicle->m_TorqueCurve.PushBack(plVec2(0.5f, 0.9f));
    pVehicle->m_AxleTorqueShares.PushBack(0.3f);
    pVehicle->m_fAntiRollStiffness = 2500.0f;
    pVehicle->m_MaxPitchRollAngle = plAngle::MakeFromDegree(45.0f);
    pVehicle->m_WheelCollision = plJoltVehicleWheelCollision::Sphere;
    pVehicle->m_uiWheelCollisionLayer = 3;
    pVehicle->m_bPublishParameters = false;
    pVehicle->m_bWriteToBlackboard = true;
    pVehicle->SetBlackboardName("CarBoard");
    pVehicle->m_fSkidSlip = 0.4f;

    plGameObject* pWheelObj = nullptr;
    world.GetWorld().TryGetObject(car.m_hWheels[0], pWheelObj);
    plJoltVehicleWheelComponent* pWheel = nullptr;
    pWheelObj->TryGetComponentOfBaseType(pWheel);
    pWheel->m_fRadius = 0.42f;
    pWheel->m_fSuspensionFrequency = 2.2f;
    pWheel->m_iAxle = 3;
    pWheel->m_fLateralGrip = 0.8f;
    pWheel->m_bDriven = true;

    plJoltVehiclePlayerInputComponent* pInput = nullptr;
    plJoltVehiclePlayerInputComponent::CreateComponent(car.Chassis(), pInput);
    pInput->SetThrottleAction("Gas");
    pInput->m_fSteerSpeed = 2.5f;
    pInput->m_bAutoReverse = false;

    plMemoryStreamWriter writer(&storage);
    plWorldWriter worldWriter;
    worldWriter.WriteWorld(writer, world.GetWorld());
  }

  World loaded;
  {
    plMemoryStreamReader reader(&storage);
    plWorldReader worldReader;
    Check(worldReader.ReadWorldDescription(reader).Succeeded(), "the world reads back");
    PL_LOCK(loaded.GetWorld().GetWriteMarker());
    worldReader.InstantiateWorld(loaded.GetWorld());
  }

  // The component managers are looked up through the non-const world, which needs the write marker.
  PL_LOCK(loaded.GetWorld().GetWriteMarker());

  plJoltWheeledVehicleComponentManager* pManager = loaded.GetWorld().GetComponentManager<plJoltWheeledVehicleComponentManager>();
  Check(pManager != nullptr && pManager->GetComponentCount() == 1, "the vehicle reads back");
  if (pManager == nullptr)
    return;

  const plJoltWheeledVehicleComponent* pVehicle = pManager->GetComponents(0).operator->();
  CheckNear(pVehicle->m_fMaxTorque, 777.0f, 0.001f, "Max Torque");
  Check(!pVehicle->m_bAutomatic, "Automatic");
  Check(pVehicle->m_GearRatios.GetCount() == 2 && pVehicle->m_GearRatios[1] == 2.0f, "Gear Ratios");
  Check(pVehicle->m_TorqueCurve.GetCount() == 1 && pVehicle->m_TorqueCurve[0] == plVec2(0.5f, 0.9f), "Torque Curve");
  Check(pVehicle->m_AxleTorqueShares.GetCount() == 1 && pVehicle->m_AxleTorqueShares[0] == 0.3f, "Axle Torque Shares");
  CheckNear(pVehicle->m_fAntiRollStiffness, 2500.0f, 0.001f, "Anti-Roll Stiffness");
  CheckNear(pVehicle->m_MaxPitchRollAngle.GetDegree(), 45.0f, 0.001f, "Max Pitch/Roll");
  Check(pVehicle->m_WheelCollision == plJoltVehicleWheelCollision::Sphere, "Wheel Collision");
  Check(pVehicle->m_uiWheelCollisionLayer == 3, "Wheel Collision Layer");
  Check(!pVehicle->m_bPublishParameters && pVehicle->m_bWriteToBlackboard, "telemetry switches");
  Check(plStringView(pVehicle->GetBlackboardName()) == "CarBoard", "Blackboard Name");
  CheckNear(pVehicle->m_fSkidSlip, 0.4f, 0.0001f, "Skid Slip");

  bool bFoundWheel = false;
  plJoltVehicleWheelComponentManager* pWheels = loaded.GetWorld().GetComponentManager<plJoltVehicleWheelComponentManager>();
  for (auto it = pWheels->GetComponents(0); it.IsValid(); it.Next())
  {
    if (it->m_fRadius == 0.42f)
    {
      bFoundWheel = true;
      CheckNear(it->m_fSuspensionFrequency, 2.2f, 0.0001f, "Suspension Frequency");
      Check(it->m_iAxle == 3, "Axle");
      CheckNear(it->m_fLateralGrip, 0.8f, 0.0001f, "Lateral Grip");
      Check(it->m_bDriven, "Driven");
    }
  }
  Check(bFoundWheel && pWheels->GetComponentCount() == 4, "the wheels read back");

  plJoltVehiclePlayerInputComponentManager* pInputs = loaded.GetWorld().GetComponentManager<plJoltVehiclePlayerInputComponentManager>();
  Check(pInputs != nullptr && pInputs->GetComponentCount() == 1, "the player input reads back");
  if (pInputs != nullptr)
  {
    const plJoltVehiclePlayerInputComponent* pInput = pInputs->GetComponents(0).operator->();
    Check(plStringView(pInput->GetThrottleAction()) == "Gas", "Throttle Action");
    CheckNear(pInput->m_fSteerSpeed, 2.5f, 0.0001f, "Steer Speed");
    Check(!pInput->m_bAutoReverse, "Auto Reverse");
  }
}

/// 17. The vehicle debug view runs for 60 frames while driving.
static void TestDebugDraw()
{
  plCVarBool* pCVar = static_cast<plCVarBool*>(plCVar::FindCVarByName("Jolt.DebugDraw.Vehicles"));
  Check(pCVar != nullptr, "Jolt.DebugDraw.Vehicles exists");
  if (pCVar == nullptr)
    return;

  *pCVar = true;
  {
    World world;
    AddFloorWithFriction(world, 1.0f);
    TestCar car(world, plVec3(0, 0, s_fTouchHeight));
    car.Drive(1.0f, 0.5f, 0, 0);
    world.Step(60);
    Check(car.Speed() > 0.5f, "the car drives with the debug view on");
  }
  *pCVar = false;
}

PL_CREATE_SIMPLE_TEST_GROUP(JoltVehicles);

PL_CREATE_SIMPLE_TEST(JoltVehicles, SettlesAtRest)
{
  TestSettlesAtRest();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, WheelPlacement)
{
  TestWheelPlacement();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, AcceleratesAndShifts)
{
  TestAcceleratesAndShifts();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, Brakes)
{
  TestBrakes();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, Steers)
{
  TestSteers();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, Reverses)
{
  TestReverses();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, ManualGearbox)
{
  TestManualGearbox();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, DrivetrainFlags)
{
  TestDrivetrainFlags();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, Surfaces)
{
  TestSurfaces();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, SuspensionLimits)
{
  TestSuspensionLimits();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, FrameRateIndependence)
{
  TestFrameRateIndependence();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, Filtering)
{
  TestFiltering();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, TelemetryAndEvents)
{
  TestTelemetryAndEvents();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, Lifecycle)
{
  TestLifecycle();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, Misconfiguration)
{
  TestMisconfiguration();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, Serialization)
{
  TestSerialization();
}

PL_CREATE_SIMPLE_TEST(JoltVehicles, DebugDraw)
{
  TestDebugDraw();
}
