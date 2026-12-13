#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/Messages/CommonMessages.h>
#include <Core/Utils/Blackboard.h>
#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <Foundation/Configuration/CVar.h>
#include <GameEngine/Gameplay/BlackboardComponent.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <JoltPlugin/Actors/JoltDynamicActorComponent.h>
#include <JoltPlugin/Resources/JoltMaterial.h>
#include <JoltPlugin/System/JoltCollisionFiltering.h>
#include <JoltPlugin/System/JoltCore.h>
#include <JoltPlugin/System/JoltDebugRenderer.h>
#include <JoltPlugin/System/JoltWorldModule.h>
#include <JoltPlugin/Utilities/JoltConversionUtils.h>
#include <JoltPlugin/Vehicles/JoltVehicleComponent.h>
#include <JoltPlugin/Vehicles/JoltVehicleWheelComponent.h>
#include <RendererCore/Debug/DebugRenderer.h>

plCVarBool cvar_JoltDebugDrawVehicles("Jolt.DebugDraw.Vehicles", false, plCVarFlags::None, "Draws the wheels, suspension and contacts of Jolt vehicles and their telemetry.");
plCVarFloat cvar_JoltVehiclesDebugThrottle("Jolt.Vehicles.DebugThrottle", 0.0f, plCVarFlags::None, "When not 0, drives every vehicle at this throttle (-1 to 1) instead of its own input. For testing scenes without input.");
plCVarFloat cvar_JoltVehiclesDebugSteer("Jolt.Vehicles.DebugSteer", 0.0f, plCVarFlags::None, "Steering (-1 left to 1 right) for every vehicle while Jolt.Vehicles.DebugThrottle is not 0.");

// clang-format off
PL_IMPLEMENT_MESSAGE_TYPE(plMsgVehicleDriverInput);
PL_BEGIN_DYNAMIC_REFLECTED_TYPE(plMsgVehicleDriverInput, 1, plRTTIDefaultAllocator<plMsgVehicleDriverInput>)
{
  PL_BEGIN_PROPERTIES
  {
    PL_MEMBER_PROPERTY("Forward", m_fForward),
    PL_MEMBER_PROPERTY("Right", m_fRight),
    PL_MEMBER_PROPERTY("Brake", m_fBrake),
    PL_MEMBER_PROPERTY("Handbrake", m_fHandbrake),
  }
  PL_END_PROPERTIES;
}
PL_END_DYNAMIC_REFLECTED_TYPE;

PL_BEGIN_STATIC_REFLECTED_ENUM(plJoltVehicleWheelCollision, 1)
  PL_ENUM_CONSTANTS(plJoltVehicleWheelCollision::Ray, plJoltVehicleWheelCollision::Sphere, plJoltVehicleWheelCollision::Cylinder)
PL_END_STATIC_REFLECTED_ENUM;

PL_BEGIN_ABSTRACT_COMPONENT_TYPE(plJoltVehicleComponent, 1)
{
  PL_BEGIN_PROPERTIES
  {
    PL_MEMBER_PROPERTY("MaxPitchRoll", m_MaxPitchRollAngle)->AddAttributes(new plDefaultValueAttribute(plAngle::MakeFromDegree(60.0f)), new plClampValueAttribute(plAngle::MakeFromDegree(0.0f), plAngle::MakeFromDegree(180.0f)), new plGroupAttribute("Chassis")),
    PL_ENUM_MEMBER_PROPERTY("WheelCollision", plJoltVehicleWheelCollision, m_WheelCollision),
    PL_MEMBER_PROPERTY("WheelCollisionLayer", m_uiWheelCollisionLayer)->AddAttributes(new plDynamicEnumAttribute("PhysicsCollisionLayer")),
    PL_MEMBER_PROPERTY("PublishParameters", m_bPublishParameters)->AddAttributes(new plDefaultValueAttribute(true), new plGroupAttribute("Telemetry")),
    PL_MEMBER_PROPERTY("WriteToBlackboard", m_bWriteToBlackboard),
    PL_ACCESSOR_PROPERTY("BlackboardName", GetBlackboardName, SetBlackboardName),
    PL_MEMBER_PROPERTY("SkidSlip", m_fSkidSlip)->AddAttributes(new plDefaultValueAttribute(0.3f), new plClampValueAttribute(0.01f, 10.0f)),
  }
  PL_END_PROPERTIES;
  PL_BEGIN_FUNCTIONS
  {
    PL_SCRIPT_FUNCTION_PROPERTY(SetDriverInput, In, "fForward", In, "fRight", In, "fBrake", In, "fHandbrake"),
    PL_SCRIPT_FUNCTION_PROPERTY(GetForwardInput),
    PL_SCRIPT_FUNCTION_PROPERTY(GetRightInput),
    PL_SCRIPT_FUNCTION_PROPERTY(GetBrakeInput),
    PL_SCRIPT_FUNCTION_PROPERTY(GetHandbrakeInput),
    PL_SCRIPT_FUNCTION_PROPERTY(GetSpeed),
    PL_SCRIPT_FUNCTION_PROPERTY(GetWheelCount),
    PL_SCRIPT_FUNCTION_PROPERTY(IsWheelInContact, In, "uiWheel"),
    PL_SCRIPT_FUNCTION_PROPERTY(GetWheelSuspensionCompression, In, "uiWheel"),
    PL_SCRIPT_FUNCTION_PROPERTY(GetWheelSlip, In, "uiWheel"),
    PL_SCRIPT_FUNCTION_PROPERTY(GetWheelAngularVelocity, In, "uiWheel"),
    PL_SCRIPT_FUNCTION_PROPERTY(GetWheelContactFriction, In, "uiWheel"),
    PL_SCRIPT_FUNCTION_PROPERTY(GetMaxSlip),
    PL_SCRIPT_FUNCTION_PROPERTY(IsVehicleCreated),
    PL_SCRIPT_FUNCTION_PROPERTY(RecreateVehicle),
    PL_SCRIPT_FUNCTION_PROPERTY(DestroyVehicle),
    PL_SCRIPT_FUNCTION_PROPERTY(Teleport, In, "vGlobalPosition", In, "qGlobalRotation"),
  }
  PL_END_FUNCTIONS;
  PL_BEGIN_MESSAGEHANDLERS
  {
    PL_MESSAGE_HANDLER(plMsgVehicleDriverInput, OnMsgVehicleDriverInput),
    PL_MESSAGE_HANDLER(plJoltMsgDisconnectConstraints, OnJoltMsgDisconnectConstraints),
  }
  PL_END_MESSAGEHANDLERS;
  PL_BEGIN_ATTRIBUTES
  {
    new plCategoryAttribute("Physics/Jolt/Vehicles"),
    new plDirectionVisualizerAttribute(plBasisAxis::PositiveX, 2.0f, plColor::DeepSkyBlue),
  }
  PL_END_ATTRIBUTES;
}
PL_END_ABSTRACT_COMPONENT_TYPE
// clang-format on

