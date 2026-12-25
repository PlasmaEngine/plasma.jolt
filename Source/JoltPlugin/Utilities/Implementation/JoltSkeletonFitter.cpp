#include <JoltPlugin/JoltPluginPCH.h>

#include <Core/Physics/SurfaceResource.h>
#include <Core/ResourceManager/ResourceManager.h>
#include <JoltPlugin/CharacterCloth/JoltClothBuilder.h>
#include <JoltPlugin/Utilities/JoltSkeletonFitter.h>
#include <RendererCore/AnimationSystem/AnimationPose.h>
#include <RendererCore/AnimationSystem/HumanoidAvatar.h>
#include <RendererCore/AnimationSystem/SkeletonBuilder.h>
#include <RendererCore/AnimationSystem/SkeletonResource.h>
#include <RendererCore/Meshes/CpuMeshResource.h>
#include <RendererCore/Meshes/MeshResource.h>

namespace
{
  constexpr plUInt32 s_uiMaxParts = 20;

  /// How a joint bends, as angles from the rest pose.
  struct JointRange
  {
    enum class Toward : plUInt8
    {
      Nothing, ///< bends equally far in all directions
      Front,
      Back,
      Down,
    };

    Toward m_Toward = Toward::Nothing;
    float m_fMinDegree = -30.0f; ///< away from m_Toward
    float m_fMaxDegree = 30.0f;  ///< toward m_Toward
    float m_fSideDegree = 30.0f;
    float m_fTwistDegree = 15.0f;
  };

  JointRange GetRange(plUInt8 uiBone)
  {
    using Toward = JointRange::Toward;

    switch (uiBone)
    {
      case plHumanoidBone::Spine:
      case plHumanoidBone::MiddleSpine:
      case plHumanoidBone::Chest:
        return {Toward::Front, -12.0f, 25.0f, 15.0f, 12.0f};

      case plHumanoidBone::Neck:
      case plHumanoidBone::Head:
        return {Toward::Front, -30.0f, 30.0f, 25.0f, 30.0f};

      case plHumanoidBone::LeftUpperLeg:
      case plHumanoidBone::RightUpperLeg:
        return {Toward::Front, -20.0f, 95.0f, 30.0f, 20.0f};

      case plHumanoidBone::LeftLowerLeg:
      case plHumanoidBone::RightLowerLeg:
        return {Toward::Back, -2.0f, 130.0f, 4.0f, 4.0f};

      case plHumanoidBone::LeftFoot:
      case plHumanoidBone::RightFoot:
        return {Toward::Nothing, -25.0f, 25.0f, 15.0f, 10.0f};

      case plHumanoidBone::LeftUpperArm:
      case plHumanoidBone::RightUpperArm:
        // the limit toward the hanging arm depends on how far the rest pose holds the arm up
        return {Toward::Down, -60.0f, 10.0f, 75.0f, 40.0f};

      case plHumanoidBone::LeftLowerArm:
      case plHumanoidBone::RightLowerArm:
        return {Toward::Front, -2.0f, 135.0f, 5.0f, 35.0f};

      case plHumanoidBone::LeftHand:
      case plHumanoidBone::RightHand:
        return {Toward::Nothing, -45.0f, 45.0f, 25.0f, 10.0f};

      default:
        return {};
    }
  }

  /// The bone of the body part that hangs on this one, or COUNT for the last one of a limb.
  plUInt8 GetNextBone(plUInt8 uiBone)
  {
    switch (uiBone)
    {
      case plHumanoidBone::LeftUpperLeg:
      case plHumanoidBone::LeftLowerLeg:
      case plHumanoidBone::RightUpperLeg:
      case plHumanoidBone::RightLowerLeg:
      case plHumanoidBone::LeftUpperArm:
      case plHumanoidBone::LeftLowerArm:
      case plHumanoidBone::RightUpperArm:
      case plHumanoidBone::RightLowerArm:
        return static_cast<plUInt8>(uiBone + 1);

      case plHumanoidBone::Neck:
        return plHumanoidBone::Head;

      default:
        return plHumanoidBone::COUNT;
    }
  }

