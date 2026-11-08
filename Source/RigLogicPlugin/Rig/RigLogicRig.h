#pragma once

#include <Foundation/Containers/DynamicArray.h>
#include <Foundation/Containers/HashTable.h>
#include <Foundation/IO/Stream.h>
#include <Foundation/Strings/HashedString.h>
#include <Foundation/Types/UniquePtr.h>
#include <RigLogicPlugin/RigLogicDLL.h>

namespace rl4
{
  class RigLogic;
  class RigInstance;
} // namespace rl4

namespace dna
{
  class BinaryStreamReader;
}

namespace trio
{
  class MemoryStream;
}

/// \brief What a DNA file contains and how faithfully this package can evaluate it.
///
/// Filled from the full DNA when an asset is transformed (all layers, including the ones the runtime never loads),
/// and stored with the rig so the editor and the log can say what is degraded and why.
struct PL_RIGLOGICPLUGIN_DLL plRigLogicDnaReport
{
  plString m_sName;
  plString m_sDatabase;     ///< DB name and complexity, e.g. "MH.6 / A1"
  plUInt16 m_uiFileGeneration = 0;
  plUInt16 m_uiFileVersion = 0;
  plUInt16 m_uiLodCount = 0;

  plUInt16 m_uiGuiControls = 0;
  plUInt16 m_uiRawControls = 0;
  plUInt16 m_uiPsdControls = 0;
  plUInt16 m_uiJoints = 0;
  plUInt16 m_uiJointGroups = 0;
  plUInt16 m_uiBlendShapeChannels = 0;
  plUInt16 m_uiAnimatedMaps = 0;
  plUInt16 m_uiMeshes = 0;
  plUInt16 m_uiRbfSolvers = 0;
  plUInt16 m_uiTwists = 0;
  plUInt16 m_uiSwings = 0;

  /// Neural networks or ML operation sets in the DNA. The package never loads or evaluates them.
  plUInt16 m_uiNeuralNetworks = 0;
  plUInt16 m_uiMLTypes = 0;

  bool m_bCentimeters = true;
  bool m_bDegrees = true;
  bool m_bMayaYUp = true; ///< x = left, y = up, z = front: the frame the default skeleton import transform expects

  /// True when everything the DNA describes is evaluated: nothing machine-learned is skipped.
  bool m_bExactFidelity = true;

  plDynamicArray<plString> m_Warnings;
  plDynamicArray<plString> m_Errors;

  plResult Serialize(plStreamWriter& inout_stream) const;
  plResult Deserialize(plStreamReader& inout_stream);
  void Log(plStringView sContext) const;
};

/// \brief One RigLogic rig: the DNA's behaviour and the evaluator built from it, shared by every character that uses it.
///
/// Thread safe after creation: the evaluator is stateless, all per-character state lives in plRigLogicInstance.
/// Machine-learned behaviour is never loaded (neither the DNA layer nor the evaluator).
class PL_RIGLOGICPLUGIN_DLL plRigLogicRig
{
  PL_DISALLOW_COPY_AND_ASSIGN(plRigLogicRig);

public:
  ~plRigLogicRig();

  /// \brief The DNA layers the runtime reads: everything the evaluator needs except geometry and learned behaviour.
  static plUInt32 GetRuntimeDataLayers();

  /// \brief Reads a DNA file's bytes and builds the evaluator. Fails with errors in out_report when the DNA cannot be
  /// read or has nothing to evaluate.
  static plResult Create(plArrayPtr<const plUInt8> dnaBytes, plUniquePtr<plRigLogicRig>& out_pRig, plRigLogicDnaReport* out_pReport = nullptr);

  /// \brief Inspects a DNA file with all layers loaded, without building an evaluator.
  static plResult Inspect(plArrayPtr<const plUInt8> dnaBytes, plRigLogicDnaReport& out_report);

  plUInt16 GetLodCount() const { return m_uiLodCount; }

  plUInt16 GetRawControlCount() const { return static_cast<plUInt16>(m_RawControlNames.GetCount()); }
  const plHashedString& GetRawControlName(plUInt16 uiIndex) const { return m_RawControlNames[uiIndex]; }
  plUInt16 FindRawControl(const plTempHashedString& sName) const;

  plUInt16 GetGuiControlCount() const { return static_cast<plUInt16>(m_GuiControlNames.GetCount()); }
  const plHashedString& GetGuiControlName(plUInt16 uiIndex) const { return m_GuiControlNames[uiIndex]; }
  plUInt16 FindGuiControl(const plTempHashedString& sName) const;

  plUInt16 GetJointCount() const { return static_cast<plUInt16>(m_JointNames.GetCount()); }
  const plHashedString& GetJointName(plUInt16 uiIndex) const { return m_JointNames[uiIndex]; }
  plUInt16 GetJointParent(plUInt16 uiIndex) const { return m_JointParents[uiIndex]; }

  /// Joints whose attributes RigLogic changes at the given LOD. Others keep their neutral values.
  plArrayPtr<const plUInt16> GetDrivenJoints(plUInt16 uiLod) const { return m_DrivenJointsPerLod[uiLod]; }

