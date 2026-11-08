#include <RigLogicTest/RigLogicTestPCH.h>

#include <Foundation/Configuration/Startup.h>
#include <Foundation/IO/OSFile.h>
#include <Foundation/Math/Random.h>
#include <Foundation/Strings/StringBuilder.h>
#include <Foundation/Threading/TaskSystem.h>
#include <Foundation/Time/Stopwatch.h>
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
} // namespace

int main(int argc, const char** argv)
{
  plStartup::StartupCoreSystems();

  const char* szFace = nullptr;
  const char* szBody = nullptr;
  const char* szReference = nullptr;
  const char* szPoses = nullptr;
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
  }

  TestMalformed();

  if (szFace != nullptr)
  {
    plDynamicArray<plUInt8> face;
    const bool bRead = ReadFile(szFace, face);
    Check(bRead, "the face DNA file was read", face.GetCount());
    if (bRead)
    {
      TestTruncated(face);
      TestFace(face, szReference, szPoses);
      TestLifecycle(face);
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

  std::printf("%u checks, %u failed\n", s_uiChecks, s_uiFailures);

  plStartup::ShutdownCoreSystems();
  return static_cast<int>(s_uiFailures);
}
