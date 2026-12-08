#include <EditorPluginRigLogic/EditorPluginRigLogicPCH.h>

#include <EditorFramework/Actions/AssetActions.h>
#include <EditorFramework/Actions/ProjectActions.h>
#include <EditorPluginRigLogic/Import/DnaModelImporter.h>
#include <EditorUi/Widgets.h>
#include <Foundation/Configuration/Plugin.h>
#include <GuiFoundation/Action/ActionMapManager.h>
#include <GuiFoundation/Action/CommandHistoryActions.h>
#include <GuiFoundation/Action/DocumentActions.h>
#include <GuiFoundation/Action/StandardMenus.h>
#include <ModelImporter2/ModelImporter.h>
#include <RigLogicPlugin/Components/RigLogicComponent.h>

// The editor side of the package: the DNA model importer, the RigLogic Rig asset, and hiding component properties that
// do nothing in the current setup.

namespace
{
  constexpr const char* s_szMenuBar = "RigLogicRigAssetMenuBar";
  constexpr const char* s_szToolBar = "RigLogicRigAssetToolBar";

  /// The package's editor icons ("EditorIcons/TypeIcons/..." for ":/TypeIcons/..."): the plugin binary sits in
  /// <package>/Bin/<config>, both in the source tree and in an installed copy.
  plString GetIconFolder()
  {
    plStringBuilder sBinary, sCopy;
    plPlugin::GetPluginPaths("plEditorPluginRigLogic", sBinary, sCopy, 0);

    plStringBuilder sFolder = sBinary.GetFileDirectory();
    sFolder.PathParentDirectory(2);
    sFolder.AppendPath("EditorIcons");
    return sFolder;
  }

  plString s_sIconFolder;

  void RigLogicPropertyMetaState(plPropertyMetaStateEvent& e)
  {
    if (e.m_pObject->GetTypeAccessor().GetType() != plGetStaticRTTI<plRigLogicComponent>())
      return;

    // the skeleton is found through the object's animated meshes unless set; the joint options matter only with joints
    const bool bApplyJoints = e.m_pObject->GetTypeAccessor().GetValue("ApplyJoints").ConvertTo<bool>();
    (*e.m_pPropertyStates)["Body"].m_Visibility = bApplyJoints ? plPropertyUiState::Default : plPropertyUiState::Invisible;
    (*e.m_pPropertyStates)["Skeleton"].m_Visibility = bApplyJoints ? plPropertyUiState::Default : plPropertyUiState::Invisible;
  }

  void OnLoadPlugin()
  {
    s_sIconFolder = GetIconFolder();
    plEditorUi::AddIconFolder(s_sIconFolder);

    // registered in headless processes too: they transform the skeleton and mesh assets made from DNA files
    {
      plModelImporter2::ImporterRegistration importer;
      importer.m_Extensions.PushBack("dna");
      importer.m_sDisplayName = "MetaHuman DNA";
      importer.m_sProviderId = plDnaModelImporter::s_sProviderId;
      importer.m_bSupportsAnimations = false;
      importer.m_Factory = []() -> plUniquePtr<plModelImporter2::Importer>
      { return PL_DEFAULT_NEW(plDnaModelImporter); };
      plModelImporter2::RegisterImporter(std::move(importer));
    }

    plActionMapManager::RegisterActionMap(s_szMenuBar).IgnoreResult();
    plStandardMenus::MapActions(s_szMenuBar, plStandardMenuTypes::Default | plStandardMenuTypes::Edit);
    plProjectActions::MapActions(s_szMenuBar);
    plDocumentActions::MapMenuActions(s_szMenuBar);
    plAssetActions::MapMenuActions(s_szMenuBar);
    plDocumentActions::MapToolsActions(s_szMenuBar);
    plCommandHistoryActions::MapActions(s_szMenuBar);

    plActionMapManager::RegisterActionMap(s_szToolBar).IgnoreResult();
    plDocumentActions::MapToolbarActions(s_szToolBar);
    plCommandHistoryActions::MapActions(s_szToolBar, "");
    plAssetActions::MapToolBarActions(s_szToolBar, true);

    plPropertyMetaState::GetSingleton()->m_Events.AddEventHandler(RigLogicPropertyMetaState);
  }

  void OnUnloadPlugin()
  {
    // the registry holds a factory that points into this DLL
    plModelImporter2::UnregisterImporterProvider(plDnaModelImporter::s_sProviderId);

    plPropertyMetaState::GetSingleton()->m_Events.RemoveEventHandler(RigLogicPropertyMetaState);

    plActionMapManager::UnregisterActionMap(s_szMenuBar).IgnoreResult();
    plActionMapManager::UnregisterActionMap(s_szToolBar).IgnoreResult();

    plEditorUi::RemoveIconFolder(s_sIconFolder);
    s_sIconFolder.Clear();
  }
} // namespace

PL_PLUGIN_ON_LOADED()
{
  OnLoadPlugin();
}

PL_PLUGIN_ON_UNLOADED()
{
  OnUnloadPlugin();
}
