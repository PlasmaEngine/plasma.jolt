#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <Jolt/Physics/Vehicle/TrackedVehicleController.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <JoltPlugin/Vehicles/JoltTrackedVehicleComponent.h>
#include <JoltPlugin/Vehicles/JoltVehicleWheelComponent.h>

// clang-format off
PL_BEGIN_COMPONENT_TYPE(plJoltTrackedVehicleComponent, 1, plComponentMode::Dynamic)
{
  PL_BEGIN_PROPERTIES
  {
    PL_MEMBER_PROPERTY("TrackInertia", m_fTrackInertia)->AddAttributes(new plDefaultValueAttribute(10.0f), new plClampValueAttribute(0.01f, plVariant()), new plGroupAttribute("Tracks")),
    PL_MEMBER_PROPERTY("TrackAngularDamping", m_fTrackAngularDamping)->AddAttributes(new plDefaultValueAttribute(0.5f), new plClampValueAttribute(0.0f, plVariant())),
    PL_MEMBER_PROPERTY("TrackBrakeTorque", m_fTrackBrakeTorque)->AddAttributes(new plDefaultValueAttribute(15000.0f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" Nm")),
    PL_MEMBER_PROPERTY("SteerStrength", m_fSteerStrength)->AddAttributes(new plDefaultValueAttribute(0.8f), new plClampValueAttribute(0.0f, 0.95f)),
    PL_MEMBER_PROPERTY("PivotThreshold", m_fPivotThreshold)->AddAttributes(new plDefaultValueAttribute(0.1f), new plClampValueAttribute(0.0f, 1.0f)),
  }
  PL_END_PROPERTIES;
  PL_BEGIN_FUNCTIONS
  {
    PL_SCRIPT_FUNCTION_PROPERTY(GetLeftTrackSpeed),
    PL_SCRIPT_FUNCTION_PROPERTY(GetRightTrackSpeed),
  }
  PL_END_FUNCTIONS;
}
PL_END_COMPONENT_TYPE;
// clang-format on

namespace
{
  // The vehicle puts the wheels on the left of the chassis (-Y) on track 0 and the ones on the right on track 1. Jolt's track
  // names do not matter here: the steering ratios are set per track index.
  constexpr int s_iLeftTrack = static_cast<int>(JPH::ETrackSide::Left);
  constexpr int s_iRightTrack = static_cast<int>(JPH::ETrackSide::Right);
} // namespace

plJoltTrackedVehicleComponent::plJoltTrackedVehicleComponent() = default;
plJoltTrackedVehicleComponent::~plJoltTrackedVehicleComponent() = default;

void plJoltTrackedVehicleComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();

  s << m_fTrackInertia;
  s << m_fTrackAngularDamping;
  s << m_fTrackBrakeTorque;
  s << m_fSteerStrength;
  s << m_fPivotThreshold;
}

void plJoltTrackedVehicleComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);
  inout_stream.GetComponentTypeVersion(GetStaticRTTI());
  auto& s = inout_stream.GetStream();

  s >> m_fTrackInertia;
  s >> m_fTrackAngularDamping;
  s >> m_fTrackBrakeTorque;
  s >> m_fSteerStrength;
  s >> m_fPivotThreshold;
}

JPH::WheelSettings* plJoltTrackedVehicleComponent::CreateWheelSettings(const plJoltVehicleWheelComponent& wheel, const plJoltVehicleWheelState& state)
{
  PL_IGNORE_UNUSED(state);

  JPH::WheelSettingsTV* pWheel = new JPH::WheelSettingsTV();

  // Jolt's default track friction, scaled by the wheel's grip.
  pWheel->mLongitudinalFriction *= plMath::Max(wheel.m_fLongitudinalGrip, 0.0f);
  pWheel->mLateralFriction *= plMath::Max(wheel.m_fLateralGrip, 0.0f);

  return pWheel;
}

JPH::VehicleControllerSettings* plJoltTrackedVehicleComponent::CreateControllerSettings(JPH::VehicleConstraintSettings& inout_settings)
{
  PL_IGNORE_UNUSED(inout_settings);

  JPH::TrackedVehicleControllerSettings* pController = new JPH::TrackedVehicleControllerSettings();
  FillEngineAndGearbox(pController->mEngine, pController->mTransmission);

  for (int iTrack : {s_iLeftTrack, s_iRightTrack})
  {
    const bool bLeft = iTrack == s_iLeftTrack;

    JPH::VehicleTrackSettings& track = pController->mTracks[iTrack];
    track.mWheels.clear();
    track.mInertia = plMath::Max(m_fTrackInertia, 0.01f);
    track.mAngularDamping = plMath::Max(m_fTrackAngularDamping, 0.0f);
    track.mMaxBrakeTorque = plMath::Max(m_fTrackBrakeTorque, 0.0f);
    track.mDifferentialRatio = plMath::Max(m_fDifferentialRatio, 0.01f);

    // The wheels are sorted front to back, so the last driven one is the rearmost.
    int iDriven = -1;
    int iRearmost = -1;
    for (plUInt32 i = 0; i < m_Wheels.GetCount(); ++i)
    {
      if (m_Wheels[i].m_bLeft != bLeft)
        continue;

      track.mWheels.push_back(i);
      iRearmost = static_cast<int>(i);

      const plJoltVehicleWheelComponent* pWheel = nullptr;
      if (GetWorld()->TryGetComponent(m_Wheels[i].m_hWheel, pWheel) && pWheel->m_bDriven)
        iDriven = static_cast<int>(i);
    }

    if (iRearmost < 0)
    {
      plLog::Error("Jolt tracked vehicle '{}' has no wheels on its {} side. It needs wheels on both sides of the chassis.", GetOwner()->GetName(), bLeft ? "left" : "right");
      delete pController;
      return nullptr;
    }

    track.mDrivenWheel = static_cast<JPH::uint>(iDriven >= 0 ? iDriven : iRearmost);

    const plJoltVehicleWheelComponent* pDriven = nullptr;
    const bool bHasDriven = GetWorld()->TryGetComponent(m_Wheels[track.mDrivenWheel].m_hWheel, pDriven);
    m_fTrackRadius[iTrack] = bHasDriven ? pDriven->m_fRadius : 0.0f;
    m_fTrackSpeed[iTrack] = 0.0f;
  }

  return pController;
}

