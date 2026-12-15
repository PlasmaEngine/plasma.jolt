#pragma once

#include <JoltPlugin/Character/JoltCharacterControllerComponent.h>

struct plMsgApplyRootMotion;

using plJoltDefaultCharacterComponentManager = plComponentManager<class plJoltDefaultCharacterComponent>;

/// \brief An example character controller (CC) implementation build upon plJoltCharacterControllerComponent
///
/// This component implements typical behavior for an FPS type of game.
/// It is mainly meant as an example, as most games would rather implement their own CC to control the exact details.
///
/// It is also possible to derive from this component and override some virtual functions to just tweak the behavior of this
/// sample implementation, in case you only need minor tweaks.
class PL_JOLTPLUGIN_DLL plJoltDefaultCharacterComponent : public plJoltCharacterControllerComponent
{
  PL_DECLARE_COMPONENT_TYPE(plJoltDefaultCharacterComponent, plJoltCharacterControllerComponent, plJoltDefaultCharacterComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

protected:
  virtual void OnSimulationStarted() override;
  virtual void OnActivated() override;
  virtual void OnDeactivated() override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltCharacterControllerComponent

public:
  plJoltDefaultCharacterComponent();
  ~plJoltDefaultCharacterComponent();

  enum class GroundState : plUInt8
  {
    OnGround, ///< Character is touching the ground
    Sliding,  ///< Character is touching a steep surface and therefore slides downwards
    InAir,    ///< Character isn't touching any ground surface (may still touch a wall or ceiling)
  };

  /// How many degrees per second the character turns
  plAngle m_RotateSpeed = plAngle::MakeFromDegree(90.0f); // [ property ]

  /// The radius of the capsule shape
  float m_fShapeRadius = 0.25f;

  /// The total cylinder height when the character crouches.
  float m_fCylinderHeightCrouch = 0.9f;

  /// The total cylinder height when the character stands.
  float m_fCylinderHeightStand = 1.7f;

  /// The radius of the feet area, where it is checked whether the CC properly stands on the ground.
  float m_fFootRadius = 0.15f;

  /// Meters per second movement speed when crouching.
  float m_fWalkSpeedCrouching = 0.5f;

  /// Meters per second movement speed when standing.
  float m_fWalkSpeedStanding = 1.5f;

  /// Meters per second movement speed when standing and running.
  float m_fWalkSpeedRunning = 3.5f;

  /// The maximum step height that the CC can step up in a single frame.
  float m_fMaxStepUp = 0.25f;

  /// The maximum step height that the CC can step down in a single frame (without 'falling').
  float m_fMaxStepDown = 0.25f;

  /// The physics impulse to use for jumping.
  float m_fJumpImpulse = 5.0f;

  /// The surface interaction to spawn regularly when walking.
  plHashedString m_sWalkSurfaceInteraction; // [ property ]

  /// The surface type to use for interactions, when no other surface type is available.
  plSurfaceResourceHandle m_hFallbackWalkSurface; // [ property ]

  /// How far the CC has to walk for spawning another surface interaction
  float m_fWalkInteractionDistance = 1.0f; // [ property ]

  /// How far the CC has to run for spawning another surface interaction.
  float m_fRunInteractionDistance = 3.0f;                                                          // [ property ]

  void SetWalkSurfaceInteraction(const char* szName) { m_sWalkSurfaceInteraction.Assign(szName); } // [ property ]
  const char* GetWalkSurfaceInteraction() const { return m_sWalkSurfaceInteraction.GetData(); }    // [ property ]

  void SetFallbackWalkSurfaceFile(plStringView sFile);                                             // [ property ]
  plStringView GetFallbackWalkSurfaceFile() const;                                                 // [ property ]

  /// How fast to move while falling. The higher, the more "air control" the player has.
  float m_fAirSpeed = 2.5f; // [ property ]

  /// How much lateral motion to lose while falling.
  float m_fAirFriction = 0.5f; // [ property ]

  /// \brief Sets an object GUID for an object that is the 'head' (controls the camera).
  void SetHeadObjectReference(const char* szReference); // [ property ]

  /// \brief This message is used to steer the CC.
  void SetInputState(plMsgMoveCharacterController& ref_msg); // [ msg handler ]

  /// \brief Returns the current height of the entire capsule (crouching or standing).
  float GetCurrentCapsuleHeight() const;

  /// \brief Returns the current height of the cylindrical part of the capsule (crouching or standing).
  float GetCurrentCylinderHeight() const;

  /// \brief Returns the radius of the shape. This never changes at runtime.
  virtual float GetShapeRadius() const override;

  GroundState GetGroundState() const { return m_LastGroundState; }
  bool IsStandingOnGround() const { return m_LastGroundState == GroundState::OnGround; } // [ scriptable ]
  bool IsSlidingOnGround() const { return m_LastGroundState == GroundState::Sliding; }   // [ scriptable ]
  bool IsInAir() const { return m_LastGroundState == GroundState::InAir; }               // [ scriptable ]
  bool IsCrouching() const { return m_uiIsCrouchingBit; }                                // [ scriptable ]

  /// \brief Makes the CC jump during the next update (if possible)
  void Jump(); // [ scriptable ]

  /// \brief Sets the 'run' flag for the next update. Automatically reset by next frame.
  void Run(); // [ scriptable ]

  /// \brief Makes the CC crouch during the next update (if possible)
  void Crouch(); // [ scriptable ]

  /// \brief Sets the movement direction for the next update.
  ///
  /// Note: Values are typically in -1 to 1 range.
  /// The actual movement speed is configured elsewhere and depends on whether the CC crouches, jumps or runs.
  void Move(float fForward, float fRight); // [ scriptable ]

  /// \brief Sets the rotation amount for the next update.
  ///
  /// Note: The actual rotation speed is another property.
  void RotateZ(float fAmount); // [ scriptable ]

  /// Instantly teleports the character to the target position. Doesn't change its rotation.
  void TeleportCharacter(const plVec3& vGlobalFootPosition);

  /// \brief Throws the character with a velocity in metres per second, during the next update, as a jump pad does.
  ///
  /// The velocity is added to the character's own, or with bOverrideXY and bOverrideZ it replaces the sideways or
  /// the upward part of it. A launch lifts the character off the ground even where it could not jump.
  void LaunchCharacter(const plVec3& vVelocity, bool bOverrideXY, bool bOverrideZ); // [ scriptable ]

  /// \brief Adds a walking direction in world space for the next update, scaled by fScale.
  ///
  /// The direction is taken into the character's own frame; its upward part is ignored. What all calls of a frame add
  /// up to is limited to a length of one, together with Move(), and then multiplied by the walking speed.
  void AddMovementInput(const plVec3& vWorldDirection, float fScale); // [ scriptable ]

  /// \brief Turns the character immediately about its up axis by this many degrees. Positive turns right.
  ///
  /// Unlike RotateZ(), the amount is not multiplied by the rotation speed.
  void AddYawInput(float fDegrees); // [ scriptable ]

  /// \brief Immediately tilts the head object up (positive) or down by this many degrees.
  ///
  /// The tilt is kept between MaxHeadPitch up and down. Without a head object nothing tilts.
  void AddPitchInput(float fDegrees); // [ scriptable ]

  /// \brief How far the head object is tilted up (positive) or down, in degrees.
  float GetHeadPitch() const { return m_fHeadPitch; } // [ scriptable ]

  /// \brief Sets the head tilt angle in degrees directly.
  void SetHeadPitch(float fDegrees); // [ scriptable ]

  /// \brief Sets the standing walk speed in metres per second.
  void SetWalkSpeed(float fSpeed); // [ scriptable ]
  float GetWalkSpeed() const { return m_fWalkSpeedStanding; } // [ scriptable ]

  /// \brief Immediately clears horizontal and vertical velocity and pending input.
  void StopMovement(); // [ scriptable ]

  /// \brief Enables or disables character controller movement simulation.
  void SetMovementEnabled(bool bEnabled); // [ scriptable ]

  /// \brief Rotates the character around its up axis towards vTargetPos (clamped to fMaxTurnDeg when > 0).
  void FacePoint(const plVec3& vTargetPos, float fMaxTurnDeg); // [ scriptable ]

  /// \brief The character's velocity in metres per second, in world space, as it moved in the last update.
  plVec3 GetVelocity() const; // [ scriptable ]

  /// \brief The walking input of the last update in world space: its length is how far the stick or keys were pushed (0 to 1).
  ///
  /// Zero when nothing asked the character to walk. Animation logic reads it to tell starting and stopping from coasting.
  plVec3 GetMovementInput() const { return m_vLastMovementInput; } // [ scriptable ]

  struct Config
  {
    bool m_bAllowJump = true;
    bool m_bAllowCrouch = true;
    bool m_bApplyGroundVelocity = true;
    plVec3 m_vVelocity = plVec3::MakeZero();
    float m_fPushDownForce = 0;
    plHashedString m_sGroundInteraction;
    float m_fGroundInteractionDistanceThreshold = 1.0f;
    float m_fMaxStepUp = 0;
    float m_fMaxStepDown = 0;
  };

protected:
  void OnUpdateLocalBounds(plMsgUpdateLocalBounds& msg) const;
  virtual void OnApplyRootMotion(plMsgApplyRootMotion& msg);

  virtual void DetermineConfig(Config& out_inputs);

  virtual void UpdateCharacter() override;
  virtual void ApplyRotationZ();

  /// \brief Clears the input states to neutral values
  void ResetInputState();

  void ResetInternalState();

  /// \brief Creates a new shape with the given height (and fixed radius)
  virtual JPH::Ref<JPH::Shape> MakeNextCharacterShape() override;

  void ApplyCrouchState();
  void InteractWithSurfaces(const ContactPoint& contact, const Config& cfg);

  void StoreLateralVelocity();
  void ClampLateralVelocity();
  void ClampUpVelocity();
  void MoveHeadObject();
  void DebugVisualizations();

  void CheckFeet();

  GroundState m_LastGroundState = GroundState::InAir;

  plUInt8 m_uiInputJumpBit : 1;
  plUInt8 m_uiInputCrouchBit : 1;
  plUInt8 m_uiInputRunBit : 1;
  plUInt8 m_uiIsCrouchingBit : 1;
  plAngle m_InputRotateZ;
  plVec2 m_vInputDirection = plVec2::MakeZero();
  float m_fVelocityUp = 0.0f;
  float m_fNextCylinderHeight = 0;
  float m_fAccumulatedWalkDistance = 0.0f;
  plVec2 m_vVelocityLateral = plVec2::MakeZero();
  plTransform m_PreviousTransform;
  bool m_bFeetOnSolidGround = false;

  float m_fCurrentCylinderHeight = 0;

  float m_fHeadHeightOffset = 0.0f;
  float m_fHeadTargetHeight = 0.0f;
  plGameObjectHandle m_hHeadObject;

  plVec3 m_vAbsoluteRootMotion = plVec3::MakeZero();

  plUInt32 m_uiUserDataIndex = plInvalidIndex;
  plUInt32 m_uiJoltBodyID = plInvalidIndex;

  plUniquePtr<JPH::CharacterContactListener> m_pContactListener;

  // the launch for the next update (LaunchCharacter)
  plVec3 m_vLaunchVelocity = plVec3::MakeZero();
  bool m_bLaunchPending = false;
  bool m_bLaunchOverrideXY = false;
  bool m_bLaunchOverrideZ = false;

  // The head object's initial rotation and current tilt.
  plQuat m_qHeadBaseRotation = plQuat::MakeIdentity();
  float m_fHeadPitch = 0.0f;
  plAngle m_MaxHeadPitch = plAngle::MakeFromDegree(89.0f);
  plVec3 m_vLastMovementInput = plVec3::MakeZero();

private:
  const char* DummyGetter() const { return nullptr; }
};
