#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <JoltPlugin/Actors/JoltDynamicActorComponent.h>
#include <JoltPlugin/Actors/JoltQueryShapeActorComponent.h>
#include <JoltPlugin/Components/JoltHitboxComponent.h>
#include <JoltPlugin/Shapes/JoltShapeBoxComponent.h>
#include <JoltPlugin/Shapes/JoltShapeCapsuleComponent.h>
#include <JoltPlugin/Shapes/JoltShapeSphereComponent.h>
#include <JoltPlugin/System/JoltWorldModule.h>
#include <RendererCore/AnimationSystem/Declarations.h>
#include <RendererCore/AnimationSystem/SkeletonResource.h>

// clang-format off
PL_BEGIN_COMPONENT_TYPE(plJoltHitboxComponent, 3, plComponentMode::Dynamic)
{
  PL_BEGIN_PROPERTIES
  {
    PL_MEMBER_PROPERTY("QueryShapeOnly", m_bQueryShapeOnly)->AddAttributes(new plDefaultValueAttribute(true)),
    PL_MEMBER_PROPERTY("UpdateThreshold", m_UpdateThreshold),
  }
  PL_END_PROPERTIES;
  PL_BEGIN_MESSAGEHANDLERS
  {
    PL_MESSAGE_HANDLER(plMsgAnimationPoseUpdated, OnAnimationPoseUpdated),
  }
  PL_END_MESSAGEHANDLERS;
  PL_BEGIN_FUNCTIONS
  {
    PL_SCRIPT_FUNCTION_PROPERTY(GetObjectFilterID),
    PL_SCRIPT_FUNCTION_PROPERTY(RecreatePhysicsShapes),
    PL_SCRIPT_FUNCTION_PROPERTY(Reflection_SetSeveredJoints, In, "JointNames"),
    PL_SCRIPT_FUNCTION_PROPERTY(SeverJoint, In, "sJointName"),
    PL_SCRIPT_FUNCTION_PROPERTY(ClearSeveredJoints),
    PL_SCRIPT_FUNCTION_PROPERTY(IsJointSevered, In, "sJointName"),
  }
  PL_END_FUNCTIONS;
  PL_BEGIN_ATTRIBUTES
  {
    new plCategoryAttribute("Physics/Jolt/Animation"),
  }
  PL_END_ATTRIBUTES;
}
PL_END_DYNAMIC_REFLECTED_TYPE;
// clang-format on

plJoltHitboxComponent::plJoltHitboxComponent() = default;
plJoltHitboxComponent::~plJoltHitboxComponent() = default;

void plJoltHitboxComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();

  s << m_bQueryShapeOnly;
  s << m_UpdateThreshold;

  // version 3
  m_SeveredJoints.Save(s);
}

void plJoltHitboxComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);
  const plUInt32 uiVersion = inout_stream.GetComponentTypeVersion(GetStaticRTTI());
  auto& s = inout_stream.GetStream();

  s >> m_bQueryShapeOnly;
  s >> m_UpdateThreshold;

  if (uiVersion >= 3)
  {
    m_SeveredJoints.Load(s);
  }
}

void plJoltHitboxComponent::OnSimulationStarted()
{
  SUPER::OnSimulationStarted();

  RecreatePhysicsShapes();
}

void plJoltHitboxComponent::OnDeactivated()
{
  if (m_uiObjectFilterID != plInvalidIndex)
  {
    plJoltWorldModule* pModule = GetWorld()->GetOrCreateModule<plJoltWorldModule>();
    pModule->DeleteObjectFilterID(m_uiObjectFilterID);
  }

  DestroyPhysicsShapes();

  SUPER::OnDeactivated();
}

