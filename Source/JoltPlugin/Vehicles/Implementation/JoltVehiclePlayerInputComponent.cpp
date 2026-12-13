#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <GameEngine/Gameplay/InputComponent.h>
#include <JoltPlugin/Vehicles/JoltVehiclePlayerInputComponent.h>
#include <JoltPlugin/Vehicles/JoltWheeledVehicleComponent.h>

// clang-format off
PL_BEGIN_COMPONENT_TYPE(plJoltVehiclePlayerInputComponent, 1, plComponentMode::Static)
{
  PL_BEGIN_PROPERTIES
  {
    PL_ACCESSOR_PROPERTY("ThrottleAction", GetThrottleAction, SetThrottleAction)->AddAttributes(new plDefaultValueAttribute("Throttle"), new plGroupAttribute("Actions")),
    PL_ACCESSOR_PROPERTY("BrakeAction", GetBrakeAction, SetBrakeAction)->AddAttributes(new plDefaultValueAttribute("Brake")),
    PL_ACCESSOR_PROPERTY("SteerLeftAction", GetSteerLeftAction, SetSteerLeftAction)->AddAttributes(new plDefaultValueAttribute("SteerLeft")),
    PL_ACCESSOR_PROPERTY("SteerRightAction", GetSteerRightAction, SetSteerRightAction)->AddAttributes(new plDefaultValueAttribute("SteerRight")),
    PL_ACCESSOR_PROPERTY("HandbrakeAction", GetHandbrakeAction, SetHandbrakeAction)->AddAttributes(new plDefaultValueAttribute("Handbrake")),
    PL_ACCESSOR_PROPERTY("ShiftUpAction", GetShiftUpAction, SetShiftUpAction)->AddAttributes(new plDefaultValueAttribute("ShiftUp")),
    PL_ACCESSOR_PROPERTY("ShiftDownAction", GetShiftDownAction, SetShiftDownAction)->AddAttributes(new plDefaultValueAttribute("ShiftDown")),
    PL_MEMBER_PROPERTY("DeadZone", m_fDeadZone)->AddAttributes(new plDefaultValueAttribute(0.05f), new plClampValueAttribute(0.0f, 0.9f), new plGroupAttribute("Feel")),
    PL_MEMBER_PROPERTY("SteerSpeed", m_fSteerSpeed)->AddAttributes(new plDefaultValueAttribute(4.0f), new plClampValueAttribute(0.1f, 100.0f), new plSuffixAttribute(" /s")),
    PL_MEMBER_PROPERTY("SteerReturnSpeed", m_fSteerReturnSpeed)->AddAttributes(new plDefaultValueAttribute(6.0f), new plClampValueAttribute(0.1f, 100.0f), new plSuffixAttribute(" /s")),
    PL_MEMBER_PROPERTY("AutoReverse", m_bAutoReverse)->AddAttributes(new plDefaultValueAttribute(true)),
  }
  PL_END_PROPERTIES;
  PL_BEGIN_FUNCTIONS
  {
    PL_SCRIPT_FUNCTION_PROPERTY(GetSteering),
  }
  PL_END_FUNCTIONS;
  PL_BEGIN_ATTRIBUTES
  {
    new plCategoryAttribute("Physics/Jolt/Vehicles"),
  }
  PL_END_ATTRIBUTES;
}
PL_END_COMPONENT_TYPE;
// clang-format on

namespace
{
  /// Below this speed (m/s) the vehicle counts as standing, so the brake turns into reverse and the throttle drives off.
  constexpr float s_fStandingSpeed = 0.5f;

  float ApplyDeadZone(float fValue, float fDeadZone)
  {
    const float fAbs = plMath::Abs(fValue);
    if (fAbs <= fDeadZone)
      return 0.0f;

    // Rescale so the output still reaches 1 at full input.
    return plMath::Sign(fValue) * plMath::Min((fAbs - fDeadZone) / plMath::Max(1.0f - fDeadZone, 0.01f), 1.0f);
  }
} // namespace

plJoltVehiclePlayerInputComponent::plJoltVehiclePlayerInputComponent()
{
  m_sThrottleAction.Assign("Throttle");
  m_sBrakeAction.Assign("Brake");
  m_sSteerLeftAction.Assign("SteerLeft");
  m_sSteerRightAction.Assign("SteerRight");
  m_sHandbrakeAction.Assign("Handbrake");
  m_sShiftUpAction.Assign("ShiftUp");
  m_sShiftDownAction.Assign("ShiftDown");
}

plJoltVehiclePlayerInputComponent::~plJoltVehiclePlayerInputComponent() = default;

void plJoltVehiclePlayerInputComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();

  s << m_sThrottleAction;
  s << m_sBrakeAction;
  s << m_sSteerLeftAction;
  s << m_sSteerRightAction;
  s << m_sHandbrakeAction;
  s << m_sShiftUpAction;
  s << m_sShiftDownAction;
  s << m_fDeadZone;
  s << m_fSteerSpeed;
  s << m_fSteerReturnSpeed;
  s << m_bAutoReverse;
}

void plJoltVehiclePlayerInputComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);
  inout_stream.GetComponentTypeVersion(GetStaticRTTI());
  auto& s = inout_stream.GetStream();

  s >> m_sThrottleAction;
  s >> m_sBrakeAction;
  s >> m_sSteerLeftAction;
  s >> m_sSteerRightAction;
  s >> m_sHandbrakeAction;
  s >> m_sShiftUpAction;
  s >> m_sShiftDownAction;
  s >> m_fDeadZone;
  s >> m_fSteerSpeed;
  s >> m_fSteerReturnSpeed;
  s >> m_bAutoReverse;
}

