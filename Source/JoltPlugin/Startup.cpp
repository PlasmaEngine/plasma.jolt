#include <JoltPlugin/JoltPluginPCH.h>

#include <Foundation/Configuration/Startup.h>
#include <JoltPlugin/CharacterCloth/JoltClothResource.h>
#include <JoltPlugin/Resources/JoltDestructibleMeshResource.h>
#include <JoltPlugin/Resources/JoltMeshResource.h>
#include <JoltPlugin/System/JoltCore.h>

// clang-format off
PL_BEGIN_SUBSYSTEM_DECLARATION(Jolt, JoltPlugin)

  BEGIN_SUBSYSTEM_DEPENDENCIES
    "Foundation",
    "Core"
  END_SUBSYSTEM_DEPENDENCIES

  ON_CORESYSTEMS_STARTUP
  {
    plResourceManager::RegisterResourceForAssetType("Jolt_Colmesh_Triangle", plGetStaticRTTI<plJoltMeshResource>());
    plResourceManager::RegisterResourceForAssetType("Jolt_Colmesh_Convex", plGetStaticRTTI<plJoltMeshResource>());

    plResourceManager::RegisterResourceForAssetType("DestructibleMesh", plGetStaticRTTI<plJoltDestructibleMeshResource>());
    plResourceManager::RegisterResourceForAssetType("Jolt_Cloth", plGetStaticRTTI<plJoltClothResource>());

    plJoltMeshResourceDescriptor desc;
    plJoltMeshResourceHandle hResource = plResourceManager::CreateResource<plJoltMeshResource>("Missing Jolt Mesh", std::move(desc), "Empty collision mesh");
    plResourceManager::SetResourceTypeMissingFallback<plJoltMeshResource>(hResource);

    plJoltDestructibleMeshResourceDescriptor descDestructible;
    plJoltDestructibleMeshResourceHandle hDestructibleResource = plResourceManager::CreateResource<plJoltDestructibleMeshResource>("Missing Destructible Mesh", std::move(descDestructible), "Empty destructible mesh");
    plResourceManager::SetResourceTypeMissingFallback<plJoltDestructibleMeshResource>(hDestructibleResource);

    plJoltCore::Startup();
  }

  ON_CORESYSTEMS_SHUTDOWN
  {
    plResourceManager::SetResourceTypeMissingFallback<plJoltMeshResource>(plJoltMeshResourceHandle());
    plResourceManager::SetResourceTypeMissingFallback<plJoltDestructibleMeshResource>(plJoltDestructibleMeshResourceHandle());

    // Cloth and collision mesh resources hold Jolt objects, which are freed through the allocator that plJoltCore::Shutdown() removes.
    plResourceManager::FreeAllUnusedResources();

    plJoltCore::Shutdown();

    plJoltMeshResource::CleanupDynamicPluginReferences();
    plJoltDestructibleMeshResource::CleanupDynamicPluginReferences();
    plJoltClothResource::CleanupDynamicPluginReferences();
  }

PL_END_SUBSYSTEM_DECLARATION;
// clang-format on


PL_STATICLINK_FILE(JoltPlugin, JoltPlugin_Startup);
