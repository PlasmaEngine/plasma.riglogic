#include <EditorPluginRigLogic/EditorPluginRigLogicPCH.h>

#include <EditorPluginRigLogic/RigAsset/RigLogicRigAsset.h>
#include <EditorPluginRigLogic/RigAsset/RigLogicRigAssetManager.h>
#include <EditorPluginRigLogic/RigAsset/RigLogicRigAssetWindow.h>

// clang-format off
PL_BEGIN_DYNAMIC_REFLECTED_TYPE(plRigLogicRigAssetDocumentManager, 1, plRTTIDefaultAllocator<plRigLogicRigAssetDocumentManager>)
PL_END_DYNAMIC_REFLECTED_TYPE;
// clang-format on

plRigLogicRigAssetDocumentManager::plRigLogicRigAssetDocumentManager()
{
  plDocumentManager::s_Events.AddEventHandler(plMakeDelegate(&plRigLogicRigAssetDocumentManager::OnDocumentManagerEvent, this));

  m_DocTypeDesc.m_sDocumentTypeName = "RigLogic Rig";
  m_DocTypeDesc.m_sFileExtension = "plRigLogicRigAsset";
  m_DocTypeDesc.m_sIcon = ":/AssetIcons/Skeleton.svg";
  m_DocTypeDesc.m_sAssetCategory = "Animation";
  m_DocTypeDesc.m_pDocumentType = plGetStaticRTTI<plRigLogicRigAssetDocument>();
  m_DocTypeDesc.m_pManager = this;
  m_DocTypeDesc.m_CompatibleTypes.PushBack("CompatibleAsset_RigLogic_Rig");

  m_DocTypeDesc.m_sResourceFileExtension = "plBinRigLogicRig";
  m_DocTypeDesc.m_AssetDocumentFlags = plAssetDocumentFlags::AutoTransformOnSave;
}

plRigLogicRigAssetDocumentManager::~plRigLogicRigAssetDocumentManager()
{
  plDocumentManager::s_Events.RemoveEventHandler(plMakeDelegate(&plRigLogicRigAssetDocumentManager::OnDocumentManagerEvent, this));
}

void plRigLogicRigAssetDocumentManager::OnDocumentManagerEvent(const plDocumentManager::Event& e)
{
  if (e.m_Type == plDocumentManager::Event::Type::DocumentWindowRequested && e.m_pDocument->GetDynamicRTTI() == plGetStaticRTTI<plRigLogicRigAssetDocument>())
  {
    new plRigLogicRigAssetDocumentWindow(e.m_pDocument); // NOLINT: Not a memory leak
  }
}

void plRigLogicRigAssetDocumentManager::InternalCreateDocument(plStringView sDocumentTypeName, plStringView sPath, bool bCreateNewDocument, plDocument*& out_pDocument, const plDocumentObject* pOpenContext)
{
  out_pDocument = new plRigLogicRigAssetDocument(sPath);
}

void plRigLogicRigAssetDocumentManager::InternalGetSupportedDocumentTypes(plDynamicArray<const plDocumentTypeDescriptor*>& inout_DocumentTypes) const
{
  inout_DocumentTypes.PushBack(&m_DocTypeDesc);
}