/// The filters of the wheel collision tests. They live as long as the vehicle, because the collision tester keeps pointers to them.
struct plJoltVehicleFilters
{
  /// Ignores the chassis body and every body that shares its object filter ID.
  class BodyFilter final : public JPH::BodyFilter
  {
  public:
    JPH::BodyID m_ChassisBody;
    plUInt32 m_uiChassisFilterID = plInvalidIndex - 1;

    virtual bool ShouldCollide(const JPH::BodyID& inBodyID) const override { return inBodyID != m_ChassisBody; }
    virtual bool ShouldCollideLocked(const JPH::Body& inBody) const override { return inBody.GetCollisionGroup().GetGroupID() != m_uiChassisFilterID; }
  };

  plJoltVehicleFilters(plUInt8 uiLayer)
    : m_BroadPhase(plPhysicsShapeType::Static | plPhysicsShapeType::Dynamic)
    , m_ObjectLayer(uiLayer)
  {
  }

  plJoltBroadPhaseLayerFilter m_BroadPhase;
  plJoltObjectLayerFilter m_ObjectLayer;
  BodyFilter m_Body;
};

namespace
{
  // The engine's chassis frame: +X forward, +Y right, +Z up. Jolt's wheel basis puts "right" at forward x up, which is -Y here.
  const JPH::Vec3 s_vForward(1, 0, 0);
  const JPH::Vec3 s_vUp(0, 0, 1);
  const JPH::Vec3 s_vJoltRight(0, -1, 0);

  constexpr float s_fLandAirTime = 0.2f;
  constexpr float s_fSkidEndFraction = 0.7f;

  void GatherWheels(plGameObject* pObject, plDynamicArray<plJoltVehicleWheelComponent*>& out_wheels)
  {
    for (auto it = pObject->GetChildren(); it.IsValid(); ++it)
    {
      // A vehicle further down (a trailer) owns the wheels under it.
      plJoltVehicleComponent* pOtherVehicle = nullptr;
      if (it->TryGetComponentOfBaseType(pOtherVehicle))
        continue;

      plJoltVehicleWheelComponent* pWheel = nullptr;
      if (it->IsActive() && it->TryGetComponentOfBaseType(pWheel) && pWheel->IsActive())
        out_wheels.PushBack(pWheel);

      GatherWheels(&(*it), out_wheels);
    }
  }
} // namespace

plJoltVehicleComponent::plJoltVehicleComponent() = default;
plJoltVehicleComponent::~plJoltVehicleComponent() = default;

void plJoltVehicleComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();

  s << m_MaxPitchRollAngle;
  s << static_cast<plUInt8>(m_WheelCollision.GetValue());
  s << m_uiWheelCollisionLayer;
  s << m_bPublishParameters;
  s << m_bWriteToBlackboard;
  s << m_sBlackboardName;
  s << m_fSkidSlip;
}

void plJoltVehicleComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);
  inout_stream.GetComponentTypeVersion(GetStaticRTTI());
  auto& s = inout_stream.GetStream();

  plUInt8 uiCollision = 0;
  s >> m_MaxPitchRollAngle;
  s >> uiCollision;
  m_WheelCollision.SetValue(uiCollision);
  s >> m_uiWheelCollisionLayer;
  s >> m_bPublishParameters;
  s >> m_bWriteToBlackboard;
  s >> m_sBlackboardName;
  s >> m_fSkidSlip;
}

void plJoltVehicleComponent::OnSimulationStarted()
{
  SUPER::OnSimulationStarted();

  CreateVehicle();
}

void plJoltVehicleComponent::OnDeactivated()
{
  DestroyVehicle();

  SUPER::OnDeactivated();
}

void plJoltVehicleComponent::SetDriverInput(float fForward, float fRight, float fBrake, float fHandbrake)
{
  m_fForwardInput = plMath::Clamp(fForward, -1.0f, 1.0f);
  m_fRightInput = plMath::Clamp(fRight, -1.0f, 1.0f);
  m_fBrakeInput = plMath::Clamp(fBrake, 0.0f, 1.0f);
  m_fHandbrakeInput = plMath::Clamp(fHandbrake, 0.0f, 1.0f);
}

void plJoltVehicleComponent::OnMsgVehicleDriverInput(plMsgVehicleDriverInput& ref_msg)
{
  SetDriverInput(ref_msg.m_fForward, ref_msg.m_fRight, ref_msg.m_fBrake, ref_msg.m_fHandbrake);
}

bool plJoltVehicleComponent::IsWheelInContact(plUInt32 uiWheel) const
{
  return uiWheel < m_Wheels.GetCount() && m_Wheels[uiWheel].m_bContact;
}

float plJoltVehicleComponent::GetWheelSuspensionCompression(plUInt32 uiWheel) const
{
  return uiWheel < m_Wheels.GetCount() ? m_Wheels[uiWheel].m_fCompression : 0.0f;
}

float plJoltVehicleComponent::GetWheelSlip(plUInt32 uiWheel) const
{
  if (uiWheel >= m_Wheels.GetCount() || !m_Wheels[uiWheel].m_bContact)
    return 0.0f;

  const plJoltVehicleWheelState& wheel = m_Wheels[uiWheel];
  return plMath::Max(plMath::Abs(wheel.m_fLongitudinalSlip), plMath::Abs(plMath::Tan(plAngle::MakeFromRadian(plMath::Clamp(wheel.m_fLateralSlip, -1.5f, 1.5f)))));
}

float plJoltVehicleComponent::GetWheelAngularVelocity(plUInt32 uiWheel) const
{
  return uiWheel < m_Wheels.GetCount() ? m_Wheels[uiWheel].m_fAngularVelocity : 0.0f;
}

float plJoltVehicleComponent::GetWheelContactFriction(plUInt32 uiWheel) const
{
  return uiWheel < m_Wheels.GetCount() && m_Wheels[uiWheel].m_bContact ? m_Wheels[uiWheel].m_fContactFriction : 0.0f;
}

plSurfaceResourceHandle plJoltVehicleComponent::GetWheelContactSurface(plUInt32 uiWheel) const
{
  return uiWheel < m_Wheels.GetCount() ? m_Wheels[uiWheel].m_hContactSurface : plSurfaceResourceHandle();
}

plGameObjectHandle plJoltVehicleComponent::GetWheelObject(plUInt32 uiWheel) const
{
  return uiWheel < m_Wheels.GetCount() ? m_Wheels[uiWheel].m_hObject : plGameObjectHandle();
}

plInt32 plJoltVehicleComponent::GetWheelAxle(plUInt32 uiWheel) const
{
  return uiWheel < m_Wheels.GetCount() ? m_Wheels[uiWheel].m_iAxle : -1;
}

void plJoltVehicleComponent::RecreateVehicle()
{
  DestroyVehicle();

  if (IsActiveAndSimulating())
    CreateVehicle();
}

void plJoltVehicleComponent::Teleport(const plVec3& vGlobalPosition, const plQuat& qGlobalRotation)
{
  // The wheel objects go back to their authored pose before the chassis moves, so the vehicle that is created again reads them right.
  const bool bWasCreated = m_pConstraint != nullptr;
  DestroyVehicle();

  GetOwner()->SetGlobalPosition(vGlobalPosition);
  GetOwner()->SetGlobalRotation(qGlobalRotation);

  plJoltDynamicActorComponent* pActor = FindChassisActor();
  plJoltWorldModule* pModule = GetWorld()->GetModule<plJoltWorldModule>();

  if (pActor != nullptr && pActor->GetJoltBodyID() != plInvalidIndex && pModule != nullptr && pModule->GetJoltSystem() != nullptr)
  {
    JPH::BodyInterface& bodies = pModule->GetJoltSystem()->GetBodyInterface();
    const JPH::BodyID bodyId(pActor->GetJoltBodyID());

    bodies.SetPositionAndRotation(bodyId, plJoltConversionUtils::ToVec3(vGlobalPosition), plJoltConversionUtils::ToQuat(qGlobalRotation).Normalized(), JPH::EActivation::Activate);
    bodies.SetLinearAndAngularVelocity(bodyId, JPH::Vec3::sZero(), JPH::Vec3::sZero());
  }

  if (bWasCreated && IsActiveAndSimulating())
    CreateVehicle();
}

