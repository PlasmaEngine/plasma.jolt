#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <Foundation/Configuration/CVar.h>
#include <Foundation/Profiling/Profiling.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <JoltPlugin/Vehicles/JoltVehicleWheelComponent.h>
#include <JoltPlugin/Vehicles/JoltWheeledVehicleComponent.h>

plCVarFloat cvar_JoltVehiclesDebugThrottle("Jolt.Vehicles.DebugThrottle", 0.0f, plCVarFlags::None, "When not 0, drives every wheeled vehicle at this throttle (-1 to 1) instead of its own input. For testing scenes without input.");
plCVarFloat cvar_JoltVehiclesDebugSteer("Jolt.Vehicles.DebugSteer", 0.0f, plCVarFlags::None, "Steering (-1 left to 1 right) for every wheeled vehicle while Jolt.Vehicles.DebugThrottle is not 0.");

// clang-format off
PL_BEGIN_COMPONENT_TYPE(plJoltWheeledVehicleComponent, 1, plComponentMode::Dynamic)
{
  PL_BEGIN_PROPERTIES
  {
    PL_MEMBER_PROPERTY("MaxTorque", m_fMaxTorque)->AddAttributes(new plDefaultValueAttribute(500.0f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" Nm"), new plGroupAttribute("Engine")),
    PL_MEMBER_PROPERTY("MinRPM", m_fMinRPM)->AddAttributes(new plDefaultValueAttribute(1000.0f), new plClampValueAttribute(0.0f, plVariant())),
    PL_MEMBER_PROPERTY("MaxRPM", m_fMaxRPM)->AddAttributes(new plDefaultValueAttribute(6000.0f), new plClampValueAttribute(1.0f, plVariant())),
    PL_ARRAY_MEMBER_PROPERTY("TorqueCurve", m_TorqueCurve)->AddAttributes(new plMaxArraySizeAttribute(16)),
    PL_MEMBER_PROPERTY("EngineInertia", m_fEngineInertia)->AddAttributes(new plDefaultValueAttribute(0.5f), new plClampValueAttribute(0.01f, plVariant())),
    PL_MEMBER_PROPERTY("EngineAngularDamping", m_fEngineAngularDamping)->AddAttributes(new plDefaultValueAttribute(0.2f), new plClampValueAttribute(0.0f, plVariant())),
    PL_MEMBER_PROPERTY("Automatic", m_bAutomatic)->AddAttributes(new plDefaultValueAttribute(true), new plGroupAttribute("Gearbox")),
    PL_ARRAY_MEMBER_PROPERTY("GearRatios", m_GearRatios)->AddAttributes(new plMaxArraySizeAttribute(16)),
    PL_ARRAY_MEMBER_PROPERTY("ReverseGearRatios", m_ReverseGearRatios)->AddAttributes(new plMaxArraySizeAttribute(4)),
    PL_MEMBER_PROPERTY("ShiftUpRPM", m_fShiftUpRPM)->AddAttributes(new plDefaultValueAttribute(4000.0f), new plClampValueAttribute(0.0f, plVariant())),
    PL_MEMBER_PROPERTY("ShiftDownRPM", m_fShiftDownRPM)->AddAttributes(new plDefaultValueAttribute(2000.0f), new plClampValueAttribute(0.0f, plVariant())),
    PL_MEMBER_PROPERTY("SwitchTime", m_fSwitchTime)->AddAttributes(new plDefaultValueAttribute(0.5f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" s")),
    PL_MEMBER_PROPERTY("ClutchReleaseTime", m_fClutchReleaseTime)->AddAttributes(new plDefaultValueAttribute(0.3f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" s")),
    PL_MEMBER_PROPERTY("SwitchLatency", m_fSwitchLatency)->AddAttributes(new plDefaultValueAttribute(0.5f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" s")),
    PL_MEMBER_PROPERTY("ClutchStrength", m_fClutchStrength)->AddAttributes(new plDefaultValueAttribute(10.0f), new plClampValueAttribute(0.0f, plVariant())),
    PL_MEMBER_PROPERTY("DifferentialRatio", m_fDifferentialRatio)->AddAttributes(new plDefaultValueAttribute(3.42f), new plClampValueAttribute(0.01f, plVariant()), new plGroupAttribute("Drivetrain")),
    PL_MEMBER_PROPERTY("LimitedSlipRatio", m_fLimitedSlipRatio)->AddAttributes(new plDefaultValueAttribute(1.4f), new plClampValueAttribute(1.0f, plVariant())),
    PL_MEMBER_PROPERTY("AxleLimitedSlipRatio", m_fAxleLimitedSlipRatio)->AddAttributes(new plDefaultValueAttribute(1.4f), new plClampValueAttribute(1.0f, plVariant())),
    PL_ARRAY_MEMBER_PROPERTY("AxleTorqueShares", m_AxleTorqueShares)->AddAttributes(new plMaxArraySizeAttribute(8)),
    PL_MEMBER_PROPERTY("AntiRollStiffness", m_fAntiRollStiffness)->AddAttributes(new plDefaultValueAttribute(1000.0f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" N/m"), new plGroupAttribute("Stability")),
  }
  PL_END_PROPERTIES;
  PL_BEGIN_FUNCTIONS
  {
    PL_SCRIPT_FUNCTION_PROPERTY(ShiftUp),
    PL_SCRIPT_FUNCTION_PROPERTY(ShiftDown),
    PL_SCRIPT_FUNCTION_PROPERTY(SetGear, In, "iGear"),
    PL_SCRIPT_FUNCTION_PROPERTY(GetEngineRPM),
    PL_SCRIPT_FUNCTION_PROPERTY(GetCurrentGear),
    PL_SCRIPT_FUNCTION_PROPERTY(GetClutchFriction),
    PL_SCRIPT_FUNCTION_PROPERTY(IsSwitchingGear),
  }
  PL_END_FUNCTIONS;
}
PL_END_COMPONENT_TYPE;
// clang-format on

