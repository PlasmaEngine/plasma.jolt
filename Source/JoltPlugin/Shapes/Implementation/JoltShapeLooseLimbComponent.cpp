#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/Messages/UpdateLocalBoundsMessage.h>
#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <JoltPlugin/Resources/JoltMaterial.h>
#include <JoltPlugin/Shapes/JoltShapeLooseLimbComponent.h>
#include <JoltPlugin/Utilities/JoltConversionUtils.h>

// clang-format off
PL_BEGIN_COMPONENT_TYPE(plJoltShapeLooseLimbComponent, 1, plComponentMode::Static)
{
  PL_BEGIN_ATTRIBUTES
  {
    new plHiddenAttribute(),
  }
  PL_END_ATTRIBUTES;
  PL_BEGIN_MESSAGEHANDLERS
  {
    PL_MESSAGE_HANDLER(plMsgUpdateLocalBounds, OnUpdateLocalBounds),
  }
  PL_END_MESSAGEHANDLERS;
}
PL_END_COMPONENT_TYPE;
// clang-format on

plJoltShapeLooseLimbComponent::plJoltShapeLooseLimbComponent() = default;
plJoltShapeLooseLimbComponent::~plJoltShapeLooseLimbComponent() = default;

void plJoltShapeLooseLimbComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);

  inout_stream.GetStream().WriteArray(m_Points).IgnoreResult();
}

void plJoltShapeLooseLimbComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);

  inout_stream.GetStream().ReadArray(m_Points).IgnoreResult();
}

void plJoltShapeLooseLimbComponent::SetPoints(plArrayPtr<const plVec3> points)
{
  m_Points = points;

  if (IsActiveAndInitialized())
  {
    GetOwner()->UpdateLocalBounds();
  }
}

void plJoltShapeLooseLimbComponent::OnUpdateLocalBounds(plMsgUpdateLocalBounds& msg) const
{
  if (!m_Points.IsEmpty())
  {
    msg.AddBounds(plBoundingBoxSphere::MakeFromPoints(m_Points.GetData(), m_Points.GetCount()), plInvalidSpatialDataCategory);
  }
}

void plJoltShapeLooseLimbComponent::CreateShapes(plDynamicArray<plJoltSubShape>& out_Shapes, const plTransform& rootTransform, float fDensity, const plJoltMaterial* pMaterial)
{
  plHybridArray<JPH::Vec3, 64> points;
  for (const plVec3& vPoint : m_Points)
  {
    points.PushBack(plJoltConversionUtils::ToVec3(vPoint));
  }

  JPH::ConvexHullShapeSettings settings(points.GetData(), static_cast<int>(points.GetCount()));
  settings.mUserData = reinterpret_cast<plUInt64>(GetUserData());
  settings.mMaterial = pMaterial;
  settings.mDensity = fDensity;

  plJoltSubShape sub;
  sub.m_Transform = plTransform::MakeLocalTransform(rootTransform, GetOwner()->GetGlobalTransform());

  const auto result = settings.Create();
  if (result.IsValid() && result.Get()->GetInnerRadius() > 0.003f)
  {
    sub.m_pShape = result.Get().GetPtr();
  }
  else
  {
    // nearly all points are in one plane or on one line, a shape like that can't move
    const plBoundingBox box = plBoundingBox::MakeFromPoints(m_Points.GetData(), m_Points.GetCount());

    auto* pBox = new JPH::BoxShape(plJoltConversionUtils::ToVec3(box.GetHalfExtents().CompMax(plVec3(0.01f))), 0.005f);
    pBox->SetDensity(fDensity);
    pBox->SetUserData(reinterpret_cast<plUInt64>(GetUserData()));
    pBox->SetMaterial(pMaterial);

    sub.m_pShape = pBox;
    sub.m_Transform.m_vPosition += sub.m_Transform.m_qRotation * box.GetCenter();
  }

  sub.m_pShape->AddRef();
  out_Shapes.PushBack(sub);
}


PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Shapes_Implementation_JoltShapeLooseLimbComponent);
