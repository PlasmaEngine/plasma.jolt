#pragma once

#include <Core/ResourceManager/ResourceHandle.h>
#include <Foundation/Math/Transform.h>
#include <Foundation/Types/ArrayPtr.h>
#include <JoltPlugin/JoltPluginDLL.h>

class plGameObject;
class plJoltDynamicActorComponent;

using plSurfaceResourceHandle = plTypedResourceHandle<class plSurfaceResource>;

/// \brief Describes a limb that was cut off and moves on its own.
struct PL_JOLTPLUGIN_DLL plJoltLooseLimbDesc
{
  /// The smallest convex shape around these points collides. In the space of the limb's mesh, at least 4 and at most 256.
  plArrayPtr<const plVec3> m_Points;

  /// Moves the limb from its mesh space to where it starts in the world.
  plTransform m_StartTransform = plTransform::MakeIdentity();

  plVec3 m_vLinearVelocity = plVec3::MakeZero();  ///< Of the center of mass, in world space.
  plVec3 m_vAngularVelocity = plVec3::MakeZero(); ///< Radians per second, in world space.

  float m_fMass = 0.0f; ///< Kilograms, for the entire limb. Zero makes it as heavy as water.

  plUInt8 m_uiCollisionLayer = 0;
  plSurfaceResourceHandle m_hSurface;
};

/// \brief Turns a game object into a physically simulated loose limb.
class PL_JOLTPLUGIN_DLL plJoltLooseLimb
{
public:
  /// \brief Moves the object to the start transform and adds a dynamic actor and its shape to it.
  ///
  /// The limb collides with the world, dynamic objects and ragdolls, but it neither blocks nor pushes characters.
  /// The body is created when the actor's simulation starts, until then the actor can be adjusted further.
  ///
  /// Fails when the points or the transform are not valid, and leaves the object unchanged then.
  static plResult SetUp(plGameObject& ref_object, const plJoltLooseLimbDesc& desc, plJoltDynamicActorComponent** out_pActor = nullptr);

  /// \brief Brings a limb back that was pushed through a floor or wall. Triangle meshes hold nothing that is behind them.
  ///
  /// Call it once per frame, before the simulation of the frame starts. ref_vMiddle is where the middle of the limb was seen
  /// outside last, in world space.
  static void KeepOutside(plGameObject& ref_object, plVec3& ref_vMiddle);
};
