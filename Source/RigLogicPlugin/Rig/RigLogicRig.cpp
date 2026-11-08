#include <RigLogicPlugin/RigLogicPCH.h>

#include <Foundation/Logging/Log.h>
#include <Foundation/Memory/Allocator.h>
#include <Foundation/Memory/AllocatorWithPolicy.h>
#include <Foundation/Memory/CommonAllocators.h>
#include <RigLogicPlugin/Rig/RigLogicDnaFile.h>
#include <RigLogicPlugin/Rig/RigLogicRig.h>

#include <dna/BinaryStreamReader.h>
#include <riglogic/RigLogic.h>

namespace
{
  /// Routes every allocation of the DNA reader and the evaluator through a tracked "RigLogic" allocator. Aligned,
  /// because the vectorised evaluators ask for SIMD alignment.
  class plRigLogicMemoryResource final : public pma::MemoryResource
  {
  public:
    plRigLogicMemoryResource()
      : m_Allocator("RigLogic", plFoundation::GetAlignedAllocator())
    {
    }

    void* allocate(std::size_t uiSize, std::size_t uiAlignment) override
    {
      return m_Allocator.Allocate(plMath::Max<std::size_t>(uiSize, 1), plMath::Max<std::size_t>(uiAlignment, 1));
    }

    void deallocate(void* pPtr, std::size_t, std::size_t) override
    {
      if (pPtr != nullptr)
        m_Allocator.Deallocate(pPtr);
    }

    plUInt64 GetLiveBytes() const { return m_Allocator.GetStats().m_uiAllocationSize; }

  private:
    plProxyAllocator m_Allocator;
  };

  plRigLogicMemoryResource& GetMemoryResource()
  {
    static plRigLogicMemoryResource s_Resource;
    return s_Resource;
  }

  plString ToString(dna::StringView s)
  {
    return plStringView(s.data(), static_cast<plUInt32>(s.size()));
  }

  template <typename... ARGS>
  void AddLine(plDynamicArray<plString>& ref_lines, const char* szFormat, ARGS&&... args)
  {
    plStringBuilder sLine;
    sLine.SetFormat(szFormat, std::forward<ARGS>(args)...);
    ref_lines.PushBack(sLine);
  }

  /// Copies the bytes into an upstream memory stream and reads the requested DNA layers. The reader keeps a pointer to
  /// the stream: destroy the reader first, then the stream.
  dna::BinaryStreamReader* ReadDna(plArrayPtr<const plUInt8> dnaBytes, dna::DataLayer layer, trio::MemoryStream*& out_pStream, plString& out_sError)
  {
    pma::MemoryResource* pMem = &GetMemoryResource();
    out_pStream = trio::MemoryStream::create(pMem);
    out_pStream->open();
    const std::size_t uiWritten = dnaBytes.IsEmpty() ? 0 : out_pStream->write(reinterpret_cast<const char*>(dnaBytes.GetPtr()), dnaBytes.GetCount());
    out_pStream->seek(0);

    if (dnaBytes.IsEmpty() || uiWritten != dnaBytes.GetCount())
    {
      out_sError = dnaBytes.IsEmpty() ? "The DNA is empty." : "DNA bytes could not be buffered.";
      trio::MemoryStream::destroy(out_pStream);
      out_pStream = nullptr;
      return nullptr;
    }

    dna::BinaryStreamReader* pReader = dna::BinaryStreamReader::create(out_pStream, layer, dna::UnknownLayerPolicy::Ignore, 0u, pMem);
    pReader->read();

    if (!sc::Status::isOk())
    {
      plStringBuilder sError;
      sError.SetFormat("DNA could not be read: {} (code {})", sc::Status::get().message, sc::Status::get().code);
      out_sError = sError;
      dna::BinaryStreamReader::destroy(pReader);
      trio::MemoryStream::destroy(out_pStream);
      out_pStream = nullptr;
      return nullptr;
    }

    return pReader;
  }

