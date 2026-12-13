#pragma once

#include <Core/Physics/SurfaceResource.h>
#include <Core/World/World.h>
#include <Foundation/Strings/HashedString.h>
#include <JoltPlugin/Declarations.h>
#include <JoltPlugin/JoltPluginDLL.h>

class plJoltVehicleWheelComponent;
class plJoltDynamicActorComponent;
class plJoltWorldModule;
struct plJoltVehicleFilters;

namespace JPH
{
  class VehicleConstraint;
  class VehicleConstraintSettings;
  class VehicleControllerSettings;
  class VehicleCollisionTester;
  class WheelSettings;
} // namespace JPH

/// \brief Sets the driver input of a vehicle. AI, script and the player input component all drive a vehicle through this message.
struct PL_JOLTPLUGIN_DLL plMsgVehicleDriverInput : public plMessage
{
  PL_DECLARE_MESSAGE_TYPE(plMsgVehicleDriverInput, plMessage);

  /// Throttle: 0 to 1 drives forward. With an automatic gearbox, below 0 selects reverse.
  float m_fForward = 0.0f;

  /// Steering: -1 is full left, 1 is full right.
  float m_fRight = 0.0f;

  /// Brake pedal, 0 to 1.
  float m_fBrake = 0.0f;

  /// Handbrake, 0 to 1. It acts on the wheels that have a handbrake torque.
  float m_fHandbrake = 0.0f;
};

/// \brief Which shape the wheels use to find the ground.
struct PL_JOLTPLUGIN_DLL plJoltVehicleWheelCollision
{
  using StorageType = plUInt8;

  enum Enum
  {
    Ray,      ///< A ray down the suspension. The cheapest, but the wheel can sink into edges and steps.
    Sphere,   ///< A sphere with the wheel radius is swept down the suspension.
    Cylinder, ///< A cylinder with the wheel radius and width is swept down the suspension. The most accurate.

    Default = Cylinder
  };
};

PL_DECLARE_REFLECTABLE_TYPE(PL_JOLTPLUGIN_DLL, plJoltVehicleWheelCollision);

/// \brief The state of one wheel, read after each physics step.
struct plJoltVehicleWheelState
{
  plComponentHandle m_hWheel;
  plGameObjectHandle m_hObject;

  /// The wheel centre at full droop and the wheel rotation, both in the chassis frame (without scale).
  plVec3 m_vRestPosition = plVec3::MakeZero();
  plQuat m_qRestRotation = plQuat::MakeIdentity();

  plInt32 m_iAxle = 0;
  bool m_bLeft = false;

  bool m_bContact = false;
  float m_fCompression = 0.0f;
  float m_fLongitudinalSlip = 0.0f;
  float m_fLateralSlip = 0.0f;
  float m_fAngularVelocity = 0.0f;
  float m_fContactFriction = 0.0f;
  float m_fLoad = 0.0f;
  float m_fAirTime = 0.0f;
  plSurfaceResourceHandle m_hContactSurface;
};

/// \brief One telemetry value that a vehicle publishes after each step.
struct plJoltVehicleTelemetryValue
{
  plHashedString m_sName;
  float m_fValue = 0.0f;
};

/// \brief Base class of the Jolt vehicles. It owns the Jolt vehicle constraint and everything all vehicle types share.
///
/// A vehicle sits on an object that also has a plJoltDynamicActorComponent (the chassis). Its wheels are child objects with a
/// plJoltVehicleWheelComponent each. The vehicle is built when the simulation starts and every wheel object is moved to its
/// simulated pose after each physics step, so a mesh under a wheel object turns, steers and follows the suspension.
///
/// Derived types add the controller: plJoltWheeledVehicleComponent for cars and trucks, plJoltMotorcycleComponent for motorcycles
/// and plJoltTrackedVehicleComponent for tanks.
class PL_JOLTPLUGIN_DLL plJoltVehicleComponent : public plComponent
{
  PL_DECLARE_ABSTRACT_COMPONENT_TYPE(plJoltVehicleComponent, plComponent);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

protected:
  virtual void OnSimulationStarted() override;
  virtual void OnDeactivated() override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltVehicleComponent

public:
  plJoltVehicleComponent();
  ~plJoltVehicleComponent();

  /// \brief How far the chassis may pitch or roll away from the world up direction. 180 degrees turns the limit off.
  plAngle m_MaxPitchRollAngle = plAngle::MakeFromDegree(60.0f); // [ property ]

  /// \brief The shape the wheels use to find the ground.
  plEnum<plJoltVehicleWheelCollision> m_WheelCollision; // [ property ]