  /// Neutral joint values in the DNA's frame and units: per joint tx ty tz qx qy qz qw sx sy sz.
  plArrayPtr<const float> GetNeutralJointValues() const;

  plUInt16 GetBlendShapeChannelCount() const { return static_cast<plUInt16>(m_BlendShapeNames.GetCount()); }
  const plHashedString& GetBlendShapeChannelName(plUInt16 uiIndex) const { return m_BlendShapeNames[uiIndex]; }
  plArrayPtr<const plHashedString> GetBlendShapeChannelNames() const { return m_BlendShapeNames; }

  plUInt16 GetAnimatedMapCount() const { return static_cast<plUInt16>(m_AnimatedMapNames.GetCount()); }
  const plHashedString& GetAnimatedMapName(plUInt16 uiIndex) const { return m_AnimatedMapNames[uiIndex]; }
  plArrayPtr<const plHashedString> GetAnimatedMapNames() const { return m_AnimatedMapNames; }

  /// Raw controls that a body rig reads from joint rotations ("<joint>.qx" ... "<joint>.qw"), -1 where absent.
  struct DriverJoint
  {
    plHashedString m_sJoint;
    plInt32 m_iControl[4] = {-1, -1, -1, -1}; ///< x y z w
    plUInt16 m_uiDnaJoint = 0xFFFF;           ///< the joint's DNA index (for its neutral rotation), 0xFFFF if not a DNA joint
  };
  plArrayPtr<const DriverJoint> GetDriverJoints() const { return m_DriverJoints; }

  const rl4::RigLogic* GetRigLogic() const { return m_pRigLogic; }
  rl4::RigLogic* GetRigLogic() { return m_pRigLogic; }

  plUInt64 GetHeapMemoryUsage() const { return m_uiHeapBytes; }

  /// Values per joint in the evaluator's output: translation 3, quaternion 4, scale 3.
  static constexpr plUInt32 s_uiAttributesPerJoint = 10;

private:
  plRigLogicRig();

  trio::MemoryStream* m_pStream = nullptr; ///< outlives the reader, which points to it
  dna::BinaryStreamReader* m_pReader = nullptr;
  rl4::RigLogic* m_pRigLogic = nullptr;
  plUInt16 m_uiLodCount = 0;
  plUInt64 m_uiHeapBytes = 0;

  plDynamicArray<plHashedString> m_RawControlNames;
  plDynamicArray<plHashedString> m_GuiControlNames;
  plDynamicArray<plHashedString> m_JointNames;
  plDynamicArray<plUInt16> m_JointParents;
  plDynamicArray<plDynamicArray<plUInt16>> m_DrivenJointsPerLod;
  plDynamicArray<plHashedString> m_BlendShapeNames;
  plDynamicArray<plHashedString> m_AnimatedMapNames;
  plDynamicArray<DriverJoint> m_DriverJoints;
  plHashTable<plTempHashedString, plUInt16> m_RawControlLookup;
  plHashTable<plTempHashedString, plUInt16> m_GuiControlLookup;
};

/// \brief The per-character state of a rig: control values, LOD and the last evaluated outputs.
///
/// Each character owns one. Instances of the same rig are independent and may be evaluated on different threads at
/// the same time; one instance must only be used by one thread at a time.
class PL_RIGLOGICPLUGIN_DLL plRigLogicInstance
{
  PL_DISALLOW_COPY_AND_ASSIGN(plRigLogicInstance);

public:
  explicit plRigLogicInstance(plRigLogicRig& ref_rig);
  ~plRigLogicInstance();

  const plRigLogicRig& GetRig() const { return *m_pRig; }

  void SetLod(plUInt16 uiLod);
  plUInt16 GetLod() const;

  void SetRawControl(plUInt16 uiIndex, float fValue);
  float GetRawControl(plUInt16 uiIndex) const;
  void ResetRawControls();

  void SetGuiControl(plUInt16 uiIndex, float fValue);
  float GetGuiControl(plUInt16 uiIndex) const;

  /// \brief Maps the GUI controls onto the raw controls (the rig's own GUI-to-raw curves). Call after setting GUI controls.
  void MapGuiToRaw();

  /// \brief Evaluates the rig: PSD and RBF controls, then joints, blend shapes and animated maps.
  void Evaluate();

  /// Joint deltas against the neutral pose, s_uiAttributesPerJoint values per DNA joint (translation and scale add,
  /// the rotation multiplies: neutral * delta).
  plArrayPtr<const float> GetJointOutputs() const;
  plArrayPtr<const float> GetBlendShapeOutputs() const;
  plArrayPtr<const float> GetAnimatedMapOutputs() const;

private:
  plRigLogicRig* m_pRig = nullptr;
  rl4::RigInstance* m_pInstance = nullptr;
};

/// \brief Composes one joint's local transform from neutral values and an evaluator delta, both in the DNA's frame.
///
/// Translation and scale add, the rotation is neutral * delta (Hamilton product), as Epic's integration composes them.
PL_RIGLOGICPLUGIN_DLL void plRigLogicComposeJoint(const float* pNeutral, const float* pDelta, float* out_pTranslation3, float* out_pRotation4, float* out_pScale3);
