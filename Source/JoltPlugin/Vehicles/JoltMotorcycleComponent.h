#pragma once

#include <JoltPlugin/Vehicles/JoltWheeledVehicleComponent.h>

using plJoltMotorcycleComponentManager = plJoltVehicleComponentManager<class plJoltMotorcycleComponent>;

/// \brief A motorcycle: a wheeled vehicle on two wheels that keeps itself upright and leans into turns.
///
/// It is set up like a plJoltWheeledVehicleComponent, with one front wheel that steers and one driven rear wheel, both on the
/// chassis centre line. A lean controller balances the chassis: it leans the motorcycle so that the turn does not tip it over,
/// and limits the steering at speed to what it can lean for.
///
/// Leave Max Pitch Roll Angle on the vehicle above Max Lean Angle, or the roll limit stops the lean.
class PL_JOLTPLUGIN_DLL plJoltMotorcycleComponent : public plJoltWheeledVehicleComponent
{
  PL_DECLARE_COMPONENT_TYPE(plJoltMotorcycleComponent, plJoltWheeledVehicleComponent, plJoltMotorcycleComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltMotorcycleComponent

public:
  plJoltMotorcycleComponent();
  ~plJoltMotorcycleComponent();

  /// \brief How far the motorcycle may lean into a turn.
  plAngle m_MaxLeanAngle = plAngle::MakeFromDegree(45.0f); // [ property ]

  /// \brief The stiffness of the spring that leans the chassis to the angle the turn needs.
  float m_fLeanSpringConstant = 5000.0f; // [ property ]

  /// \brief The damping of the lean spring. Each physics step uses at most half of roll inertia / time step, the most that stays
  /// stable, so a light chassis gets less damping than set here.
  float m_fLeanSpringDamping = 1000.0f; // [ property ]

  /// \brief How much the lean angle is smoothed: 0 follows the turn at once, values towards 1 lean in more slowly.
  float m_fLeanSmoothing = 0.8f; // [ property ]

  /// \brief The current lean angle: the roll of the chassis away from the world up direction, positive when leaning right.
  plAngle GetLeanAngle() const { return m_LeanAngle; }

  /// \brief The lean angle in degrees, for scripts.
  float GetLeanAngleDegrees() const { return m_LeanAngle.GetDegree(); } // [ scriptable ]

protected:
  virtual JPH::VehicleControllerSettings* CreateControllerSettings(JPH::VehicleConstraintSettings& inout_settings) override;
  virtual void PostStepController(plTime deltaTime) override;
  virtual void GetTelemetry(plHybridArray<plJoltVehicleTelemetryValue, 8>& out_values) const override;
  virtual void BuildDebugText(plStringBuilder& out_sText) const override;

  plAngle m_LeanAngle;
};