void plJoltVehicleComponent::OnJoltMsgDisconnectConstraints(plJoltMsgDisconnectConstraints& ref_msg)
{
  PL_IGNORE_UNUSED(ref_msg);
  DestroyVehicle();
}

plJoltDynamicActorComponent* plJoltVehicleComponent::FindChassisActor() const
{
  plJoltDynamicActorComponent* pActor = nullptr;
  const_cast<plGameObject*>(GetOwner())->TryGetComponentOfBaseType(pActor);
  return pActor;
}

void plJoltVehicleComponent::CreateVehicle()
{
  if (m_pConstraint != nullptr)
    return;

  plJoltDynamicActorComponent* pActor = FindChassisActor();
  if (pActor == nullptr || !pActor->IsActive())
  {
    plLog::Error("Jolt vehicle '{}' needs an active Jolt Dynamic Actor on the same object. The vehicle is not created.", GetOwner()->GetName());
    return;
  }

  if (pActor->GetKinematic())
  {
    plLog::Error("Jolt vehicle '{}': the chassis actor is kinematic. The vehicle is not created.", GetOwner()->GetName());
    return;
  }

  pActor->EnsureSimulationStarted();

  if (pActor->GetJoltBodyID() == plInvalidIndex)
  {
    plLog::Error("Jolt vehicle '{}': the chassis actor has no body (does it have shapes?). The vehicle is not created.", GetOwner()->GetName());
    return;
  }

  plHybridArray<plJoltVehicleWheelComponent*, 8> wheelComps;
  GatherWheels(GetOwner(), wheelComps);

  if (wheelComps.IsEmpty())
  {
    plLog::Error("Jolt vehicle '{}' has no Jolt Vehicle Wheel components on its child objects. The vehicle is not created.", GetOwner()->GetName());
    return;
  }

  for (const plJoltVehicleWheelComponent* pWheel : wheelComps)
  {
    if (pWheel->m_fRadius <= 0.0f || pWheel->m_fWidth <= 0.0f || pWheel->m_fSuspensionMaxLength <= pWheel->m_fSuspensionMinLength || pWheel->m_fSuspensionMinLength < 0.0f)
    {
      plLog::Error("Jolt vehicle '{}': wheel '{}' needs a radius and width above zero and a Max Length above its Min Length. The vehicle is not created.", GetOwner()->GetName(), pWheel->GetOwner()->GetName());
      return;
    }
  }

  // The chassis frame, without scale, which is the body frame Jolt uses for wheel positions. Global transforms of child objects
  // are only updated during the world update, so right after the chassis moved (Teleport) they still show the old place: bring
  // them up to date before reading them.
  GetOwner()->UpdateGlobalTransform();
  const plTransform chassis = GetOwner()->GetGlobalTransform();
  const plQuat qInvChassis = chassis.m_qRotation.GetInverse();

  plHybridArray<plJoltVehicleWheelState, 8> states;
  states.SetCount(wheelComps.GetCount());

  for (plUInt32 i = 0; i < wheelComps.GetCount(); ++i)
  {
    plGameObject* pWheelObj = wheelComps[i]->GetOwner();
    pWheelObj->UpdateGlobalTransform();
    plJoltVehicleWheelState& state = states[i];
    state.m_hWheel = wheelComps[i]->GetHandle();
    state.m_hObject = pWheelObj->GetHandle();
    state.m_vRestPosition = qInvChassis * (pWheelObj->GetGlobalPosition() - chassis.m_vPosition);
    state.m_qRestRotation = qInvChassis * pWheelObj->GetGlobalRotation();
    state.m_bLeft = state.m_vRestPosition.y < 0.0f;
  }

  // Axles: wheels at about the same position along the forward axis share one, numbered from the front. An explicit axle on the
  // wheel overrides that.
  {
    plHybridArray<plUInt32, 8> order;
    for (plUInt32 i = 0; i < states.GetCount(); ++i)
      order.PushBack(i);

    order.Sort([&](plUInt32 a, plUInt32 b)
      { return states[a].m_vRestPosition.x > states[b].m_vRestPosition.x; });

    plInt32 iAxle = -1;
    float fAxleX = 0.0f;
    for (plUInt32 i : order)
    {
      const float fTolerance = plMath::Max(0.1f, wheelComps[i]->m_fRadius * 0.5f);
      if (iAxle < 0 || plMath::Abs(states[i].m_vRestPosition.x - fAxleX) > fTolerance)
      {
        ++iAxle;
        fAxleX = states[i].m_vRestPosition.x;
      }

      states[i].m_iAxle = wheelComps[i]->m_iAxle >= 0 ? wheelComps[i]->m_iAxle : iAxle;
    }
  }

  // Jolt's wheel order: by axle, the left wheel first.
  {
    plHybridArray<plUInt32, 8> order;
    for (plUInt32 i = 0; i < states.GetCount(); ++i)
      order.PushBack(i);

    order.Sort([&](plUInt32 a, plUInt32 b)
      {
      if (states[a].m_iAxle != states[b].m_iAxle)
        return states[a].m_iAxle < states[b].m_iAxle;
      return states[a].m_vRestPosition.y < states[b].m_vRestPosition.y; });

    m_Wheels.Clear();
    plHybridArray<plJoltVehicleWheelComponent*, 8> sortedComps;
    for (plUInt32 i : order)
    {
      m_Wheels.PushBack(states[i]);
      sortedComps.PushBack(wheelComps[i]);
    }
    wheelComps = sortedComps;
  }

  JPH::VehicleConstraintSettings settings;
  settings.mUp = s_vUp;
  settings.mForward = s_vForward;
  settings.mMaxPitchRollAngle = plMath::Clamp(m_MaxPitchRollAngle, plAngle::MakeFromDegree(0.0f), plAngle::MakeFromDegree(180.0f)).GetRadian();

  float fMinWheelSize = plMath::MaxValue<float>();

  for (plUInt32 i = 0; i < m_Wheels.GetCount(); ++i)
  {
    const plJoltVehicleWheelComponent& wheel = *wheelComps[i];

    JPH::WheelSettings* pWheel = CreateWheelSettings(wheel, m_Wheels[i]);
    pWheel->mPosition = plJoltConversionUtils::ToVec3(m_Wheels[i].m_vRestPosition) + s_vUp * wheel.m_fSuspensionMaxLength;
    pWheel->mSuspensionForcePoint = plJoltConversionUtils::ToVec3(m_Wheels[i].m_vRestPosition);
    pWheel->mSuspensionDirection = -s_vUp;
    pWheel->mSteeringAxis = s_vUp;
    pWheel->mWheelUp = s_vUp;
    pWheel->mWheelForward = s_vForward;
    pWheel->mSuspensionMinLength = wheel.m_fSuspensionMinLength;
    pWheel->mSuspensionMaxLength = wheel.m_fSuspensionMaxLength;
    pWheel->mSuspensionPreloadLength = plMath::Max(0.0f, wheel.m_fSuspensionPreload);
    pWheel->mSuspensionSpring = JPH::SpringSettings(JPH::ESpringMode::FrequencyAndDamping, plMath::Max(0.01f, wheel.m_fSuspensionFrequency), plMath::Max(0.0f, wheel.m_fSuspensionDamping));
    pWheel->mRadius = wheel.m_fRadius;
    pWheel->mWidth = wheel.m_fWidth;
    settings.mWheels.push_back(pWheel);

    fMinWheelSize = plMath::Min(fMinWheelSize, wheel.m_fRadius, wheel.m_fWidth * 0.5f);
  }

  settings.mController = CreateControllerSettings(settings);

  // The vehicle type logged why it cannot be built.
  if (settings.mController == nullptr)
  {
    m_Wheels.Clear();
    return;
  }

  plJoltWorldModule* pModule = GetWorld()->GetOrCreateModule<plJoltWorldModule>();
  JPH::PhysicsSystem* pSystem = pModule->GetJoltSystem();

  {
    JPH::BodyLockWrite bodyLock(pSystem->GetBodyLockInterface(), JPH::BodyID(pActor->GetJoltBodyID()));
    if (!bodyLock.Succeeded())
    {
      plLog::Error("Jolt vehicle '{}': the chassis body could not be locked. The vehicle is not created.", GetOwner()->GetName());
      m_Wheels.Clear();
      return;
    }

    m_pConstraint = new JPH::VehicleConstraint(bodyLock.GetBody(), settings);
  }

  m_pConstraint->AddRef();

  // The wheel collision tests: the chosen shape, against static and dynamic bodies on layers that collide with the wheel layer,
  // never against the chassis itself. Triggers (sensors) are skipped by Jolt's testers.
  {
    m_pFilters = PL_DEFAULT_NEW(plJoltVehicleFilters, m_uiWheelCollisionLayer);
    m_pFilters->m_Body.m_ChassisBody = JPH::BodyID(pActor->GetJoltBodyID());
    m_pFilters->m_Body.m_uiChassisFilterID = pActor->GetObjectFilterID();

    const plVec3 vGravity = pModule->GetObjectGravity();
    const JPH::Vec3 vWorldUp = vGravity.IsZero() ? s_vUp : plJoltConversionUtils::ToVec3(-vGravity.GetNormalized());
    const JPH::ObjectLayer layer = plJoltCollisionFiltering::ConstructObjectLayer(m_uiWheelCollisionLayer, plJoltBroadphaseLayer::Query);

    JPH::VehicleCollisionTester* pTester = nullptr;
    switch (m_WheelCollision.GetValue())
    {
      case plJoltVehicleWheelCollision::Ray:
        pTester = new JPH::VehicleCollisionTesterRay(layer, vWorldUp);
        break;
      case plJoltVehicleWheelCollision::Sphere:
        pTester = new JPH::VehicleCollisionTesterCastSphere(layer, fMinWheelSize, vWorldUp);
        break;
      default:
        pTester = new JPH::VehicleCollisionTesterCastCylinder(layer);
        break;
    }

    pTester->SetBroadPhaseLayerFilter(&m_pFilters->m_BroadPhase);
    pTester->SetObjectLayerFilter(&m_pFilters->m_ObjectLayer);
    pTester->SetBodyFilter(&m_pFilters->m_Body);
    m_pConstraint->SetVehicleCollisionTester(pTester);
  }

  // Tyre grip combines with the friction of the surface under the wheel (its sub-shape's material, so a mesh or heightfield with
  // several surfaces works), the same way Jolt combines it by default: the square root of the product.
  m_pConstraint->SetCombineFriction([](JPH::uint, float& ref_fLongitudinal, float& ref_fLateral, const JPH::Body& body, const JPH::SubShapeID& subShape)
    {
    float fFriction = body.GetFriction();
    if (const plJoltMaterial* pMaterial = static_cast<const plJoltMaterial*>(body.GetShape()->GetMaterial(subShape)))
      fFriction = pMaterial->m_fFriction;

    fFriction = plMath::Max(fFriction, 0.0f);
    ref_fLongitudinal = plMath::Sqrt(plMath::Max(ref_fLongitudinal, 0.0f) * fFriction);
    ref_fLateral = plMath::Sqrt(plMath::Max(ref_fLateral, 0.0f) * fFriction); });

  pSystem->AddConstraint(m_pConstraint);
  pSystem->AddStepListener(m_pConstraint);

  m_hChassisActor = pActor->GetHandle();
  m_uiChassisBodyID = pActor->GetJoltBodyID();
  pActor->AddConstraint(GetHandle());

  m_fSpeed = 0.0f;
  m_fMaxSlip = 0.0f;
  m_bSkidding = false;
}

