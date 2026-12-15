#include <RigLogicTest/RigLogicTestPCH.h>

#include <Foundation/Configuration/Startup.h>
#include <Foundation/IO/OSFile.h>
#include <Foundation/Math/Random.h>
#include <Foundation/Strings/StringBuilder.h>
#include <Foundation/Time/Stopwatch.h>
#include <Foundation/IO/MemoryStream.h>
#include <Core/World/World.h>
#include <RendererCore/AnimationSystem/EditableSkeleton.h>
#include <RendererCore/Meshes/MeshResourceDescriptor.h>
#include <GameEngine/Animation/Facial/FacialAnimationComponent.h>
#include <RigLogicPlugin/Components/RigLogicComponent.h>
#include <RigLogicPlugin/Components/RigLogicPerformanceComponent.h>
#include <RigLogicPlugin/Import/DnaMeshBuilder.h>
#include <RigLogicPlugin/Rig/RigLogicDnaFile.h>
#include <RigLogicPlugin/Rig/RigLogicRig.h>

#include <dna/BinaryStreamReader.h>
#include <riglogic/RigLogic.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

// Headless checks for the RigLogic integration. Prints one line per check and returns the number of failures.
//
//   RigLogicTest --face <face.dna> [--body <body.dna>] [--reference <face_reference.bin> --poses <face_poses.txt>]
//
// The reference file is written by Tests/ReferenceEvaluator from the same DNA and poses with the pristine upstream
// library (scalar code path); the package evaluates through the vectorised one.

namespace
{
  plUInt32 s_uiFailures = 0;
  plUInt32 s_uiChecks = 0;

  void Check(bool bOk, const char* szWhat, double fValue = 0.0)
  {
    ++s_uiChecks;
    if (!bOk)
      ++s_uiFailures;
    std::printf("%s  %s (%.7g)\n", bOk ? "PASS" : "FAIL", szWhat, fValue);
  }

  void Info(const char* szWhat, double fValue)
  {
    std::printf("INFO  %s (%.7g)\n", szWhat, fValue);
  }

