#include "JoltTestSupport.h"

#include <JoltPlugin/Components/JoltHitboxComponent.h>
#include <JoltPlugin/Components/JoltRagdollComponent.h>
#include <JoltPlugin/Utilities/JoltLooseLimb.h>
#include <JoltPlugin/Utilities/JoltSkeletonFitter.h>
#include <RendererCore/AnimationSystem/AnimationPose.h>
#include <RendererCore/AnimationSystem/SkeletonBuilder.h>
#include <RendererCore/AnimationSystem/SkeletonResource.h>
#include <RendererCore/Meshes/MeshResourceDescriptor.h>

using namespace JoltTest;

namespace
{
  /// A body part of the test character: a joint with a tube of skin around it.
  struct Part
  {
    const char* m_szJoint;
    const char* m_szParent;
    plVec3 m_vJoint; ///< in the space of the character
    plVec3 m_vEnd;   ///< where the tube ends
    float m_fRadius; ///< zero for a joint that moves no skin
  };

  /// A character with stretched out arms that looks along +x and stands on z = 0. It has a twist joint in the left upper arm.
  constexpr plUInt32 s_uiParts = 17;
  const Part s_Parts[s_uiParts] = {
    {"Hips", nullptr, plVec3(0, 0, 1.0f), plVec3(0, 0, 1.15f), 0.15f},
    {"Spine", "Hips", plVec3(0, 0, 1.15f), plVec3(0, 0, 1.5f), 0.16f},
    {"Neck", "Spine", plVec3(0, 0, 1.52f), plVec3(0, 0, 1.6f), 0.06f},
    {"Head", "Neck", plVec3(0, 0, 1.62f), plVec3(0, 0, 1.8f), 0.1f},

    {"UpperArm_L", "Spine", plVec3(0, 0.2f, 1.45f), plVec3(0, 0.34f, 1.45f), 0.05f},
    {"UpperArmTwist_L", "UpperArm_L", plVec3(0, 0.34f, 1.45f), plVec3(0, 0.48f, 1.45f), 0.05f},
    {"LowerArm_L", "UpperArm_L", plVec3(0, 0.48f, 1.45f), plVec3(0, 0.74f, 1.45f), 0.04f},
    {"Hand_L", "LowerArm_L", plVec3(0, 0.74f, 1.45f), plVec3(0, 0.9f, 1.45f), 0.04f},

    {"UpperArm_R", "Spine", plVec3(0, -0.2f, 1.45f), plVec3(0, -0.48f, 1.45f), 0.05f},
    {"LowerArm_R", "UpperArm_R", plVec3(0, -0.48f, 1.45f), plVec3(0, -0.74f, 1.45f), 0.04f},
    {"Hand_R", "LowerArm_R", plVec3(0, -0.74f, 1.45f), plVec3(0, -0.9f, 1.45f), 0.04f},

    {"Thigh_L", "Hips", plVec3(0, 0.1f, 0.95f), plVec3(0, 0.1f, 0.53f), 0.08f},
    {"Calf_L", "Thigh_L", plVec3(0, 0.1f, 0.53f), plVec3(0, 0.1f, 0.1f), 0.06f},
    {"Foot_L", "Calf_L", plVec3(0, 0.1f, 0.08f), plVec3(0.2f, 0.1f, 0.05f), 0.04f},

    {"Thigh_R", "Hips", plVec3(0, -0.1f, 0.95f), plVec3(0, -0.1f, 0.53f), 0.08f},
    {"Calf_R", "Thigh_R", plVec3(0, -0.1f, 0.53f), plVec3(0, -0.1f, 0.1f), 0.06f},
    {"Foot_R", "Calf_R", plVec3(0, -0.1f, 0.08f), plVec3(0.2f, -0.1f, 0.05f), 0.04f},
  };

  constexpr plUInt32 s_uiRings = 4;
  constexpr plUInt32 s_uiSides = 10;

  /// All joints but the twist joint get a shape.
  constexpr plUInt32 s_uiShapes = s_uiParts - 1;

  plHashedString MakeName(const char* szName)
  {
    plHashedString sName;
    sName.Assign(szName);
    return sName;
  }

  void MakeSkeleton(plSkeletonResourceDescriptor& out_desc)
  {
    plSkeletonBuilder builder;
    plMap<plString, plUInt16> joints;

    for (const Part& part : s_Parts)
    {
      plVec3 vParent = plVec3::MakeZero();
      plUInt16 uiParent = plInvalidJointIndex;

      for (const Part& other : s_Parts)
      {
        if (part.m_szParent != nullptr && plStringUtils::IsEqual(other.m_szJoint, part.m_szParent))
        {
          vParent = other.m_vJoint;
          uiParent = joints[part.m_szParent];
        }
      }

      joints[part.m_szJoint] = builder.AddJoint(part.m_szJoint, plTransform(part.m_vJoint - vParent), uiParent);
    }

    builder.BuildSkeleton(out_desc.m_Skeleton);

    // what most imported characters have, although it says nothing about these joints
    out_desc.m_Skeleton.m_BoneDirection = plBasisAxis::PositiveY;
  }