void plJoltVehicleComponent::DestroyVehicle()
{
  if (m_pConstraint == nullptr)
    return;

  JPH::VehicleConstraint* pConstraint = m_pConstraint;
  m_pConstraint = nullptr;

  if (plJoltWorldModule* pModule = GetWorld()->GetModule<plJoltWorldModule>())
  {
    if (JPH::PhysicsSystem* pSystem = pModule->GetJoltSystem())
    {
      // The step listener first: the system must never step a vehicle whose constraint is gone.
      pSystem->RemoveStepListener(pConstraint);
      pSystem->RemoveConstraint(pConstraint);
    }
  }

  plJoltDynamicActorComponent* pActor = nullptr;
  if (GetWorld()->TryGetComponent(m_hChassisActor, pActor))
    pActor->RemoveConstraint(GetHandle());

  // Releasing the constraint releases the collision tester, which points to the filters.
  pConstraint->Release();
  m_pFilters.Clear();

  // Wheel objects go back to their authored pose.
  const plTransform chassis = GetOwner()->GetGlobalTransform();
  for (const plJoltVehicleWheelState& wheel : m_Wheels)
  {
    plGameObject* pWheelObj = nullptr;
    if (GetWorld()->TryGetObject(wheel.m_hObject, pWheelObj))
    {
      pWheelObj->SetGlobalPosition(chassis.m_vPosition + chassis.m_qRotation * wheel.m_vRestPosition);
      pWheelObj->SetGlobalRotation(chassis.m_qRotation * wheel.m_qRestRotation);
    }
  }

  m_Wheels.Clear();
  m_hChassisActor.Invalidate();
  m_uiChassisBodyID = plInvalidIndex;
  m_fSpeed = 0.0f;
  m_fMaxSlip = 0.0f;
  m_bSkidding = false;
}