void plJoltVehiclePlayerInputComponent::OnDeactivated()
{
  // Let go of the pedals, so the vehicle does not keep driving without a player.
  if (plJoltVehicleComponent* pVehicle = FindVehicle())
    pVehicle->SetDriverInput(0.0f, 0.0f, 0.0f, 0.0f);

  m_fSteer = 0.0f;

  SUPER::OnDeactivated();
}

plJoltVehicleComponent* plJoltVehiclePlayerInputComponent::FindVehicle() const
{
  for (const plGameObject* pObject = GetOwner(); pObject != nullptr; pObject = pObject->GetParent())
  {
    plJoltVehicleComponent* pVehicle = nullptr;
    if (const_cast<plGameObject*>(pObject)->TryGetComponentOfBaseType(pVehicle))
      return pVehicle;
  }

  return nullptr;
}

plInputComponent* plJoltVehiclePlayerInputComponent::FindInput() const
{
  for (const plGameObject* pObject = GetOwner(); pObject != nullptr; pObject = pObject->GetParent())
  {
    plInputComponent* pInput = nullptr;
    if (const_cast<plGameObject*>(pObject)->TryGetComponentOfBaseType(pInput) && pInput->IsActive())
      return pInput;
  }

  return nullptr;
}

void plJoltVehiclePlayerInputComponent::Update()
{
  const plInputComponent* pInput = FindInput();
  if (pInput == nullptr)
    return;

  const float fThrottle = pInput->GetCurrentInputState(m_sThrottleAction.GetData());
  const float fBrake = pInput->GetCurrentInputState(m_sBrakeAction.GetData());
  const float fSteer = pInput->GetCurrentInputState(m_sSteerRightAction.GetData()) - pInput->GetCurrentInputState(m_sSteerLeftAction.GetData());
  const float fHandbrake = pInput->GetCurrentInputState(m_sHandbrakeAction.GetData());
  const bool bShiftUp = pInput->GetCurrentInputState(m_sShiftUpAction.GetData(), true) > 0.0f;
  const bool bShiftDown = pInput->GetCurrentInputState(m_sShiftDownAction.GetData(), true) > 0.0f;

  ApplyActionValues(fThrottle, fBrake, fSteer, fHandbrake, bShiftUp, bShiftDown, GetWorld()->GetClock().GetTimeDiff());
}

void plJoltVehiclePlayerInputComponent::ApplyActionValues(float fThrottle, float fBrake, float fSteer, float fHandbrake, bool bShiftUp, bool bShiftDown, plTime deltaTime)
{
  plJoltVehicleComponent* pVehicle = FindVehicle();
  if (pVehicle == nullptr)
    return;

  fThrottle = plMath::Clamp(ApplyDeadZone(fThrottle, m_fDeadZone), 0.0f, 1.0f);
  fBrake = plMath::Clamp(ApplyDeadZone(fBrake, m_fDeadZone), 0.0f, 1.0f);
  fSteer = plMath::Clamp(ApplyDeadZone(fSteer, m_fDeadZone), -1.0f, 1.0f);
  fHandbrake = plMath::Clamp(ApplyDeadZone(fHandbrake, m_fDeadZone), 0.0f, 1.0f);

  // Steering follows the input at Steer Speed, and returns to the centre (or crosses it) at Steer Return Speed.
  {
    const bool bReturning = fSteer == 0.0f || (fSteer * m_fSteer < 0.0f);
    const float fRate = bReturning ? m_fSteerReturnSpeed : m_fSteerSpeed;
    const float fMaxStep = fRate * deltaTime.AsFloatInSeconds();
    m_fSteer += plMath::Clamp(fSteer - m_fSteer, -fMaxStep, fMaxStep);
  }

  plJoltWheeledVehicleComponent* pWheeled = plDynamicCast<plJoltWheeledVehicleComponent*>(pVehicle);
  const bool bAutomatic = pWheeled == nullptr || pWheeled->m_bAutomatic;

  float fForward = 0.0f;
  float fBrakeOut = 0.0f;

  if (!bAutomatic)
  {
    // A manual gearbox: the pedals are the pedals, reverse is a gear.
    fForward = fThrottle;
    fBrakeOut = fBrake;

    if (bShiftUp)
      pWheeled->ShiftUp();
    if (bShiftDown)
      pWheeled->ShiftDown();
  }
  else
  {
    const float fSpeed = pVehicle->GetSpeed();

    if (fThrottle > 0.0f)
    {
      if (fSpeed < -s_fStandingSpeed)
        fBrakeOut = fThrottle; // still rolling backwards: brake first
      else
        fForward = fThrottle;
    }

    if (fBrake > 0.0f)
    {
      if (fSpeed > s_fStandingSpeed || !m_bAutoReverse)
        fBrakeOut = plMath::Max(fBrakeOut, fBrake);
      else if (fThrottle == 0.0f)
        fForward = -fBrake; // standing or already reversing: drive backwards
    }
  }

  pVehicle->SetDriverInput(fForward, m_fSteer, fBrakeOut, fHandbrake);
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Vehicles_Implementation_JoltVehiclePlayerInputComponent);