  /// Shoulders and toes are too small for a body of their own.
  bool IsPart(plUInt8 uiBone)
  {
    return uiBone != plHumanoidBone::LeftShoulder && uiBone != plHumanoidBone::RightShoulder && uiBone != plHumanoidBone::LeftToes && uiBone != plHumanoidBone::RightToes;
  }

  class Fitter
  {
  public:
    Fitter(const plSkeletonResourceDescriptor& skeleton, const plMeshResourceDescriptor& mesh)
      : m_Source(skeleton)
      , m_Skeleton(skeleton.m_Skeleton)
      , m_Mesh(mesh)
    {
    }

    plResult Run(plSkeletonResourceDescriptor& out_fitted)
    {
      ComputeRestPose();

      if (ReadSkin().Failed())
        return PL_FAILURE;

      m_PartOfJoint.SetCount(m_Skeleton.GetJointCount(), plInvalidJointIndex);

      if (FindHumanoidBones())
        ChooseHumanoidParts();
      else
        ChooseLargeParts();

      if (FitShapes() == 0)
        return PL_FAILURE;

      FindDirections();
      Build(out_fitted);
      return PL_SUCCESS;
    }

  private:
    struct Joint
    {
      /// Where the ragdoll body or hitbox of this joint is in the rest pose, in the space of the character's object.
      plVec3 m_vPosition = plVec3::MakeZero();
      plQuat m_qRotation = plQuat::MakeIdentity();

      plMat4 m_mRestPose = plMat4::MakeIdentity(); ///< the same with the scale and the mirroring that a body can't have
      plMat4 m_mToBody = plMat4::MakeIdentity();   ///< from the mesh to the body
      bool m_bInMesh = false;

      plUInt8 m_uiBone = plHumanoidBone::COUNT;
      plUInt32 m_uiVertices = 0;
      const plJoltClothCollider* m_pShape = nullptr;
    };

    struct SkinVertex
    {
      plVec3 m_vPosition;
      plUInt16 m_uiJoint[4]; ///< plInvalidJointIndex for bones the skeleton doesn't have
      float m_fWeight[4];
    };

    /// Root transform, rest pose and mesh can all be mirrored, each on its own. The bodies are placed with
    /// plMsgAnimationPoseUpdated::ComputeFullBoneTransform(), so doing the same here gets every combination right.
    void ComputeRestPose()
    {
      const plMat4 mRoot = m_Source.m_RootTransform.GetAsMat4();
      const plUInt16 uiJoints = m_Skeleton.GetJointCount();
      m_Joints.SetCount(uiJoints);

      plDynamicArray<plMat4> pose;
      pose.SetCount(uiJoints);

      for (plUInt16 j = 0; j < uiJoints; ++j)
      {
        const plSkeletonJoint& joint = m_Skeleton.GetJointByIndex(j);
        const plMat4 mLocal = joint.GetRestPoseLocalTransform().GetAsMat4();

        pose[j] = joint.GetParentIndex() < j ? pose[joint.GetParentIndex()] * mLocal : mLocal;
        plMsgAnimationPoseUpdated::ComputeFullBoneTransform(mRoot, pose[j], m_Joints[j].m_mRestPose, m_Joints[j].m_qRotation);
        m_Joints[j].m_vPosition = m_Joints[j].m_mRestPose.GetTranslationVector();
      }
    }

