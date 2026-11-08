#include <RigLogicPlugin/RigLogicPCH.h>

#include <Core/ResourceManager/ResourceManager.h>
#include <Foundation/Configuration/Startup.h>
#include <RigLogicPlugin/Rig/RigLogicResource.h>

// clang-format off
PL_BEGIN_SUBSYSTEM_DECLARATION(RigLogic, RigLogicPlugin)

  BEGIN_SUBSYSTEM_DEPENDENCIES
    "Foundation",
    "Core"
  END_SUBSYSTEM_DEPENDENCIES

  ON_CORESYSTEMS_STARTUP
  {
    plResourceManager::RegisterResourceForAssetType("RigLogic Rig", plGetStaticRTTI<plRigLogicResource>());
  }

  ON_HIGHLEVELSYSTEMS_SHUTDOWN
  {
    // rigs hold memory from the plugin's allocator, which must outlive them
    plResourceManager::FreeAllUnusedResources();
  }

PL_END_SUBSYSTEM_DECLARATION;
// clang-format on
