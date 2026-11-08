#include <RigLogicPlugin/RigLogicPCH.h>

#include <Foundation/Utilities/AssetFileHeader.h>
#include <RigLogicPlugin/Rig/RigLogicResource.h>

// clang-format off
PL_BEGIN_DYNAMIC_REFLECTED_TYPE(plRigLogicResource, 1, plRTTIDefaultAllocator<plRigLogicResource>)
PL_END_DYNAMIC_REFLECTED_TYPE;
// clang-format on

PL_RESOURCE_IMPLEMENT_COMMON_CODE(plRigLogicResource);

namespace
{
  constexpr plUInt8 s_uiDescriptorVersion = 1;
}

plResult plRigLogicResourceDescriptor::Save(plStreamWriter& inout_stream) const
{
  inout_stream << s_uiDescriptorVersion;
  PL_SUCCEED_OR_RETURN(m_Report.Serialize(inout_stream));

  const plUInt64 uiBytes = m_DnaBytes.GetCount();
  inout_stream << uiBytes;
  return inout_stream.WriteBytes(m_DnaBytes.GetData(), m_DnaBytes.GetCount());
}

plResult plRigLogicResourceDescriptor::Load(plStreamReader& inout_stream)
{
  plUInt8 uiVersion = 0;
  inout_stream >> uiVersion;
  if (uiVersion != s_uiDescriptorVersion)
  {
    plLog::Error("RigLogic rig data version {} is not supported (expected {}). Transform the asset again.", uiVersion, s_uiDescriptorVersion);
    return PL_FAILURE;
  }

  PL_SUCCEED_OR_RETURN(m_Report.Deserialize(inout_stream));

  plUInt64 uiBytes = 0;
  inout_stream >> uiBytes;
  if (uiBytes == 0 || uiBytes > 1024ull * 1024ull * 1024ull)
    return PL_FAILURE;

  m_DnaBytes.SetCountUninitialized(static_cast<plUInt32>(uiBytes));
  return inout_stream.ReadBytes(m_DnaBytes.GetData(), uiBytes) == uiBytes ? PL_SUCCESS : PL_FAILURE;
}

plRigLogicResource::plRigLogicResource()
  : plResource(DoUpdate::OnAnyThread, 1)
{
}

plRigLogicResource::~plRigLogicResource() = default;

PL_RESOURCE_IMPLEMENT_CREATEABLE(plRigLogicResource, plRigLogicResourceDescriptor)
{
  return Build(descriptor);
}

plResourceLoadDesc plRigLogicResource::Build(const plRigLogicResourceDescriptor& desc)
{
  m_pRig.Clear();
  m_Report = desc.m_Report;

  plResourceLoadDesc res;
  res.m_uiQualityLevelsDiscardable = 0;
  res.m_uiQualityLevelsLoadable = 0;
  res.m_State = plResourceState::Loaded;

  plRigLogicDnaReport runtimeReport;
  if (plRigLogicRig::Create(desc.m_DnaBytes, m_pRig, &runtimeReport).Failed())
  {
    for (const plString& sError : runtimeReport.m_Errors)
      m_Report.m_Errors.PushBack(sError);

    m_Report.Log(GetResourceIdOrDescription());
    return res;
  }

  if (!m_Report.m_bExactFidelity || !m_Report.m_Warnings.IsEmpty())
    m_Report.Log(GetResourceIdOrDescription());

  return res;
}

plResourceLoadDesc plRigLogicResource::UnloadData(Unload WhatToUnload)
{
  PL_IGNORE_UNUSED(WhatToUnload);

  m_pRig.Clear();

  plResourceLoadDesc res;
  res.m_uiQualityLevelsDiscardable = 0;
  res.m_uiQualityLevelsLoadable = 0;
  res.m_State = plResourceState::Unloaded;
  return res;
}

plResourceLoadDesc plRigLogicResource::UpdateContent(plStreamReader* pStream)
{
  PL_LOG_BLOCK("plRigLogicResource::UpdateContent", GetResourceIdOrDescription());

  plResourceLoadDesc res;
  res.m_uiQualityLevelsDiscardable = 0;
  res.m_uiQualityLevelsLoadable = 0;

  if (pStream == nullptr)
  {
    res.m_State = plResourceState::LoadedResourceMissing;
    return res;
  }

  // the standard file reader writes the absolute path first
  {
    plStringBuilder sAbsFilePath;
    (*pStream) >> sAbsFilePath;
  }

  plAssetFileHeader header;
  if (header.Read(*pStream).Failed())
  {
    res.m_State = plResourceState::LoadedResourceMissing;
    return res;
  }

  plRigLogicResourceDescriptor desc;
  if (desc.Load(*pStream).Failed())
  {
    plLog::Error("RigLogic rig '{}' is damaged.", GetResourceIdOrDescription());
    res.m_State = plResourceState::LoadedResourceMissing;
    return res;
  }

  return Build(desc);
}

void plRigLogicResource::UpdateMemoryUsage(MemoryUsage& out_NewMemoryUsage)
{
  out_NewMemoryUsage.m_uiMemoryCPU = sizeof(*this) + (m_pRig ? m_pRig->GetHeapMemoryUsage() : 0);
  out_NewMemoryUsage.m_uiMemoryGPU = 0;
}
