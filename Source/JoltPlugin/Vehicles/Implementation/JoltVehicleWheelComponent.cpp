#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <JoltPlugin/Vehicles/JoltVehicleWheelComponent.h>

// clang-format off
PL_BEGIN_COMPONENT_TYPE(plJoltVehicleWheelComponent, 1, plComponentMode::Dynamic)
{
  PL_BEGIN_PROPERTIES
  {
    PL_MEMBER_PROPERTY("Radius", m_fRadius)->AddAttributes(new plDefaultValueAttribute(0.35f), new plClampValueAttribute(0.01f, plVariant()), new plSuffixAttribute(" m"), new plGroupAttribute("Wheel")),
    PL_MEMBER_PROPERTY("Width", m_fWidth)->AddAttributes(new plDefaultValueAttribute(0.25f), new plClampValueAttribute(0.01f, plVariant()), new plSuffixAttribute(" m")),
    PL_MEMBER_PROPERTY("Inertia", m_fInertia)->AddAttributes(new plDefaultValueAttribute(0.9f), new plClampValueAttribute(0.01f, plVariant()), new plSuffixAttribute(" kg m^2")),
    PL_MEMBER_PROPERTY("AngularDamping", m_fAngularDamping)->AddAttributes(new plDefaultValueAttribute(0.2f), new plClampValueAttribute(0.0f, plVariant())),
    PL_MEMBER_PROPERTY("Axle", m_iAxle)->AddAttributes(new plDefaultValueAttribute(-1), new plClampValueAttribute(-1, 15)),
    PL_MEMBER_PROPERTY("SuspensionMinLength", m_fSuspensionMinLength)->AddAttributes(new plDefaultValueAttribute(0.3f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" m"), new plGroupAttribute("Suspension")),
    PL_MEMBER_PROPERTY("SuspensionMaxLength", m_fSuspensionMaxLength)->AddAttributes(new plDefaultValueAttribute(0.5f), new plClampValueAttribute(0.01f, plVariant()), new plSuffixAttribute(" m")),
    PL_MEMBER_PROPERTY("SuspensionPreload", m_fSuspensionPreload)->AddAttributes(new plDefaultValueAttribute(0.0f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" m")),
    PL_MEMBER_PROPERTY("SuspensionFrequency", m_fSuspensionFrequency)->AddAttributes(new plDefaultValueAttribute(1.5f), new plClampValueAttribute(0.01f, 20.0f), new plSuffixAttribute(" Hz")),
    PL_MEMBER_PROPERTY("SuspensionDamping", m_fSuspensionDamping)->AddAttributes(new plDefaultValueAttribute(0.5f), new plClampValueAttribute(0.0f, 2.0f)),
    PL_MEMBER_PROPERTY("MaxSteerAngle", m_MaxSteerAngle)->AddAttributes(new plDefaultValueAttribute(plAngle::MakeFromDegree(0.0f)), new plClampValueAttribute(plAngle::MakeFromDegree(0.0f), plAngle::MakeFromDegree(89.0f)), new plGroupAttribute("Steering and Drive")),
    PL_MEMBER_PROPERTY("Driven", m_bDriven)->AddAttributes(new plDefaultValueAttribute(true)),
    PL_MEMBER_PROPERTY("BrakeTorque", m_fBrakeTorque)->AddAttributes(new plDefaultValueAttribute(1500.0f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" Nm"), new plGroupAttribute("Brakes")),
    PL_MEMBER_PROPERTY("HandbrakeTorque", m_fHandbrakeTorque)->AddAttributes(new plDefaultValueAttribute(0.0f), new plClampValueAttribute(0.0f, plVariant()), new plSuffixAttribute(" Nm")),
    PL_MEMBER_PROPERTY("LongitudinalGrip", m_fLongitudinalGrip)->AddAttributes(new plDefaultValueAttribute(1.0f), new plClampValueAttribute(0.0f, 4.0f), new plGroupAttribute("Tyre")),
    PL_MEMBER_PROPERTY("LateralGrip", m_fLateralGrip)->AddAttributes(new plDefaultValueAttribute(1.0f), new plClampValueAttribute(0.0f, 4.0f)),
  }
  PL_END_PROPERTIES;
  PL_BEGIN_ATTRIBUTES
  {
    new plCategoryAttribute("Physics/Jolt/Vehicles"),
    new plCylinderVisualizerAttribute(plBasisAxis::PositiveY, "Width", "Radius", plColor::Orange),
    new plDirectionVisualizerAttribute(plBasisAxis::PositiveZ, 1.0f, plColor::YellowGreen, nullptr, "SuspensionMaxLength"),
  }
  PL_END_ATTRIBUTES;
}
PL_END_COMPONENT_TYPE;
// clang-format on

plJoltVehicleWheelComponent::plJoltVehicleWheelComponent() = default;
plJoltVehicleWheelComponent::~plJoltVehicleWheelComponent() = default;

void plJoltVehicleWheelComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();

  s << m_fRadius;
  s << m_fWidth;
  s << m_fInertia;
  s << m_fAngularDamping;
  s << m_iAxle;
  s << m_fSuspensionMinLength;
  s << m_fSuspensionMaxLength;
  s << m_fSuspensionPreload;
  s << m_fSuspensionFrequency;
  s << m_fSuspensionDamping;
  s << m_MaxSteerAngle;
  s << m_bDriven;
  s << m_fBrakeTorque;
  s << m_fHandbrakeTorque;
  s << m_fLongitudinalGrip;
  s << m_fLateralGrip;
}

void plJoltVehicleWheelComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);
  inout_stream.GetComponentTypeVersion(GetStaticRTTI());
  auto& s = inout_stream.GetStream();

  s >> m_fRadius;
  s >> m_fWidth;
  s >> m_fInertia;
  s >> m_fAngularDamping;
  s >> m_iAxle;
  s >> m_fSuspensionMinLength;
  s >> m_fSuspensionMaxLength;
  s >> m_fSuspensionPreload;
  s >> m_fSuspensionFrequency;
  s >> m_fSuspensionDamping;
  s >> m_MaxSteerAngle;
  s >> m_bDriven;
  s >> m_fBrakeTorque;
  s >> m_fHandbrakeTorque;
  s >> m_fLongitudinalGrip;
  s >> m_fLateralGrip;
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Vehicles_Implementation_JoltVehicleWheelComponent);
