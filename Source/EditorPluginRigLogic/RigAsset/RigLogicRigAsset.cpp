#include <EditorPluginRigLogic/EditorPluginRigLogicPCH.h>

#include <EditorFramework/GUI/ExposedParameters.h>
#include <EditorPluginRigLogic/RigAsset/RigLogicRigAsset.h>
#include <Foundation/IO/FileSystem/FileReader.h>
#include <Foundation/IO/OSFile.h>
#include <RigLogicPlugin/Rig/RigLogicDnaFile.h>
#include <RigLogicPlugin/Rig/RigLogicResource.h>
#include <ToolsFoundation/Command/TreeCommands.h>
#include <ToolsFoundation/Object/ObjectCommandAccessor.h>

#include <dna/BinaryStreamReader.h>
#include <dna/BinaryStreamWriter.h>
#include <riglogic/RigLogic.h>

// clang-format off
PL_BEGIN_DYNAMIC_REFLECTED_TYPE(plRigLogicRigAssetProperties, 1, plRTTIDefaultAllocator<plRigLogicRigAssetProperties>)
{
  PL_BEGIN_PROPERTIES
  {
    PL_MEMBER_PROPERTY("DnaFile", m_sDnaFile)->AddAttributes(new plFileBrowserAttribute("Select DNA File", "*.dna")),
  }
  PL_END_PROPERTIES;
}
PL_END_DYNAMIC_REFLECTED_TYPE;

PL_BEGIN_DYNAMIC_REFLECTED_TYPE(plRigLogicRigAssetDocument, 1, plRTTINoAllocator)
PL_END_DYNAMIC_REFLECTED_TYPE;

PL_BEGIN_DYNAMIC_REFLECTED_TYPE(plRigLogicRigAssetDocumentGenerator, 1, plRTTIDefaultAllocator<plRigLogicRigAssetDocumentGenerator>)
PL_END_DYNAMIC_REFLECTED_TYPE;
// clang-format on

namespace
{
  plResult ReadDnaFile(plStringView sDataDirRelative, plDynamicArray<plUInt8>& out_bytes, plStringBuilder& out_sAbsolute)
  {
    out_sAbsolute = sDataDirRelative;
    if (out_sAbsolute.IsEmpty() || !plEditorApp::GetSingleton()->MakeDataDirectoryRelativePathAbsolute(out_sAbsolute))
      return PL_FAILURE;

    plFileReader file;
    if (file.Open(out_sAbsolute).Failed())
      return PL_FAILURE;

    out_bytes.SetCountUninitialized(static_cast<plUInt32>(file.GetFileSize()));
    return file.ReadBytes(out_bytes.GetData(), out_bytes.GetCount()) == out_bytes.GetCount() ? PL_SUCCESS : PL_FAILURE;
  }

  /// Writes the DNA again with only the layers the runtime reads.
  plResult StripToRuntimeLayers(plArrayPtr<const plUInt8> dnaBytes, plDynamicArray<plUInt8>& out_bytes, plString& out_sError)
  {
    plRigLogicDnaFile source;
    PL_SUCCEED_OR_RETURN(source.Load(dnaBytes, plRigLogicRig::GetRuntimeDataLayers(), out_sError));

    trio::MemoryStream* pStream = trio::MemoryStream::create();
    pStream->open();
    dna::BinaryStreamWriter* pWriter = dna::BinaryStreamWriter::create(pStream);
    pWriter->setFrom(&source.Get(), static_cast<dna::DataLayer>(plRigLogicRig::GetRuntimeDataLayers()));
    pWriter->write();
    const bool bOk = sc::Status::isOk();
    if (!bOk)
      out_sError = sc::Status::get().message;
    dna::BinaryStreamWriter::destroy(pWriter);

    if (bOk)
    {
      const plUInt64 uiSize = pStream->size();
      pStream->seek(0);
      out_bytes.SetCountUninitialized(static_cast<plUInt32>(uiSize));
      pStream->read(reinterpret_cast<char*>(out_bytes.GetData()), static_cast<std::size_t>(uiSize));
    }

    pStream->close();
    trio::MemoryStream::destroy(pStream);
    return bOk ? PL_SUCCESS : PL_FAILURE;
  }
} // namespace

plRigLogicRigAssetDocument::plRigLogicRigAssetDocument(plStringView sDocumentPath)
  : plSimpleAssetDocument<plRigLogicRigAssetProperties>(sDocumentPath, plAssetDocEngineConnection::None)
{
}