    /// Collects the skin that is not part of a garment, with skeleton joints instead of the mesh's bones.
    plResult ReadSkin()
    {
      const plMeshBufferResourceDescriptor& buffer = m_Mesh.MeshBufferDesc();
      const plUInt32 uiVertices = buffer.GetVertexCount();

      if (uiVertices == 0 || m_Mesh.m_Bones.IsEmpty() || !buffer.GetVertexStreamConfig().HasSkinningData())
        return PL_FAILURE;

      plDynamicArray<plUInt16> jointOfBone;

      for (auto it = m_Mesh.m_Bones.GetIterator(); it.IsValid(); ++it)
      {
        const plUInt32 uiBone = it.Value().m_uiBoneIndex;
        const plUInt16 uiJoint = m_Skeleton.FindJointByName(it.Key());

        while (jointOfBone.GetCount() <= uiBone)
          jointOfBone.PushBack(plInvalidJointIndex);

        jointOfBone[uiBone] = uiJoint;

        if (uiJoint == plInvalidJointIndex)
          continue;

        // skins the vertices in the rest pose, then takes them into the space of the body
        Joint& joint = m_Joints[uiJoint];
        joint.m_mToBody = plTransform(joint.m_vPosition, joint.m_qRotation).GetAsMat4().GetInverse() * joint.m_mRestPose * it.Value().m_GlobalInverseRestPoseMatrix;
        joint.m_bInMesh = true;
      }

      plDynamicArray<bool> isGarment;
      isGarment.SetCount(uiVertices, false);

      for (const auto& garment : m_Mesh.GetClothSubMeshes())
      {
        const plUInt32 uiEnd = garment.m_bIsProxy ? 0 : plMath::Min(garment.m_uiFirstVertex + garment.m_uiVertexCount, uiVertices);
        for (plUInt32 v = garment.m_uiFirstVertex; v < uiEnd; ++v)
        {
          isGarment[v] = true;
        }
      }

      for (plUInt32 v = 0; v < uiVertices; ++v)
      {
        if (isGarment[v])
          continue;

        const plVec4U16 bones = buffer.GetBoneIndices(v);
        const plVec4 weights = buffer.GetBoneWeights(v);

        SkinVertex& vertex = m_Skin.ExpandAndGetRef();
        vertex.m_vPosition = buffer.GetPosition(v);

        for (plUInt32 i = 0; i < 4; ++i)
        {
          const plUInt16 uiBone = bones.GetData()[i];
          vertex.m_uiJoint[i] = uiBone < jointOfBone.GetCount() ? jointOfBone[uiBone] : plInvalidJointIndex;
          vertex.m_fWeight[i] = weights.GetData()[i];
        }
      }

      return m_Skin.IsEmpty() ? PL_FAILURE : PL_SUCCESS;
    }

    bool FindHumanoidBones()
    {
      for (plUInt16& uiJoint : m_JointOfBone)
        uiJoint = plInvalidJointIndex;

      if (m_Source.m_HumanoidAvatar.IsValidHumanoid())
      {
        for (plUInt32 b = 0; b < plHumanoidBone::COUNT; ++b)
          m_JointOfBone[b] = m_Source.m_HumanoidAvatar.m_JointIndices[b];
      }
      else
      {
        plString names[plHumanoidBone::COUNT];

        {
          // a creature that is not a humanoid is nothing to warn about
          PL_LOG_BLOCK_MUTE();
          plHumanoidAutoMapBones(m_Skeleton, plMakeArrayPtr(names));
        }

        for (plUInt32 b = 0; b < plHumanoidBone::COUNT; ++b)
        {
          if (!names[b].IsEmpty())
            m_JointOfBone[b] = m_Skeleton.FindJointByName(plTempHashedString(names[b].GetView()));
        }
      }

      constexpr plUInt8 required[] = {plHumanoidBone::Hips, plHumanoidBone::LeftUpperLeg, plHumanoidBone::LeftLowerLeg, plHumanoidBone::RightUpperLeg, plHumanoidBone::RightLowerLeg,
        plHumanoidBone::LeftUpperArm, plHumanoidBone::LeftLowerArm, plHumanoidBone::RightUpperArm, plHumanoidBone::RightLowerArm};

      for (plUInt8 uiBone : required)
      {
        if (m_JointOfBone[uiBone] >= m_Joints.GetCount())
          return false;
      }

      return true;
    }

    void ChooseHumanoidParts()
    {
      for (plUInt8 b = 0; b < plHumanoidBone::COUNT; ++b)
      {
        if (IsPart(b) && m_JointOfBone[b] < m_Joints.GetCount())
          m_Joints[m_JointOfBone[b]].m_uiBone = b;
      }

      for (plUInt16 j = 0; j < m_Joints.GetCount(); ++j)
      {
        plUInt16 uiPart = j;
        while (uiPart != plInvalidJointIndex && m_Joints[uiPart].m_uiBone == plHumanoidBone::COUNT)
          uiPart = m_Skeleton.GetJointByIndex(uiPart).GetParentIndex();

        // hair, tails and weapons hang on the body, but they must not make its shapes bigger
        if (uiPart != plInvalidJointIndex && IsWithinPart(j, uiPart))
          m_PartOfJoint[j] = uiPart;
      }
    }