void plJoltHitboxComponent::OnAnimationPoseUpdated(plMsgAnimationPoseUpdated& ref_msg)
{
  if (!IsPoseOfShapes(ref_msg))
    return;

  if (m_UpdateThreshold.IsPositive())
  {
    const plTime tNow = GetWorld()->GetClock().GetAccumulatedTime();

    if (tNow - m_LastUpdate < m_UpdateThreshold)
      return;

    m_LastUpdate = tNow;
  }

  for (const auto& shape : m_Shapes)
  {
    plMat4 boneTrans;
    plQuat boneRot;
    ref_msg.ComputeFullBoneTransform(shape.m_uiAttachedToBone, boneTrans, boneRot);

    plTransform pose;
    pose.SetIdentity();
    pose.m_vPosition = boneTrans.GetTranslationVector() + boneRot * shape.m_vOffsetPos;
    pose.m_qRotation = boneRot * shape.m_qOffsetRot;

    plGameObject* pGO = nullptr;
    if (GetWorld()->TryGetObject(shape.m_hActorObject, pGO))
    {
      pGO->SetLocalPosition(pose.m_vPosition);
      pGO->SetLocalRotation(pose.m_qRotation);
    }
  }
}

void plJoltHitboxComponent::RecreatePhysicsShapes()
{
  const plSkeletonResourceHandle hSkeleton = FindSkeleton();

  if (!hSkeleton.IsValid())
    return;

  DestroyPhysicsShapes();
  CreatePhysicsShapes(hSkeleton);

  m_LastUpdate = plTime::MakeZero();
}

void plJoltHitboxComponent::SetSkeleton(const plSkeletonResourceHandle& hSkeleton)
{
  m_hSkeleton = hSkeleton;
}

plSkeletonResourceHandle plJoltHitboxComponent::FindSkeleton() const
{
  if (m_hSkeleton.IsValid())
    return m_hSkeleton;

  // the mesh only answers through a non-const message handler
  plMsgQueryAnimationSkeleton msg;
  const_cast<plGameObject*>(GetOwner())->SendMessage(msg);

  return msg.m_hSkeleton;
}

void plJoltHitboxComponent::SetSeveredJoints(plArrayPtr<const plHashedString> joints)
{
  if (m_SeveredJoints.Set(joints))
    UpdateSeveredShapes();
}

void plJoltHitboxComponent::Reflection_SetSeveredJoints(const plVariantArray& joints)
{
  if (m_SeveredJoints.Set(joints))
    UpdateSeveredShapes();
}

void plJoltHitboxComponent::SeverJoint(const plHashedString& sJointName)
{
  if (m_SeveredJoints.Add(sJointName))
    UpdateSeveredShapes();
}

void plJoltHitboxComponent::ClearSeveredJoints()
{
  if (m_SeveredJoints.Clear())
    UpdateSeveredShapes();
}

bool plJoltHitboxComponent::IsJointSevered(const plHashedString& sJointName) const
{
  if (m_SeveredJoints.IsEmpty())
    return false;

  const plSkeletonResourceHandle hSkeleton = FindSkeleton();

  if (!hSkeleton.IsValid())
    return m_SeveredJoints.IsSevered(nullptr, sJointName);

  plResourceLock<plSkeletonResource> pSkeleton(hSkeleton, plResourceAcquireMode::BlockTillLoaded);
  return m_SeveredJoints.IsSevered(&pSkeleton->GetDescriptor().m_Skeleton, sJointName);
}

void plJoltHitboxComponent::UpdateSeveredShapes()
{
  // Without the ID the shapes were not created yet. They consider the severed joints when they are.
  if (m_uiObjectFilterID == plInvalidIndex)
    return;

  const plSkeletonResourceHandle hSkeleton = FindSkeleton();

  if (!hSkeleton.IsValid())
    return;

  {
    plResourceLock<plSkeletonResource> pSkeleton(hSkeleton, plResourceAcquireMode::BlockTillLoaded);

    for (plUInt32 i = m_Shapes.GetCount(); i > 0; --i)
    {
      const Shape& shape = m_Shapes[i - 1];

      if (m_SeveredJoints.IsSevered(pSkeleton->GetDescriptor().m_Skeleton, shape.m_uiAttachedToBone))
      {
        GetWorld()->DeleteObjectDelayed(shape.m_hActorObject);
        m_Shapes.RemoveAtAndSwap(i - 1);
      }
    }
  }

  CreatePhysicsShapes(hSkeleton);

  // the next pose moves the new shapes into place
  m_LastUpdate = plTime::MakeZero();
}

