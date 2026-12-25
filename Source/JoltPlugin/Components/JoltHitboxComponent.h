#pragma once

#include <Core/ResourceManager/ResourceHandle.h>
#include <Core/World/Component.h>
#include <Core/World/World.h>
#include <JoltPlugin/JoltPluginDLL.h>
#include <JoltPlugin/Utilities/JoltSeveredJoints.h>

struct plMsgAnimationPoseUpdated;

using plSkeletonResourceHandle = plTypedResourceHandle<class plSkeletonResource>;

using plJoltHitboxComponentManager = plComponentManager<class plJoltHitboxComponent>;

/// \brief Adds physics shapes to an animated character for hit detection.
///
/// Attach this component to an animated mesh, to give it a physical representation.
/// The shapes for each bone are defined through the skeleton.
///
/// Typically these shapes are "query shapes" only, meaning they don't participate in the physical simulation,
/// so they won't push other objects aside.
/// They can only be detected through raycasts and scene queries (assuming those queries have the plPhysicsShapeType::Query flag set).
class PL_JOLTPLUGIN_DLL plJoltHitboxComponent : public plComponent
{
  PL_DECLARE_COMPONENT_TYPE(plJoltHitboxComponent, plComponent, plJoltHitboxComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

protected:
  virtual void OnSimulationStarted() override;
  virtual void OnDeactivated() override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltHitboxComponent

public:
  plJoltHitboxComponent();
  ~plJoltHitboxComponent();

  /// \brief The same object filter ID is assigned to all hit shapes.
  plUInt32 GetObjectFilterID() const { return m_uiObjectFilterID; } // [ scriptable ]

  /// \brief If true, shapes can only be detected with raycasts and scene queries. If false, they will be kinematic objects in the simulation and push other rigid bodies aside.
  bool m_bQueryShapeOnly = true; // [ property ]

  /// \brief At which interval to update the hitbox transforms. Set to zero for full updates every frame.
  plTime m_UpdateThreshold; // [ property ]

  /// \brief Updates the shape transforms to conform with the new pose, but only if the update threshold was exceeded.
  void OnAnimationPoseUpdated(plMsgAnimationPoseUpdated& ref_msg); // [ msg handler ]

  /// \brief Destroys the current shape objects and creates new ones.
  ///
  /// This can be used to update the shapes when for example the object was scaled.
  /// Be aware that all child objects that were attached to the previous physics shape objects will
  /// be deleted as well. So any 'attachments' will disappear.
  void RecreatePhysicsShapes(); // [ scriptable ]

  /// \brief Uses the shapes of this skeleton instead of those of the animated mesh's skeleton.
  ///
  /// It must have the same joints as the mesh's skeleton, for example one from plJoltSkeletonFitter.
  /// If the shapes exist already, call RecreatePhysicsShapes() afterwards. The skeleton is not serialized.
  void SetSkeleton(const plSkeletonResourceHandle& hSkeleton);

  /// \brief Replaces the list of joints at which the character lost a limb. Everything below such a joint is gone as well.
  ///
  /// Severed limbs have no shapes, so raycasts and scene queries pass through. Joints that are not in the list anymore get their
  /// shapes back with the next pose. All other shapes stay as they are.
  ///
  /// This can be called at any time and the list is kept when the component is deactivated and activated again.
  void SetSeveredJoints(plArrayPtr<const plHashedString> joints);
  plArrayPtr<const plHashedString> GetSeveredJoints() const { return m_SeveredJoints.GetJoints(); }

  /// \brief Adds one joint to the severed joints. See SetSeveredJoints().
  void SeverJoint(const plHashedString& sJointName); // [ scriptable ]

  /// \brief Gives the character all its limbs back.
  void ClearSeveredJoints(); // [ scriptable ]

  /// \brief Whether the joint itself or any joint above it is severed.
  bool IsJointSevered(const plHashedString& sJointName) const; // [ scriptable ]

protected:
  void CreatePhysicsShapes(const plSkeletonResourceHandle& hSkeleton);
  void DestroyPhysicsShapes();

  struct Shape
  {
    plUInt16 m_uiAttachedToBone = 0xFFFF;
    plVec3 m_vOffsetPos;
    plQuat m_qOffsetRot;

    plGameObjectHandle m_hActorObject;

    plUInt32 m_uiGeometryIndex = plInvalidIndex;
    plHashedString m_sJoint;
  };

  /// Shared by all hit shapes. The component creates and frees it, the actors only use it.
  plUInt32 m_uiObjectFilterID = plInvalidIndex;
  plTime m_LastUpdate;
  plDynamicArray<Shape> m_Shapes;

private:
  void Reflection_SetSeveredJoints(const plVariantArray& joints); // [ scriptable ]

  plSkeletonResourceHandle FindSkeleton() const;
  void UpdateSeveredShapes();
  bool HasShapeForGeometry(plUInt32 uiGeometryIndex) const;
  bool IsPoseOfShapes(const plMsgAnimationPoseUpdated& msg) const;

  plSkeletonResourceHandle m_hSkeleton;
  plJoltSeveredJoints m_SeveredJoints;
};
