#pragma once

#include <Foundation/Containers/HybridArray.h>
#include <Foundation/Strings/HashedString.h>
#include <Foundation/Types/Variant.h>
#include <JoltPlugin/JoltPluginDLL.h>

class plSkeleton;
class plStreamReader;
class plStreamWriter;

/// \brief The joints at which a character lost a limb.
///
/// Only the joints at the cuts are stored. Every joint below a cut counts as severed as well.
class PL_JOLTPLUGIN_DLL plJoltSeveredJoints
{
public:
  plJoltSeveredJoints();
  ~plJoltSeveredJoints();

  bool IsEmpty() const { return m_Joints.IsEmpty(); }

  /// \brief The joints at the cuts, in the order they were added.
  plArrayPtr<const plHashedString> GetJoints() const { return m_Joints; }

  /// \brief Replaces all cuts. Returns whether anything changed.
  bool Set(plArrayPtr<const plHashedString> joints);

  /// \brief The same for an array of names that comes from a script.
  bool Set(const plVariantArray& joints);

  /// \brief Adds a cut. Returns whether anything changed.
  bool Add(const plHashedString& sJoint);

  /// \brief Removes all cuts. Returns whether anything changed.
  bool Clear();

  /// \brief Whether the joint or one of its parents is cut off.
  bool IsSevered(const plSkeleton& skeleton, plUInt16 uiJoint) const;

  /// \brief Whether the joint or one of its parents is cut off. Without a skeleton only the cuts themselves are known.
  bool IsSevered(const plSkeleton* pSkeleton, const plHashedString& sJoint) const;

  void Save(plStreamWriter& inout_stream) const;
  void Load(plStreamReader& inout_stream);

private:
  plHybridArray<plHashedString, 4> m_Joints;
};
