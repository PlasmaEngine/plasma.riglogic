#pragma once

#include <Core/ResourceManager/Resource.h>
#include <RigLogicPlugin/Rig/RigLogicRig.h>

using plRigLogicResourceHandle = plTypedResourceHandle<class plRigLogicResource>;

/// \brief The contents of a transformed RigLogic Rig asset: the runtime DNA layers and the report made from the full DNA.
struct PL_RIGLOGICPLUGIN_DLL plRigLogicResourceDescriptor
{
  /// DNA bytes holding only the layers plRigLogicRig::GetRuntimeDataLayers() names.
  plDynamicArray<plUInt8> m_DnaBytes;

  /// Made from the full DNA when the asset was transformed.
  plRigLogicDnaReport m_Report;

  plResult Save(plStreamWriter& inout_stream) const;
  plResult Load(plStreamReader& inout_stream);
};

/// \brief A RigLogic rig, built once and shared by every character that uses it.
///
/// The rig is built when the resource loads. GetRig() returns nullptr when the DNA could not be evaluated; the
/// resource's report says why.
class PL_RIGLOGICPLUGIN_DLL plRigLogicResource : public plResource
{
  PL_ADD_DYNAMIC_REFLECTION(plRigLogicResource, plResource);
  PL_RESOURCE_DECLARE_COMMON_CODE(plRigLogicResource);
  PL_RESOURCE_DECLARE_CREATEABLE(plRigLogicResource, plRigLogicResourceDescriptor);

public:
  plRigLogicResource();
  ~plRigLogicResource();

  plRigLogicRig* GetRig() const { return m_pRig.Borrow(); }
  const plRigLogicDnaReport& GetReport() const { return m_Report; }

private:
  virtual plResourceLoadDesc UnloadData(Unload WhatToUnload) override;
  virtual plResourceLoadDesc UpdateContent(plStreamReader* pStream) override;
  virtual void UpdateMemoryUsage(MemoryUsage& out_NewMemoryUsage) override;

  plResourceLoadDesc Build(const plRigLogicResourceDescriptor& desc);

  plUniquePtr<plRigLogicRig> m_pRig;
  plRigLogicDnaReport m_Report;
};