  void FillReport(const dna::Reader& r, bool bHasMLLayers, plRigLogicDnaReport& out)
  {
    out.m_sName = ToString(r.getName());
    {
      plStringBuilder sDatabase;
      sDatabase.SetFormat("{} / {}", ToString(r.getDBName()), ToString(r.getDBComplexity()));
      out.m_sDatabase = sDatabase;
    }
    out.m_uiFileGeneration = r.getFileFormatGeneration();
    out.m_uiFileVersion = r.getFileFormatVersion();
    out.m_uiLodCount = r.getLODCount();
    out.m_uiGuiControls = r.getGUIControlCount();
    out.m_uiRawControls = r.getRawControlCount();
    out.m_uiPsdControls = r.getPSDCount();
    out.m_uiJoints = r.getJointCount();
    out.m_uiJointGroups = r.getJointGroupCount();
    out.m_uiBlendShapeChannels = r.getBlendShapeChannelCount();
    out.m_uiAnimatedMaps = r.getAnimatedMapCount();
    out.m_uiMeshes = r.getMeshCount();
    out.m_uiRbfSolvers = r.getRBFSolverCount();
    out.m_uiTwists = r.getTwistCount();
    out.m_uiSwings = r.getSwingCount();

    if (bHasMLLayers)
    {
      out.m_uiNeuralNetworks = r.getNeuralNetworkCount();
      out.m_uiMLTypes = r.getMLTypeCount();
    }

    out.m_bCentimeters = r.getTranslationUnit() == dna::TranslationUnit::cm;
    out.m_bDegrees = r.getRotationUnit() == dna::RotationUnit::degrees;

    const dna::CoordinateSystem cs = r.getCoordinateSystem();
    out.m_bMayaYUp = cs.x == dna::Direction::left && cs.y == dna::Direction::up && cs.z == dna::Direction::front;

    if (out.m_uiFileGeneration != 2)
      AddLine(out.m_Errors, "DNA file format generation {} is not supported (expected 2).", out.m_uiFileGeneration);

    if (out.m_uiLodCount == 0)
      out.m_Errors.PushBack("The DNA has no levels of detail.");

    if (out.m_uiJoints == 0 && out.m_uiBlendShapeChannels == 0 && out.m_uiAnimatedMaps == 0)
      out.m_Errors.PushBack("The DNA has no joints, blend shapes or animated maps to evaluate.");

    if (out.m_uiRawControls == 0)
      out.m_Errors.PushBack("The DNA has no raw controls, so nothing can drive the rig.");

    if (out.m_uiNeuralNetworks > 0 || out.m_uiMLTypes > 0)
    {
      out.m_bExactFidelity = false;
      AddLine(out.m_Warnings, "The DNA contains machine-learned behaviour ({} neural networks, {} ML types). It is not evaluated: "
                              "joint corrections that Epic's full evaluation adds through it are missing.",
        out.m_uiNeuralNetworks, out.m_uiMLTypes);
    }

    if (!out.m_bMayaYUp)
    {
      AddLine(out.m_Warnings, "The DNA's axes are x={} y={} z={} (0 left, 1 right, 2 up, 3 down, 4 front, 5 back) instead of left/up/front: "
                              "the skeleton asset's import transform must be set to match.",
        static_cast<int>(cs.x), static_cast<int>(cs.y), static_cast<int>(cs.z));
    }

    if (!out.m_bCentimeters)
      out.m_Warnings.PushBack("The DNA is in metres: set the skeleton asset's uniform scaling to 1 instead of 0.01.");
  }
} // namespace

//////////////////////////////////////////////////////////////////////////

plRigLogicDnaFile::~plRigLogicDnaFile()
{
  if (m_pReader != nullptr)
    dna::BinaryStreamReader::destroy(m_pReader);
  if (m_pStream != nullptr)
    trio::MemoryStream::destroy(m_pStream);
}

plResult plRigLogicDnaFile::Load(plArrayPtr<const plUInt8> dnaBytes, plUInt32 uiLayers, plString& out_sError)
{
  PL_ASSERT_DEV(m_pReader == nullptr, "Load once");
  m_pReader = ReadDna(dnaBytes, static_cast<dna::DataLayer>(uiLayers), m_pStream, out_sError);
  return m_pReader != nullptr ? PL_SUCCESS : PL_FAILURE;
}

const dna::Reader& plRigLogicDnaFile::Get() const
{
  return *m_pReader;
}