    bool IsWithinPart(plUInt16 uiJoint, plUInt16 uiPart) const
    {
      if (uiJoint == uiPart)
        return true;

      const plUInt8 uiNext = GetNextBone(m_Joints[uiPart].m_uiBone);
      plUInt16 uiEnd = uiNext != plHumanoidBone::COUNT ? m_JointOfBone[uiNext] : plInvalidJointIndex;

      // hands, feet, the head and the torso are about as long as the part they hang on
      if (uiEnd >= m_Joints.GetCount())
        uiEnd = m_Skeleton.GetJointByIndex(uiPart).GetParentIndex();
      if (uiEnd >= m_Joints.GetCount())
        return true;

      const plVec3 vPart = m_Joints[uiPart].m_vPosition;
      return (m_Joints[uiJoint].m_vPosition - vPart).GetLength() <= (m_Joints[uiEnd].m_vPosition - vPart).GetLength() * 1.2f;
    }

    /// Joints that move little skin belong to the part of their parent.
    void ChooseLargeParts()
    {
      for (const SkinVertex& vertex : m_Skin)
      {
        plUInt32 uiStrongest = 0;
        for (plUInt32 i = 1; i < 4; ++i)
        {
          if (vertex.m_fWeight[i] > vertex.m_fWeight[uiStrongest])
            uiStrongest = i;
        }

        if (vertex.m_uiJoint[uiStrongest] != plInvalidJointIndex)
          ++m_Joints[vertex.m_uiJoint[uiStrongest]].m_uiVertices;
      }

      plDynamicArray<plUInt32> sizes;
      for (const Joint& joint : m_Joints)
        sizes.PushBack(joint.m_uiVertices);

      sizes.Sort([](plUInt32 a, plUInt32 b)
        { return a > b; });

      plUInt32 uiMinVertices = plMath::Max(12u, m_Skin.GetCount() / 100);
      if (sizes.GetCount() > s_uiMaxParts)
        uiMinVertices = plMath::Max(uiMinVertices, sizes[s_uiMaxParts] + 1);

      for (plUInt16 j = 0; j < m_Joints.GetCount(); ++j)
      {
        const plUInt16 uiParent = m_Skeleton.GetJointByIndex(j).GetParentIndex();

        if (m_Joints[j].m_uiVertices >= uiMinVertices)
          m_PartOfJoint[j] = j;
        else if (uiParent < j)
          m_PartOfJoint[j] = m_PartOfJoint[uiParent];
      }
    }

    plUInt32 FitShapes()
    {
      plDynamicArray<plVec3> positions;
      plDynamicArray<plVec4U16> joints;
      plDynamicArray<plVec4> weights;

      for (const SkinVertex& vertex : m_Skin)
      {
        const plUInt16 uiPart = FindPart(vertex);
        if (uiPart == plInvalidJointIndex)
          continue;

        positions.PushBack(vertex.m_vPosition);
        joints.PushBack(plVec4U16(uiPart, 0, 0, 0));
        weights.PushBack(plVec4(1, 0, 0, 0));
      }

      plDynamicArray<plHashedString> names;
      plDynamicArray<plMat4> toBody;
      for (plUInt16 j = 0; j < m_Joints.GetCount(); ++j)
      {
        names.PushBack(m_Skeleton.GetJointByIndex(j).GetName());
        toBody.PushBack(m_Joints[j].m_mToBody);
      }

      plJoltClothSkinFitOptions options;
      options.m_uiMinVertices = 6; // the limbs of a character for the distance may have only two rings of vertices
      plJoltClothBuilder::FitCollidersFromSkin(positions, joints, weights, names, toBody, options, nullptr, m_Shapes);

      for (const plJoltClothCollider& shape : m_Shapes)
        m_Joints[m_Skeleton.FindJointByName(shape.m_sJoint)].m_pShape = &shape;

      return m_Shapes.GetCount();
    }

