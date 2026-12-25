#pragma once

#include <Core/ResourceManager/ResourceHandle.h>
#include <JoltPlugin/JoltPluginDLL.h>

class plMeshResourceDescriptor;
struct plSkeletonResourceDescriptor;

using plMeshResourceHandle = plTypedResourceHandle<class plMeshResource>;
using plSkeletonResourceHandle = plTypedResourceHandle<class plSkeletonResource>;

/// \brief Gives characters whose skeleton has no physics shapes a set of them, so that ragdolls and hitboxes work without any setup.
///
/// Every body part gets one capsule or sphere that is fitted to its skin. On a humanoid the parts are found with
/// plHumanoidAutoMapBones(), and the joints between them bend the way those of a human do. The parts of any other creature are the
/// joints that move a good share of its skin, and all their joints bend equally far.
class PL_JOLTPLUGIN_DLL plJoltSkeletonFitter
{
public:
  /// \brief Whether the skeleton has at least one physics shape.
  static bool HasShapes(const plSkeletonResourceDescriptor& skeleton);

  /// \brief Copies the skeleton and gives the copy shapes and joint limits. Existing shapes are not copied.
  ///
  /// The joints of the copy are the same and in the same order. Fails when the mesh has no skinning data for this skeleton.
  static plResult Fit(const plSkeletonResourceDescriptor& skeleton, const plMeshResourceDescriptor& mesh, plSkeletonResourceDescriptor& out_fitted);

  /// \brief Returns a skeleton with shapes: hSkeleton itself when it has some, else a copy that is fitted to the mesh.
  ///
  /// The copy is made once for a mesh and a skeleton and shared by all characters that use both, for as long as one of them does.
  /// The first call loads the mesh into main memory and waits for that, so make it from a background task.
  /// Returns hSkeleton when no shapes could be fitted.
  static plSkeletonResourceHandle GetOrCreateFittedSkeleton(const plMeshResourceHandle& hMesh, const plSkeletonResourceHandle& hSkeleton);
};