plUInt32 plRigLogicDnaFile::GetAllLayers()
{
  return static_cast<plUInt32>(dna::DataLayer::All);
}

plUInt32 plRigLogicDnaFile::GetGeometryLayers()
{
  return static_cast<plUInt32>(dna::DataLayer::Geometry);
}

//////////////////////////////////////////////////////////////////////////

plResult plRigLogicDnaReport::Serialize(plStreamWriter& inout_stream) const
{
  const plUInt8 uiVersion = 1;
  inout_stream << uiVersion;
  inout_stream << m_sName << m_sDatabase << m_uiFileGeneration << m_uiFileVersion << m_uiLodCount;
  inout_stream << m_uiGuiControls << m_uiRawControls << m_uiPsdControls << m_uiJoints << m_uiJointGroups;
  inout_stream << m_uiBlendShapeChannels << m_uiAnimatedMaps << m_uiMeshes << m_uiRbfSolvers << m_uiTwists << m_uiSwings;
  inout_stream << m_uiNeuralNetworks << m_uiMLTypes << m_bCentimeters << m_bDegrees << m_bMayaYUp << m_bExactFidelity;
  PL_SUCCEED_OR_RETURN(inout_stream.WriteArray(m_Warnings));
  PL_SUCCEED_OR_RETURN(inout_stream.WriteArray(m_Errors));
  return PL_SUCCESS;
}

plResult plRigLogicDnaReport::Deserialize(plStreamReader& inout_stream)
{
  plUInt8 uiVersion = 0;
  inout_stream >> uiVersion;
  if (uiVersion != 1)
    return PL_FAILURE;

  inout_stream >> m_sName >> m_sDatabase >> m_uiFileGeneration >> m_uiFileVersion >> m_uiLodCount;
  inout_stream >> m_uiGuiControls >> m_uiRawControls >> m_uiPsdControls >> m_uiJoints >> m_uiJointGroups;
  inout_stream >> m_uiBlendShapeChannels >> m_uiAnimatedMaps >> m_uiMeshes >> m_uiRbfSolvers >> m_uiTwists >> m_uiSwings;
  inout_stream >> m_uiNeuralNetworks >> m_uiMLTypes >> m_bCentimeters >> m_bDegrees >> m_bMayaYUp >> m_bExactFidelity;
  PL_SUCCEED_OR_RETURN(inout_stream.ReadArray(m_Warnings));
  PL_SUCCEED_OR_RETURN(inout_stream.ReadArray(m_Errors));
  return PL_SUCCESS;
}

void plRigLogicDnaReport::Log(plStringView sContext) const
{
  PL_LOG_BLOCK("RigLogic DNA", sContext);

  plLog::Info("'{}' ({}), generation {} version {}, {} LODs", m_sName, m_sDatabase, m_uiFileGeneration, m_uiFileVersion, m_uiLodCount);
  plLog::Info("{} GUI / {} raw / {} PSD controls, {} joints in {} groups, {} blend shapes, {} animated maps", m_uiGuiControls, m_uiRawControls,
    m_uiPsdControls, m_uiJoints, m_uiJointGroups, m_uiBlendShapeChannels, m_uiAnimatedMaps);
  plLog::Info("{} RBF solvers, {} twists, {} swings, {} neural networks (not loaded)", m_uiRbfSolvers, m_uiTwists, m_uiSwings, m_uiNeuralNetworks);

  for (const plString& s : m_Warnings)
    plLog::Warning("{}", s);

  for (const plString& s : m_Errors)
    plLog::Error("{}", s);
}

//////////////////////////////////////////////////////////////////////////

plRigLogicRig::plRigLogicRig() = default;

plRigLogicRig::~plRigLogicRig()
{
  if (m_pRigLogic != nullptr)
    rl4::RigLogic::destroy(m_pRigLogic);

  if (m_pReader != nullptr)
    dna::BinaryStreamReader::destroy(m_pReader);

  if (m_pStream != nullptr)
    trio::MemoryStream::destroy(m_pStream);
}

