#include <JoltPlugin/JoltPluginPCH.h>

#include <Foundation/IO/Stream.h>
#include <JoltPlugin/Utilities/JoltSeveredJoints.h>
#include <RendererCore/AnimationSystem/Skeleton.h>

plJoltSeveredJoints::plJoltSeveredJoints() = default;
plJoltSeveredJoints::~plJoltSeveredJoints() = default;

bool plJoltSeveredJoints::Set(plArrayPtr<const plHashedString> joints)
{
  plHybridArray<plHashedString, 4> unique;

  for (const plHashedString& sJoint : joints)
  {
    if (!sJoint.IsEmpty() && !unique.Contains(sJoint))
      unique.PushBack(sJoint);
  }

  bool bChanged = unique.GetCount() != m_Joints.GetCount();
  for (const plHashedString& sJoint : unique)
  {
    bChanged = bChanged || !m_Joints.Contains(sJoint);
  }

  if (bChanged)
    m_Joints = unique;

  return bChanged;
}

bool plJoltSeveredJoints::Set(const plVariantArray& joints)
{
  plHybridArray<plHashedString, 4> names;

  for (const plVariant& joint : joints)
  {
    if (joint.CanConvertTo<plString>())
      names.ExpandAndGetRef().Assign(joint.ConvertTo<plString>());
  }

  return Set(names.GetArrayPtr());
}

bool plJoltSeveredJoints::Add(const plHashedString& sJoint)
{
  if (sJoint.IsEmpty() || m_Joints.Contains(sJoint))
    return false;

  m_Joints.PushBack(sJoint);
  return true;
}

bool plJoltSeveredJoints::Clear()
{
  if (m_Joints.IsEmpty())
    return false;

  m_Joints.Clear();
  return true;
}

bool plJoltSeveredJoints::IsSevered(const plSkeleton& skeleton, plUInt16 uiJoint) const
{
  if (m_Joints.IsEmpty())
    return false;

  while (uiJoint < skeleton.GetJointCount())
  {
    const plSkeletonJoint& joint = skeleton.GetJointByIndex(uiJoint);

    if (m_Joints.Contains(joint.GetName()))
      return true;

    uiJoint = joint.GetParentIndex();
  }

  return false;
}

bool plJoltSeveredJoints::IsSevered(const plSkeleton* pSkeleton, const plHashedString& sJoint) const
{
  if (m_Joints.Contains(sJoint))
    return true;

  return pSkeleton != nullptr && IsSevered(*pSkeleton, pSkeleton->FindJointByName(sJoint));
}

void plJoltSeveredJoints::Save(plStreamWriter& inout_stream) const
{
  inout_stream.WriteArray(m_Joints).AssertSuccess();
}

void plJoltSeveredJoints::Load(plStreamReader& inout_stream)
{
  inout_stream.ReadArray(m_Joints).AssertSuccess();
}

PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Utilities_Implementation_JoltSeveredJoints);
