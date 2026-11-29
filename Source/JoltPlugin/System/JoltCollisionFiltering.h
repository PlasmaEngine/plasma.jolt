#pragma once

#include <Core/Interfaces/PhysicsWorldModule.h>
#include <Foundation/Basics.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <JoltPlugin/CharacterCloth/JoltClothDeclarations.h>
#include <JoltPlugin/JoltPluginDLL.h>
#include <Jolt/Physics/Body/BodyFilter.h>

class plCollisionFilterConfig;

namespace JPH
{
  using ObjectLayer = plUInt16;
} // namespace JPH

enum class plJoltBroadphaseLayer : plUInt8
{
  Static,
  Dynamic,
  Query,
  Trigger,
  Character,
  Ragdoll,
  Rope,
  Cloth,
  Debris,

  /// Body shapes that only character cloth collides with. There is no plPhysicsShapeType for it, so queries never find them.
  ClothCollider,

  ENUM_COUNT
};

namespace plJoltCollisionFiltering
{
  /// \brief Constructs the JPH::ObjectLayer value from the desired collision group index and the broadphase into which the object shall be sorted
  PL_JOLTPLUGIN_DLL JPH::ObjectLayer ConstructObjectLayer(plUInt8 uiCollisionGroup, plJoltBroadphaseLayer broadphase);

  /// \brief Returns the (hard-coded) collision mask that determines which other broad-phases to collide with.
  PL_JOLTPLUGIN_DLL plUInt32 GetBroadphaseCollisionMask(plJoltBroadphaseLayer broadphase);

  /// \brief The object layer of a character cloth soft body.
  ///
  /// Such a body is stepped by its component and never added to the physics system, so the layer is not part of any
  /// broadphase. It only tells the filters what the garment collides with when it gathers its colliders.
  PL_JOLTPLUGIN_DLL JPH::ObjectLayer ConstructCharacterClothLayer(plUInt8 uiCollisionGroup, plJoltClothWorldCollision::Enum worldCollision);

  PL_JOLTPLUGIN_DLL bool IsCharacterClothLayer(JPH::ObjectLayer layer);

}; // namespace plJoltCollisionFiltering


class PL_JOLTPLUGIN_DLL plJoltObjectToBroadphaseLayer final : public JPH::BroadPhaseLayerInterface
{
public:
  virtual plUInt32 GetNumBroadPhaseLayers() const override;

  virtual JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override;

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
  virtual const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override;
#endif
};

class PL_JOLTPLUGIN_DLL plJoltBroadPhaseLayerFilter final : public JPH::BroadPhaseLayerFilter
{
public:
  plJoltBroadPhaseLayerFilter(plBitflags<plPhysicsShapeType> shapeTypes)
  {
    // cloth colliders have no shape type, and no query may find them
    m_uiCollisionMask = shapeTypes.GetValue() & ~PL_BIT(static_cast<plUInt32>(plJoltBroadphaseLayer::ClothCollider));
  }

  plUInt32 m_uiCollisionMask = 0;

  virtual bool ShouldCollide(JPH::BroadPhaseLayer inLayer) const override
  {
    return (PL_BIT(static_cast<plUInt8>(inLayer)) & m_uiCollisionMask) != 0;
  }
};

class PL_JOLTPLUGIN_DLL plJoltObjectLayerFilter final : public JPH::ObjectLayerFilter
{
public:
  plUInt32 m_uiCollisionLayer = 0;

  plJoltObjectLayerFilter(plUInt32 uiCollisionLayer)
    : m_uiCollisionLayer(uiCollisionLayer)
  {
  }

  virtual bool ShouldCollide(JPH::ObjectLayer inLayer) const override;
};

class PL_JOLTPLUGIN_DLL plJoltObjectVsBroadPhaseLayerFilter final : public JPH::ObjectVsBroadPhaseLayerFilter
{
public:
  plJoltObjectVsBroadPhaseLayerFilter() = default;

  virtual bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override;
};

class PL_JOLTPLUGIN_DLL plJoltObjectLayerPairFilter final : public JPH::ObjectLayerPairFilter
{
public:
  plJoltObjectLayerPairFilter() = default;

  virtual bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::ObjectLayer inLayer2) const override;
};

class PL_JOLTPLUGIN_DLL plJoltBodyFilter final : public JPH::BodyFilter
{
public:
  plUInt32 m_uiObjectFilterIDToIgnore = plInvalidIndex - 1;

  plJoltBodyFilter(plUInt32 uiBodyFilterIdToIgnore = plInvalidIndex - 1)
    : m_uiObjectFilterIDToIgnore(uiBodyFilterIdToIgnore)
  {
  }

  void ClearFilter()
  {
    m_uiObjectFilterIDToIgnore = plInvalidIndex - 1;
  }

  virtual bool ShouldCollideLocked(const JPH::Body& body) const override
  {
    return body.GetCollisionGroup().GetGroupID() != m_uiObjectFilterIDToIgnore;
  }
};
