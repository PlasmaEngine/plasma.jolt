#pragma once

#include <JoltPlugin/Vehicles/JoltWheeledVehicleComponent.h>

using plJoltTrackedVehicleComponentManager = plJoltVehicleComponentManager<class plJoltTrackedVehicleComponent>;

/// \brief A tank: an engine and a gearbox that drive two tracks, one on each side, and steers by running them at different speeds.
///
/// It is set up like a plJoltWheeledVehicleComponent, with road wheels as child objects that each have a plJoltVehicleWheelComponent.
/// The wheels on the left of the chassis make up the left track and the ones on the right the right track. On each side the engine
/// turns the rearmost wheel that has Driven ticked (the rearmost wheel if none has), and the track turns the others at the same
/// speed. The wheels' steering, brake and handbrake settings are not used: the brakes act on the tracks.
///
/// Steering slows the inner track while driving. Steering without throttle turns the tank on the spot, the tracks running in
/// opposite directions.
class PL_JOLTPLUGIN_DLL plJoltTrackedVehicleComponent : public plJoltWheeledVehicleComponent
{
  PL_DECLARE_COMPONENT_TYPE(plJoltTrackedVehicleComponent, plJoltWheeledVehicleComponent, plJoltTrackedVehicleComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltTrackedVehicleComponent

public:
  plJoltTrackedVehicleComponent();
  ~plJoltTrackedVehicleComponent();

  /// \brief The moment of inertia of a track and its wheels, as seen on the driven wheel.
  float m_fTrackInertia = 10.0f; // [ property ] kg m^2

  /// \brief How quickly a track stops turning on its own.
  float m_fTrackAngularDamping = 0.5f; // [ property ]

  /// \brief The brake torque on the driven wheel of each track.
  float m_fTrackBrakeTorque = 15000.0f; // [ property ] N m

  /// \brief How much the inner track slows down at full steering while driving: 0 does not slow it, 1 nearly stops it.
  float m_fSteerStrength = 0.8f; // [ property ]

  /// \brief Below this throttle, steering turns the tank on the spot.
  float m_fPivotThreshold = 0.1f; // [ property ]

  /// \brief The speed of the left and right track in m/s at the track surface, positive when driving forward.
  float GetLeftTrackSpeed() const { return m_fTrackSpeed[0]; }  // [ scriptable ]
  float GetRightTrackSpeed() const { return m_fTrackSpeed[1]; } // [ scriptable ]

protected:
  virtual JPH::VehicleControllerSettings* CreateControllerSettings(JPH::VehicleConstraintSettings& inout_settings) override;
  virtual JPH::WheelSettings* CreateWheelSettings(const plJoltVehicleWheelComponent& wheel, const plJoltVehicleWheelState& state) override;
  virtual void PreStep() override;
  virtual void PostStepController(plTime deltaTime) override;
  virtual void GetTelemetry(plHybridArray<plJoltVehicleTelemetryValue, 8>& out_values) const override;
  virtual void BuildDebugText(plStringBuilder& out_sText) const override;

  float m_fTrackSpeed[2] = {0.0f, 0.0f};
  float m_fTrackRadius[2] = {0.0f, 0.0f};
};
