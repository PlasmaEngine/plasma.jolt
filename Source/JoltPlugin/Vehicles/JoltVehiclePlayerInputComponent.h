#pragma once

#include <Core/World/World.h>
#include <Foundation/Strings/HashedString.h>
#include <JoltPlugin/JoltPluginDLL.h>

class plJoltVehicleComponent;
class plInputComponent;

using plJoltVehiclePlayerInputComponentManager = plComponentManagerSimple<class plJoltVehiclePlayerInputComponent, plComponentUpdateType::WhenSimulating>;

/// \brief Lets a player drive a Jolt vehicle with the actions of an input action map.
///
/// Put it on the vehicle (or a child of it) next to, or under, a plInputComponent. Every frame it reads the throttle, brake, steering
/// and handbrake actions from that input component and sends them to the vehicle with SetDriverInput().
///
/// Steering moves towards the stick or key position at Steer Speed and back to the centre at Steer Return Speed, so keyboard steering
/// is not all-or-nothing. With Auto Reverse, holding the brake while the vehicle stands still drives it backwards, and throttle while
/// it rolls backwards brakes first. With a manual gearbox, Shift Up and Shift Down select the gears.
class PL_JOLTPLUGIN_DLL plJoltVehiclePlayerInputComponent : public plComponent
{
  PL_DECLARE_COMPONENT_TYPE(plJoltVehiclePlayerInputComponent, plComponent, plJoltVehiclePlayerInputComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

protected:
  virtual void OnDeactivated() override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltVehiclePlayerInputComponent

public:
  plJoltVehiclePlayerInputComponent();
  ~plJoltVehiclePlayerInputComponent();

  plHashedString m_sThrottleAction;   // [ property ]
  plHashedString m_sBrakeAction;      // [ property ]
  plHashedString m_sSteerLeftAction;  // [ property ]
  plHashedString m_sSteerRightAction; // [ property ]
  plHashedString m_sHandbrakeAction;  // [ property ]
  plHashedString m_sShiftUpAction;    // [ property ]
  plHashedString m_sShiftDownAction;  // [ property ]

  /// \brief Inputs below this are treated as zero.
  float m_fDeadZone = 0.05f; // [ property ]

  /// \brief How fast the steering follows the input, in full lock per second.
  float m_fSteerSpeed = 4.0f; // [ property ]

  /// \brief How fast the steering returns to the centre once the input is released, in full lock per second.
  float m_fSteerReturnSpeed = 6.0f; // [ property ]

  /// \brief Brake while standing still drives backwards (automatic gearbox only).
  bool m_bAutoReverse = true; // [ property ]

  /// \brief Turns raw action values into driver input for the vehicle and applies it. Update() calls it with the values of the input
  /// component; tests and replays can call it directly.
  ///
  /// \param fThrottle 0 to 1.
  /// \param fBrake 0 to 1.
  /// \param fSteer -1 (left) to 1 (right).
  /// \param fHandbrake 0 to 1.
  void ApplyActionValues(float fThrottle, float fBrake, float fSteer, float fHandbrake, bool bShiftUp, bool bShiftDown, plTime deltaTime);

  /// \brief The current, smoothed steering value.
  float GetSteering() const { return m_fSteer; } // [ scriptable ]

  void SetThrottleAction(const char* sz) { m_sThrottleAction.Assign(sz); }
  const char* GetThrottleAction() const { return m_sThrottleAction.GetData(); }
  void SetBrakeAction(const char* sz) { m_sBrakeAction.Assign(sz); }
  const char* GetBrakeAction() const { return m_sBrakeAction.GetData(); }
  void SetSteerLeftAction(const char* sz) { m_sSteerLeftAction.Assign(sz); }
  const char* GetSteerLeftAction() const { return m_sSteerLeftAction.GetData(); }
  void SetSteerRightAction(const char* sz) { m_sSteerRightAction.Assign(sz); }
  const char* GetSteerRightAction() const { return m_sSteerRightAction.GetData(); }
  void SetHandbrakeAction(const char* sz) { m_sHandbrakeAction.Assign(sz); }
  const char* GetHandbrakeAction() const { return m_sHandbrakeAction.GetData(); }
  void SetShiftUpAction(const char* sz) { m_sShiftUpAction.Assign(sz); }
  const char* GetShiftUpAction() const { return m_sShiftUpAction.GetData(); }
  void SetShiftDownAction(const char* sz) { m_sShiftDownAction.Assign(sz); }
  const char* GetShiftDownAction() const { return m_sShiftDownAction.GetData(); }

protected:
  friend plJoltVehiclePlayerInputComponentManager;

  void Update();

  plJoltVehicleComponent* FindVehicle() const;
  plInputComponent* FindInput() const;

  float m_fSteer = 0.0f;
};