plUInt32 plRigLogicRig::GetRuntimeDataLayers()
{
  return static_cast<plUInt32>(dna::DataLayer::RBFBehavior | dna::DataLayer::TwistSwingBehavior | dna::DataLayer::JointBehaviorMetadata);
}

plResult plRigLogicRig::Inspect(plArrayPtr<const plUInt8> dnaBytes, plRigLogicDnaReport& out_report)
{
  out_report = {};

  plString sError;
  trio::MemoryStream* pStream = nullptr;
  dna::BinaryStreamReader* pReader = ReadDna(dnaBytes, dna::DataLayer::All, pStream, sError);
  if (pReader == nullptr)
  {
    out_report.m_Errors.PushBack(sError);
    return PL_FAILURE;
  }

  FillReport(*pReader, true, out_report);
  dna::BinaryStreamReader::destroy(pReader);
  trio::MemoryStream::destroy(pStream);
  return out_report.m_Errors.IsEmpty() ? PL_SUCCESS : PL_FAILURE;
}

plResult plRigLogicRig::Create(plArrayPtr<const plUInt8> dnaBytes, plUniquePtr<plRigLogicRig>& out_pRig, plRigLogicDnaReport* out_pReport)
{
  plRigLogicDnaReport report;
  plString sError;

  const plUInt64 uiBytesBefore = GetMemoryResource().GetLiveBytes();

  trio::MemoryStream* pStream = nullptr;
  dna::BinaryStreamReader* pReader = ReadDna(dnaBytes, static_cast<dna::DataLayer>(GetRuntimeDataLayers()), pStream, sError);
  if (pReader == nullptr)
  {
    report.m_Errors.PushBack(sError);
    if (out_pReport)
      *out_pReport = std::move(report);
    return PL_FAILURE;
  }

  FillReport(*pReader, false, report);

  if (!report.m_Errors.IsEmpty())
  {
    dna::BinaryStreamReader::destroy(pReader);
    trio::MemoryStream::destroy(pStream);
    if (out_pReport)
      *out_pReport = std::move(report);
    return PL_FAILURE;
  }

  rl4::Configuration config;
  config.calculationType = rl4::CalculationType::AnyVector;
  config.floatingPointType = rl4::FloatingPointType::Float;
  config.loadJoints = true;
  config.loadBlendShapes = true;
  config.loadAnimatedMaps = true;
  config.loadMachineLearnedBehavior = false;
  config.loadRBFBehavior = true;
  config.loadTwistSwingBehavior = true;
  config.rotationType = rl4::RotationType::Quaternions;

  rl4::RigLogic* pRigLogic = rl4::RigLogic::create(pReader, config, &GetMemoryResource());
  if (pRigLogic == nullptr || !sc::Status::isOk())
  {
    AddLine(report.m_Errors, "RigLogic could not be built from the DNA: {}", sc::Status::isOk() ? "unknown error" : sc::Status::get().message);
    if (pRigLogic != nullptr)
      rl4::RigLogic::destroy(pRigLogic);
    dna::BinaryStreamReader::destroy(pReader);
    trio::MemoryStream::destroy(pStream);
    if (out_pReport)
      *out_pReport = std::move(report);
    return PL_FAILURE;
  }

  plUniquePtr<plRigLogicRig> pRig(PL_DEFAULT_NEW(plRigLogicRig));
  pRig->m_pStream = pStream;
  pRig->m_pReader = pReader;
  pRig->m_pRigLogic = pRigLogic;
  pRig->m_uiLodCount = pRigLogic->getLODCount();

  const dna::Reader& r = *pReader;

  pRig->m_RawControlNames.SetCount(r.getRawControlCount());
  for (plUInt16 i = 0; i < r.getRawControlCount(); ++i)
  {
    pRig->m_RawControlNames[i].Assign(ToString(r.getRawControlName(i)));
    pRig->m_RawControlLookup.Insert(plTempHashedString(pRig->m_RawControlNames[i]), i);
  }

  pRig->m_GuiControlNames.SetCount(r.getGUIControlCount());
  for (plUInt16 i = 0; i < r.getGUIControlCount(); ++i)
  {
    pRig->m_GuiControlNames[i].Assign(ToString(r.getGUIControlName(i)));
    pRig->m_GuiControlLookup.Insert(plTempHashedString(pRig->m_GuiControlNames[i]), i);
  }

  pRig->m_JointNames.SetCount(r.getJointCount());
  pRig->m_JointParents.SetCount(r.getJointCount());
  plHashTable<plTempHashedString, plUInt16> jointLookup;
  for (plUInt16 i = 0; i < r.getJointCount(); ++i)
  {
    pRig->m_JointNames[i].Assign(ToString(r.getJointName(i)));
    pRig->m_JointParents[i] = r.getJointParentIndex(i);
    jointLookup.Insert(plTempHashedString(pRig->m_JointNames[i]), i);
  }

  pRig->m_DrivenJointsPerLod.SetCount(pRig->m_uiLodCount);
  for (plUInt16 lod = 0; lod < pRig->m_uiLodCount; ++lod)
  {
    plDynamicArray<bool> driven;
    driven.SetCount(r.getJointCount(), false);
    for (const plUInt16 uiAttr : pRigLogic->getJointVariableAttributeIndices(lod))
    {
      const plUInt16 uiJoint = static_cast<plUInt16>(uiAttr / s_uiAttributesPerJoint);
      if (uiJoint < driven.GetCount())
        driven[uiJoint] = true;
    }

    for (plUInt16 j = 0; j < driven.GetCount(); ++j)
    {
      if (driven[j])
        pRig->m_DrivenJointsPerLod[lod].PushBack(j);
    }
  }

  pRig->m_BlendShapeNames.SetCount(r.getBlendShapeChannelCount());
  for (plUInt16 i = 0; i < r.getBlendShapeChannelCount(); ++i)
    pRig->m_BlendShapeNames[i].Assign(ToString(r.getBlendShapeChannelName(i)));

  pRig->m_AnimatedMapNames.SetCount(r.getAnimatedMapCount());
  for (plUInt16 i = 0; i < r.getAnimatedMapCount(); ++i)
    pRig->m_AnimatedMapNames[i].Assign(ToString(r.getAnimatedMapName(i)));

  // Body rigs read joint rotations as raw controls named "<joint>.qx" .. "<joint>.qw".
  {
    plHashTable<plTempHashedString, plUInt32> driverIndex;
    const char* szSuffix[4] = {".qx", ".qy", ".qz", ".qw"};

    for (plUInt16 i = 0; i < pRig->m_RawControlNames.GetCount(); ++i)
    {
      const plStringView sName = pRig->m_RawControlNames[i].GetView();
      for (plUInt32 c = 0; c < 4; ++c)
      {
        if (!sName.EndsWith(szSuffix[c]))
          continue;

        plStringView sJoint = sName;
        sJoint.Shrink(0, 3);

        plUInt32 uiDriver = 0;
        if (!driverIndex.TryGetValue(plTempHashedString(sJoint), uiDriver))
        {
          uiDriver = pRig->m_DriverJoints.GetCount();
          DriverJoint& d = pRig->m_DriverJoints.ExpandAndGetRef();
          d.m_sJoint.Assign(sJoint);
          jointLookup.TryGetValue(plTempHashedString(sJoint), d.m_uiDnaJoint);
          driverIndex.Insert(plTempHashedString(sJoint), uiDriver);
        }

        pRig->m_DriverJoints[uiDriver].m_iControl[c] = i;
      }
    }
  }

  pRig->m_uiHeapBytes = GetMemoryResource().GetLiveBytes() - uiBytesBefore;

  if (out_pReport)
    *out_pReport = std::move(report);

  out_pRig = std::move(pRig);
  return PL_SUCCESS;
}