  /// \brief The collision layer the wheels test against. Bodies on layers that do not collide with it are driven through.
  plUInt8 m_uiWheelCollisionLayer = 0; // [ property ]

  /// \brief Sends the telemetry (Vehicle.Speed, Vehicle.RPM, ...) as plMsgSetFloatParameter to this object and its children after
  /// every physics step, so that sound components under the vehicle can follow it.
  bool m_bPublishParameters = true; // [ property ]

  /// \brief Writes the same telemetry values into a blackboard found on this object or one of its parents.
  bool m_bWriteToBlackboard = false; // [ property ]

  /// \brief The name of the blackboard to write to. Empty takes the nearest one.
  plHashedString m_sBlackboardName; // [ property ]

  void SetBlackboardName(const char* szName) { m_sBlackboardName.Assign(szName); } // [ property ]
  const char* GetBlackboardName() const { return m_sBlackboardName.GetData(); }   // [ property ]

  /// \brief A wheel whose slip is above this counts as skidding, which sends Vehicle.SkidStart and Vehicle.SkidEnd.
  float m_fSkidSlip = 0.3f; // [ property ]

  /// \brief Sets the driver input. It stays until the next call.
  ///
  /// \param fForward Throttle from 0 to 1. With an automatic gearbox, a negative value drives backwards.
  /// \param fRight Steering from -1 (full left) to 1 (full right).
  /// \param fBrake Brake pedal from 0 to 1.
  /// \param fHandbrake Handbrake from 0 to 1.
  void SetDriverInput(float fForward, float fRight, float fBrake, float fHandbrake); // [ scriptable ]

  float GetForwardInput() const { return m_fForwardInput; }     // [ scriptable ]
  float GetRightInput() const { return m_fRightInput; }         // [ scriptable ]
  float GetBrakeInput() const { return m_fBrakeInput; }         // [ scriptable ]
  float GetHandbrakeInput() const { return m_fHandbrakeInput; } // [ scriptable ]

  void OnMsgVehicleDriverInput(plMsgVehicleDriverInput& ref_msg); // [ msg handler ]

  /// \brief The speed along the chassis forward axis in m/s. Negative when driving backwards.
  float GetSpeed() const { return m_fSpeed; } // [ scriptable ]

  /// \brief The number of wheels the vehicle was built with.
  plUInt32 GetWheelCount() const { return m_Wheels.GetCount(); } // [ scriptable ]

  /// \brief Whether the wheel touches the ground.
  bool IsWheelInContact(plUInt32 uiWheel) const; // [ scriptable ]

  /// \brief How far the suspension is compressed: 0 at full droop, 1 against the bump stop.
  float GetWheelSuspensionCompression(plUInt32 uiWheel) const; // [ scriptable ]

  /// \brief The larger of the longitudinal slip ratio and the tangent of the lateral slip angle. Around 0.1 the tyre is at its
  /// grip limit, above 0.3 it skids.
  float GetWheelSlip(plUInt32 uiWheel) const; // [ scriptable ]

  /// \brief The wheel's rotation speed in rad/s, positive when rolling forward.
  float GetWheelAngularVelocity(plUInt32 uiWheel) const; // [ scriptable ]

  /// \brief The friction of the surface under the wheel, or 0 without contact.
  float GetWheelContactFriction(plUInt32 uiWheel) const; // [ scriptable ]

  /// \brief The surface under the wheel. Invalid without contact or when the ground has no surface.
  plSurfaceResourceHandle GetWheelContactSurface(plUInt32 uiWheel) const;

  /// \brief The object that carries the wheel component.
  plGameObjectHandle GetWheelObject(plUInt32 uiWheel) const;

  /// \brief The axle the vehicle put the wheel on, 0 being the front-most.
  plInt32 GetWheelAxle(plUInt32 uiWheel) const;

  /// \brief The largest slip over all wheels in contact. See GetWheelSlip().
  float GetMaxSlip() const { return m_fMaxSlip; } // [ scriptable ]

  /// \brief Whether the Jolt vehicle exists, which is the case while simulating with a valid setup.
  bool IsVehicleCreated() const { return m_pConstraint != nullptr; } // [ scriptable ]

  /// \brief Rebuilds the vehicle from the current properties of the vehicle and its wheels. Use it after changing properties while
  /// simulating. Wheel spin, engine speed and gear start from rest again.
  void RecreateVehicle(); // [ scriptable ]

  /// \brief Removes the vehicle from the simulation. The chassis keeps simulating as a plain body. Calling it twice does nothing.
  void DestroyVehicle(); // [ scriptable ]