  void MakeMesh(plMeshResourceDescriptor& out_desc)
  {
    plMeshBufferResourceDescriptor& buffer = out_desc.MeshBufferDesc();
    buffer.AddCommonStreams();
    buffer.AddStream(plMeshVertexStreamType::SkinningData);
    buffer.AllocateStreams(s_uiParts * s_uiRings * s_uiSides, plGALPrimitiveTopology::Triangles, s_uiParts * (s_uiRings - 1) * s_uiSides * 2, true);

    plUInt32 uiVertex = 0;
    plUInt32 uiTriangle = 0;

    for (plUInt32 p = 0; p < s_uiParts; ++p)
    {
      const Part& part = s_Parts[p];

      plMeshResourceDescriptor::BoneData bone;
      bone.m_uiBoneIndex = static_cast<plUInt16>(p);
      bone.m_GlobalInverseRestPoseMatrix = plMat4::MakeTranslation(-part.m_vJoint);
      out_desc.m_Bones.Insert(MakeName(part.m_szJoint), bone);

      plVec3 vAxis = part.m_vEnd - part.m_vJoint;
      vAxis.Normalize();

      plVec3 vSideX = vAxis.GetOrthogonalVector();
      vSideX.Normalize();
      const plVec3 vSideY = vAxis.CrossRH(vSideX);

      const plUInt32 uiFirst = uiVertex;

      for (plUInt32 r = 0; r < s_uiRings; ++r)
      {
        const plVec3 vCenter = plMath::Lerp(part.m_vJoint, part.m_vEnd, static_cast<float>(r) / (s_uiRings - 1));

        for (plUInt32 s = 0; s < s_uiSides; ++s)
        {
          const plAngle angle = plAngle::MakeFromDegree(360.0f * s / s_uiSides);
          const plVec3 vNormal = vSideX * plMath::Cos(angle) + vSideY * plMath::Sin(angle);

          buffer.SetPosition(uiVertex, vCenter + vNormal * part.m_fRadius);
          buffer.SetNormal(uiVertex, vNormal);
          buffer.SetBoneIndices(uiVertex, plVec4U16(static_cast<plUInt16>(p), 0, 0, 0));
          buffer.SetBoneWeights(uiVertex, plVec4(1, 0, 0, 0));
          ++uiVertex;
        }
      }

      for (plUInt32 r = 0; r + 1 < s_uiRings; ++r)
      {
        for (plUInt32 s = 0; s < s_uiSides; ++s)
        {
          const plUInt32 a = uiFirst + r * s_uiSides + s;
          const plUInt32 b = uiFirst + r * s_uiSides + (s + 1) % s_uiSides;

          buffer.SetTriangleIndices(uiTriangle++, a, b, a + s_uiSides);
          buffer.SetTriangleIndices(uiTriangle++, b, b + s_uiSides, a + s_uiSides);
        }
      }
    }

    out_desc.AddSubMesh(uiTriangle, 0, 0);
    out_desc.ComputeBounds();
  }

  /// The skeleton of the test character with fitted shapes. A new resource every time, so that no test depends on another one.
  plSkeletonResourceHandle MakeFittedSkeleton()
  {
    plSkeletonResourceDescriptor skeleton;
    MakeSkeleton(skeleton);

    plMeshResourceDescriptor mesh;
    MakeMesh(mesh);

    plSkeletonResourceDescriptor fitted;
    Check(plJoltSkeletonFitter::Fit(skeleton, mesh, fitted).Succeeded(), "shapes can be fitted to the test character");

    static plUInt32 s_uiCounter = 0;
    plStringBuilder sName;
    sName.SetFormat("JoltGoreTest-Skeleton-{}", ++s_uiCounter);

    return plResourceManager::CreateResource<plSkeletonResource>(sName, std::move(fitted), sName);
  }

  plUInt32 CountBodies(World& ref_test) { return ref_test.GetJolt().GetJoltSystem()->GetNumBodies(); }

  /// Shoots along -x through a point of the character. Returns the filter ID of what was hit, or an invalid ID.
  plUInt32 Shoot(World& ref_test, const plVec3& vTarget, plBitflags<plPhysicsShapeType> types)
  {
    plPhysicsCastResult result;
    if (!ref_test.GetJolt().Raycast(result, vTarget + plVec3(3, 0, 0), plVec3(-1, 0, 0), 6.0f, plPhysicsQueryParameters(0, types)))
      return plInvalidIndex;

    return result.m_uiObjectFilterID;
  }

  bool HitsHitbox(World& ref_test, const plVec3& vTarget) { return Shoot(ref_test, vTarget, plPhysicsShapeType::Query) != plInvalidIndex; }

  const plVec3 s_vLowerArm(0, 0.6f, 1.45f);
  const plVec3 s_vUpperArm(0, 0.3f, 1.45f);
  const plVec3 s_vOtherArm(0, -0.6f, 1.45f);
  const plVec3 s_vChest(0, 0, 1.3f);
} // namespace

