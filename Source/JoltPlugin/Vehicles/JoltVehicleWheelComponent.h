#pragma once

#include <Core/World/World.h>
#include <JoltPlugin/JoltPluginDLL.h>

using plJoltVehicleWheelComponentManager = plComponentManager<class plJoltVehicleWheelComponent>;

/// \brief One wheel of a Jolt vehicle.
///
/// Put it on a child object of the vehicle's chassis, at the wheel centre with the suspension at full droop (Max Length). The
/// object's X axis is the rolling direction and its Y axis the axle. While simulating, the vehicle moves this object every
/// frame to the simulated wheel pose: spin, steering and suspension travel. A wheel mesh is simply another component on it,
/// or a child of it.
///
/// The wheel holds everything that belongs to one corner of the car: size, suspension, steering, brakes, grip and whether
/// the engine drives it. Front-, rear- and all-wheel drive follow from which wheels have Driven ticked.
class PL_JOLTPLUGIN_DLL plJoltVehicleWheelComponent : public plComponent
{
  PL_DECLARE_COMPONENT_TYPE(plJoltVehicleWheelComponent, plComponent, plJoltVehicleWheelComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltVehicleWheelComponent

public:
  plJoltVehicleWheelComponent();
  ~plJoltVehicleWheelComponent();

  float m_fRadius = 0.35f;                 // [ property ]
  float m_fWidth = 0.25f;                  // [ property ]
  float m_fInertia = 0.9f;                 // [ property ] kg m^2
  float m_fAngularDamping = 0.2f;          // [ property ]

  /// \brief Which axle the wheel is on. -1 groups the wheels by their position along the chassis forward axis.
  plInt8 m_iAxle = -1; // [ property ]

  float m_fSuspensionMinLength = 0.3f;     // [ property ] m, from the attachment point to the wheel centre, fully compressed
  float m_fSuspensionMaxLength = 0.5f;     // [ property ] m, fully extended
  float m_fSuspensionPreload = 0.0f;       // [ property ] m
  float m_fSuspensionFrequency = 1.5f;     // [ property ] Hz
  float m_fSuspensionDamping = 0.5f;       // [ property ] damping ratio

  plAngle m_MaxSteerAngle = plAngle::MakeFromDegree(0.0f); // [ property ]

  /// \brief Whether the engine drives this wheel.
  bool m_bDriven = true; // [ property ]

  float m_fBrakeTorque = 1500.0f;          // [ property ] N m
  float m_fHandbrakeTorque = 0.0f;         // [ property ] N m

  float m_fLongitudinalGrip = 1.0f;        // [ property ] scales the tyre's forward friction curve
  float m_fLateralGrip = 1.0f;             // [ property ] scales the tyre's sideways friction curve

  /// \brief The suspension length at full droop, which is how far the visualizer draws the travel.
  float GetSuspensionTravel() const { return m_fSuspensionMaxLength; }
};