plUInt16 plRigLogicRig::FindRawControl(const plTempHashedString& sName) const
{
  plUInt16 uiIndex = 0xFFFF;
  m_RawControlLookup.TryGetValue(sName, uiIndex);
  return uiIndex;
}

plUInt16 plRigLogicRig::FindGuiControl(const plTempHashedString& sName) const
{
  plUInt16 uiIndex = 0xFFFF;
  m_GuiControlLookup.TryGetValue(sName, uiIndex);
  return uiIndex;
}

plArrayPtr<const float> plRigLogicRig::GetNeutralJointValues() const
{
  const auto values = m_pRigLogic->getNeutralJointValues();
  return plArrayPtr<const float>(values.data(), static_cast<plUInt32>(values.size()));
}

//////////////////////////////////////////////////////////////////////////

plRigLogicInstance::plRigLogicInstance(plRigLogicRig& ref_rig)
  : m_pRig(&ref_rig)
{
  m_pInstance = rl4::RigInstance::create(ref_rig.GetRigLogic(), &GetMemoryResource());
}

plRigLogicInstance::~plRigLogicInstance()
{
  if (m_pInstance != nullptr)
    rl4::RigInstance::destroy(m_pInstance);
}

void plRigLogicInstance::SetLod(plUInt16 uiLod)
{
  m_pInstance->setLOD(plMath::Min<plUInt16>(uiLod, m_pRig->GetLodCount() - 1));
}