/// Every body part gets a shape around its skin, and the joints bend the way they do on a human.
static void TestFittedSkeleton()
{
  plSkeletonResourceDescriptor skeleton;
  MakeSkeleton(skeleton);

  plMeshResourceDescriptor mesh;
  MakeMesh(mesh);

  Check(!plJoltSkeletonFitter::HasShapes(skeleton), "the source skeleton has no shapes");

  plSkeletonResourceDescriptor fitted;
  Check(plJoltSkeletonFitter::Fit(skeleton, mesh, fitted).Succeeded(), "the skeleton gets shapes");
  Check(plJoltSkeletonFitter::HasShapes(fitted), "the fitted skeleton has shapes");
  Check(fitted.m_Geometry.GetCount() == s_uiShapes, "every body part has one shape, twist joints have none");
  Check(fitted.m_Skeleton.GetJointCount() == skeleton.m_Skeleton.GetJointCount(), "the joints stay the same");

  const plQuat qBoneDirection = plBasisAxis::GetBasisRotation(plBasisAxis::PositiveX, fitted.m_Skeleton.m_BoneDirection);

  plUInt16 uiLastJoint = 0;
  for (const plSkeletonResourceGeometry& geo : fitted.m_Geometry)
  {
    Check(geo.m_uiAttachedToJoint >= uiLastJoint, "the shapes are sorted by joint");
    uiLastJoint = geo.m_uiAttachedToJoint;

    const plSkeletonJoint& joint = fitted.m_Skeleton.GetJointByIndex(geo.m_uiAttachedToJoint);
    Check(joint.GetName() == skeleton.m_Skeleton.GetJointByIndex(geo.m_uiAttachedToJoint).GetName(), "the joints keep their order");

    for (const Part& part : s_Parts)
    {
      if (!(joint.GetName() == plTempHashedString(part.m_szJoint)))
        continue;

      // the tubes start at the joint, and all joints have an identity rotation
      plVec3 vCenter = geo.m_Transform.m_vPosition;
      if (geo.m_Type == plSkeletonJointGeometryType::Capsule)
        vCenter.x += geo.m_Transform.m_vScale.x * 0.5f;

      vCenter = part.m_vJoint + qBoneDirection * vCenter;

      // the skin of the twist joint belongs to the upper arm
      const bool bTwisted = plStringUtils::IsEqual(part.m_szJoint, "UpperArm_L");
      const plVec3 vExpected = bTwisted ? plVec3(0, 0.34f, 1.45f) : (part.m_vJoint + part.m_vEnd) * 0.5f;

      Check((vCenter - vExpected).GetLength() < 0.04f, "a shape sits in the middle of its body part");
      Check(geo.m_Transform.m_vScale.z > part.m_fRadius * 0.6f && geo.m_Transform.m_vScale.z < part.m_fRadius * 1.3f, "a shape is about as thick as its body part");
    }
  }

  const plSkeletonJoint& knee = fitted.m_Skeleton.GetJointByIndex(fitted.m_Skeleton.FindJointByName(plTempHashedString("Calf_L")));
  Check(knee.GetJointType() == plSkeletonJointType::SwingTwist, "the knee has limits");

  // the knee turns around y, which the twist limit restricts, and hardly around the other two axes
  Check(knee.GetTwistLimitHalfAngle().GetDegree() > 50.0f, "the knee bends far");
  Check(knee.GetHalfSwingLimitY().GetDegree() < 15.0f && knee.GetHalfSwingLimitZ().GetDegree() < 15.0f, "the knee does not bend sideways");

  // the middle of the range is a bent leg: the foot moves to the back
  const plVec3 vShin = knee.GetLocalOrientation() * plVec3(0, 0, -1);
  Check(vShin.x < -0.5f, "the knee bends to the back");

  const plSkeletonJoint& elbow = fitted.m_Skeleton.GetJointByIndex(fitted.m_Skeleton.FindJointByName(plTempHashedString("LowerArm_R")));
  const plVec3 vForearm = elbow.GetLocalOrientation() * plVec3(0, -1, 0);
  Check(vForearm.x > 0.5f, "the elbow bends to the front");
}