  bool ReadFile(const char* szPath, plDynamicArray<plUInt8>& out_bytes)
  {
    std::ifstream f(szPath, std::ios::binary | std::ios::ate);
    if (!f)
      return false;
    const auto size = static_cast<plUInt32>(f.tellg());
    out_bytes.SetCountUninitialized(size);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(out_bytes.GetData()), size);
    return static_cast<bool>(f);
  }

  struct Pose
  {
    std::string m_sName;
    std::vector<std::pair<std::string, float>> m_Controls;
  };

  std::vector<Pose> ReadPoses(const char* szPath)
  {
    std::vector<Pose> poses;
    std::ifstream in(szPath);
    std::string line;
    while (std::getline(in, line))
    {
      if (line.empty() || line[0] == '#')
        continue;
      std::istringstream ls(line);
      Pose p;
      ls >> p.m_sName;
      std::string assign;
      while (ls >> assign)
      {
        const auto eq = assign.find('=');
        p.m_Controls.emplace_back(assign.substr(0, eq), std::stof(assign.substr(eq + 1)));
      }
      poses.push_back(std::move(p));
    }
    return poses;
  }

  struct ReferencePose
  {
    std::string m_sName;
    std::vector<float> m_Joints, m_BlendShapes, m_AnimatedMaps;
  };

  std::vector<ReferencePose> ReadReference(const char* szPath)
  {
    std::vector<ReferencePose> out;
    std::ifstream in(szPath, std::ios::binary);
    auto readArray = [&](std::vector<float>& v)
    {
      plUInt32 n = 0;
      in.read(reinterpret_cast<char*>(&n), 4);
      v.resize(n);
      in.read(reinterpret_cast<char*>(v.data()), n * 4);
    };
    while (true)
    {
      plUInt32 uiNameLen = 0;
      if (!in.read(reinterpret_cast<char*>(&uiNameLen), 4))
        break;
      ReferencePose p;
      p.m_sName.resize(uiNameLen);
      in.read(p.m_sName.data(), uiNameLen);
      readArray(p.m_Joints);
      readArray(p.m_BlendShapes);
      readArray(p.m_AnimatedMaps);
      out.push_back(std::move(p));
    }
    return out;
  }

  /// The upstream reference's rest values: every raw control 0 except quaternion w of joint drivers, which is 1.
  void SetRestControls(plRigLogicInstance& inst)
  {
    const plRigLogicRig& rig = inst.GetRig();
    for (plUInt16 i = 0; i < rig.GetRawControlCount(); ++i)
      inst.SetRawControl(i, rig.GetRawControlName(i).GetView().EndsWith(".qw") ? 1.0f : 0.0f);
  }

  bool ApplyPose(plRigLogicInstance& inst, const Pose& pose)
  {
    SetRestControls(inst);
    for (const auto& c : pose.m_Controls)
    {
      const plUInt16 uiIndex = inst.GetRig().FindRawControl(plTempHashedString(c.first.c_str()));
      if (uiIndex == 0xFFFF)
        return false;
      inst.SetRawControl(uiIndex, c.second);
    }
    return true;
  }

  float MaxAbsDiff(plArrayPtr<const float> a, const std::vector<float>& b)
  {
    if (a.GetCount() != b.size())
      return 1e30f;
    float fMax = 0.0f;
    for (plUInt32 i = 0; i < a.GetCount(); ++i)
      fMax = plMath::Max(fMax, plMath::Abs(a[i] - b[i]));
    return fMax;
  }

  //////////////////////////////////////////////////////////////////////////

  void TestMalformed()
  {
    plUniquePtr<plRigLogicRig> pRig;
    plRigLogicDnaReport report;

    Check(plRigLogicRig::Create({}, pRig, &report).Failed() && pRig == nullptr && !report.m_Errors.IsEmpty(), "empty DNA is rejected with an error");

    plDynamicArray<plUInt8> garbage;
    plRandom rng;
    rng.Initialize(7);
    garbage.SetCount(4096);
    for (auto& b : garbage)
      b = static_cast<plUInt8>(rng.UIntInRange(256));
    Check(plRigLogicRig::Create(garbage, pRig, &report).Failed() && pRig == nullptr && !report.m_Errors.IsEmpty(), "random bytes are rejected with an error");

    garbage[0] = 'D';
    garbage[1] = 'N';
    garbage[2] = 'A';
    Check(plRigLogicRig::Create(garbage, pRig, &report).Failed() && pRig == nullptr, "a DNA signature followed by garbage is rejected");
  }

  void TestTruncated(const plDynamicArray<plUInt8>& dna)
  {
    bool bAllRejected = true;
    for (plUInt32 uiCut : {16u, 256u, dna.GetCount() / 3, dna.GetCount() / 2, dna.GetCount() - 64})
    {
      plUniquePtr<plRigLogicRig> pRig;
      plRigLogicDnaReport report;
      const bool bFailed = plRigLogicRig::Create(dna.GetArrayPtr().GetSubArray(0, uiCut), pRig, &report).Failed();
      bAllRejected &= bFailed && pRig == nullptr;
    }
    Check(bAllRejected, "truncated copies of the face DNA are rejected without crashing");
  }

  void TestFace(const plDynamicArray<plUInt8>& dna, const char* szReference, const char* szPoses)
  {
    plRigLogicDnaReport inspect;
    const bool bInspected = plRigLogicRig::Inspect(dna, inspect).Succeeded();
    Check(bInspected, "the face DNA is inspected with all layers");
    Info("face: raw controls", inspect.m_uiRawControls);
    Info("face: joints", inspect.m_uiJoints);
    Info("face: animated maps", inspect.m_uiAnimatedMaps);
    Info("face: blend shape channels", inspect.m_uiBlendShapeChannels);
    Info("face: neural networks", inspect.m_uiNeuralNetworks);
    Check(inspect.m_bMayaYUp && inspect.m_bCentimeters, "the face DNA is in the expected frame (left/up/front, centimetres)");
    Check(inspect.m_bExactFidelity == (inspect.m_uiNeuralNetworks == 0 && inspect.m_uiMLTypes == 0), "exact fidelity is claimed only without learned behaviour");

    plUniquePtr<plRigLogicRig> pRig;
    plRigLogicDnaReport report;
    plStopwatch sw;
    const bool bCreated = plRigLogicRig::Create(dna, pRig, &report).Succeeded() && pRig != nullptr;
    Check(bCreated, "the face rig is built", sw.GetRunningTotal().GetMilliseconds());
    if (!bCreated)
      return;

    Info("face rig heap bytes", static_cast<double>(pRig->GetHeapMemoryUsage()));
    Check(pRig->GetJointCount() == inspect.m_uiJoints && pRig->GetRawControlCount() == inspect.m_uiRawControls, "runtime layers keep every joint and control");
    Check(pRig->GetDriverJoints().GetCount() == 3, "the face reads neck_01, neck_02 and head as driver joints", pRig->GetDriverJoints().GetCount());

    plUInt32 uiPrevDriven = 0xFFFFFFFF;
    bool bMonotonic = true;
    for (plUInt16 lod = 0; lod < pRig->GetLodCount(); ++lod)
    {
      const plUInt32 uiDriven = pRig->GetDrivenJoints(lod).GetCount();
      bMonotonic &= uiDriven <= uiPrevDriven;
      uiPrevDriven = uiDriven;
      plStringBuilder s;
      s.SetFormat("face LOD {} driven joints", lod);
      Info(s, uiDriven);
    }
    Check(bMonotonic && pRig->GetDrivenJoints(0).GetCount() > 0, "every LOD drives a subset of the joints of the LOD before it");

    plRigLogicInstance inst(*pRig);

    // neutral: every delta is zero / identity
    SetRestControls(inst);
    inst.Evaluate();
    {
      float fMax = 0.0f;
      const auto out = inst.GetJointOutputs();
      for (plUInt32 i = 0; i < out.GetCount(); ++i)
      {
        const bool bW = (i % plRigLogicRig::s_uiAttributesPerJoint) == 6;
        fMax = plMath::Max(fMax, plMath::Abs(out[i] - (bW ? 1.0f : 0.0f)));
      }
      Check(fMax < 1e-5f, "the neutral pose changes no joint", fMax);
    }

    if (szReference != nullptr && szPoses != nullptr)
    {
      const std::vector<Pose> poses = ReadPoses(szPoses);
      const std::vector<ReferencePose> ref = ReadReference(szReference);
      Check(!poses.empty() && poses.size() == ref.size(), "reference poses were read", static_cast<double>(ref.size()));

      for (size_t p = 0; p < poses.size() && p < ref.size(); ++p)
      {
        const bool bKnown = ApplyPose(inst, poses[p]);
        inst.SetLod(0);
        inst.Evaluate();

        const float fJ = MaxAbsDiff(inst.GetJointOutputs(), ref[p].m_Joints);
        const float fB = MaxAbsDiff(inst.GetBlendShapeOutputs(), ref[p].m_BlendShapes);
        const float fA = MaxAbsDiff(inst.GetAnimatedMapOutputs(), ref[p].m_AnimatedMaps);

        plStringBuilder s;
        s.SetFormat("pose '{}' joints match the upstream evaluator", poses[p].m_sName.c_str());
        Check(bKnown && fJ < 2e-4f, s, fJ);
        s.SetFormat("pose '{}' blend shapes and animated maps match", poses[p].m_sName.c_str());
        Check(bKnown && fB < 1e-5f && fA < 1e-5f, s, plMath::Max(fB, fA));
      }

      // the expressions actually move something
      float fJawMotion = 0.0f;
      for (size_t p = 0; p < ref.size(); ++p)
      {
        if (ref[p].m_sName == "jawOpen")
        {
          for (size_t i = 0; i < ref[p].m_Joints.size(); ++i)
          {
            if ((i % plRigLogicRig::s_uiAttributesPerJoint) < 3)
              fJawMotion = plMath::Max(fJawMotion, plMath::Abs(ref[p].m_Joints[i]));
          }
        }
      }
      Check(fJawMotion > 0.5f, "jawOpen moves joints by more than half a centimetre", fJawMotion);
    }

    // instance isolation: interleaved evaluation of two instances gives the same as evaluating each alone
    {
      plRigLogicInstance a(*pRig), b(*pRig);
      Pose pa{"a", {{"CTRL_expressions.jawOpen", 1.0f}}};
      Pose pb{"b", {{"CTRL_expressions.eyeBlinkL", 1.0f}, {"CTRL_expressions.mouthCornerPullR", 1.0f}}};

      ApplyPose(a, pa);
      a.Evaluate();
      std::vector<float> aAlone(a.GetJointOutputs().GetPtr(), a.GetJointOutputs().GetEndPtr());

      ApplyPose(b, pb);
      b.SetLod(2);
      b.Evaluate();
      a.Evaluate();

      Check(MaxAbsDiff(a.GetJointOutputs(), aAlone) == 0.0f, "another instance of the same rig does not affect an instance");
      Check(a.GetLod() == 0 && b.GetLod() == 2, "instances keep their own LOD");
    }

    // evaluating instances of one rig on several threads at once
    {
      constexpr plUInt32 uiThreads = 8;
      std::vector<plUniquePtr<plRigLogicInstance>> instances;
      std::vector<std::vector<float>> expected(uiThreads);
      for (plUInt32 t = 0; t < uiThreads; ++t)
      {
        instances.push_back(PL_DEFAULT_NEW(plRigLogicInstance, *pRig));
        Pose pose{"t", {{"CTRL_expressions.jawOpen", 0.1f * t}, {"CTRL_expressions.eyeBlinkR", 1.0f - 0.1f * t}}};
        ApplyPose(*instances[t], pose);
        instances[t]->Evaluate();
        expected[t].assign(instances[t]->GetJointOutputs().GetPtr(), instances[t]->GetJointOutputs().GetEndPtr());
      }

      std::vector<std::thread> threads;
      std::vector<float> worst(uiThreads, 0.0f);
      for (plUInt32 t = 0; t < uiThreads; ++t)
      {
        threads.emplace_back([&, t]()
          {
            for (int i = 0; i < 200; ++i)
            {
              instances[t]->Evaluate();
              worst[t] = plMath::Max(worst[t], MaxAbsDiff(instances[t]->GetJointOutputs(), expected[t]));
            } });
      }
      for (auto& th : threads)
        th.join();

      float fWorst = 0.0f;
      for (float f : worst)
        fWorst = plMath::Max(fWorst, f);
      Check(fWorst == 0.0f, "8 instances evaluated concurrently give their single-threaded results", fWorst);
    }

    // timing, LOD 0 and the lowest LOD
    for (plUInt16 lod : {plUInt16(0), static_cast<plUInt16>(pRig->GetLodCount() - 1)})
    {
      Pose pose{"t", {{"CTRL_expressions.jawOpen", 0.5f}, {"CTRL_expressions.mouthCornerPullL", 0.5f}}};
      ApplyPose(inst, pose);
      inst.SetLod(lod);
      inst.Evaluate();
      plStopwatch timer;
      constexpr int iRuns = 500;
      for (int i = 0; i < iRuns; ++i)
        inst.Evaluate();
      plStringBuilder s;
      s.SetFormat("face evaluation at LOD {} (microseconds per evaluation)", lod);
      Info(s, timer.GetRunningTotal().GetMicroseconds() / iRuns);
    }
  }

  void TestBody(const plDynamicArray<plUInt8>& dna)
  {
    plUniquePtr<plRigLogicRig> pRig;
    plRigLogicDnaReport report;
    const bool bCreated = plRigLogicRig::Create(dna, pRig, &report).Succeeded() && pRig != nullptr;
    Check(bCreated, "the body rig is built");
    if (!bCreated)
      return;

    plUInt32 uiDriverControls = 0;
    for (const auto& d : pRig->GetDriverJoints())
      for (plInt32 c : d.m_iControl)
        uiDriverControls += c >= 0 ? 1 : 0;

    Info("body: driver joints", pRig->GetDriverJoints().GetCount());
    Check(uiDriverControls == pRig->GetRawControlCount(), "every body raw control is a joint rotation", uiDriverControls);

    bool bAllMapped = true;
    for (const auto& d : pRig->GetDriverJoints())
      bAllMapped &= d.m_uiDnaJoint != 0xFFFF;
    Check(bAllMapped, "every body driver is a joint of the body DNA");

    // A bent calf drives correctives; the rest pose drives none.
    plRigLogicInstance inst(*pRig);
    SetRestControls(inst);
    inst.Evaluate();
    float fRest = 0.0f;
    for (plUInt32 i = 0; i < inst.GetJointOutputs().GetCount(); ++i)
    {
      const bool bW = (i % plRigLogicRig::s_uiAttributesPerJoint) == 6;
      fRest = plMath::Max(fRest, plMath::Abs(inst.GetJointOutputs()[i] - (bW ? 1.0f : 0.0f)));
    }
    // the RBF solvers interpolate a small residual at the neutral A-pose, which is not one of their target poses
    Check(fRest < 0.01f, "the body rest pose drives correctives by less than 0.1 mm", fRest);

    const plUInt16 qx = pRig->FindRawControl(plTempHashedString("calf_l.qx"));
    const plUInt16 qw = pRig->FindRawControl(plTempHashedString("calf_l.qw"));
    if (qx != 0xFFFF && qw != 0xFFFF)
    {
      // 60 degrees about x
      inst.SetRawControl(qx, std::sin(0.5235988f));
      inst.SetRawControl(qw, std::cos(0.5235988f));
      inst.Evaluate();
      float fMoved = 0.0f;
      for (plUInt32 i = 0; i < inst.GetJointOutputs().GetCount(); ++i)
      {
        const bool bW = (i % plRigLogicRig::s_uiAttributesPerJoint) == 6;
        fMoved = plMath::Max(fMoved, plMath::Abs(inst.GetJointOutputs()[i] - (bW ? 1.0f : 0.0f)));
      }
      Check(fMoved > 1e-3f, "a bent calf drives corrective joints", fMoved);
    }
  }

  /// Index uiIndex of the mesh's triangle list, 16 or 32 bits wide.
  plUInt32 GetIndex(const plMeshBufferResourceDescriptor& mb, plUInt32 uiIndex)
  {
    const plArrayPtr<const plUInt8> data = mb.GetIndexBufferData();
    return mb.Uses32BitIndices() ? reinterpret_cast<const plUInt32*>(data.GetPtr())[uiIndex] : reinterpret_cast<const plUInt16*>(data.GetPtr())[uiIndex];
  }

  /// Model-space transforms of every DNA joint for the rig's current outputs (neutral composed with the deltas).
  void ComposeModelPose(const plRigLogicRig& rig, const plRigLogicInstance* pInst, plDynamicArray<plMat4>& out_model)
  {
    const auto neutral = rig.GetNeutralJointValues();
    const plUInt16 uiCount = rig.GetJointCount();
    plDynamicArray<plTransform> local;
    local.SetCount(uiCount);
    for (plUInt16 j = 0; j < uiCount; ++j)
    {
      const float* n = &neutral[j * plRigLogicRig::s_uiAttributesPerJoint];
      float t[3], q[4], s[3];
      if (pInst != nullptr)
      {
        plRigLogicComposeJoint(n, &pInst->GetJointOutputs()[j * plRigLogicRig::s_uiAttributesPerJoint], t, q, s);
      }
      else
      {
        const float id[10] = {0, 0, 0, 0, 0, 0, 1, 0, 0, 0};
        plRigLogicComposeJoint(n, id, t, q, s);
      }
      local[j] = plTransform(plVec3(t[0], t[1], t[2]), plQuat(q[0], q[1], q[2], q[3]), plVec3(s[0], s[1], s[2]));
    }

    out_model.SetCount(uiCount);
    plDynamicArray<bool> done;
    done.SetCount(uiCount, false);
    auto resolve = [&](auto& self, plUInt16 j) -> void
    {
      if (done[j])
        return;
      const plUInt16 p = rig.GetJointParent(j);
      if (p == j || p >= uiCount)
        out_model[j] = local[j].GetAsMat4();
      else
      {
        self(self, p);
        out_model[j] = out_model[p] * local[j].GetAsMat4();
      }
      done[j] = true;
    };
    for (plUInt16 j = 0; j < uiCount; ++j)
      resolve(resolve, j);
  }

  /// Full-influence linear blend skinning of a built mesh on the CPU, with model-space joint matrices by DNA joint.
  void SkinMesh(const plMeshResourceDescriptor& mesh, const plRigLogicRig& rig, const plDynamicArray<plMat4>& model, plDynamicArray<plVec3>& out_positions)
  {
    const plMeshDeformationData* pDef = mesh.GetDeformationData();
    const plMeshBufferResourceDescriptor& mb = mesh.MeshBufferDesc();

    plDynamicArray<plMat4> skin;
    skin.SetCount(mesh.m_Bones.GetCount());
    for (auto it : mesh.m_Bones)
    {
      plUInt16 uiJoint = 0xFFFF;
      for (plUInt16 j = 0; j < rig.GetJointCount(); ++j)
      {
        if (rig.GetJointName(j) == it.Key())
          uiJoint = j;
      }
      skin[it.Value().m_uiBoneIndex] = uiJoint != 0xFFFF ? model[uiJoint] * it.Value().m_GlobalInverseRestPoseMatrix : plMat4::MakeIdentity();
    }

    out_positions.SetCount(mb.GetVertexCount());
    for (plUInt32 v = 0; v < mb.GetVertexCount(); ++v)
    {
      const plVec3 p = mb.GetPosition(v);
      plVec3 acc = plVec3::MakeZero();
      for (plUInt32 i = pDef->m_InfluenceOffsets[v]; i < pDef->m_InfluenceOffsets[v + 1]; ++i)
        acc += (skin[pDef->m_Influences[i].m_uiBone] * p) * pDef->m_Influences[i].m_fWeight;
      out_positions[v] = acc;
    }
  }

  void TestMeshBuilder(const plDynamicArray<plUInt8>& dna)
  {
    plDynamicArray<plDynamicArray<plString>> lods;
    Check(plDnaMeshBuilder::ListMeshes(dna, lods).Succeeded() && lods.GetCount() == 8, "the face DNA lists meshes for 8 LODs", lods.GetCount());

    plEditableSkeleton skeleton;
    Check(plDnaMeshBuilder::BuildSkeleton(dna, skeleton).Succeeded(), "a skeleton is built from the face DNA");

    plUInt32 uiJoints = 0;
    auto count = [&](auto& self, const plEditableSkeletonJoint* pJoint) -> void
    {
      ++uiJoints;
      for (auto* c : pJoint->m_Children)
        self(self, c);
    };
    for (auto* c : skeleton.m_Children)
      count(count, c);
    Check(uiJoints == 870 && skeleton.m_Children.GetCount() == 1, "the skeleton has the DNA's 870 joints under one root", uiJoints);

    plUniquePtr<plRigLogicRig> pRig;
    if (plRigLogicRig::Create(dna, pRig).Failed())
      return;

    // the skeleton's rest pose is the evaluator's neutral pose, value for value
    {
      plHashTable<plHashedString, const plEditableSkeletonJoint*> byName;
      auto collect = [&](auto& self, const plEditableSkeletonJoint* pJoint) -> void
      {
        byName.Insert(pJoint->m_sName, pJoint);
        for (auto* c : pJoint->m_Children)
          self(self, c);
      };
      for (auto* c : skeleton.m_Children)
        collect(collect, c);

      float fWorst = 0.0f;
      const auto neutral = pRig->GetNeutralJointValues();
      for (plUInt16 j = 0; j < pRig->GetJointCount(); ++j)
      {
        const plEditableSkeletonJoint* pJoint = nullptr;
        if (!byName.TryGetValue(pRig->GetJointName(j), pJoint))
        {
          fWorst = 1e30f;
          continue;
        }
        const float* n = &neutral[j * plRigLogicRig::s_uiAttributesPerJoint];
        const plTransform& t = pJoint->m_LocalTransform;
        const float d[7] = {t.m_vPosition.x - n[0], t.m_vPosition.y - n[1], t.m_vPosition.z - n[2], t.m_qRotation.x - n[3], t.m_qRotation.y - n[4], t.m_qRotation.z - n[5],
          t.m_qRotation.w - n[6]};
        for (float f : d)
          fWorst = plMath::Max(fWorst, plMath::Abs(f));
      }
      Check(fWorst == 0.0f, "the skeleton's rest pose equals RigLogic's neutral joint values exactly", fWorst);
    }

    plDnaMeshBuildOptions options;
    plMeshResourceDescriptor mesh;
    plDnaMeshBuildResult result;
    plStopwatch sw;
    const bool bBuilt = plDnaMeshBuilder::BuildMesh(dna, options, mesh, &result).Succeeded();
    Check(bBuilt, "the face LOD 0 meshes are built", sw.GetRunningTotal().GetMilliseconds());
    if (!bBuilt)
      return;

    Check(result.m_MeshNames.GetCount() == 9 && result.m_MaterialNames[0] == "head", "LOD 0 has 9 meshes, the first material slot is 'head'", result.m_MeshNames.GetCount());
    Info("face LOD 0 vertices", result.m_uiVertices);
    Info("face LOD 0 triangles", result.m_uiTriangles);
    Info("face LOD 0 bones", result.m_uiBones);
    Info("face LOD 0 max influences", result.m_uiMaxInfluences);
    Info("face LOD 0 vertices with more than 4 influences", result.m_uiVerticesOverFourInfluences);
    Check(result.m_uiMaxInfluences == 12, "every influence is kept (up to 12)", result.m_uiMaxInfluences);
    Check(mesh.GetDeformationData() != nullptr && mesh.GetDeformationData()->HasInfluences(), "the influences are in the mesh's deformation data");

    // where the eyes are: the eye joints sit at the centre of the eyeball meshes
    {
      plDynamicArray<plMat4> model;
      ComposeModelPose(*pRig, nullptr, model);

      plUInt32 uiEyeMesh = plInvalidIndex;
      for (plUInt32 s = 0; s < result.m_MeshNames.GetCount(); ++s)
        if (result.m_MeshNames[s] == "eyeLeft_lod0_mesh")
          uiEyeMesh = s;

      plUInt16 uiEyeJoint = 0xFFFF;
      for (plUInt16 j = 0; j < pRig->GetJointCount(); ++j)
        if (pRig->GetJointName(j) == plTempHashedString("FACIAL_L_Eye"))
          uiEyeJoint = j;

      if (uiEyeMesh != plInvalidIndex && uiEyeJoint != 0xFFFF)
      {
        const auto& sm = mesh.GetSubMeshes()[uiEyeMesh];
        const plMeshBufferResourceDescriptor& mb = mesh.MeshBufferDesc();
        plVec3 vMin(1e9f), vMax(-1e9f);
        for (plUInt32 t = sm.m_uiFirstPrimitive; t < sm.m_uiFirstPrimitive + sm.m_uiPrimitiveCount; ++t)
        {
          for (plUInt32 k = 0; k < 3; ++k)
          {
            const plVec3 p = mb.GetPosition(GetIndex(mb, t * 3 + k));
            vMin = vMin.CompMin(p);
            vMax = vMax.CompMax(p);
          }
        }
        const plVec3 vCentre = (vMin + vMax) * 0.5f;
        const float fDist = (model[uiEyeJoint].GetTranslationVector() - vCentre).GetLength();
        Info("eyeball diameter (cm)", (vMax - vMin).y);
        Check(fDist < 0.3f, "the left eye joint sits at the eyeball's centre (cm)", fDist);
      }
      else
      {
        Check(false, "the left eye mesh and joint exist");
      }

      // neutral skinning with all influences reproduces the bind pose
      plDynamicArray<plVec3> skinned;
      SkinMesh(mesh, *pRig, model, skinned);
      float fWorst = 0.0f;
      for (plUInt32 v = 0; v < skinned.GetCount(); ++v)
        fWorst = plMath::Max(fWorst, (skinned[v] - mesh.MeshBufferDesc().GetPosition(v)).GetLength());
      Check(fWorst < 1e-3f, "skinning the neutral pose reproduces the mesh (cm)", fWorst);

      // jawOpen moves the lower teeth down and leaves the upper teeth
      plRigLogicInstance inst(*pRig);
      SetRestControls(inst);
      inst.SetRawControl(pRig->FindRawControl(plTempHashedString("CTRL_expressions.jawOpen")), 1.0f);
      inst.Evaluate();
      plDynamicArray<plMat4> jawModel;
      ComposeModelPose(*pRig, &inst, jawModel);
      plDynamicArray<plVec3> jaw;
      SkinMesh(mesh, *pRig, jawModel, jaw);

      plUInt32 uiTeeth = plInvalidIndex;
      for (plUInt32 s = 0; s < result.m_MeshNames.GetCount(); ++s)
        if (result.m_MeshNames[s] == "teeth_lod0_mesh")
          uiTeeth = s;
      if (uiTeeth != plInvalidIndex)
      {
        const auto& sm = mesh.GetSubMeshes()[uiTeeth];
        const plMeshBufferResourceDescriptor& mb = mesh.MeshBufferDesc();
        float fMaxDrop = 0.0f, fMinDrop = 1e9f;
        for (plUInt32 t = sm.m_uiFirstPrimitive; t < sm.m_uiFirstPrimitive + sm.m_uiPrimitiveCount; ++t)
        {
          for (plUInt32 k = 0; k < 3; ++k)
          {
            const plUInt32 v = GetIndex(mb, t * 3 + k);
            const float fDrop = mesh.MeshBufferDesc().GetPosition(v).y - jaw[v].y; // DNA y is up
            fMaxDrop = plMath::Max(fMaxDrop, fDrop);
            fMinDrop = plMath::Min(fMinDrop, fDrop);
          }
        }
        Info("jawOpen: largest downward motion of a tooth vertex (cm)", fMaxDrop);
        Info("jawOpen: smallest downward motion of a tooth vertex (cm)", fMinDrop);
        Check(fMaxDrop > 1.0f && fMinDrop < 0.05f, "jawOpen lowers the lower teeth and leaves the upper teeth");
      }
    }

    // deformation data survives the mesh file
    {
      plDefaultMemoryStreamStorage storage;
      plMemoryStreamWriter writer(&storage);
      mesh.Save(writer);
      plMemoryStreamReader reader(&storage);
      plMeshResourceDescriptor loaded;
      const bool bLoaded = loaded.Load(reader).Succeeded();
      const plMeshDeformationData* a = mesh.GetDeformationData();
      const plMeshDeformationData* b = loaded.GetDeformationData();
      Check(bLoaded && b != nullptr && a->m_Influences.GetCount() == b->m_Influences.GetCount() && a->m_InfluenceOffsets == b->m_InfluenceOffsets,
        "the mesh file keeps all influences", b ? b->m_Influences.GetCount() : 0);
    }
  }

  void TestBlendShapeMesh(const char* szPath)
  {
    plDynamicArray<plUInt8> dna;
    if (!ReadFile(szPath, dna))
    {
      std::printf("SKIP  blend shape mesh: %s not readable\n", szPath);
      return;
    }

    plDnaMeshBuildOptions options;
    options.m_IncludeTags.PushBack("M");
    plMeshResourceDescriptor mesh;
    plDnaMeshBuildResult result;
    const bool bBuilt = plDnaMeshBuilder::BuildMesh(dna, options, mesh, &result).Succeeded();
    Check(bBuilt, "the blend shape test DNA's meshes are built");
    if (!bBuilt)
      return;

    const plMeshDeformationData* pDef = mesh.GetDeformationData();
    Check(pDef != nullptr && pDef->HasMorphTargets() && result.m_uiMorphTargets == 4, "its 4 blend shape targets become morph targets", result.m_uiMorphTargets);
    if (pDef == nullptr || !pDef->HasMorphTargets())
      return;

    plUniquePtr<plRigLogicRig> pRig;
    if (plRigLogicRig::Create(dna, pRig).Succeeded())
    {
      bool bNamesMatch = pDef->m_MorphChannels.GetCount() == pRig->GetBlendShapeChannelCount();
      for (plUInt32 c = 0; bNamesMatch && c < pDef->m_MorphChannels.GetCount(); ++c)
        bNamesMatch = pDef->m_MorphChannels[c] == pRig->GetBlendShapeChannelName(static_cast<plUInt16>(c));
      Check(bNamesMatch, "morph channels are the rig's blend shape channels, in the rig's order", pDef->m_MorphChannels.GetCount());
    }

    // weight 1 on every channel reproduces the DNA's target positions
    {
      plRigLogicDnaFile file;
      plString sError;
      file.Load(dna, plRigLogicDnaFile::GetAllLayers(), sError).IgnoreResult();
      float fWorst = 0.0f;
      plUInt32 uiChecked = 0;
      const dna::Reader& r = file.Get();
      for (plUInt32 s = 0; s < result.m_MeshNames.GetCount(); ++s)
      {
        plUInt16 m = 0;
        for (plUInt16 i = 0; i < r.getMeshCount(); ++i)
          if (plStringView(r.getMeshName(i).data(), static_cast<plUInt32>(r.getMeshName(i).size())) == result.m_MeshNames[s].GetView())
            m = i;

        const auto& sm = mesh.GetSubMeshes()[s];
        const plMeshBufferResourceDescriptor& mb = mesh.MeshBufferDesc();
        for (plUInt16 t = 0; t < r.getBlendShapeTargetCount(m); ++t)
        {
          const plUInt32 uiChannel = r.getBlendShapeChannelIndex(m, t);
          const auto dv = r.getBlendShapeTargetVertexIndices(m, t);
          const auto dx = r.getBlendShapeTargetDeltaXs(m, t);
          for (size_t i = 0; i < dv.size(); ++i)
          {
            // find the built vertices of this DNA position and compare their stored delta
            for (plUInt32 tri = sm.m_uiFirstPrimitive; tri < sm.m_uiFirstPrimitive + sm.m_uiPrimitiveCount; ++tri)
            {
              for (plUInt32 k = 0; k < 3; ++k)
              {
                const plUInt32 v = GetIndex(mb, tri * 3 + k);
                const plVec3 base = mesh.MeshBufferDesc().GetPosition(v);
                const plVec3 dnaPos(r.getVertexPositionXs(m)[dv[i]], r.getVertexPositionYs(m)[dv[i]], r.getVertexPositionZs(m)[dv[i]]);
                if (!base.IsEqual(dnaPos, 1e-6f))
                  continue;
                for (plUInt32 d = pDef->m_MorphOffsets[v]; d < pDef->m_MorphOffsets[v + 1]; ++d)
                {
                  if (pDef->m_MorphDeltas[d].m_uiChannel == uiChannel)
                  {
                    fWorst = plMath::Max(fWorst, plMath::Abs(pDef->m_MorphDeltas[d].m_vPosition.x - dx[i]));
                    ++uiChecked;
                  }
                }
              }
            }
          }
        }
      }
      Check(uiChecked > 0 && fWorst < 1e-6f, "stored morph deltas are the DNA's deltas", fWorst);
    }
  }

  /// Where on the head each animated map acts, to match the maps to the channels of a character's wrinkle region masks.
  /// For every map: the raw control that raises it most, and the texture-space UV centroid (v down) of the head vertices
  /// that control moves, weighted by the square of how far they move. Also prints which side of the UV is the character's
  /// left. Not a check: a report for authoring the mask layout of the MetaHuman skin material.
  void ReportAnimatedMapRegions(const plDynamicArray<plUInt8>& dna)
  {
    plUniquePtr<plRigLogicRig> pRig;
    if (plRigLogicRig::Create(dna, pRig).Failed())
      return;

    plDnaMeshBuildOptions options;
    plMeshResourceDescriptor mesh;
    plDnaMeshBuildResult result;
    if (plDnaMeshBuilder::BuildMesh(dna, options, mesh, &result).Failed())
      return;

    const plMeshBufferResourceDescriptor& mb = mesh.MeshBufferDesc();
    plUInt32 uiHead = plInvalidIndex;
    for (plUInt32 s = 0; s < result.m_MeshNames.GetCount(); ++s)
      if (result.m_MeshNames[s] == "head_lod0_mesh")
        uiHead = s;
    if (uiHead == plInvalidIndex)
      return;

    plHashSet<plUInt32> headSet;
    const auto& sm = mesh.GetSubMeshes()[uiHead];
    for (plUInt32 t = sm.m_uiFirstPrimitive; t < sm.m_uiFirstPrimitive + sm.m_uiPrimitiveCount; ++t)
      for (plUInt32 k = 0; k < 3; ++k)
        headSet.Insert(GetIndex(mb, t * 3 + k));
    plDynamicArray<plUInt32> head;
    for (plUInt32 v : headSet)
      head.PushBack(v);

    {
      double fLeftU = 0.0, fRightU = 0.0;
      plUInt32 uiLeft = 0, uiRight = 0;
      for (plUInt32 v : head)
      {
        // DNA x points to the character's left
        if (mb.GetPosition(v).x > 1.0f)
          fLeftU += mb.GetTexCoord0(v).x, ++uiLeft;
        else if (mb.GetPosition(v).x < -1.0f)
          fRightU += mb.GetTexCoord0(v).x, ++uiRight;
      }
      std::printf("MAPREGION side: character left at mean u %.3f, right at %.3f\n", fLeftU / plMath::Max(1u, uiLeft), fRightU / plMath::Max(1u, uiRight));
    }

    plRigLogicInstance inst(*pRig);
    const plUInt16 uiMaps = pRig->GetAnimatedMapCount();

    // per raw control at 1: the animated map outputs
    plDynamicArray<float> response;
    response.SetCount(pRig->GetRawControlCount() * uiMaps);
    for (plUInt16 c = 0; c < pRig->GetRawControlCount(); ++c)
    {
      if (pRig->GetRawControlName(c).GetView().StartsWith("CTRL_expressions.") == false)
        continue;
      SetRestControls(inst);
      inst.SetRawControl(c, 1.0f);
      inst.Evaluate();
      const auto out = inst.GetAnimatedMapOutputs();
      for (plUInt16 m = 0; m < uiMaps && m < out.GetCount(); ++m)
        response[c * uiMaps + m] = out[m];
    }

    plDynamicArray<plMat4> model;
    plDynamicArray<plVec3> rest, posed;
    ComposeModelPose(*pRig, nullptr, model);
    SkinMesh(mesh, *pRig, model, rest);

    for (plUInt16 m = 0; m < uiMaps; ++m)
    {
      plUInt16 uiBest = 0xFFFF;
      float fBest = 0.0f;
      for (plUInt16 c = 0; c < pRig->GetRawControlCount(); ++c)
      {
        if (response[c * uiMaps + m] > fBest)
        {
          fBest = response[c * uiMaps + m];
          uiBest = c;
        }
      }
      if (uiBest == 0xFFFF)
      {
        std::printf("MAPREGION %s: no control raises it\n", pRig->GetAnimatedMapName(m).GetData());
        continue;
      }

      SetRestControls(inst);
      inst.SetRawControl(uiBest, 1.0f);
      inst.Evaluate();
      ComposeModelPose(*pRig, &inst, model);
      SkinMesh(mesh, *pRig, model, posed);

      double fW = 0.0, fU = 0.0, fV = 0.0;
      for (plUInt32 v : head)
      {
        const double d2 = (posed[v] - rest[v]).GetLengthSquared();
        fW += d2;
        fU += d2 * mb.GetTexCoord0(v).x;
        fV += d2 * mb.GetTexCoord0(v).y;
      }
      std::printf("MAPREGION %s: %s %.2f uv (%.3f, %.3f)\n", pRig->GetAnimatedMapName(m).GetData(), pRig->GetRawControlName(uiBest).GetData(), fBest,
        fW > 0.0 ? fU / fW : -1.0, fW > 0.0 ? fV / fW : -1.0);
    }
  }

  void TestLifecycle(const plDynamicArray<plUInt8>& dna)
  {
    // Rigs and instances created and destroyed repeatedly leave nothing behind in the RigLogic allocator.
    plUInt64 uiFirst = 0;
    plUInt64 uiLast = 0;
    for (int i = 0; i < 20; ++i)
    {
      plUniquePtr<plRigLogicRig> pRig;
      plRigLogicRig::Create(dna, pRig).IgnoreResult();
      {
        plDynamicArray<plUniquePtr<plRigLogicInstance>> instances;
        for (int k = 0; k < 4; ++k)
          instances.PushBack(PL_DEFAULT_NEW(plRigLogicInstance, *pRig));
        for (auto& p : instances)
          p->Evaluate();
      }
      if (i == 0)
        uiFirst = pRig->GetHeapMemoryUsage();
      uiLast = pRig->GetHeapMemoryUsage();
    }
    Check(uiFirst == uiLast, "repeated creation builds rigs of the same size", static_cast<double>(uiLast));
  }

  void TestAnimationCurves()
  {
    // Animation curves reach the component's controls in one message. Without a rig every curve is kept; the rig
    // filters them against its controls once it is loaded.
    plWorldDesc desc("RigLogicCurves");
    plWorld world(desc);
    PL_LOCK(world.GetWriteMarker());

    plGameObjectDesc objDesc;
    objDesc.m_bDynamic = true;
    plGameObject* pObject = nullptr;
    world.CreateObject(objDesc, pObject);

    plRigLogicComponent* pRigLogic = nullptr;
    plRigLogicComponent::CreateComponent(pObject, pRigLogic);

    // messages reach a component once the world has initialized it
    world.Update();
    pRigLogic->SetControl("CTRL_expressions.browRaiseL", 0.25f);

    const plHashedString names[] = {plMakeHashedString("CTRL_expressions.jawOpen"), plMakeHashedString("CTRL_expressions.mouthSmileL"), plMakeHashedString("CTRL_expressions.mouthFunnel")};
    float values[] = {0.75f, 0.5f};

    plMsgSetAnimationCurves msg;
    msg.m_Names = plMakeArrayPtr(names, 2);
    msg.m_Values = plMakeArrayPtr(values, 2);
    pObject->SendMessage(msg);

    Check(plMath::IsEqual(pRigLogic->GetControl("CTRL_expressions.jawOpen"), 0.75f, 1e-6f), "a curve sets the control it is named after", pRigLogic->GetControl("CTRL_expressions.jawOpen"));
    Check(plMath::IsEqual(pRigLogic->GetControl("CTRL_expressions.mouthSmileL"), 0.5f, 1e-6f), "every curve of the message is applied", pRigLogic->GetControl("CTRL_expressions.mouthSmileL"));
    Check(plMath::IsEqual(pRigLogic->GetControl("CTRL_expressions.browRaiseL"), 0.25f, 1e-6f), "controls without a curve keep their value", pRigLogic->GetControl("CTRL_expressions.browRaiseL"));

    values[0] = 0.0f;
    msg.m_Names = plMakeArrayPtr(names, 1);
    msg.m_Values = plMakeArrayPtr(values, 1);
    pObject->SendMessage(msg);
    Check(pRigLogic->GetControl("CTRL_expressions.jawOpen") == 0.0f, "a later message overrides the value", pRigLogic->GetControl("CTRL_expressions.jawOpen"));
    Check(plMath::IsEqual(pRigLogic->GetControl("CTRL_expressions.mouthSmileL"), 0.5f, 1e-6f), "curves missing from a later message keep their value", pRigLogic->GetControl("CTRL_expressions.mouthSmileL"));

    // a malformed message (more names than values) applies what it can
    const plHashedString badNames[] = {names[0], names[2]};
    const float badValues[] = {0.1f};

    plMsgSetAnimationCurves bad;
    bad.m_Names = plMakeArrayPtr(badNames, 2);
    bad.m_Values = plMakeArrayPtr(badValues, 1);
    pObject->SendMessage(bad);
    Check(plMath::IsEqual(pRigLogic->GetControl("CTRL_expressions.jawOpen"), 0.1f, 1e-6f), "names with values are applied", pRigLogic->GetControl("CTRL_expressions.jawOpen"));
    Check(pRigLogic->GetControl("CTRL_expressions.mouthFunnel") == 0.0f, "names without values are ignored", pRigLogic->GetControl("CTRL_expressions.mouthFunnel"));
  }

  /// The channels of the MetaHuman Face Profile (the package's asset document) are raw controls of the face DNA, and
  /// each one moves the face: its joints, or for a few controls only the wrinkle maps.
  void TestMetaHumanProfile(const plDynamicArray<plUInt8>& dna)
  {
    plStringBuilder sPath = __FILE__;
    sPath.MakeCleanPath();
    sPath.PathParentDirectory(3); // Tests/RigLogicTest/RigLogicTest.cpp -> the package
    sPath.AppendPath("Assets/FaceProfiles/MetaHuman.plFaceProfileAsset");

    std::ifstream file(sPath.GetData());
    std::stringstream content;
    content << file.rdbuf();
    const std::string text = content.str();
    Check(!text.empty(), "the MetaHuman Face Profile document is read");

    // the channel names are the profile's plFaceProfileChannel names
    std::vector<std::string> channels;
    const std::string key = "s %Name{\"CTRL_";
    for (size_t pos = text.find(key); pos != std::string::npos; pos = text.find(key, pos + 1))
    {
      const size_t uiStart = pos + 9;
      const size_t uiEnd = text.find('"', uiStart);
      channels.push_back(text.substr(uiStart, uiEnd - uiStart));
    }
    Check(channels.size() >= 50, "the profile has the MetaHuman expression channels", static_cast<double>(channels.size()));

    plUniquePtr<plRigLogicRig> pRig;
    if (plRigLogicRig::Create(dna, pRig).Failed())
    {
      Check(false, "the face rig is created for the profile check");
      return;
    }

    plRigLogicInstance instance(*pRig);
    instance.SetLod(0);
    instance.Evaluate();
    const std::vector<float> neutralJoints(instance.GetJointOutputs().GetPtr(), instance.GetJointOutputs().GetEndPtr());
    const std::vector<float> neutralMaps(instance.GetAnimatedMapOutputs().GetPtr(), instance.GetAnimatedMapOutputs().GetEndPtr());

    // some controls are correctives that only act on an open mouth (the lips-together controls seal the lips while the
    // jaw is open), so a channel that moves nothing from the neutral face is measured again with the jaw half open
    const plUInt16 uiJaw = pRig->FindRawControl(plTempHashedString("CTRL_expressions.jawOpen"));
    Check(uiJaw != 0xFFFF, "the face DNA has the jawOpen control");

    std::vector<float> jawJoints;
    std::vector<float> jawMaps;
    if (uiJaw != 0xFFFF)
    {
      instance.ResetRawControls();
      instance.SetRawControl(uiJaw, 0.5f);
      instance.Evaluate();
      jawJoints.assign(instance.GetJointOutputs().GetPtr(), instance.GetJointOutputs().GetEndPtr());
      jawMaps.assign(instance.GetAnimatedMapOutputs().GetPtr(), instance.GetAnimatedMapOutputs().GetEndPtr());
    }

    // the largest change of the joint and animated map outputs against a reference, with the control at 1
    auto measure = [&](plUInt16 uiControl, bool bJawOpen, const std::vector<float>& refJoints, const std::vector<float>& refMaps, float& out_fJoints, float& out_fMaps)
    {
      instance.ResetRawControls();
      if (bJawOpen)
        instance.SetRawControl(uiJaw, 0.5f);
      instance.SetRawControl(uiControl, 1.0f);
      instance.Evaluate();

      out_fJoints = 0.0f;
      plArrayPtr<const float> joints = instance.GetJointOutputs();
      for (plUInt32 i = 0; i < joints.GetCount() && i < refJoints.size(); ++i)
        out_fJoints = plMath::Max(out_fJoints, plMath::Abs(joints[i] - refJoints[i]));

      out_fMaps = 0.0f;
      plArrayPtr<const float> maps = instance.GetAnimatedMapOutputs();
      for (plUInt32 i = 0; i < maps.GetCount() && i < refMaps.size(); ++i)
        out_fMaps = plMath::Max(out_fMaps, plMath::Abs(maps[i] - refMaps[i]));
    };

    plUInt32 uiMissing = 0;
    plUInt32 uiStill = 0;
    plUInt32 uiMapsOnly = 0;
    for (const std::string& sChannel : channels)
    {
      const plUInt16 uiControl = pRig->FindRawControl(plTempHashedString(plStringView(sChannel.c_str())));
      if (uiControl == 0xFFFF)
      {
        ++uiMissing;
        std::printf("INFO  not a raw control of the face DNA: %s\n", sChannel.c_str());
        continue;
      }

      float fJoints = 0.0f;
      float fMaps = 0.0f;
      measure(uiControl, false, neutralJoints, neutralMaps, fJoints, fMaps);

      if (fJoints < 1e-4f && fMaps < 1e-4f && uiJaw != 0xFFFF && uiControl != uiJaw)
      {
        measure(uiControl, true, jawJoints, jawMaps, fJoints, fMaps);
        if (fJoints >= 1e-4f || fMaps >= 1e-4f)
          std::printf("INFO  moves the face with the jaw open: %s\n", sChannel.c_str());
      }

      if (fJoints < 1e-4f && fMaps < 1e-4f)
      {
        ++uiStill;
        std::printf("INFO  moves nothing: %s\n", sChannel.c_str());
      }
      else if (fJoints < 1e-4f)
      {
        ++uiMapsOnly;
        std::printf("INFO  moves only wrinkle maps: %s\n", sChannel.c_str());
      }
    }

    Check(uiMissing == 0, "every profile channel is a raw control of the face DNA", uiMissing);
    Check(uiStill == 0, "every profile channel moves the face", uiStill);
    Check(uiMapsOnly * 10 <= channels.size(), "nearly every profile channel moves joints", uiMapsOnly);
  }

  /// A Performance component under a Facial Animation component warns once that the two drive the same controls.
  void TestPerformanceWarning()
  {
    class WarningCounter : public plLogInterface
    {
    public:
      plUInt32 m_uiWarnings = 0;

      virtual void HandleLogMessage(const plLoggingEventData& le) override
      {
        if (le.m_EventType == plLogMsgType::WarningMsg && le.m_sText.FindSubString("RigLogic Performance component") != nullptr)
          ++m_uiWarnings;
      }
    };

    for (const bool bFace : {false, true})
    {
      WarningCounter log;
      plLogSystemScope scope(&log);

      plWorldDesc desc("RigLogicPerformanceWarning");
      plWorld world(desc);
      PL_LOCK(world.GetWriteMarker());
      world.SetWorldSimulationEnabled(true);

      plGameObjectDesc characterDesc;
      characterDesc.m_sName.Assign("Character");
      characterDesc.m_bDynamic = true;
      plGameObject* pCharacter = nullptr;
      const plGameObjectHandle hCharacter = world.CreateObject(characterDesc, pCharacter);

      if (bFace)
      {
        plFacialAnimationComponent* pFace = nullptr;
        plFacialAnimationComponent::CreateComponent(pCharacter, pFace);
      }

      plGameObjectDesc headDesc;
      headDesc.m_sName.Assign("Head");
      headDesc.m_hParent = hCharacter;
      headDesc.m_bDynamic = true;
      plGameObject* pHead = nullptr;
      world.CreateObject(headDesc, pHead);

      plRigLogicComponent* pRigLogic = nullptr;
      plRigLogicComponent::CreateComponent(pHead, pRigLogic);
      plRigLogicPerformanceComponent* pPerformance = nullptr;
      plRigLogicPerformanceComponent::CreateComponent(pHead, pPerformance);

      world.Update();
      world.Update();

      if (bFace)
        Check(log.m_uiWarnings == 1, "a Performance component under a face warns once", log.m_uiWarnings);
      else
        Check(log.m_uiWarnings == 0, "a Performance component without a face does not warn", log.m_uiWarnings);
    }
  }
} // namespace

