#include <EditorPluginRigLogic/EditorPluginRigLogicPCH.h>

#include <EditorPluginRigLogic/RigAsset/RigLogicRigAssetWindow.h>
#include <ToolsFoundation/Object/DocumentObjectManager.h>

plRigLogicRigAssetDocumentWindow::plRigLogicRigAssetDocumentWindow(plDocument* pDocument)
  : plDocumentWindow(pDocument)
{
  SetMenuBarActions("RigLogicRigAssetMenuBar");
  SetToolBarActions("RigLogicRigAssetToolBar");

  AddPropertiesPanel({"RigLogicRigAssetDockWidget", "RigLogic Rig"});
  pDocument->GetSelectionManager()->SetSelection(pDocument->GetObjectManager()->GetRootObject()->GetChildren()[0]);
}