/// Many imported characters are mirrored by their root transform, and the import can have mirrored the vertices and the bind pose
/// as well. Theirs has to fit and bend the same way in the world.
static void TestFittedMirroredSkeleton(bool bMirroredMesh)
{
  plSkeletonResourceDescriptor skeleton;
  MakeSkeleton(skeleton);

  // swaps left and right, the character still stands upright and looks along +x
  skeleton.m_RootTransform = plTransform(plVec3::MakeZero(), plQuat::MakeFromAxisAndAngle(plVec3::MakeAxisX(), plAngle::MakeFromDegree(180.0f)), plVec3(1, 1, -1));

  plMeshResourceDescriptor mesh;
  MakeMesh(mesh);

  if (bMirroredMesh)
  {
    const plMat4 mImport = plMat4::MakeScaling(plVec3(1, -1, 1));

    plMeshBufferResourceDescriptor& buffer = mesh.MeshBufferDesc();
    for (plUInt32 v = 0; v < buffer.GetVertexCount(); ++v)
      buffer.SetPosition(v, mImport.TransformPosition(buffer.GetPosition(v)));

    for (auto it = mesh.m_Bones.GetIterator(); it.IsValid(); ++it)
      it.Value().m_GlobalInverseRestPoseMatrix = it.Value().m_GlobalInverseRestPoseMatrix * mImport.GetInverse();
  }

  plSkeletonResourceDescriptor fitted;
  Check(plJoltSkeletonFitter::Fit(skeleton, mesh, fitted).Succeeded(), "a mirrored skeleton gets shapes");

  const plMat4 mRoot = skeleton.m_RootTransform.GetAsMat4();
  const plQuat qBoneDirection = plBasisAxis::GetBasisRotation(plBasisAxis::PositiveX, fitted.m_Skeleton.m_BoneDirection);

  // all joints have an identity rotation, so this is the rotation of every ragdoll body and hitbox in the rest pose
  plQuat qJoint;
  qJoint.ReconstructFromMat4(mRoot);

  for (const plSkeletonResourceGeometry& geo : fitted.m_Geometry)
  {
    for (const Part& part : s_Parts)
    {
      if (!(fitted.m_Skeleton.GetJointByIndex(geo.m_uiAttachedToJoint).GetName() == plTempHashedString(part.m_szJoint)))
        continue;

      plVec3 vCenter = geo.m_Transform.m_vPosition;
      if (geo.m_Type == plSkeletonJointGeometryType::Capsule)
        vCenter.x += geo.m_Transform.m_vScale.x * 0.5f;

      vCenter = mRoot.TransformPosition(part.m_vJoint) + qJoint * (qBoneDirection * vCenter);

      const bool bTwisted = plStringUtils::IsEqual(part.m_szJoint, "UpperArm_L");
      const plVec3 vExpected = bTwisted ? plVec3(0, 0.34f, 1.45f) : (part.m_vJoint + part.m_vEnd) * 0.5f;

      Check((vCenter - mRoot.TransformPosition(vExpected)).GetLength() < 0.04f, "a shape of a mirrored skeleton sits in the middle of its body part");
    }
  }

  // from the rest pose to the middle of the range, in the world
  auto Bend = [&](const char* szJoint, const plVec3& vBone)
  {
    const plSkeletonJoint& joint = fitted.m_Skeleton.GetJointByIndex(fitted.m_Skeleton.FindJointByName(plTempHashedString(szJoint)));
    return qJoint * (joint.GetLocalOrientation() * (qJoint.GetInverse() * mRoot.TransformDirection(vBone)));
  };

  Check(Bend("Calf_L", plVec3(0, 0, -1)).x < -0.5f, "the knee of a mirrored skeleton bends to the back");
  Check(Bend("LowerArm_R", plVec3(0, -1, 0)).x > 0.5f, "the elbow of a mirrored skeleton bends to the front");
  Check(Bend("Thigh_R", plVec3(0, 0, -1)).x > 0.3f, "the hip of a mirrored skeleton bends to the front");
}

/// Creatures that are no humanoids get shapes for the joints that move a good share of the skin.
static void TestFittedCreature(const char* szRoot)
{
  plSkeletonResourceDescriptor skeleton;
  {
    plSkeletonBuilder builder;
    const plUInt16 uiRoot = builder.AddJoint(szRoot, plTransform(plVec3(0, 0, 0.2f)));
    const plUInt16 uiMiddle = builder.AddJoint("SegmentB", plTransform(plVec3(0.4f, 0, 0)), uiRoot);
    builder.AddJoint("Antenna", plTransform(plVec3(0.4f, 0, 0)), uiMiddle);
    builder.BuildSkeleton(skeleton.m_Skeleton);
    skeleton.m_Skeleton.m_BoneDirection = plBasisAxis::PositiveX;
  }

  plMeshResourceDescriptor mesh;
  plMeshBufferResourceDescriptor& buffer = mesh.MeshBufferDesc();
  buffer.AddCommonStreams();
  buffer.AddStream(plMeshVertexStreamType::SkinningData);
  buffer.AllocateStreams(2 * 40 + 3, plGALPrimitiveTopology::Triangles, 1, true);
  buffer.SetTriangleIndices(0, 0, 1, 2);

  const char* bones[] = {szRoot, "SegmentB", "Antenna"};
  for (plUInt32 b = 0; b < 3; ++b)
  {
    plMeshResourceDescriptor::BoneData bone;
    bone.m_uiBoneIndex = static_cast<plUInt16>(b);
    bone.m_GlobalInverseRestPoseMatrix = plMat4::MakeTranslation(plVec3(-0.4f * b, 0, -0.2f));
    mesh.m_Bones.Insert(MakeName(bones[b]), bone);
  }

  for (plUInt32 v = 0; v < buffer.GetVertexCount(); ++v)
  {
    const plUInt32 uiBone = v / 40;
    const plAngle angle = plAngle::MakeFromDegree(36.0f * (v % 10));

    buffer.SetPosition(v, plVec3(0.4f * uiBone + 0.1f * ((v % 40) / 10), 0.1f * plMath::Cos(angle), 0.2f + 0.1f * plMath::Sin(angle)));
    buffer.SetBoneIndices(v, plVec4U16(static_cast<plUInt16>(uiBone), 0, 0, 0));
    buffer.SetBoneWeights(v, plVec4(1, 0, 0, 0));
  }

  plSkeletonResourceDescriptor fitted;
  Check(plJoltSkeletonFitter::Fit(skeleton, mesh, fitted).Succeeded(), "a creature gets shapes");
  Check(fitted.m_Geometry.GetCount() == 2, "joints that move hardly any skin get no shape");

  plMeshResourceDescriptor empty;
  plSkeletonResourceDescriptor unused;
  Check(plJoltSkeletonFitter::Fit(skeleton, empty, unused).Failed(), "a mesh without skin can't be fitted");
}