    /// The part that most of a vertex belongs to. The twist joints of a limb count together with the limb.
    plUInt16 FindPart(const SkinVertex& vertex) const
    {
      for (plUInt32 i = 0; i < 4; ++i)
      {
        const plUInt16 uiPart = vertex.m_uiJoint[i] != plInvalidJointIndex ? m_PartOfJoint[vertex.m_uiJoint[i]] : plInvalidJointIndex;

        // without a bind pose in the mesh the skin can't be moved into the space of the joint
        if (uiPart == plInvalidJointIndex || !m_Joints[uiPart].m_bInMesh)
          continue;

        float fWeight = 0.0f;
        for (plUInt32 k = 0; k < 4; ++k)
        {
          if (vertex.m_uiJoint[k] != plInvalidJointIndex && m_PartOfJoint[vertex.m_uiJoint[k]] == uiPart)
            fWeight += vertex.m_fWeight[k];
        }

        if (fWeight >= 0.5f)
          return uiPart;
      }

      return plInvalidJointIndex;
    }

    plVec3 GetShapeCenter(const Joint& joint) const
    {
      return joint.m_vPosition + joint.m_qRotation * joint.m_pShape->m_Transform.m_vPosition;
    }

    /// Finds out where up and front are. The feet point to the front, which also works for a mirrored skeleton.
    void FindDirections()
    {
      m_vUp.SetZero();
      m_vFront.SetZero();

      for (const auto uiBone : {plHumanoidBone::Hips, plHumanoidBone::LeftUpperArm, plHumanoidBone::RightUpperArm})
      {
        if (m_JointOfBone[uiBone] >= m_Joints.GetCount())
          return;
      }

      const plVec3 vHips = m_Joints[m_JointOfBone[plHumanoidBone::Hips]].m_vPosition;
      const plVec3 vShoulders = (m_Joints[m_JointOfBone[plHumanoidBone::LeftUpperArm]].m_vPosition + m_Joints[m_JointOfBone[plHumanoidBone::RightUpperArm]].m_vPosition) * 0.5f;

      m_vUp = vShoulders - vHips;
      if (m_vUp.NormalizeIfNotZero(plVec3::MakeZero()).Failed())
        return;

      for (const auto uiFoot : {plHumanoidBone::LeftFoot, plHumanoidBone::RightFoot})
      {
        if (m_JointOfBone[uiFoot] < m_Joints.GetCount() && m_Joints[m_JointOfBone[uiFoot]].m_pShape != nullptr)
          m_vFront += GetShapeCenter(m_Joints[m_JointOfBone[uiFoot]]) - m_Joints[m_JointOfBone[uiFoot]].m_vPosition;
      }

      m_vFront -= m_vUp * m_vFront.Dot(m_vUp);

      if (m_vFront.GetLength() < 0.02f || m_vFront.NormalizeIfNotZero(plVec3::MakeZero()).Failed())
        m_vFront.SetZero();
    }

    plVec3 GetBoneDirection(const Joint& joint) const
    {
      const plUInt8 uiNext = joint.m_uiBone != plHumanoidBone::COUNT ? GetNextBone(joint.m_uiBone) : static_cast<plUInt8>(plHumanoidBone::COUNT);

      plVec3 vDirection = GetShapeCenter(joint) - joint.m_vPosition;
      if (uiNext != plHumanoidBone::COUNT && m_JointOfBone[uiNext] < m_Joints.GetCount())
        vDirection = m_Joints[m_JointOfBone[uiNext]].m_vPosition - joint.m_vPosition;

      vDirection.NormalizeIfNotZero(joint.m_qRotation * plVec3::MakeAxisY()).IgnoreResult();
      return vDirection;
    }

    plVec3 GetTarget(JointRange::Toward toward) const
    {
      switch (toward)
      {
        case JointRange::Toward::Front:
          return m_vFront;
        case JointRange::Toward::Back:
          return -m_vFront;
        case JointRange::Toward::Down:
          return -m_vUp;
        default:
          return plVec3::MakeZero();
      }
    }

