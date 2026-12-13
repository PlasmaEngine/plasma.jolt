#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Vehicle/MotorcycleController.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <JoltPlugin/Vehicles/JoltMotorcycleComponent.h>

// clang-format off
PL_BEGIN_COMPONENT_TYPE(plJoltMotorcycleComponent, 1, plComponentMode::Dynamic)
{
  PL_BEGIN_PROPERTIES
  {
    PL_MEMBER_PROPERTY("MaxLeanAngle", m_MaxLeanAngle)->AddAttributes(new plDefaultValueAttribute(plAngle::MakeFromDegree(45.0f)), new plClampValueAttribute(plAngle::MakeFromDegree(0.0f), plAngle::MakeFromDegree(80.0f)), new plGroupAttribute("Lean")),
    PL_MEMBER_PROPERTY("LeanSpringConstant", m_fLeanSpringConstant)->AddAttributes(new plDefaultValueAttribute(5000.0f), new plClampValueAttribute(0.0f, plVariant())),
    PL_MEMBER_PROPERTY("LeanSpringDamping", m_fLeanSpringDamping)->AddAttributes(new plDefaultValueAttribute(1000.0f), new plClampValueAttribute(0.0f, plVariant())),
    PL_MEMBER_PROPERTY("LeanSmoothing", m_fLeanSmoothing)->AddAttributes(new plDefaultValueAttribute(0.8f), new plClampValueAttribute(0.0f, 0.99f)),
  }
  PL_END_PROPERTIES;
  PL_BEGIN_FUNCTIONS
  {
    PL_SCRIPT_FUNCTION_PROPERTY(GetLeanAngleDegrees),
  }
  PL_END_FUNCTIONS;
}
PL_END_COMPONENT_TYPE;
// clang-format on

namespace
{
  /// Jolt's motorcycle controller with the lean damping kept stable.
  ///
  /// Jolt applies the lean damping inside the velocity solver iterations, each time against the roll velocity its own impulse just
  /// changed. That only settles while damping * time step stays below the chassis roll inertia; above it the impulse grows with
  /// every iteration and throws the motorcycle over. A light or narrow chassis gets there with the default damping, so the damping
  /// used for a step is held to half that limit.
  class plJoltMotorcycleController : public JPH::MotorcycleController
  {
  public:
    plJoltMotorcycleController(const JPH::MotorcycleControllerSettings& settings, JPH::VehicleConstraint& ref_constraint)
      : JPH::MotorcycleController(settings, ref_constraint)
      , m_fRequestedDamping(settings.mLeanSpringDamping)
    {
    }

  protected:
    virtual void PreCollide(float fDeltaTime, JPH::PhysicsSystem& ref_system) override
    {
      float fDamping = m_fRequestedDamping;

      const JPH::Body* pBody = mConstraint.GetVehicleBody();
      if (fDeltaTime > 0.0f && pBody->IsDynamic())
      {
        const JPH::Vec3 vForward = pBody->GetRotation() * mConstraint.GetLocalForward();
        const float fInvRollInertia = vForward.Dot(pBody->GetInverseInertia().Multiply3x3(vForward));
        if (fInvRollInertia > 0.0f)
          fDamping = plMath::Min(fDamping, 0.5f / (fInvRollInertia * fDeltaTime));
      }

      SetLeanSpringDamping(fDamping);
      JPH::MotorcycleController::PreCollide(fDeltaTime, ref_system);
    }

    float m_fRequestedDamping = 0.0f;
  };

  class plJoltMotorcycleControllerSettings : public JPH::MotorcycleControllerSettings
  {
  public:
    virtual JPH::VehicleController* ConstructController(JPH::VehicleConstraint& ref_constraint) const override { return new plJoltMotorcycleController(*this, ref_constraint); }
  };
} // namespace

plJoltMotorcycleComponent::plJoltMotorcycleComponent() = default;

plJoltMotorcycleComponent::~plJoltMotorcycleComponent() = default;

void plJoltMotorcycleComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();

  s << m_MaxLeanAngle;
  s << m_fLeanSpringConstant;
  s << m_fLeanSpringDamping;
  s << m_fLeanSmoothing;
}

void plJoltMotorcycleComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);
  inout_stream.GetComponentTypeVersion(GetStaticRTTI());
  auto& s = inout_stream.GetStream();

  s >> m_MaxLeanAngle;
  s >> m_fLeanSpringConstant;
  s >> m_fLeanSpringDamping;
  s >> m_fLeanSmoothing;
}

JPH::VehicleControllerSettings* plJoltMotorcycleComponent::CreateControllerSettings(JPH::VehicleConstraintSettings& inout_settings)
{
  JPH::MotorcycleControllerSettings* pController = new plJoltMotorcycleControllerSettings();
  FillWheeledControllerSettings(*pController, inout_settings);

  pController->mMaxLeanAngle = plMath::Clamp(m_MaxLeanAngle, plAngle::MakeFromDegree(0.0f), plAngle::MakeFromDegree(80.0f)).GetRadian();
  pController->mLeanSpringConstant = plMath::Max(m_fLeanSpringConstant, 0.0f);
  pController->mLeanSpringDamping = plMath::Max(m_fLeanSpringDamping, 0.0f);
  pController->mLeanSmoothingFactor = plMath::Clamp(m_fLeanSmoothing, 0.0f, 0.99f);

  if (m_Wheels.GetCount() != 2)
  {
    plLog::Warning("Jolt motorcycle '{}' has {} wheels. It balances on one front and one rear wheel.", GetOwner()->GetName(), m_Wheels.GetCount());
  }

  m_LeanAngle = plAngle();
  return pController;
}

void plJoltMotorcycleComponent::PostStepController(plTime deltaTime)
{
  SUPER::PostStepController(deltaTime);

  // The roll of the chassis: leaning right turns the right axis (+Y) down.
  const plVec3 vRight = GetOwner()->GetGlobalRotation() * plVec3(0, 1, 0);
  m_LeanAngle = plMath::ASin(plMath::Clamp(-vRight.z, -1.0f, 1.0f));
}

void plJoltMotorcycleComponent::GetTelemetry(plHybridArray<plJoltVehicleTelemetryValue, 8>& out_values) const
{
  SUPER::GetTelemetry(out_values);

  static const plHashedString s_sLean = plMakeHashedString("Vehicle.Lean");
  out_values.PushBack({s_sLean, m_LeanAngle.GetDegree()});
}

void plJoltMotorcycleComponent::BuildDebugText(plStringBuilder& out_sText) const
{
  SUPER::BuildDebugText(out_sText);

  out_sText.AppendFormat("\nlean {} deg", plArgF(m_LeanAngle.GetDegree(), 1));
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Vehicles_Implementation_JoltMotorcycleComponent);