/// Shots pass through a severed arm, and hit it again once the character has it back.
static void TestHitboxes()
{
  World test;
  plGameObject* pObject = test.CreateObject(plVec3::MakeZero());

  plJoltHitboxComponent* pHitbox = nullptr;
  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    plJoltHitboxComponent::CreateComponent(pObject, pHitbox);
    pHitbox->SetSkeleton(MakeFittedSkeleton());
  }

  plSkeletonResourceDescriptor skeleton;
  MakeSkeleton(skeleton);

  auto SendRestPose = [&]()
  {
    plDynamicArray<plMat4> joints;
    for (const Part& part : s_Parts)
      joints.PushBack(plMat4::MakeTranslation(part.m_vJoint));

    plMsgAnimationPoseUpdated pose;
    pose.m_pRootTransform = &skeleton.m_RootTransform;
    pose.m_pSkeleton = &skeleton.m_Skeleton;
    pose.m_ModelTransforms = joints;

    PL_LOCK(test.GetWorld().GetWriteMarker());
    pObject->SendMessage(pose);
  };

  test.Step(2);
  SendRestPose();
  test.Step(3);

  Check(CountBodies(test) == s_uiShapes, "every shape is a body");
  Check(HitsHitbox(test, s_vLowerArm) && HitsHitbox(test, s_vUpperArm) && HitsHitbox(test, s_vOtherArm) && HitsHitbox(test, s_vChest), "a complete character can be hit everywhere");

  const plUInt32 uiFilterID = pHitbox->GetObjectFilterID();
  Check(Shoot(test, s_vLowerArm, plPhysicsShapeType::Query) == uiFilterID, "all shapes share the ID of the component");

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    pHitbox->SeverJoint(MakeName("LowerArm_L"));
    Check(pHitbox->IsJointSevered(MakeName("Hand_L")), "the hand is gone together with the lower arm");
    Check(!pHitbox->IsJointSevered(MakeName("UpperArm_L")), "the upper arm is still there");
  }

  test.Step(3);
  SendRestPose();
  test.Step(3);

  Check(CountBodies(test) == s_uiShapes - 2, "the lower arm and the hand have no bodies anymore");
  Check(!HitsHitbox(test, s_vLowerArm), "shots pass where the lower arm was");
  Check(HitsHitbox(test, s_vUpperArm) && HitsHitbox(test, s_vOtherArm) && HitsHitbox(test, s_vChest), "all other parts can still be hit");
  Check(Shoot(test, s_vChest, plPhysicsShapeType::Query) == uiFilterID, "the ID stays the same");

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    pHitbox->ClearSeveredJoints();
  }

  test.Step(1);
  SendRestPose();
  test.Step(3);

  Check(CountBodies(test) == s_uiShapes, "the character has all its shapes back");
  Check(HitsHitbox(test, s_vLowerArm), "the lower arm can be hit again");
  Check(Shoot(test, s_vLowerArm, plPhysicsShapeType::Query) == uiFilterID, "the new shapes have the same ID as the old ones");
}

/// The shapes share one filter ID. It is free for others exactly once, after the last shape is gone.
static void TestFilterIDs()
{
  World test;
  const plSkeletonResourceHandle hSkeleton = MakeFittedSkeleton();

  plGameObject* pFirst = test.CreateObject(plVec3::MakeZero());
  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    plJoltHitboxComponent* pHitbox = nullptr;
    plJoltHitboxComponent::CreateComponent(pFirst, pHitbox);
    pHitbox->SetSkeleton(hSkeleton);
  }

  test.Step(3);

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    test.GetWorld().DeleteObjectNow(pFirst->GetHandle());
  }

  test.Step(3);
  Check(CountBodies(test) == 0, "the shapes are gone together with the character");

  plSet<plUInt32> ids;
  for (plUInt32 i = 0; i < 40; ++i)
    ids.Insert(test.GetJolt().CreateObjectFilterID());

  Check(ids.GetCount() == 40, "no filter ID is given out twice");
}

/// A ragdoll that starts without an arm has no bodies for it.
static void TestSeverBeforeStart()
{
  World test;
  test.AddFloor();
  test.Step(1);

  const plUInt32 uiOtherBodies = CountBodies(test);
  plGameObject* pObject = test.CreateObject(plVec3(0, 0, 0.5f));

  plJoltRagdollComponent* pRagdoll = nullptr;
  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    plJoltRagdollComponent::CreateComponent(pObject, pRagdoll);
    pRagdoll->SetSkeleton(MakeFittedSkeleton());
    pRagdoll->SeverJoint(MakeName("UpperArm_L"));
    pRagdoll->SeverJoint(MakeName("Calf_R"));
  }

  test.Step(3);
  Check(CountBodies(test) == uiOtherBodies + s_uiShapes - 5, "the arm and the lower leg have no bodies");

  test.StepSeconds(3.0f);

  const plVec3 vPosition = test.GetPosition(pObject->GetHandle());
  Check(vPosition.IsValid(), "the ragdoll stays valid");
  Check(vPosition.z > -0.1f && vPosition.z < 0.6f, "the ragdoll lies on the floor");
}