    void SetLimit(plSkeletonBuilder& ref_builder, plUInt16 uiJoint, plUInt16 uiParentPart) const
    {
      const Joint& joint = m_Joints[uiJoint];
      const plVec3 vBone = GetBoneDirection(joint);
      const plVec3 vTarget = GetTarget(GetRange(joint.m_uiBone).m_Toward);

      JointRange range = GetRange(joint.m_uiBone);

      if (range.m_Toward == JointRange::Toward::Down)
        range.m_fMaxDegree += plMath::ACos(plMath::Clamp(vBone.Dot(vTarget), -1.0f, 1.0f)).GetDegree();

      plVec3 vBend = vBone.CrossRH(vTarget);

      if (vBend.GetLength() < 0.2f || vBend.NormalizeIfNotZero(plVec3::MakeZero()).Failed())
      {
        // The joint already points there or the direction is unknown, so there is no telling which way it bends.
        const float fWidest = plMath::Max(range.m_fMaxDegree, range.m_fSideDegree) * 0.6f;
        range.m_fMaxDegree = fWidest;
        range.m_fMinDegree = -fWidest;
        range.m_fSideDegree = fWidest;
        vBend = vBone.GetOrthogonalVector();
        vBend.Normalize();
      }

      const plVec3 vSide = vBone.CrossRH(vBend);
      const float fHalfBend = (range.m_fMaxDegree - range.m_fMinDegree) * 0.5f;
      const plAngle center = plAngle::MakeFromDegree((range.m_fMaxDegree + range.m_fMinDegree) * 0.5f);

      // The limits apply to the joint's own axes, which seldom match the directions of the bone.
      auto GetAxisLimit = [&](const plVec3& vLocalAxis)
      {
        const plVec3 vAxis = joint.m_qRotation * vLocalAxis;
        const float fBone = vAxis.Dot(vBone);
        const float fBend = vAxis.Dot(vBend);
        const float fSide = vAxis.Dot(vSide);

        return plAngle::MakeFromDegree(plMath::Clamp(fBone * fBone * range.m_fTwistDegree + fBend * fBend * fHalfBend + fSide * fSide * range.m_fSideDegree, 1.0f, 170.0f));
      };

      // The limits are symmetric, so the middle of the range becomes the joint's neutral pose.
      const plQuat qNeutral = m_Joints[uiParentPart].m_qRotation.GetInverse() * plQuat::MakeFromAxisAndAngle(vBend, center) * joint.m_qRotation;

      // On a ragdoll the Y limit restricts the rotation around the joint's X axis and the twist limit the one around its Y axis.
      ref_builder.SetJointLimit(uiJoint, qNeutral, plSkeletonJointType::SwingTwist, GetAxisLimit(plVec3::MakeAxisX()), GetAxisLimit(plVec3::MakeAxisZ()), GetAxisLimit(plVec3::MakeAxisY()), plAngle(), 3.0f);
    }

    void AddShape(const Joint& joint, plUInt16 uiJoint, plSkeletonResourceDescriptor& ref_fitted) const
    {
      const plJoltClothCollider& shape = *joint.m_pShape;

      plSkeletonResourceGeometry& geo = ref_fitted.m_Geometry.ExpandAndGetRef();
      geo.m_uiAttachedToJoint = uiJoint;
      geo.m_Transform = shape.m_Transform;
      geo.m_Transform.m_vScale.Set(1.0f, 1.0f, shape.m_fRadius);
      geo.m_Type = plSkeletonJointGeometryType::Sphere;

      if (shape.m_Type == plJoltClothCollider::Type::Capsule)
      {
        geo.m_Type = plSkeletonJointGeometryType::Capsule;
        geo.m_Transform.m_vScale.x = shape.m_fLength;

        // the capsule of a skeleton gets moved by half its length along X, whatever its rotation is
        geo.m_Transform.m_vPosition.x -= shape.m_fLength * 0.5f;
      }
    }

