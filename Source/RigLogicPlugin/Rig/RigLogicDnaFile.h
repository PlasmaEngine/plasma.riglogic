#pragma once

#include <Foundation/Strings/String.h>
#include <RigLogicPlugin/RigLogicDLL.h>

namespace dna
{
  class BinaryStreamReader;
  class Reader;
} // namespace dna

namespace trio
{
  class MemoryStream;
}

/// \brief A DNA file read into upstream's reader, with the layers asked for. For code that links OpenRigLogic itself
/// (the editor plugin and the tests) and needs the DNA's raw data.
class PL_RIGLOGICPLUGIN_DLL plRigLogicDnaFile
{
  PL_DISALLOW_COPY_AND_ASSIGN(plRigLogicDnaFile);

public:
  plRigLogicDnaFile() = default;
  ~plRigLogicDnaFile();

  /// \param uiLayers dna::DataLayer bits. Fails with the reader's message in out_sError.
  plResult Load(plArrayPtr<const plUInt8> dnaBytes, plUInt32 uiLayers, plString& out_sError);

  const dna::Reader& Get() const;
  bool IsLoaded() const { return m_pReader != nullptr; }

  static plUInt32 GetAllLayers();
  static plUInt32 GetGeometryLayers();

private:
  trio::MemoryStream* m_pStream = nullptr;
  dna::BinaryStreamReader* m_pReader = nullptr;
};