int main(int argc, const char** argv)
{
  // unbuffered, so a crash still shows the checks that ran
  std::setvbuf(stdout, nullptr, _IONBF, 0);

  plStartup::StartupCoreSystems();

  const char* szFace = nullptr;
  const char* szBody = nullptr;
  const char* szReference = nullptr;
  const char* szPoses = nullptr;
  const char* szBlendShapes = nullptr;
  for (int i = 1; i + 1 < argc; i += 2)
  {
    const plStringView sArg = argv[i];
    if (sArg == "--face")
      szFace = argv[i + 1];
    else if (sArg == "--body")
      szBody = argv[i + 1];
    else if (sArg == "--reference")
      szReference = argv[i + 1];
    else if (sArg == "--poses")
      szPoses = argv[i + 1];
    else if (sArg == "--blendshapes")
      szBlendShapes = argv[i + 1];
    else if (sArg == "--map-regions")
    {
      plDynamicArray<plUInt8> face;
      if (ReadFile(argv[i + 1], face))
        ReportAnimatedMapRegions(face);
      plStartup::ShutdownCoreSystems();
      return 0;
    }
  }

  TestMalformed();
  TestAnimationCurves();
  TestPerformanceWarning();

  if (szFace != nullptr)
  {
    plDynamicArray<plUInt8> face;
    const bool bRead = ReadFile(szFace, face);
    Check(bRead, "the face DNA file was read", face.GetCount());
    if (bRead)
    {
      TestTruncated(face);
      TestFace(face, szReference, szPoses);
      TestMeshBuilder(face);
      TestLifecycle(face);
      TestMetaHumanProfile(face);
    }
  }
  else
  {
    std::printf("SKIP  face checks: pass --face <dna>\n");
  }

  if (szBody != nullptr)
  {
    plDynamicArray<plUInt8> body;
    if (ReadFile(szBody, body))
      TestBody(body);
  }

  if (szBlendShapes != nullptr)
    TestBlendShapeMesh(szBlendShapes);

  std::printf("%u checks, %u failed\n", s_uiChecks, s_uiFailures);

  plStartup::ShutdownCoreSystems();
  return static_cast<int>(s_uiFailures);
}