/// A ragdoll that loses an arm while it moves keeps moving the same way.
static void TestSeverWhileRunning()
{
  World test;
  test.AddFloor();
  test.Step(1);

  const plUInt32 uiOtherBodies = CountBodies(test);
  plGameObject* pObject = test.CreateObject(plVec3(0, 0, 4.0f));

  plJoltRagdollComponent* pRagdoll = nullptr;
  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    plJoltRagdollComponent::CreateComponent(pObject, pRagdoll);
    pRagdoll->SetSkeleton(MakeFittedSkeleton());
  }

  test.Step(20);
  Check(CountBodies(test) == uiOtherBodies + s_uiShapes, "the ragdoll starts complete");

  const plUInt32 uiFilterID = pRagdoll->GetObjectFilterID();

  plVec3 vBefore, vAfter, vAngular;
  Check(pRagdoll->GetJointVelocity(MakeName("Head"), vBefore, vAngular).Succeeded(), "the velocity of a limb is known");
  Check(vBefore.z < -1.0f, "the ragdoll is falling");
  CheckNear(pRagdoll->GetBodyVelocity().z, vBefore.z, 0.6f, "the body as a whole falls as fast as its head");
  Check(pRagdoll->GetJointVelocity(MakeName("UpperArmTwist_L"), vAfter, vAngular).Succeeded(), "a joint without a body moves like its parent");
  Check(pRagdoll->GetJointVelocity(MakeName("Tail"), vAfter, vAngular).Failed(), "an unknown joint has no velocity");

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    pRagdoll->SeverJoint(MakeName("LowerArm_L"));
    pRagdoll->SeverJoint(MakeName("LowerArm_L"));
    Check(pRagdoll->GetSeveredJoints().GetCount() == 1, "the same cut counts once");
    Check(pRagdoll->GetJointVelocity(MakeName("LowerArm_L"), vAfter, vAngular).Succeeded() && vAfter.z < -1.0f, "the severed limb's motion can be passed on to a loose limb");
  }

  test.Step(1);

  Check(CountBodies(test) == uiOtherBodies + s_uiShapes - 2, "the lower arm and the hand are gone after one step");
  Check(pRagdoll->GetObjectFilterID() == uiFilterID, "the ragdoll keeps its filter ID");
  Check(test.GetJolt().GetActiveRagdolls().GetCount() == 1, "the ragdoll is still active");

  Check(pRagdoll->GetJointVelocity(MakeName("Head"), vAfter, vAngular).Succeeded(), "the remaining bodies are known");
  CheckNear(vAfter.z, vBefore.z, 0.6f, "the remaining bodies keep falling at the same speed");

  // one cut after the other, up to a body without limbs
  for (const char* szJoint : {"UpperArm_L", "Thigh_R", "Head", "UpperArm_R", "Calf_L"})
  {
    {
      PL_LOCK(test.GetWorld().GetWriteMarker());
      pRagdoll->SeverJoint(MakeName(szJoint));
    }

    test.Step(7);
    Check(test.GetPosition(pObject->GetHandle()).IsValid(), "the ragdoll stays valid while it loses limbs");
  }

  // left are the hips, the spine, the neck and one thigh
  Check(CountBodies(test) == uiOtherBodies + 4, "only the bodies of the remaining limbs are left");

  test.StepSeconds(3.0f);
  const plVec3 vPosition = test.GetPosition(pObject->GetHandle());
  Check(vPosition.IsValid() && vPosition.z > -0.1f - 1.2f && vPosition.z < 0.6f, "what is left of the ragdoll lies on the floor");

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    pRagdoll->ClearSeveredJoints();
  }

  test.Step(2);
  Check(CountBodies(test) == uiOtherBodies + s_uiShapes, "the ragdoll gets all its limbs back");

  test.StepSeconds(2.0f);
  Check(test.GetPosition(pObject->GetHandle()).IsValid(), "the restored ragdoll stays valid");

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    test.GetWorld().DeleteObjectNow(pObject->GetHandle());
  }

  test.Step(3);
  Check(CountBodies(test) == uiOtherBodies, "the ragdoll leaves no bodies behind");
  Check(test.GetJolt().GetActiveRagdolls().GetCount() == 0, "the ragdoll leaves the list of active ones");
}

/// Jolt limits how fast a body spins, but rounding leaves some of them a little above the limit, and it accepts no new body like that.
static void TestSeverWhileSpinning()
{
  World test;
  plGameObject* pObject = test.CreateObject(plVec3(0, 0, 4.0f));

  plJoltRagdollComponent* pRagdoll = nullptr;
  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    plJoltRagdollComponent::CreateComponent(pObject, pRagdoll);
    pRagdoll->SetSkeleton(MakeFittedSkeleton());
  }

  test.Step(5);

  JPH::PhysicsSystem& system = *test.GetJolt().GetJoltSystem();
  const JPH::BodyID* bodies = system.GetActiveBodiesUnsafe(JPH::EBodyType::RigidBody);
  Check(system.GetNumActiveBodies(JPH::EBodyType::RigidBody) == s_uiShapes, "all limbs are awake");

  plUInt32 uiAboveLimit = 0;
  for (plUInt32 i = 0; i < system.GetNumActiveBodies(JPH::EBodyType::RigidBody); ++i)
  {
    const JPH::Vec3 vAxis = JPH::Vec3(1.0f + i, 2.0f - 0.7f * i, 0.3f * i - 1.5f).Normalized();
    system.GetBodyInterface().SetAngularVelocity(bodies[i], vAxis * 100.0f);

    const JPH::BodyLockRead lock(system.GetBodyLockInterface(), bodies[i]);
    uiAboveLimit += lock.GetBody().GetAngularVelocity().Length() > lock.GetBody().GetMotionProperties()->GetMaxAngularVelocity() ? 1 : 0;
  }
  Check(uiAboveLimit > 0, "some limbs spin faster than a new body may");

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    pRagdoll->SeverJoint(MakeName("Head"));
  }

  test.Step(1);
  Check(CountBodies(test) == s_uiShapes - 1, "a ragdoll that spins as fast as it can loses its head");

  plVec3 vLinear, vAngular;
  Check(pRagdoll->GetJointVelocity(MakeName("Hand_L"), vLinear, vAngular).Succeeded() && vAngular.GetLength() > 5.0f, "and keeps spinning");
}