    void Build(plSkeletonResourceDescriptor& out_fitted) const
    {
      out_fitted.m_RootTransform = m_Source.m_RootTransform;
      out_fitted.m_fMaxImpulse = m_Source.m_fMaxImpulse;
      out_fitted.m_uiLeftFootJoint = m_Source.m_uiLeftFootJoint;
      out_fitted.m_uiRightFootJoint = m_Source.m_uiRightFootJoint;
      out_fitted.m_HumanoidAvatar = m_Source.m_HumanoidAvatar;
      out_fitted.m_Geometry.Clear();

      plSkeletonBuilder builder;

      for (plUInt16 j = 0; j < m_Joints.GetCount(); ++j)
      {
        const plSkeletonJoint& joint = m_Skeleton.GetJointByIndex(j);

        builder.AddJoint(joint.GetName(), joint.GetRestPoseLocalTransform(), joint.GetParentIndex());
        builder.SetJointCollisionLayer(j, joint.GetCollisionLayer());

        if (joint.GetSurface().IsValid())
          builder.SetJointSurface(j, joint.GetSurface().GetResourceID());

        if (m_Joints[j].m_pShape == nullptr)
          continue;

        AddShape(m_Joints[j], j, out_fitted);

        plUInt16 uiParentPart = joint.GetParentIndex();
        while (uiParentPart != plInvalidJointIndex && m_Joints[uiParentPart].m_pShape == nullptr)
          uiParentPart = m_Skeleton.GetJointByIndex(uiParentPart).GetParentIndex();

        if (uiParentPart != plInvalidJointIndex)
          SetLimit(builder, j, uiParentPart);
      }

      builder.BuildSkeleton(out_fitted.m_Skeleton);

      // Shapes are relative to the bone direction, and with +X that is the space of the body. It is also the default, which a skeleton
      // falls back to when it is moved.
      out_fitted.m_Skeleton.m_BoneDirection = plBasisAxis::PositiveX;
    }

    const plSkeletonResourceDescriptor& m_Source;
    const plSkeleton& m_Skeleton;
    const plMeshResourceDescriptor& m_Mesh;

    plDynamicArray<Joint> m_Joints;
    plDynamicArray<SkinVertex> m_Skin;
    plDynamicArray<plUInt16> m_PartOfJoint; ///< the joint whose shape covers the skin of this one
    plUInt16 m_JointOfBone[plHumanoidBone::COUNT];
    plDynamicArray<plJoltClothCollider> m_Shapes;

    plVec3 m_vUp = plVec3::MakeZero();
    plVec3 m_vFront = plVec3::MakeZero();
  };
} // namespace

bool plJoltSkeletonFitter::HasShapes(const plSkeletonResourceDescriptor& skeleton)
{
  for (const plSkeletonResourceGeometry& geo : skeleton.m_Geometry)
  {
    if (geo.m_Type != plSkeletonJointGeometryType::None)
      return true;
  }

  return false;
}

plResult plJoltSkeletonFitter::Fit(const plSkeletonResourceDescriptor& skeleton, const plMeshResourceDescriptor& mesh, plSkeletonResourceDescriptor& out_fitted)
{
  Fitter fitter(skeleton, mesh);
  return fitter.Run(out_fitted);
}

plSkeletonResourceHandle plJoltSkeletonFitter::GetOrCreateFittedSkeleton(const plMeshResourceHandle& hMesh, const plSkeletonResourceHandle& hSkeleton)
{
  if (!hMesh.IsValid() || !hSkeleton.IsValid())
    return hSkeleton;

  plResourceLock<plSkeletonResource> pSkeleton(hSkeleton, plResourceAcquireMode::BlockTillLoaded_NeverFail);
  if (pSkeleton.GetAcquireResult() != plResourceAcquireResult::Final || HasShapes(pSkeleton->GetDescriptor()))
    return hSkeleton;

  plStringBuilder sName;
  sName.SetFormat("JoltFitted-{}-{}", hMesh.GetResourceID(), hSkeleton.GetResourceID());

  const plSkeletonResourceHandle hExisting = plResourceManager::GetExistingResource<plSkeletonResource>(sName);
  if (hExisting.IsValid())
    return hExisting;

  const plCpuMeshResourceHandle hCpuMesh = plResourceManager::LoadResource<plCpuMeshResource>(hMesh.GetResourceID());
  plResourceLock<plCpuMeshResource> pCpuMesh(hCpuMesh, plResourceAcquireMode::BlockTillLoaded_NeverFail);
  if (pCpuMesh.GetAcquireResult() != plResourceAcquireResult::Final)
    return hSkeleton;

  plSkeletonResourceDescriptor fitted;
  if (Fit(pSkeleton->GetDescriptor(), pCpuMesh->GetDescriptor(), fitted).Failed())
    return hSkeleton;

  return plResourceManager::GetOrCreateResource<plSkeletonResource>(sName, std::move(fitted), sName);
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Utilities_Implementation_JoltSkeletonFitter);