void plJoltTrackedVehicleComponent::PreStep()
{
  JPH::TrackedVehicleController* pController = static_cast<JPH::TrackedVehicleController*>(m_pConstraint->GetController());

  const float fSteer = plMath::Clamp(m_fRightInput, -1.0f, 1.0f);
  float fForward = m_fForwardInput;
  float fOuter = 1.0f;
  float fInner = 1.0f;

  if (plMath::Abs(fForward) < m_fPivotThreshold && fSteer != 0.0f)
  {
    // Turning on the spot: the tracks run in opposite directions, as fast as the steering asks.
    fForward = plMath::Abs(fSteer);
    fInner = -1.0f;
  }
  else
  {
    // Jolt does not take a ratio of exactly 0, which Steer Strength stays below.
    fInner = 1.0f - plMath::Clamp(m_fSteerStrength, 0.0f, 0.95f) * plMath::Abs(fSteer);
  }

  // Steering right slows the right track.
  const float fLeftRatio = fSteer > 0.0f ? fOuter : fInner;
  const float fRightRatio = fSteer > 0.0f ? fInner : fOuter;

  pController->SetDriverInput(fForward, fSteer == 0.0f ? 1.0f : fLeftRatio, fSteer == 0.0f ? 1.0f : fRightRatio, plMath::Max(m_fBrakeInput, m_fHandbrakeInput));

  if (m_bGearRequested)
  {
    if (!m_bAutomatic)
      pController->GetTransmission().Set(m_iRequestedGear, 1.0f);

    m_bGearRequested = false;
  }
}

void plJoltTrackedVehicleComponent::PostStepController(plTime deltaTime)
{
  PL_IGNORE_UNUSED(deltaTime);

  const JPH::TrackedVehicleController* pController = static_cast<const JPH::TrackedVehicleController*>(m_pConstraint->GetController());

  m_fEngineRPM = pController->GetEngine().GetCurrentRPM();
  m_fClutch = pController->GetTransmission().GetClutchFriction();
  m_bSwitchingGear = pController->GetTransmission().IsSwitchingGear();

  const plInt32 iGear = pController->GetTransmission().GetCurrentGear();
  if (iGear != m_iGear)
  {
    m_iGear = iGear;

    static const plHashedString s_sGearChanged = plMakeHashedString("Vehicle.GearChanged");
    SendEvent(s_sGearChanged, plVariant(iGear));
  }

  for (int iTrack : {s_iLeftTrack, s_iRightTrack})
  {
    m_fTrackSpeed[iTrack] = pController->GetTracks()[iTrack].mAngularVelocity * m_fTrackRadius[iTrack];
  }

  // Tracks do not report a tyre slip.
  for (plJoltVehicleWheelState& wheel : m_Wheels)
  {
    wheel.m_fLongitudinalSlip = 0.0f;
    wheel.m_fLateralSlip = 0.0f;
  }
}

void plJoltTrackedVehicleComponent::GetTelemetry(plHybridArray<plJoltVehicleTelemetryValue, 8>& out_values) const
{
  SUPER::GetTelemetry(out_values);

  static const plHashedString s_sLeftTrack = plMakeHashedString("Vehicle.LeftTrackSpeed");
  static const plHashedString s_sRightTrack = plMakeHashedString("Vehicle.RightTrackSpeed");

  out_values.PushBack({s_sLeftTrack, m_fTrackSpeed[s_iLeftTrack]});
  out_values.PushBack({s_sRightTrack, m_fTrackSpeed[s_iRightTrack]});
}

void plJoltTrackedVehicleComponent::BuildDebugText(plStringBuilder& out_sText) const
{
  SUPER::BuildDebugText(out_sText);

  out_sText.AppendFormat("\ntracks L {} R {} m/s", plArgF(m_fTrackSpeed[s_iLeftTrack], 1), plArgF(m_fTrackSpeed[s_iRightTrack], 1));
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Vehicles_Implementation_JoltTrackedVehicleComponent);