void plJoltVehicleComponent::WakeUp()
{
  if (m_uiChassisBodyID == plInvalidIndex)
    return;

  plJoltWorldModule* pModule = GetWorld()->GetModule<plJoltWorldModule>();
  if (pModule == nullptr || pModule->GetJoltSystem() == nullptr)
    return;

  JPH::BodyInterface& bodies = pModule->GetBodyInterface();
  const JPH::BodyID bodyId(m_uiChassisBodyID);

  if (bodies.IsAdded(bodyId) && !bodies.IsActive(bodyId))
    bodies.ActivateBody(bodyId);
}

void plJoltVehicleComponent::UpdatePreStep()
{
  if (!IsActiveAndSimulating() || m_pConstraint == nullptr)
    return;

  if (cvar_JoltVehiclesDebugThrottle != 0.0f)
  {
    SetDriverInput(cvar_JoltVehiclesDebugThrottle, cvar_JoltVehiclesDebugSteer, 0.0f, 0.0f);
  }

  if (m_fForwardInput != 0.0f || m_fRightInput != 0.0f || m_fBrakeInput != 0.0f || m_fHandbrakeInput != 0.0f || HasPendingRequest())
  {
    WakeUp();
  }

  PreStep();
}

void plJoltVehicleComponent::PostStep(plTime deltaTime)
{
  plJoltWorldModule* pModule = GetWorld()->GetModule<plJoltWorldModule>();
  if (m_pConstraint == nullptr || pModule == nullptr)
    return;

  const float fDeltaTime = plMath::Max(deltaTime.AsFloatInSeconds(), 0.0001f);
  const JPH::Body* pBody = m_pConstraint->GetVehicleBody();
  m_fSpeed = pBody->GetLinearVelocity().Dot(pBody->GetRotation() * s_vForward);

  const JPH::BodyLockInterfaceNoLock& noLock = pModule->GetJoltSystem()->GetBodyLockInterfaceNoLock();

  for (plUInt32 i = 0; i < m_Wheels.GetCount(); ++i)
  {
    plJoltVehicleWheelState& state = m_Wheels[i];
    const JPH::Wheel* pWheel = m_pConstraint->GetWheel(i);
    const JPH::WheelSettings* pSettings = pWheel->GetSettings();

    const bool bHadContact = state.m_bContact;
    state.m_bContact = pWheel->HasContact();
    state.m_fAngularVelocity = pWheel->GetAngularVelocity();

    const float fTravel = plMath::Max(pSettings->mSuspensionMaxLength - pSettings->mSuspensionMinLength, 0.001f);
    state.m_fCompression = plMath::Clamp((pSettings->mSuspensionMaxLength - pWheel->GetSuspensionLength()) / fTravel, 0.0f, 1.0f);
    state.m_fLoad = state.m_bContact ? pWheel->GetSuspensionLambda() / fDeltaTime : 0.0f;

    state.m_hContactSurface.Invalidate();
    state.m_fContactFriction = 0.0f;

    if (state.m_bContact)
    {
      JPH::BodyLockRead lock(noLock, pWheel->GetContactBodyID());
      if (lock.Succeeded())
      {
        const JPH::Body& ground = lock.GetBody();
        state.m_fContactFriction = ground.GetFriction();

        if (const plJoltMaterial* pMaterial = static_cast<const plJoltMaterial*>(ground.GetShape()->GetMaterial(pWheel->GetContactSubShapeID())))
        {
          state.m_fContactFriction = pMaterial->m_fFriction;

          if (pMaterial->m_pSurface != nullptr)
            state.m_hContactSurface = plSurfaceResourceHandle(pMaterial->m_pSurface);
        }
      }

      if (!bHadContact && state.m_fAirTime >= s_fLandAirTime)
      {
        static const plHashedString s_sWheelLanded = plMakeHashedString("Vehicle.WheelLanded");
        SendEvent(s_sWheelLanded, plVariant(static_cast<plInt32>(i)));
      }

      state.m_fAirTime = 0.0f;
    }
    else
    {
      state.m_fAirTime += fDeltaTime;
    }
  }

  PostStepController(deltaTime);

  m_fMaxSlip = 0.0f;
  for (plUInt32 i = 0; i < m_Wheels.GetCount(); ++i)
    m_fMaxSlip = plMath::Max(m_fMaxSlip, GetWheelSlip(i));

  if (!m_bSkidding && m_fMaxSlip > m_fSkidSlip)
  {
    m_bSkidding = true;
    static const plHashedString s_sSkidStart = plMakeHashedString("Vehicle.SkidStart");
    SendEvent(s_sSkidStart, plVariant(m_fMaxSlip));
  }
  else if (m_bSkidding && m_fMaxSlip < m_fSkidSlip * s_fSkidEndFraction)
  {
    m_bSkidding = false;
    static const plHashedString s_sSkidEnd = plMakeHashedString("Vehicle.SkidEnd");
    SendEvent(s_sSkidEnd, plVariant(m_fMaxSlip));
  }

  UpdateWheelObjects();
  PublishTelemetry();

  if (cvar_JoltDebugDrawVehicles)
    DebugDraw();
}