  /// \brief Moves the vehicle to a new place and stops it: the chassis loses all velocity, and wheel spin, engine speed and gear start
  /// from rest again. Use it to reset a vehicle, since a dynamic actor does not follow changes to its object's transform.
  void Teleport(const plVec3& vGlobalPosition, const plQuat& qGlobalRotation); // [ scriptable ]

  /// \brief Removes the vehicle when its chassis body goes away.
  void OnJoltMsgDisconnectConstraints(plJoltMsgDisconnectConstraints& ref_msg); // [ msg handler ]

  /// \brief The Jolt constraint, for advanced uses. Null while the vehicle does not exist.
  JPH::VehicleConstraint* GetJoltConstraint() const { return m_pConstraint; }

protected:
  template <typename ComponentType>
  friend class plJoltVehicleComponentManager;

  /// \brief Called by the component manager before each physics update: applies Jolt.Vehicles.DebugThrottle, wakes the chassis
  /// when there is input, and calls PreStep(). Does nothing while the vehicle does not exist.
  void UpdatePreStep();

  /// \brief Whether the vehicle waits for something to happen in the next step even without driver input (a requested gear), so
  /// the chassis has to wake up.
  virtual bool HasPendingRequest() const { return false; }

  /// \brief Creates the controller settings and adds anything else the vehicle type needs (anti-roll bars). The wheels are already
  /// in inout_settings.mWheels and in m_Wheels, in the same order.
  virtual JPH::VehicleControllerSettings* CreateControllerSettings(JPH::VehicleConstraintSettings& inout_settings) = 0;

  /// \brief Creates the Jolt settings of one wheel. The base fills in the placement afterwards.
  virtual JPH::WheelSettings* CreateWheelSettings(const plJoltVehicleWheelComponent& wheel, const plJoltVehicleWheelState& state) = 0;

  /// \brief Called before each physics update, on the main thread. Copies the driver input into the controller.
  virtual void PreStep() = 0;

  /// \brief Called after each physics update, on the main thread, once the wheel states were read.
  virtual void PostStepController(plTime deltaTime) = 0;

  /// \brief Fills the telemetry values that are published after each step (name, value).
  virtual void GetTelemetry(plHybridArray<plJoltVehicleTelemetryValue, 8>& out_values) const;

  /// \brief The text shown above the vehicle with Jolt.DebugDraw.Vehicles.
  virtual void BuildDebugText(plStringBuilder& out_sText) const;

  void CreateVehicle();
  void PostStep(plTime deltaTime);
  void UpdateWheelObjects();
  void PublishTelemetry();
  void SendEvent(const plHashedString& sEvent, const plVariant& value);
  void DebugDraw();
  void WakeUp();

  plJoltDynamicActorComponent* FindChassisActor() const;

  JPH::VehicleConstraint* m_pConstraint = nullptr;
  plUniquePtr<plJoltVehicleFilters> m_pFilters;
  plComponentHandle m_hChassisActor;
  plUInt32 m_uiChassisBodyID = plInvalidIndex;

  plHybridArray<plJoltVehicleWheelState, 4> m_Wheels;

  float m_fForwardInput = 0.0f;
  float m_fRightInput = 0.0f;
  float m_fBrakeInput = 0.0f;
  float m_fHandbrakeInput = 0.0f;

  float m_fSpeed = 0.0f;
  float m_fMaxSlip = 0.0f;
  bool m_bSkidding = false;
};

/// \brief The component manager of every vehicle type. The Jolt world module calls it before and after each physics update.
template <typename ComponentType>
class plJoltVehicleComponentManager : public plComponentManager<ComponentType>
{
public:
  using SUPER = plComponentManager<ComponentType>;

  plJoltVehicleComponentManager(plWorld* pWorld)
    : SUPER(pWorld)
  {
  }

  /// \brief Called by the Jolt world module before it starts the physics update.
  void UpdateVehiclesPreStep()
  {
    for (auto it = this->GetComponents(0); it.IsValid(); it.Next())
    {
      ComponentType* pVehicle = it;
      pVehicle->UpdatePreStep();
    }
  }

  /// \brief Called by the Jolt world module after the physics update finished and the bodies were written back.
  void UpdateVehiclesPostStep(plTime deltaTime)
  {
    for (auto it = this->GetComponents(0); it.IsValid(); it.Next())
    {
      ComponentType* pVehicle = it;
      if (pVehicle->IsActiveAndSimulating() && pVehicle->m_pConstraint != nullptr)
        pVehicle->PostStep(deltaTime);
    }
  }
};
