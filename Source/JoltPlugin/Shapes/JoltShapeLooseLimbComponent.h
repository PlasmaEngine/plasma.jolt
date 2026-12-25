#pragma once

#include <JoltPlugin/Shapes/JoltShapeComponent.h>

using plJoltShapeLooseLimbComponentManager = plComponentManager<class plJoltShapeLooseLimbComponent>;

/// \brief The smallest convex shape around a set of points. Added by plJoltLooseLimb, not meant to be placed by hand.
class PL_JOLTPLUGIN_DLL plJoltShapeLooseLimbComponent : public plJoltShapeComponent
{
  PL_DECLARE_COMPONENT_TYPE(plJoltShapeLooseLimbComponent, plJoltShapeComponent, plJoltShapeLooseLimbComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltShapeComponent

protected:
  virtual void CreateShapes(plDynamicArray<plJoltSubShape>& out_Shapes, const plTransform& rootTransform, float fDensity, const plJoltMaterial* pMaterial) override;

  //////////////////////////////////////////////////////////////////////////
  // plJoltShapeLooseLimbComponent

public:
  plJoltShapeLooseLimbComponent();
  ~plJoltShapeLooseLimbComponent();

  /// \brief Sets the points, in the space of the owner object. Has no effect once the simulation of the actor started.
  void SetPoints(plArrayPtr<const plVec3> points);
  plArrayPtr<const plVec3> GetPoints() const { return m_Points; }

protected:
  void OnUpdateLocalBounds(plMsgUpdateLocalBounds& msg) const;

  plDynamicArray<plVec3> m_Points;
};