//////////////////////////////////////////////////////////////////////////

plJoltWheeledVehicleComponentManager::plJoltWheeledVehicleComponentManager(plWorld* pWorld)
  : SUPER(pWorld)
{
}

plJoltWheeledVehicleComponentManager::~plJoltWheeledVehicleComponentManager() = default;

void plJoltWheeledVehicleComponentManager::UpdateVehiclesPreStep()
{
  PL_PROFILE_SCOPE("JoltVehiclesPreStep");

  for (auto it = GetComponents(0); it.IsValid(); it.Next())
  {
    plJoltWheeledVehicleComponent* pVehicle = it;
    if (!pVehicle->IsActiveAndSimulating() || pVehicle->m_pConstraint == nullptr)
      continue;

    if (cvar_JoltVehiclesDebugThrottle != 0.0f)
    {
      pVehicle->SetDriverInput(cvar_JoltVehiclesDebugThrottle, cvar_JoltVehiclesDebugSteer, 0.0f, 0.0f);
    }

    if (pVehicle->m_fForwardInput != 0.0f || pVehicle->m_fRightInput != 0.0f || pVehicle->m_fBrakeInput != 0.0f || pVehicle->m_fHandbrakeInput != 0.0f || pVehicle->m_bGearRequested)
    {
      pVehicle->WakeUp();
    }

    pVehicle->PreStep();
  }
}

void plJoltWheeledVehicleComponentManager::UpdateVehiclesPostStep(plTime deltaTime)
{
  PL_PROFILE_SCOPE("JoltVehiclesPostStep");

  for (auto it = GetComponents(0); it.IsValid(); it.Next())
  {
    plJoltWheeledVehicleComponent* pVehicle = it;
    if (pVehicle->IsActiveAndSimulating() && pVehicle->m_pConstraint != nullptr)
      pVehicle->PostStep(deltaTime);
  }
}

