#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/World/World.h>
#include <GameEngine/Physics/WeightCategory.h>
#include <JoltPlugin/Actors/JoltDynamicActorComponent.h>
#include <JoltPlugin/Shapes/JoltShapeLooseLimbComponent.h>
#include <JoltPlugin/System/JoltWorldModule.h>
#include <JoltPlugin/Utilities/JoltConversionUtils.h>
#include <JoltPlugin/Utilities/JoltLooseLimb.h>

static bool HasValidShape(const plJoltLooseLimbDesc& desc)
{
  if (desc.m_Points.GetCount() < 4 || desc.m_Points.GetCount() > 256)
    return false;

  for (const plVec3& vPoint : desc.m_Points)
  {
    if (!vPoint.IsValid())
      return false;
  }

  const plVec3 vExtents = plBoundingBox::MakeFromPoints(desc.m_Points.GetPtr(), desc.m_Points.GetCount()).GetExtents();
  return plMath::Max(vExtents.x, vExtents.y, vExtents.z) > 0.001f;
}

plResult plJoltLooseLimb::SetUp(plGameObject& ref_object, const plJoltLooseLimbDesc& desc, plJoltDynamicActorComponent** out_pActor)
{
  if (out_pActor != nullptr)
    *out_pActor = nullptr;

  if (!HasValidShape(desc) || !desc.m_StartTransform.IsValid())
    return PL_FAILURE;

  ref_object.MakeDynamic();
  ref_object.SetGlobalTransform(desc.m_StartTransform);

  plJoltDynamicActorComponent* pActor = nullptr;
  plJoltDynamicActorComponent::CreateComponent(&ref_object, pActor);

  pActor->m_uiCollisionLayer = desc.m_uiCollisionLayer;
  pActor->m_hSurface = desc.m_hSurface;
  pActor->m_bCCD = true; // limbs are thin and fly fast
  pActor->SetCollideLikeRagdoll(true);
  pActor->m_fLinearDamping = 0.2f;
  pActor->m_fAngularDamping = 0.5f;
  pActor->SetInitialVelocity(desc.m_vLinearVelocity, desc.m_vAngularVelocity);

  if (desc.m_fMass > 0.0f)
  {
    pActor->m_uiWeightCategory = plWeightCategoryConfig::CustomMassKey;
    pActor->m_fWeightMass = plMath::Max(0.1f, desc.m_fMass);
  }
  else
  {
    pActor->m_uiWeightCategory = plWeightCategoryConfig::CustomDensityKey;
    pActor->m_fWeightDensity = 1000.0f;
  }

  // games push as hard as it takes to move an entire body, that would shoot a hand out of the level
  pActor->SetMaxSpeed(plMath::Max(10.0f, desc.m_vLinearVelocity.GetLength()), 12);

  // A single shape for the entire limb. The floor doesn't hold a shape with its center below it, which is where a turning
  // limb would bring a separate shape for its hand within one step.
  plJoltShapeLooseLimbComponent* pShape = nullptr;
  plJoltShapeLooseLimbComponent::CreateComponent(&ref_object, pShape);
  pShape->SetPoints(desc.m_Points);

  if (out_pActor != nullptr)
    *out_pActor = pActor;

  return PL_SUCCESS;
}

void plJoltLooseLimb::KeepOutside(plGameObject& ref_object, plVec3& ref_vMiddle)
{
  const plJoltDynamicActorComponent* pActor = nullptr;
  plJoltWorldModule* pModule = ref_object.GetWorld()->GetModule<plJoltWorldModule>();
  if (pModule == nullptr || !ref_object.TryGetComponentOfBaseType(pActor) || pActor->GetJoltBodyID() == plInvalidIndex)
    return;

  JPH::BodyInterface& bodies = pModule->GetBodyInterface();
  const JPH::BodyID bodyId(pActor->GetJoltBodyID());
  if (!bodies.IsAdded(bodyId))
    return;

  const plVec3 vMiddle = plJoltConversionUtils::ToVec3(bodies.GetCenterOfMassPosition(bodyId));
  plVec3 vWay = vMiddle - ref_vMiddle;
  const float fWay = vWay.GetLength();
  if (fWay < 0.005f) // also a limb that sinks slowly gets this far in the end
    return;

  vWay /= fWay;

  plPhysicsQueryParameters query(pActor->m_uiCollisionLayer, plPhysicsShapeType::Static);
  query.m_bIgnoreInitialOverlap = true;

  plPhysicsCastResult surface;
  if (!pModule->Raycast(surface, ref_vMiddle, vWay, fWay, query) || surface.m_vNormal.Dot(vWay) >= 0.0f)
  {
    ref_vMiddle = vMiddle;
    return;
  }

  // Only the middle has to be outside, then the surface pushes the rest out as well.
  ref_vMiddle = surface.m_vPosition + surface.m_vNormal * 0.03f;
  bodies.SetPosition(bodyId, bodies.GetPosition(bodyId) + plJoltConversionUtils::ToVec3(ref_vMiddle - vMiddle), JPH::EActivation::Activate);

  JPH::Vec3 vLinear, vAngular;
  bodies.GetLinearAndAngularVelocity(bodyId, vLinear, vAngular);
  const JPH::Vec3 vNormal = plJoltConversionUtils::ToVec3(surface.m_vNormal);
  bodies.SetLinearAndAngularVelocity(bodyId, vLinear - vNormal * plMath::Min(0.0f, vLinear.Dot(vNormal)), vAngular * 0.5f);
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Utilities_Implementation_JoltLooseLimb);