void plJoltVehicleComponent::UpdateWheelObjects()
{
  const JPH::Body* pBody = m_pConstraint->GetVehicleBody();
  plQuat qChassis = plJoltConversionUtils::ToQuat(pBody->GetRotation());
  qChassis.Normalize();
  const plVec3 vChassis = plJoltConversionUtils::ToVec3(JPH::Vec3(pBody->GetPosition()));

  for (plUInt32 i = 0; i < m_Wheels.GetCount(); ++i)
  {
    const plJoltVehicleWheelState& state = m_Wheels[i];

    plGameObject* pWheelObj = nullptr;
    if (!GetWorld()->TryGetObject(state.m_hObject, pWheelObj))
      continue;

    // Jolt's wheel axes (right and up) expressed in the wheel object's own frame, so the result keeps the authored rotation.
    const plQuat qInvRest = state.m_qRestRotation.GetInverse();
    const JPH::Vec3 vModelRight = plJoltConversionUtils::ToVec3(qInvRest * plJoltConversionUtils::ToVec3(s_vJoltRight));
    const JPH::Vec3 vModelUp = plJoltConversionUtils::ToVec3(qInvRest * plJoltConversionUtils::ToVec3(s_vUp));

    const JPH::Mat44 local = m_pConstraint->GetWheelLocalTransform(i, vModelRight, vModelUp);

    const plVec3 vLocalPos = plJoltConversionUtils::ToVec3(local.GetTranslation());
    plQuat qLocalRot = plJoltConversionUtils::ToQuat(local.GetQuaternion());
    qLocalRot.Normalize();

    pWheelObj->SetGlobalPosition(vChassis + qChassis * vLocalPos);
    pWheelObj->SetGlobalRotation(qChassis * qLocalRot);
  }
}