//////////////////////////////////////////////////////////////////////////

plJoltWheeledVehicleComponent::plJoltWheeledVehicleComponent()
{
  m_GearRatios.PushBack(2.66f);
  m_GearRatios.PushBack(1.78f);
  m_GearRatios.PushBack(1.3f);
  m_GearRatios.PushBack(1.0f);
  m_GearRatios.PushBack(0.74f);

  m_ReverseGearRatios.PushBack(-2.9f);
}

plJoltWheeledVehicleComponent::~plJoltWheeledVehicleComponent() = default;

void plJoltWheeledVehicleComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();

  s << m_fMaxTorque;
  s << m_fMinRPM;
  s << m_fMaxRPM;
  s.WriteArray(m_TorqueCurve).AssertSuccess();
  s << m_fEngineInertia;
  s << m_fEngineAngularDamping;

  s << m_bAutomatic;
  s.WriteArray(m_GearRatios).AssertSuccess();
  s.WriteArray(m_ReverseGearRatios).AssertSuccess();
  s << m_fShiftUpRPM;
  s << m_fShiftDownRPM;
  s << m_fSwitchTime;
  s << m_fClutchReleaseTime;
  s << m_fSwitchLatency;
  s << m_fClutchStrength;

  s << m_fDifferentialRatio;
  s << m_fLimitedSlipRatio;
  s << m_fAxleLimitedSlipRatio;
  s.WriteArray(m_AxleTorqueShares).AssertSuccess();

  s << m_fAntiRollStiffness;
}

void plJoltWheeledVehicleComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);
  inout_stream.GetComponentTypeVersion(GetStaticRTTI());
  auto& s = inout_stream.GetStream();

  s >> m_fMaxTorque;
  s >> m_fMinRPM;
  s >> m_fMaxRPM;
  s.ReadArray(m_TorqueCurve).AssertSuccess();
  s >> m_fEngineInertia;
  s >> m_fEngineAngularDamping;

  s >> m_bAutomatic;
  s.ReadArray(m_GearRatios).AssertSuccess();
  s.ReadArray(m_ReverseGearRatios).AssertSuccess();
  s >> m_fShiftUpRPM;
  s >> m_fShiftDownRPM;
  s >> m_fSwitchTime;
  s >> m_fClutchReleaseTime;
  s >> m_fSwitchLatency;
  s >> m_fClutchStrength;

  s >> m_fDifferentialRatio;
  s >> m_fLimitedSlipRatio;
  s >> m_fAxleLimitedSlipRatio;
  s.ReadArray(m_AxleTorqueShares).AssertSuccess();

  s >> m_fAntiRollStiffness;
}

void plJoltWheeledVehicleComponent::ShiftUp()
{
  if (m_bAutomatic)
    return;

  SetGear((m_bGearRequested ? m_iRequestedGear : m_iGear) + 1);
}

void plJoltWheeledVehicleComponent::ShiftDown()
{
  if (m_bAutomatic)
    return;

  SetGear((m_bGearRequested ? m_iRequestedGear : m_iGear) - 1);
}

void plJoltWheeledVehicleComponent::SetGear(plInt32 iGear)
{
  if (m_bAutomatic)
    return;

  const plInt32 iMax = static_cast<plInt32>(m_GearRatios.IsEmpty() ? 5 : m_GearRatios.GetCount());
  const plInt32 iMin = -static_cast<plInt32>(m_ReverseGearRatios.IsEmpty() ? 1 : m_ReverseGearRatios.GetCount());

  m_iRequestedGear = plMath::Clamp(iGear, iMin, iMax);
  m_bGearRequested = true;
}