void plRigLogicRigAssetDocument::UpdateAssetDocumentInfo(plAssetDocumentInfo* pInfo) const
{
  SUPER::UpdateAssetDocumentInfo(pInfo);

  const plRigLogicRigAssetProperties* pProp = GetProperties();

  plDynamicArray<plUInt8> bytes;
  plStringBuilder sAbsolute;
  if (ReadDnaFile(pProp->m_sDnaFile, bytes, sAbsolute).Failed())
    return;

  plUniquePtr<plRigLogicRig> pRig;
  if (plRigLogicRig::Create(bytes, pRig).Failed())
    return;

  // the raw expression controls, by name; joint-driver controls are read from the pose and not offered
  plExposedParameters* pExposed = PL_DEFAULT_NEW(plExposedParameters);
  for (plUInt16 i = 0; i < pRig->GetRawControlCount(); ++i)
  {
    const plStringView sName = pRig->GetRawControlName(i).GetView();
    if (sName.EndsWith(".qx") || sName.EndsWith(".qy") || sName.EndsWith(".qz") || sName.EndsWith(".qw"))
      continue;

    plExposedParameter* pParam = PL_DEFAULT_NEW(plExposedParameter);
    pParam->m_sName = sName;
    pParam->m_DefaultValue = 0.0f;
    pParam->m_Attributes.PushBack(PL_DEFAULT_NEW(plClampValueAttribute, 0.0f, 1.0f));
    pExposed->m_Parameters.PushBack(pParam);
  }

  pInfo->m_MetaInfo.PushBack(pExposed);
}

plTransformStatus plRigLogicRigAssetDocument::InternalTransformAsset(plStreamWriter& stream, plStringView sOutputTag, const plPlatformProfile* pAssetProfile,
  const plAssetFileHeader& AssetHeader, plBitflags<plTransformFlags> transformFlags)
{
  const plRigLogicRigAssetProperties* pProp = GetProperties();

  plDynamicArray<plUInt8> bytes;
  plStringBuilder sAbsolute;
  if (ReadDnaFile(pProp->m_sDnaFile, bytes, sAbsolute).Failed())
    return plStatus(plFmt("Could not read the DNA file '{}'.", pProp->m_sDnaFile));

  plRigLogicResourceDescriptor desc;

  if (plRigLogicRig::Inspect(bytes, desc.m_Report).Failed())
  {
    plStringBuilder sErrors;
    for (const plString& s : desc.m_Report.m_Errors)
      sErrors.AppendWithSeparator(" ", s);
    return plStatus(plFmt("The DNA cannot be evaluated: {}", sErrors));
  }

  desc.m_Report.Log(sAbsolute);

  plString sError;
  if (StripToRuntimeLayers(bytes, desc.m_DnaBytes, sError).Failed())
    return plStatus(plFmt("The DNA's runtime layers could not be written: {}", sError));

  // the stripped DNA must build the same rig as the full one
  {
    plUniquePtr<plRigLogicRig> pRig;
    plRigLogicDnaReport runtimeReport;
    if (plRigLogicRig::Create(desc.m_DnaBytes, pRig, &runtimeReport).Failed())
      return plStatus("The DNA's runtime layers do not build a rig.");
  }

  plLog::Info("RigLogic rig: {} KB of runtime DNA from {} KB", desc.m_DnaBytes.GetCount() / 1024, bytes.GetCount() / 1024);

  if (desc.Save(stream).Failed())
    return plStatus("Writing the rig failed.");

  return plStatus(PL_SUCCESS);
}

//////////////////////////////////////////////////////////////////////////

plRigLogicRigAssetDocumentGenerator::plRigLogicRigAssetDocumentGenerator()
{
  AddSupportedFileType("dna");
}

plRigLogicRigAssetDocumentGenerator::~plRigLogicRigAssetDocumentGenerator() = default;

void plRigLogicRigAssetDocumentGenerator::GetImportModes(plStringView sAbsInputFile, plDynamicArray<plAssetDocumentGenerator::ImportMode>& out_modes) const
{
  plAssetDocumentGenerator::ImportMode& info = out_modes.ExpandAndGetRef();
  info.m_Priority = plAssetDocGeneratorPriority::DefaultPriority;
  info.m_sName = "RigLogic_Rig";
  info.m_sIcon = ":/AssetIcons/Skeleton.svg";
}

plStatus plRigLogicRigAssetDocumentGenerator::Generate(plStringView sInputFileAbs, plStringView sMode, plDynamicArray<plDocument*>& out_generatedDocuments)
{
  plStringBuilder sOutFile = sInputFileAbs;
  sOutFile.ChangeFileExtension(GetDocumentExtension());

  if (plOSFile::ExistsFile(sOutFile))
  {
    plLog::Info("Skipping RigLogic rig import, the file has been imported before: '{}'", sOutFile);
    return plStatus(PL_SUCCESS);
  }

  plEditorApp* pApp = plEditorApp::GetSingleton();
  plStringBuilder sInputFileRel = sInputFileAbs;
  pApp->MakePathDataDirectoryRelative(sInputFileRel);

  plDocument* pDoc = pApp->CreateDocument(sOutFile, plDocumentFlags::None);
  if (pDoc == nullptr)
    return plStatus("Could not create the RigLogic rig document.");

  out_generatedDocuments.PushBack(pDoc);

  plRigLogicRigAssetDocument* pAssetDoc = plDynamicCast<plRigLogicRigAssetDocument*>(pDoc);
  if (pAssetDoc == nullptr)
    return plStatus("The document is not a RigLogic rig.");

  plObjectCommandAccessor ca(pAssetDoc->GetCommandHistory());
  ca.StartTransaction("Init Values");
  ca.SetValueByName(pAssetDoc->GetPropertyObject(), "DnaFile", sInputFileRel.GetView()).AssertSuccess();
  ca.FinishTransaction();

  return plStatus(PL_SUCCESS);
}