void plJoltVehicleComponent::GetTelemetry(plHybridArray<plJoltVehicleTelemetryValue, 8>& out_values) const
{
  static const plHashedString s_sSpeed = plMakeHashedString("Vehicle.Speed");
  static const plHashedString s_sThrottle = plMakeHashedString("Vehicle.Throttle");
  static const plHashedString s_sSlip = plMakeHashedString("Vehicle.Slip");

  out_values.PushBack({s_sSpeed, m_fSpeed});
  out_values.PushBack({s_sThrottle, m_fForwardInput});
  out_values.PushBack({s_sSlip, m_fMaxSlip});
}

void plJoltVehicleComponent::PublishTelemetry()
{
  if (!m_bPublishParameters && !m_bWriteToBlackboard)
    return;

  plHybridArray<plJoltVehicleTelemetryValue, 8> values;
  GetTelemetry(values);

  if (m_bPublishParameters)
  {
    plMsgSetFloatParameter msg;
    for (const plJoltVehicleTelemetryValue& value : values)
    {
      msg.m_sParameterName = value.m_sName.GetView();
      msg.m_fValue = value.m_fValue;
      GetOwner()->SendMessageRecursive(msg);
    }
  }

  if (m_bWriteToBlackboard)
  {
    plSharedPtr<plBlackboard> pBoard = plBlackboardComponent::FindBlackboard(GetOwner(), m_sBlackboardName.GetView());
    if (pBoard != nullptr)
    {
      for (const plJoltVehicleTelemetryValue& value : values)
        pBoard->SetEntryValue(value.m_sName, value.m_fValue);
    }
  }
}

void plJoltVehicleComponent::SendEvent(const plHashedString& sEvent, const plVariant& value)
{
  plMsgGenericEvent msg;
  msg.m_sMessage = sEvent;
  msg.m_Value = value;
  GetOwner()->SendMessageRecursive(msg);
}

void plJoltVehicleComponent::BuildDebugText(plStringBuilder& out_sText) const
{
  out_sText.SetFormat("{} km/h", plArgF(m_fSpeed * 3.6f, 0));

  for (plUInt32 i = 0; i < m_Wheels.GetCount(); ++i)
  {
    const plJoltVehicleWheelState& wheel = m_Wheels[i];
    out_sText.AppendFormat("\nW{} A{}{} {} comp {} load {}N slip {}", i, wheel.m_iAxle, wheel.m_bLeft ? "L" : "R", wheel.m_bContact ? "on " : "air",
      plArgF(wheel.m_fCompression, 2), plArgF(wheel.m_fLoad, 0), plArgF(GetWheelSlip(i), 2));
  }
}

void plJoltVehicleComponent::DebugDraw()
{
#ifdef JPH_DEBUG_RENDERER
  if (plJoltCore::s_pDebugRenderer != nullptr)
  {
    m_pConstraint->DrawConstraint(plJoltCore::s_pDebugRenderer.get());
    plJoltCore::DebugDraw(GetWorld());
  }
#endif

  plStringBuilder sText;
  BuildDebugText(sText);

  const plBoundingBoxSphere bounds = GetOwner()->GetGlobalBounds();
  const plVec3 vTop = bounds.IsValid() ? bounds.GetBox().GetCenter() + plVec3(0, 0, bounds.GetBox().GetHalfExtents().z + 0.5f) : GetOwner()->GetGlobalPosition() + plVec3(0, 0, 2.0f);
  plDebugRenderer::Draw3DText(GetWorld(), sText, vTop, plColor::White, 14, plDebugTextHAlign::Center, plDebugTextVAlign::Bottom);
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Vehicles_Implementation_JoltVehicleComponent);