/// Severed joints survive that the component is switched off and on again, which is what a pooled character does.
static void TestSeveredJointsAreKept()
{
  World test;
  plGameObject* pObject = test.CreateObject(plVec3(0, 0, 4.0f));

  plJoltRagdollComponent* pRagdoll = nullptr;
  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    plJoltRagdollComponent::CreateComponent(pObject, pRagdoll);
    pRagdoll->SetSkeleton(MakeFittedSkeleton());
    pRagdoll->SeverJoint(MakeName("Head"));
  }

  test.Step(3);
  Check(CountBodies(test) == s_uiShapes - 1, "the head is missing");

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    pRagdoll->SetActiveFlag(false);
  }

  test.Step(3);
  Check(CountBodies(test) == 0, "an inactive ragdoll has no bodies");

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());
    pRagdoll->SetActiveFlag(true);
  }

  test.Step(3);
  Check(CountBodies(test) == s_uiShapes - 1, "the head is still missing after the component was switched off and on");
}

/// A limb that was cut off flies on with the velocity it had, lands and stays on the floor.
static void TestLooseLimb()
{
  World test;
  test.AddFloor();
  test.Step(1);

  const plUInt32 uiOtherBodies = CountBodies(test);

  // round, wider at one end, 40 cm long
  plHybridArray<plVec3, 24> points;
  for (plUInt32 i = 0; i < 12; ++i)
  {
    const plAngle angle = plAngle::MakeFromDegree(i * 30.0f);
    const plVec3 vSide(plMath::Cos(angle), 0, plMath::Sin(angle));
    points.PushBack(vSide * 0.04f - plVec3(0, 0.2f, 0));
    points.PushBack(vSide * 0.05f + plVec3(0, 0.2f, 0));
  }

  plJoltLooseLimbDesc desc;
  desc.m_Points = points;
  desc.m_StartTransform = plTransform(plVec3(0, 0, 2.0f));
  desc.m_vLinearVelocity = plVec3(3.0f, 0, 1.0f);
  desc.m_vAngularVelocity = plVec3(0, 0, 4.0f);

  plGameObject* pLimb = test.CreateObject(plVec3::MakeZero());

  {
    PL_LOCK(test.GetWorld().GetWriteMarker());

    plJoltDynamicActorComponent* pActor = nullptr;
    Check(plJoltLooseLimb::SetUp(*pLimb, desc, &pActor).Succeeded(), "a loose limb can be set up");
    Check(pActor != nullptr, "the actor of the limb is returned");
  }

  test.Step(6);
  Check(CountBodies(test) == uiOtherBodies + 1, "a loose limb is one body");

  {
    PL_LOCK(test.GetWorld().GetReadMarker());
    const plJoltDynamicActorComponent* pActor = nullptr;
    Check(pLimb->TryGetComponentOfBaseType(pActor) && pActor->GetMass() > 2.0f && pActor->GetMass() < 3.0f, "a limb without a mass is as heavy as water");
  }

  const plVec3 vFlying = test.GetPosition(pLimb->GetHandle());
  Check(vFlying.x > 0.1f, "the limb flies on");
  Check(Shoot(test, vFlying + plVec3(0, 0, 0), plPhysicsShapeType::Dynamic) == plInvalidIndex, "characters are not blocked by a loose limb");

  test.StepSeconds(4.0f);

  const plVec3 vResting = test.GetPosition(pLimb->GetHandle());
  Check(vResting.IsValid() && vResting.z > 0.0f && vResting.z < 0.2f, "the limb lies on the floor");

  test.StepSeconds(1.0f);
  Check((test.GetPosition(pLimb->GetHandle()) - vResting).GetLength() < 0.05f, "the limb comes to rest");

  // hard enough for 200 m/s
  {
    PL_LOCK(test.GetWorld().GetWriteMarker());

    plMsgPhysicsAddImpulse push;
    push.m_vGlobalPosition = vResting;
    push.m_vImpulse = plVec3(0, 0, 500.0f);
    pLimb->SendMessage(push);
  }
  test.Step(6);

  const float fRisen = test.GetPosition(pLimb->GetHandle()).z - vResting.z;
  Check(fRisen > 0.3f && fRisen < 1.5f, "a push for an entire body doesn't shoot the limb away");

  // a flat piece of skin
  {
    const plVec3 flat[] = {plVec3(0, 0, 0), plVec3(0.1f, 0, 0), plVec3(0, 0.1f, 0), plVec3(0.1f, 0.1f, 0)};
    plJoltLooseLimbDesc skin;
    skin.m_Points = flat;
    skin.m_StartTransform = plTransform(plVec3(2.0f, 0, 1.0f));

    plGameObject* pSkin = test.CreateObject(plVec3::MakeZero());
    {
      PL_LOCK(test.GetWorld().GetWriteMarker());
      Check(plJoltLooseLimb::SetUp(*pSkin, skin).Succeeded(), "a flat limb can be set up");
    }
    test.StepSeconds(2.0f);

    const float fHeight = test.GetPosition(pSkin->GetHandle()).z;
    Check(fHeight > -0.01f && fHeight < 0.1f, "a flat limb falls to the floor and stays on it");
  }

  // nothing to build a body from
  plJoltLooseLimbDesc empty;
  plGameObject* pEmpty = test.CreateObject(plVec3(1, 2, 3));

  PL_LOCK(test.GetWorld().GetWriteMarker());
  Check(plJoltLooseLimb::SetUp(*pEmpty, empty).Failed(), "a limb without points fails");
  Check(pEmpty->GetComponents().IsEmpty(), "and leaves the object as it was");
}