bool plJoltHitboxComponent::HasShapeForGeometry(plUInt32 uiGeometryIndex) const
{
  for (const auto& shape : m_Shapes)
  {
    if (shape.m_uiGeometryIndex == uiGeometryIndex)
      return true;
  }

  return false;
}

bool plJoltHitboxComponent::IsPoseOfShapes(const plMsgAnimationPoseUpdated& msg) const
{
  // poses are sent to all child objects as well, so this may be the pose of a parent with another skeleton
  for (const auto& shape : m_Shapes)
  {
    if (shape.m_uiAttachedToBone >= msg.m_ModelTransforms.GetCount())
      return false;

    if (msg.m_pSkeleton != nullptr && !(msg.m_pSkeleton->GetJointByIndex(shape.m_uiAttachedToBone).GetName() == shape.m_sJoint))
      return false;
  }

  return true;
}

void plJoltHitboxComponent::CreatePhysicsShapes(const plSkeletonResourceHandle& hSkeleton)
{
  plResourceLock<plSkeletonResource> pSkeleton(hSkeleton, plResourceAcquireMode::BlockTillLoaded);

  const auto& desc = pSkeleton->GetDescriptor();

  m_Shapes.Reserve(desc.m_Geometry.GetCount());

  if (m_uiObjectFilterID == plInvalidIndex)
  {
    plJoltWorldModule* pModule = GetWorld()->GetOrCreateModule<plJoltWorldModule>();
    m_uiObjectFilterID = pModule->CreateObjectFilterID();
  }

  const auto srcBoneDir = pSkeleton->GetDescriptor().m_Skeleton.m_BoneDirection;
  const plQuat qBoneDirAdjustment = plBasisAxis::GetBasisRotation(plBasisAxis::PositiveX, srcBoneDir);

  const plQuat qFinalBoneRot = /*boneRot **/ qBoneDirAdjustment;

  // the capsule should extend along X, but the capsule shape goes along Z
  const plQuat qRotZtoX = plQuat::MakeFromAxisAndAngle(plVec3(0, 1, 0), plAngle::MakeFromDegree(-90));
  const plQuat qRotYtoZ = plQuat::MakeFromAxisAndAngle(plVec3(1, 0, 0), plAngle::MakeFromDegree(90));

  for (plUInt32 idx = 0; idx < desc.m_Geometry.GetCount(); ++idx)
  {
    const auto& geo = desc.m_Geometry[idx];

    if (geo.m_Type == plSkeletonJointGeometryType::None)
      continue;

    if (HasShapeForGeometry(idx) || m_SeveredJoints.IsSevered(desc.m_Skeleton, geo.m_uiAttachedToJoint))
      continue;

    if (geo.m_Type != plSkeletonJointGeometryType::Sphere && geo.m_Type != plSkeletonJointGeometryType::Box &&
        geo.m_Type != plSkeletonJointGeometryType::Capsule && geo.m_Type != plSkeletonJointGeometryType::CapsuleSideways)
    {
      plLog::Error("Hitbox skeleton '{}' contains unsupported collision geometry at index {}. Use sphere, box or capsule geometry for hitboxes.", pSkeleton->GetResourceIdOrDescription(), idx);
      continue;
    }

    if (geo.m_uiAttachedToJoint >= desc.m_Skeleton.GetJointCount())
    {
      plLog::Error("Hitbox skeleton '{}' contains collision geometry attached to an invalid joint.", pSkeleton->GetResourceIdOrDescription());
      continue;
    }

    const plSkeletonJoint& joint = desc.m_Skeleton.GetJointByIndex(geo.m_uiAttachedToJoint);

    auto& shape = m_Shapes.ExpandAndGetRef();

    plGameObject* pGO = nullptr;

    {
      plGameObjectDesc god;
      god.m_bDynamic = true;
      god.m_hParent = GetOwner()->GetHandle();
      god.m_sName = joint.GetName();
      god.m_uiTeamID = GetOwner()->GetTeamID();

      shape.m_hActorObject = GetWorld()->CreateObject(god, pGO);

      if (m_bQueryShapeOnly)
      {
        plJoltQueryShapeActorComponent* pDynAct = nullptr;
        plJoltQueryShapeActorComponent::CreateComponent(pGO, pDynAct);

        pDynAct->m_uiCollisionLayer = joint.GetCollisionLayer();
        pDynAct->m_hSurface = joint.GetSurface();
        pDynAct->SetInitialObjectFilterID(m_uiObjectFilterID);
      }
      else
      {
        plJoltDynamicActorComponent* pDynAct = nullptr;
        plJoltDynamicActorComponent::CreateComponent(pGO, pDynAct);
        pDynAct->SetKinematic(true);

        pDynAct->m_uiCollisionLayer = joint.GetCollisionLayer();
        pDynAct->m_hSurface = joint.GetSurface();
        pDynAct->SetInitialObjectFilterID(m_uiObjectFilterID);
      }
    }

    shape.m_uiGeometryIndex = idx;
    shape.m_sJoint = joint.GetName();
    shape.m_uiAttachedToBone = geo.m_uiAttachedToJoint;
    shape.m_vOffsetPos = /*boneTrans.GetTranslationVector() +*/ qFinalBoneRot * geo.m_Transform.m_vPosition;
    shape.m_qOffsetRot = qFinalBoneRot * geo.m_Transform.m_qRotation;


    if (geo.m_Type == plSkeletonJointGeometryType::Sphere)
    {
      plJoltShapeSphereComponent* pShapeComp = nullptr;
      plJoltShapeSphereComponent::CreateComponent(pGO, pShapeComp);
      pShapeComp->SetRadius(geo.m_Transform.m_vScale.z);
    }
    else if (geo.m_Type == plSkeletonJointGeometryType::Box)
    {
      plVec3 ext;
      ext.x = geo.m_Transform.m_vScale.x;
      ext.y = geo.m_Transform.m_vScale.y;
      ext.z = geo.m_Transform.m_vScale.z;

      // TODO: if offset desired
      shape.m_vOffsetPos += qFinalBoneRot * plVec3(geo.m_Transform.m_vScale.x * 0.5f, 0, 0);

      plJoltShapeBoxComponent* pShapeComp = nullptr;
      plJoltShapeBoxComponent::CreateComponent(pGO, pShapeComp);
      pShapeComp->SetHalfExtents(ext * 0.5f);
    }
    else if (geo.m_Type == plSkeletonJointGeometryType::Capsule)
    {
      shape.m_qOffsetRot = shape.m_qOffsetRot * qRotZtoX;

      // TODO: if offset desired
      shape.m_vOffsetPos += qFinalBoneRot * plVec3(geo.m_Transform.m_vScale.x * 0.5f, 0, 0);

      plJoltShapeCapsuleComponent* pShapeComp = nullptr;
      plJoltShapeCapsuleComponent::CreateComponent(pGO, pShapeComp);
      pShapeComp->SetRadius(geo.m_Transform.m_vScale.z);
      pShapeComp->SetHeight(geo.m_Transform.m_vScale.x);
    }
    else if (geo.m_Type == plSkeletonJointGeometryType::CapsuleSideways)
    {
      shape.m_qOffsetRot = shape.m_qOffsetRot * qRotYtoZ;

      plJoltShapeCapsuleComponent* pShapeComp = nullptr;
      plJoltShapeCapsuleComponent::CreateComponent(pGO, pShapeComp);
      pShapeComp->SetRadius(geo.m_Transform.m_vScale.z);
      pShapeComp->SetHeight(geo.m_Transform.m_vScale.x);
    }
    else
    {
      PL_ASSERT_NOT_IMPLEMENTED;
    }
  }
}

void plJoltHitboxComponent::DestroyPhysicsShapes()
{
  for (auto& shape : m_Shapes)
  {
    GetWorld()->DeleteObjectDelayed(shape.m_hActorObject);
  }

  m_Shapes.Clear();
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Components_Implementation_JoltHitboxComponent);