JPH::WheelSettings* plJoltWheeledVehicleComponent::CreateWheelSettings(const plJoltVehicleWheelComponent& wheel, const plJoltVehicleWheelState& state)
{
  PL_IGNORE_UNUSED(state);

  JPH::WheelSettingsWV* pWheel = new JPH::WheelSettingsWV();
  pWheel->mInertia = plMath::Max(wheel.m_fInertia, 0.01f);
  pWheel->mAngularDamping = plMath::Max(wheel.m_fAngularDamping, 0.0f);
  pWheel->mMaxSteerAngle = plMath::Clamp(wheel.m_MaxSteerAngle, plAngle::MakeFromDegree(0.0f), plAngle::MakeFromDegree(89.0f)).GetRadian();
  pWheel->mMaxBrakeTorque = plMath::Max(wheel.m_fBrakeTorque, 0.0f);
  pWheel->mMaxHandBrakeTorque = plMath::Max(wheel.m_fHandbrakeTorque, 0.0f);

  // Jolt's default tyre curves, scaled by the wheel's grip.
  for (JPH::LinearCurve::Point& point : pWheel->mLongitudinalFriction.mPoints)
    point.mY *= plMath::Max(wheel.m_fLongitudinalGrip, 0.0f);

  for (JPH::LinearCurve::Point& point : pWheel->mLateralFriction.mPoints)
    point.mY *= plMath::Max(wheel.m_fLateralGrip, 0.0f);

  return pWheel;
}