/// Triangles hold nothing that is behind them. A limb that was pressed through a floor has to come back.
static void TestLooseLimbBelowFloor()
{
  World test;
  {
    plGameObject* pFloor = test.CreateObject(plVec3::MakeZero());
    PL_LOCK(test.GetWorld().GetWriteMarker());

    plPhysicsWorldModuleInterface::TriangleMeshColliderData data;
    for (const plVec3& vCorner : {plVec3(-10, -10, 0), plVec3(10, -10, 0), plVec3(10, 10, 0), plVec3(-10, 10, 0)})
      data.m_Vertices.PushBack(vCorner);
    for (plUInt32 uiIndex : {0, 1, 2, 0, 2, 3})
      data.m_Indices.PushBack(uiIndex);
    test.GetJolt().CreateTriangleMeshCollider(pFloor, data);
  }
  test.Step(1);

  plHybridArray<plVec3, 8> points;
  for (plUInt32 i = 0; i < 8; ++i)
    points.PushBack(plVec3(i & 1 ? 0.04f : -0.04f, i & 2 ? 0.2f : -0.2f, i & 4 ? 0.03f : -0.03f));

  plJoltLooseLimbDesc desc;
  desc.m_Points = points;

  // one that lands, one that is watched below the floor, one that is not
  constexpr float heights[] = {1.0f, -0.1f, -0.1f};
  plGameObjectHandle limbs[3];
  plVec3 vMiddle(2.0f, 0, 0.1f);

  for (plUInt32 i = 0; i < 3; ++i)
  {
    plGameObject* pLimb = test.CreateObject(plVec3::MakeZero());
    limbs[i] = pLimb->GetHandle();

    PL_LOCK(test.GetWorld().GetWriteMarker());
    desc.m_StartTransform = plTransform(plVec3(i * 2.0f, 0, heights[i]));
    Check(plJoltLooseLimb::SetUp(*pLimb, desc).Succeeded(), "a loose limb can be set up");
  }

  for (plUInt32 i = 0; i < 120; ++i)
  {
    test.Step(1);

    PL_LOCK(test.GetWorld().GetWriteMarker());
    plGameObject* pLimb = nullptr;
    if (test.GetWorld().TryGetObject(limbs[1], pLimb))
      plJoltLooseLimb::KeepOutside(*pLimb, vMiddle);
  }

  CheckNear(test.GetPosition(limbs[0]).z, 0.03f, 0.03f, "a limb lies on a floor of triangles");
  CheckNear(test.GetPosition(limbs[1]).z, 0.03f, 0.03f, "a limb that was pressed through the floor comes back");
  Check(test.GetPosition(limbs[2]).z < -5.0f, "without help it falls");
}

PL_CREATE_SIMPLE_TEST_GROUP(JoltGore);

PL_CREATE_SIMPLE_TEST(JoltGore, FittedSkeleton)
{
  TestFittedSkeleton();
}

PL_CREATE_SIMPLE_TEST(JoltGore, FittedMirroredSkeleton)
{
  TestFittedMirroredSkeleton(false);
  TestFittedMirroredSkeleton(true);
}

PL_CREATE_SIMPLE_TEST(JoltGore, FittedCreature)
{
  TestFittedCreature("SegmentA");

  // one bone of a human doesn't make it a human
  TestFittedCreature("Hips");
}

PL_CREATE_SIMPLE_TEST(JoltGore, Hitboxes)
{
  TestHitboxes();
}

PL_CREATE_SIMPLE_TEST(JoltGore, FilterIDs)
{
  TestFilterIDs();
}

PL_CREATE_SIMPLE_TEST(JoltGore, SeverBeforeStart)
{
  TestSeverBeforeStart();
}

PL_CREATE_SIMPLE_TEST(JoltGore, SeverWhileRunning)
{
  TestSeverWhileRunning();
}

PL_CREATE_SIMPLE_TEST(JoltGore, SeverWhileSpinning)
{
  TestSeverWhileSpinning();
}

PL_CREATE_SIMPLE_TEST(JoltGore, SeveredJointsAreKept)
{
  TestSeveredJointsAreKept();
}

PL_CREATE_SIMPLE_TEST(JoltGore, LooseLimb)
{
  TestLooseLimb();
}

PL_CREATE_SIMPLE_TEST(JoltGore, LooseLimbBelowFloor)
{
  TestLooseLimbBelowFloor();
}
