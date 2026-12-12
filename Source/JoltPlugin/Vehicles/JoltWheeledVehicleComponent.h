#pragma once

#include <JoltPlugin/Vehicles/JoltVehicleComponent.h>

class PL_JOLTPLUGIN_DLL plJoltWheeledVehicleComponentManager : public plComponentManager<class plJoltWheeledVehicleComponent>
{
public:
  using SUPER = plComponentManager<plJoltWheeledVehicleComponent>;

  plJoltWheeledVehicleComponentManager(plWorld* pWorld);
  ~plJoltWheeledVehicleComponentManager();

private:
  friend class plJoltWorldModule;

  /// \brief Called by the Jolt world module before it starts the physics update.
  void UpdateVehiclesPreStep();

  /// \brief Called by the Jolt world module after the physics update finished and the bodies were written back.
  void UpdateVehiclesPostStep(plTime deltaTime);
};

/// \brief A car or truck: an engine, a gearbox and differentials that drive some of its wheels.
///
/// The vehicle goes on the chassis object, which needs a plJoltDynamicActorComponent. A low custom centre of mass on that actor
/// keeps the car from rolling over. Each wheel is a child object with a plJoltVehicleWheelComponent; which wheels are driven,
/// steer or take the handbrake is set on the wheels.
///
/// The engine's torque goes through the gearbox and then to one differential per axle that has driven wheels. Axle Torque
/// Shares splits the torque between those axles.
///
/// Drive it with SetDriverInput(), plMsgVehicleDriverInput or a plJoltVehiclePlayerInputComponent.
class PL_JOLTPLUGIN_DLL plJoltWheeledVehicleComponent : public plJoltVehicleComponent
{
  PL_DECLARE_COMPONENT_TYPE(plJoltWheeledVehicleComponent, plJoltVehicleComponent, plJoltWheeledVehicleComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltWheeledVehicleComponent

public:
  plJoltWheeledVehicleComponent();
  ~plJoltWheeledVehicleComponent();

  // Engine

  float m_fMaxTorque = 500.0f;           // [ property ] N m
  float m_fMinRPM = 1000.0f;             // [ property ]
  float m_fMaxRPM = 6000.0f;             // [ property ]

  /// \brief The torque curve: x is the engine speed as a fraction of Max RPM, y the fraction of Max Torque. Empty uses the default
  /// curve (0.8 at 0, 1.0 at 0.66, 0.8 at 1).
  plDynamicArray<plVec2> m_TorqueCurve;  // [ property ]

  float m_fEngineInertia = 0.5f;         // [ property ] kg m^2
  float m_fEngineAngularDamping = 0.2f;  // [ property ]

  // Gearbox

  /// \brief Whether the gearbox shifts on its own. Without it, ShiftUp(), ShiftDown() and SetGear() select the gear.
  bool m_bAutomatic = true; // [ property ]

  plDynamicArray<float> m_GearRatios;        // [ property ]
  plDynamicArray<float> m_ReverseGearRatios; // [ property ]

  float m_fShiftUpRPM = 4000.0f;         // [ property ] automatic only
  float m_fShiftDownRPM = 2000.0f;       // [ property ] automatic only
  float m_fSwitchTime = 0.5f;            // [ property ] s, automatic only
  float m_fClutchReleaseTime = 0.3f;     // [ property ] s, automatic only
  float m_fSwitchLatency = 0.5f;         // [ property ] s, automatic only
  float m_fClutchStrength = 10.0f;       // [ property ]

  // Drivetrain

  float m_fDifferentialRatio = 3.42f;    // [ property ]

  /// \brief Max / min wheel speed on one axle before the torque goes to the slower wheel. Large values make an open differential.
  float m_fLimitedSlipRatio = 1.4f;      // [ property ]

  /// \brief Max / min average wheel speed between axles before the torque goes to the slower axle.
  float m_fAxleLimitedSlipRatio = 1.4f;  // [ property ]

  /// \brief How the engine torque is split between the driven axles, front axle first. Empty or missing entries share evenly.
  plDynamicArray<float> m_AxleTorqueShares; // [ property ]

  // Stability

  /// \brief The stiffness of the anti-roll bar on every axle that has a left and a right wheel (N/m of difference in suspension
  /// travel). 0 turns them off.
  float m_fAntiRollStiffness = 1000.0f;  // [ property ]

  // Manual gearbox

  /// \brief Selects the next higher gear. Does nothing with an automatic gearbox.
  void ShiftUp(); // [ scriptable ]

  /// \brief Selects the next lower gear, going through neutral (0) into reverse (-1). Does nothing with an automatic gearbox.
  void ShiftDown(); // [ scriptable ]

  /// \brief Selects a gear: -1 and below are the reverse gears, 0 is neutral, 1 and up the forward gears. Does nothing with an
  /// automatic gearbox.
  void SetGear(plInt32 iGear); // [ scriptable ]

  // Telemetry

  float GetEngineRPM() const { return m_fEngineRPM; }   // [ scriptable ]
  plInt32 GetCurrentGear() const { return m_iGear; }     // [ scriptable ]
  float GetClutchFriction() const { return m_fClutch; } // [ scriptable ]
  bool IsSwitchingGear() const { return m_bSwitchingGear; } // [ scriptable ]

protected:
  virtual JPH::VehicleControllerSettings* CreateControllerSettings(JPH::VehicleConstraintSettings& inout_settings) override;
  virtual JPH::WheelSettings* CreateWheelSettings(const plJoltVehicleWheelComponent& wheel, const plJoltVehicleWheelState& state) override;
  virtual void PreStep() override;
  virtual void PostStepController(plTime deltaTime) override;
  virtual void GetTelemetry(plHybridArray<plJoltVehicleTelemetryValue, 8>& out_values) const override;
  virtual void BuildDebugText(plStringBuilder& out_sText) const override;

  plInt32 m_iRequestedGear = 0;
  bool m_bGearRequested = false;

  float m_fEngineRPM = 0.0f;
  plInt32 m_iGear = 0;
  float m_fClutch = 1.0f;
  bool m_bSwitchingGear = false;
};