JPH::VehicleControllerSettings* plJoltWheeledVehicleComponent::CreateControllerSettings(JPH::VehicleConstraintSettings& inout_settings)
{
  JPH::WheeledVehicleControllerSettings* pController = new JPH::WheeledVehicleControllerSettings();

  // Engine
  {
    JPH::VehicleEngineSettings& engine = pController->mEngine;
    engine.mMaxTorque = plMath::Max(m_fMaxTorque, 0.0f);
    engine.mMinRPM = plMath::Max(m_fMinRPM, 0.0f);
    engine.mMaxRPM = plMath::Max(m_fMaxRPM, engine.mMinRPM + 1.0f);
    engine.mInertia = plMath::Max(m_fEngineInertia, 0.01f);
    engine.mAngularDamping = plMath::Max(m_fEngineAngularDamping, 0.0f);

    if (!m_TorqueCurve.IsEmpty())
    {
      engine.mNormalizedTorque.Clear();
      for (const plVec2& point : m_TorqueCurve)
        engine.mNormalizedTorque.AddPoint(point.x, plMath::Max(point.y, 0.0f));
      engine.mNormalizedTorque.Sort();
    }
  }

  // Gearbox
  {
    JPH::VehicleTransmissionSettings& gearbox = pController->mTransmission;
    gearbox.mMode = m_bAutomatic ? JPH::ETransmissionMode::Auto : JPH::ETransmissionMode::Manual;

    if (!m_GearRatios.IsEmpty())
    {
      gearbox.mGearRatios.clear();
      for (float fRatio : m_GearRatios)
        gearbox.mGearRatios.push_back(plMath::Max(plMath::Abs(fRatio), 0.01f));
    }

    if (!m_ReverseGearRatios.IsEmpty())
    {
      gearbox.mReverseGearRatios.clear();
      for (float fRatio : m_ReverseGearRatios)
        gearbox.mReverseGearRatios.push_back(-plMath::Max(plMath::Abs(fRatio), 0.01f));
    }

    gearbox.mShiftUpRPM = m_fShiftUpRPM;
    gearbox.mShiftDownRPM = plMath::Min(m_fShiftDownRPM, m_fShiftUpRPM);
    gearbox.mSwitchTime = plMath::Max(m_fSwitchTime, 0.0f);
    gearbox.mClutchReleaseTime = plMath::Max(m_fClutchReleaseTime, 0.0f);
    gearbox.mSwitchLatency = plMath::Max(m_fSwitchLatency, 0.0f);
    gearbox.mClutchStrength = plMath::Max(m_fClutchStrength, 0.0f);
  }

  // One differential per left/right pair of driven wheels on an axle. The engine torque is split between the axles by the axle
  // torque shares, and within an axle evenly between its differentials.
  {
    plInt32 iMaxAxle = -1;
    for (const plJoltVehicleWheelState& wheel : m_Wheels)
      iMaxAxle = plMath::Max(iMaxAxle, wheel.m_iAxle);

    struct AxleDiffs
    {
      plHybridArray<JPH::VehicleDifferentialSettings, 2> m_Diffs;
    };

    plHybridArray<AxleDiffs, 4> axles;
    axles.SetCount(static_cast<plUInt32>(iMaxAxle + 1));

    for (plInt32 iAxle = 0; iAxle <= iMaxAxle; ++iAxle)
    {
      plHybridArray<int, 4> left, right;

      for (plUInt32 i = 0; i < m_Wheels.GetCount(); ++i)
      {
        if (m_Wheels[i].m_iAxle != iAxle)
          continue;

        const plJoltVehicleWheelComponent* pWheel = nullptr;
        if (!GetWorld()->TryGetComponent(m_Wheels[i].m_hWheel, pWheel) || !pWheel->m_bDriven)
          continue;

        (m_Wheels[i].m_bLeft ? left : right).PushBack(static_cast<int>(i));
      }

      const plUInt32 uiPairs = plMath::Max(left.GetCount(), right.GetCount());
      for (plUInt32 p = 0; p < uiPairs; ++p)
      {
        JPH::VehicleDifferentialSettings diff;
        diff.mLeftWheel = p < left.GetCount() ? left[p] : -1;
        diff.mRightWheel = p < right.GetCount() ? right[p] : -1;
        diff.mDifferentialRatio = plMath::Max(m_fDifferentialRatio, 0.01f);
        diff.mLimitedSlipRatio = plMath::Max(m_fLimitedSlipRatio, 1.0f);
        axles[iAxle].m_Diffs.PushBack(diff);
      }
    }

    float fTotalShare = 0.0f;
    for (plUInt32 iAxle = 0; iAxle < axles.GetCount(); ++iAxle)
    {
      if (!axles[iAxle].m_Diffs.IsEmpty())
        fTotalShare += iAxle < m_AxleTorqueShares.GetCount() ? plMath::Max(m_AxleTorqueShares[iAxle], 0.0f) : 1.0f;
    }

    for (plUInt32 iAxle = 0; iAxle < axles.GetCount(); ++iAxle)
    {
      const plUInt32 uiDiffs = axles[iAxle].m_Diffs.GetCount();
      if (uiDiffs == 0)
        continue;

      const float fShare = iAxle < m_AxleTorqueShares.GetCount() ? plMath::Max(m_AxleTorqueShares[iAxle], 0.0f) : 1.0f;
      const float fRatio = fTotalShare > 0.0f ? fShare / fTotalShare : 0.0f;

      for (JPH::VehicleDifferentialSettings& diff : axles[iAxle].m_Diffs)
      {
        diff.mEngineTorqueRatio = fRatio / uiDiffs;
        pController->mDifferentials.push_back(diff);
      }
    }

    pController->mDifferentialLimitedSlipRatio = plMath::Max(m_fAxleLimitedSlipRatio, 1.0f);

    if (pController->mDifferentials.empty())
    {
      plLog::Warning("Jolt vehicle '{}' has no driven wheels. Tick Driven on the wheels the engine should turn.", GetOwner()->GetName());
    }
  }

  // An anti-roll bar on every axle that has a left and a right wheel.
  if (m_fAntiRollStiffness > 0.0f)
  {
    plInt32 iMaxAxle = -1;
    for (const plJoltVehicleWheelState& wheel : m_Wheels)
      iMaxAxle = plMath::Max(iMaxAxle, wheel.m_iAxle);

    for (plInt32 iAxle = 0; iAxle <= iMaxAxle; ++iAxle)
    {
      int iLeft = -1;
      int iRight = -1;
      for (plUInt32 i = 0; i < m_Wheels.GetCount(); ++i)
      {
        if (m_Wheels[i].m_iAxle != iAxle)
          continue;

        if (m_Wheels[i].m_bLeft && iLeft < 0)
          iLeft = static_cast<int>(i);
        else if (!m_Wheels[i].m_bLeft && iRight < 0)
          iRight = static_cast<int>(i);
      }

      if (iLeft >= 0 && iRight >= 0)
      {
        JPH::VehicleAntiRollBar bar;
        bar.mLeftWheel = iLeft;
        bar.mRightWheel = iRight;
        bar.mStiffness = m_fAntiRollStiffness;
        inout_settings.mAntiRollBars.push_back(bar);
      }
    }
  }

  m_iGear = 0;
  m_bGearRequested = false;
  m_fEngineRPM = pController->mEngine.mMinRPM;
  m_fClutch = 1.0f;
  m_bSwitchingGear = false;

  return pController;
}