plUInt16 plRigLogicInstance::GetLod() const
{
  return m_pInstance->getLOD();
}

void plRigLogicInstance::SetRawControl(plUInt16 uiIndex, float fValue)
{
  if (uiIndex < m_pInstance->getRawControlCount())
    m_pInstance->setRawControl(uiIndex, fValue);
}

float plRigLogicInstance::GetRawControl(plUInt16 uiIndex) const
{
  return uiIndex < m_pInstance->getRawControlCount() ? m_pInstance->getRawControl(uiIndex) : 0.0f;
}

void plRigLogicInstance::ResetRawControls()
{
  auto values = m_pInstance->getRawControlValues();
  std::fill(values.begin(), values.end(), 0.0f);
}

void plRigLogicInstance::SetGuiControl(plUInt16 uiIndex, float fValue)
{
  if (uiIndex < m_pInstance->getGUIControlCount())
    m_pInstance->setGUIControl(uiIndex, fValue);
}

float plRigLogicInstance::GetGuiControl(plUInt16 uiIndex) const
{
  return uiIndex < m_pInstance->getGUIControlCount() ? m_pInstance->getGUIControl(uiIndex) : 0.0f;
}

void plRigLogicInstance::MapGuiToRaw()
{
  m_pRig->GetRigLogic()->mapGUIToRawControls(m_pInstance);
}

void plRigLogicInstance::Evaluate()
{
  m_pRig->GetRigLogic()->calculate(m_pInstance);
}

plArrayPtr<const float> plRigLogicInstance::GetJointOutputs() const
{
  const auto v = m_pInstance->getJointOutputs();
  return plArrayPtr<const float>(v.data(), static_cast<plUInt32>(v.size()));
}

plArrayPtr<const float> plRigLogicInstance::GetBlendShapeOutputs() const
{
  const auto v = m_pInstance->getBlendShapeOutputs();
  return plArrayPtr<const float>(v.data(), static_cast<plUInt32>(v.size()));
}

plArrayPtr<const float> plRigLogicInstance::GetAnimatedMapOutputs() const
{
  const auto v = m_pInstance->getAnimatedMapOutputs();
  return plArrayPtr<const float>(v.data(), static_cast<plUInt32>(v.size()));
}

//////////////////////////////////////////////////////////////////////////

void plRigLogicComposeJoint(const float* pN, const float* pD, float* out_pT, float* out_pQ, float* out_pS)
{
  out_pT[0] = pN[0] + pD[0];
  out_pT[1] = pN[1] + pD[1];
  out_pT[2] = pN[2] + pD[2];

  // Hamilton product neutral * delta, quaternions stored x y z w
  const float ax = pN[3], ay = pN[4], az = pN[5], aw = pN[6];
  const float bx = pD[3], by = pD[4], bz = pD[5], bw = pD[6];
  out_pQ[0] = aw * bx + ax * bw + ay * bz - az * by;
  out_pQ[1] = aw * by - ax * bz + ay * bw + az * bx;
  out_pQ[2] = aw * bz + ax * by - ay * bx + az * bw;
  out_pQ[3] = aw * bw - ax * bx - ay * by - az * bz;

  out_pS[0] = pN[7] + pD[7];
  out_pS[1] = pN[8] + pD[8];
  out_pS[2] = pN[9] + pD[9];
}