void plJoltWheeledVehicleComponent::PreStep()
{
  JPH::WheeledVehicleController* pController = static_cast<JPH::WheeledVehicleController*>(m_pConstraint->GetController());

  // Jolt steers left for a positive right input in the engine's frame (+Y is right), so the sign flips.
  pController->SetDriverInput(m_fForwardInput, -m_fRightInput, m_fBrakeInput, m_fHandbrakeInput);

  if (m_bGearRequested)
  {
    if (!m_bAutomatic)
      pController->GetTransmission().Set(m_iRequestedGear, 1.0f);

    m_bGearRequested = false;
  }
}

void plJoltWheeledVehicleComponent::PostStepController(plTime deltaTime)
{
  PL_IGNORE_UNUSED(deltaTime);

  const JPH::WheeledVehicleController* pController = static_cast<const JPH::WheeledVehicleController*>(m_pConstraint->GetController());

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

  for (plUInt32 i = 0; i < m_Wheels.GetCount(); ++i)
  {
    const JPH::WheelWV* pWheel = static_cast<const JPH::WheelWV*>(m_pConstraint->GetWheel(i));
    m_Wheels[i].m_fLongitudinalSlip = m_Wheels[i].m_bContact ? pWheel->mLongitudinalSlip : 0.0f;
    m_Wheels[i].m_fLateralSlip = m_Wheels[i].m_bContact ? pWheel->mLateralSlip : 0.0f;
  }
}

void plJoltWheeledVehicleComponent::GetTelemetry(plHybridArray<plJoltVehicleTelemetryValue, 8>& out_values) const
{
  SUPER::GetTelemetry(out_values);

  static const plHashedString s_sRPM = plMakeHashedString("Vehicle.RPM");
  static const plHashedString s_sRPMNormalized = plMakeHashedString("Vehicle.RPMNormalized");
  static const plHashedString s_sGear = plMakeHashedString("Vehicle.Gear");

  const float fRange = plMath::Max(m_fMaxRPM - m_fMinRPM, 1.0f);

  out_values.PushBack({s_sRPM, m_fEngineRPM});
  out_values.PushBack({s_sRPMNormalized, plMath::Clamp((m_fEngineRPM - m_fMinRPM) / fRange, 0.0f, 1.0f)});
  out_values.PushBack({s_sGear, static_cast<float>(m_iGear)});
}

void plJoltWheeledVehicleComponent::BuildDebugText(plStringBuilder& out_sText) const
{
  SUPER::BuildDebugText(out_sText);

  plStringBuilder sHead;
  sHead.SetFormat("{} rpm  gear {}{}  clutch {}\n", plArgF(m_fEngineRPM, 0), m_iGear, m_bSwitchingGear ? " (shifting)" : "", plArgF(m_fClutch, 2));
  sHead.Append(out_sText);
  out_sText = sHead;
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Vehicles_Implementation_JoltWheeledVehicleComponent);
