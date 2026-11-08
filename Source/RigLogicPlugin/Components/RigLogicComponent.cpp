#include <RigLogicPlugin/RigLogicPCH.h>

#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <Foundation/Profiling/Profiling.h>
#include <GameEngine/Animation/Skeletal/AnimatedMeshComponent.h>
#include <GameEngine/Animation/Skeletal/LodAnimatedMeshComponent.h>
#include <RendererCore/AnimationSystem/AnimationPose.h>
#include <RendererCore/AnimationSystem/Skeleton.h>
#include <RigLogicPlugin/Components/RigLogicComponent.h>

#include <ozz/animation/runtime/local_to_model_job.h>
#include <ozz/animation/runtime/skeleton.h>
#include <ozz/base/maths/soa_transform.h>

// clang-format off
PL_BEGIN_STATIC_REFLECTED_ENUM(plRigLogicControlSet, 1)
  PL_ENUM_CONSTANTS(plRigLogicControlSet::Raw, plRigLogicControlSet::Gui)
PL_END_STATIC_REFLECTED_ENUM;

PL_BEGIN_COMPONENT_TYPE(plRigLogicComponent, 1, plComponentMode::Dynamic)
{
  PL_BEGIN_PROPERTIES
  {
    PL_RESOURCE_ACCESSOR_PROPERTY("Rig", GetRig, SetRig)->AddAttributes(new plAssetBrowserAttribute("CompatibleAsset_RigLogic_Rig")),
    PL_RESOURCE_ACCESSOR_PROPERTY("Skeleton", GetSkeleton, SetSkeleton)->AddAttributes(new plAssetBrowserAttribute("CompatibleAsset_Mesh_Skeleton")),
    PL_ACCESSOR_PROPERTY("Body", DummyGetter, SetBodyReference)->AddAttributes(new plGameObjectReferenceAttribute()),
    PL_ENUM_MEMBER_PROPERTY("ControlSet", plRigLogicControlSet, m_ControlSet),
    PL_MEMBER_PROPERTY("Lod", m_iLod)->AddAttributes(new plDefaultValueAttribute(-1), new plClampValueAttribute(-1, 15)),
    PL_MEMBER_PROPERTY("ApplyJoints", m_bApplyJoints)->AddAttributes(new plDefaultValueAttribute(true)),
    PL_MEMBER_PROPERTY("ApplyBlendShapes", m_bApplyBlendShapes)->AddAttributes(new plDefaultValueAttribute(true)),
    PL_MEMBER_PROPERTY("ApplyAnimatedMaps", m_bApplyAnimatedMaps)->AddAttributes(new plDefaultValueAttribute(true)),
    PL_MAP_ACCESSOR_PROPERTY("Controls", GetControlNames, GetControlValue, SetControlValue, RemoveControlValue)->AddAttributes(new plExposedParametersAttribute("Rig")),
  }
  PL_END_PROPERTIES;
  PL_BEGIN_MESSAGEHANDLERS
  {
    PL_MESSAGE_HANDLER(plMsgSetFloatParameter, OnMsgSetFloatParameter),
    PL_MESSAGE_HANDLER(plMsgAnimationPosePreparing, OnAnimationPosePreparing),
    PL_MESSAGE_HANDLER(plMsgAnimationPoseUpdated, OnAnimationPoseUpdated),
  }
  PL_END_MESSAGEHANDLERS;
  PL_BEGIN_FUNCTIONS
  {
    PL_SCRIPT_FUNCTION_PROPERTY(SetControl, In, "Name", In, "Value"),
    PL_SCRIPT_FUNCTION_PROPERTY(GetControl, In, "Name"),
    PL_SCRIPT_FUNCTION_PROPERTY(ResetControls),
  }
  PL_END_FUNCTIONS;
  PL_BEGIN_ATTRIBUTES
  {
    new plCategoryAttribute("Animation"),
  }
  PL_END_ATTRIBUTES;
}
PL_END_COMPONENT_TYPE;
// clang-format on

namespace
{
  PL_ALWAYS_INLINE float& SoaLane(ozz::math::SimdFloat4& ref_v, plUInt32 uiLane)
  {
    return reinterpret_cast<float*>(&ref_v)[uiLane];
  }

  void SetSoaJoint(plArrayPtr<ozz::math::SoaTransform> transforms, plUInt32 uiJoint, const float* pT, const float* pQ, const float* pS)
  {
    ozz::math::SoaTransform& soa = transforms[uiJoint / 4];
    const plUInt32 l = uiJoint % 4;
    SoaLane(soa.translation.x, l) = pT[0];
    SoaLane(soa.translation.y, l) = pT[1];
    SoaLane(soa.translation.z, l) = pT[2];
    SoaLane(soa.rotation.x, l) = pQ[0];
    SoaLane(soa.rotation.y, l) = pQ[1];
    SoaLane(soa.rotation.z, l) = pQ[2];
    SoaLane(soa.rotation.w, l) = pQ[3];
    SoaLane(soa.scale.x, l) = pS[0];
    SoaLane(soa.scale.y, l) = pS[1];
    SoaLane(soa.scale.z, l) = pS[2];
  }

  void GetSoaRotation(plArrayPtr<const ozz::math::SoaTransform> transforms, plUInt32 uiJoint, float* out_pQ)
  {
    const ozz::math::SoaTransform& soa = transforms[uiJoint / 4];
    const plUInt32 l = uiJoint % 4;
    out_pQ[0] = reinterpret_cast<const float*>(&soa.rotation.x)[l];
    out_pQ[1] = reinterpret_cast<const float*>(&soa.rotation.y)[l];
    out_pQ[2] = reinterpret_cast<const float*>(&soa.rotation.z)[l];
    out_pQ[3] = reinterpret_cast<const float*>(&soa.rotation.w)[l];
  }

  void SetSoaFromMatrix(plArrayPtr<ozz::math::SoaTransform> transforms, plUInt32 uiJoint, const plMat4& mLocal)
  {
    plVec3 vT, vS;
    plQuat qR;
    plMat3 m3 = mLocal.GetRotationalPart();
    vS.Set(m3.GetColumn(0).GetLength(), m3.GetColumn(1).GetLength(), m3.GetColumn(2).GetLength());
    for (plUInt32 c = 0; c < 3; ++c)
    {
      if (vS.GetData()[c] > 1e-8f)
        m3.SetColumn(c, m3.GetColumn(c) / vS.GetData()[c]);
    }
    qR = plQuat::MakeFromMat3(m3);
    qR.Normalize();
    vT = mLocal.GetTranslationVector();

    const float t[3] = {vT.x, vT.y, vT.z};
    const float q[4] = {qR.x, qR.y, qR.z, qR.w};
    const float s[3] = {vS.x, vS.y, vS.z};
    SetSoaJoint(transforms, uiJoint, t, q, s);
  }
} // namespace

//////////////////////////////////////////////////////////////////////////

plRigLogicComponentManager::plRigLogicComponentManager(plWorld* pWorld)
  : plComponentManager(pWorld)
{
}

void plRigLogicComponentManager::Initialize()
{
  SUPER::Initialize();

  {
    auto desc = PL_CREATE_MODULE_UPDATE_FUNCTION_DESC(plRigLogicComponentManager::Evaluate, this);
    desc.m_Phase = plWorldUpdatePhase::PreAsync;
    desc.m_bOnlyUpdateWhenSimulating = false;
    RegisterUpdateFunction(desc);
  }

  {
    auto desc = PL_CREATE_MODULE_UPDATE_FUNCTION_DESC(plRigLogicComponentManager::Apply, this);
    desc.m_Phase = plWorldUpdatePhase::PostAsync;
    desc.m_bOnlyUpdateWhenSimulating = false;
    RegisterUpdateFunction(desc);
  }
}

void plRigLogicComponentManager::Evaluate(const plWorldModule::UpdateContext& context)
{
  PL_PROFILE_SCOPE("RigLogic Evaluate");

  for (auto it = m_ComponentStorage.GetIterator(context.m_uiFirstComponentIndex, context.m_uiComponentCount); it.IsValid(); ++it)
  {
    if (it->IsActiveAndInitialized())
      it->Evaluate();
  }
}

void plRigLogicComponentManager::Apply(const plWorldModule::UpdateContext& context)
{
  PL_PROFILE_SCOPE("RigLogic Apply");

  for (auto it = m_ComponentStorage.GetIterator(context.m_uiFirstComponentIndex, context.m_uiComponentCount); it.IsValid(); ++it)
  {
    if (it->IsActiveAndInitialized())
      it->Apply();
  }
}

//////////////////////////////////////////////////////////////////////////

plRigLogicComponent::plRigLogicComponent() = default;
plRigLogicComponent::~plRigLogicComponent() = default;

void plRigLogicComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();

  s << m_hRig;
  s << m_hSkeleton;
  inout_stream.WriteGameObjectHandle(m_hBody);
  s << m_ControlSet;
  s << m_iLod;
  s << m_bApplyJoints;
  s << m_bApplyBlendShapes;
  s << m_bApplyAnimatedMaps;

  s << m_Controls.GetCount();
  for (plUInt32 i = 0; i < m_Controls.GetCount(); ++i)
  {
    s << m_Controls.GetKey(i);
    s << m_Controls.GetValue(i);
  }
}

void plRigLogicComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();

  s >> m_hRig;
  s >> m_hSkeleton;
  m_hBody = inout_stream.ReadGameObjectHandle();
  s >> m_ControlSet;
  s >> m_iLod;
  s >> m_bApplyJoints;
  s >> m_bApplyBlendShapes;
  s >> m_bApplyAnimatedMaps;

  plUInt32 uiCount = 0;
  s >> uiCount;
  m_Controls.Clear();
  for (plUInt32 i = 0; i < uiCount; ++i)
  {
    plHashedString sName;
    float fValue = 0.0f;
    s >> sName;
    s >> fValue;
    m_Controls.Insert(sName, fValue);
  }
  m_Controls.Sort();
}

void plRigLogicComponent::OnActivated()
{
  SUPER::OnActivated();
  m_bReportedProblem = false;
}

void plRigLogicComponent::OnDeactivated()
{
  m_pInstance.Clear();
  m_pMappedSkeleton = nullptr;
  m_LastModelPose.Clear();
  m_pLastPoseSkeleton = nullptr;

  SUPER::OnDeactivated();
}

void plRigLogicComponent::SetRig(const plRigLogicResourceHandle& hRig)
{
  if (m_hRig == hRig)
    return;

  m_hRig = hRig;
  m_pInstance.Clear();
  m_bReportedProblem = false;
}

void plRigLogicComponent::SetSkeleton(const plSkeletonResourceHandle& hSkeleton)
{
  m_hSkeleton = hSkeleton;
  m_pMappedSkeleton = nullptr;
}

void plRigLogicComponent::SetBodyReference(const char* szReference)
{
  auto resolver = GetWorld()->GetGameObjectReferenceResolver();
  if (!resolver.IsValid())
    return;

  m_hBody = resolver(szReference, GetHandle(), "Body");
}

void plRigLogicComponent::SetControl(const char* szName, float fValue)
{
  plHashedString sName;
  sName.Assign(szName);
  m_Controls[sName] = fValue;
}

float plRigLogicComponent::GetControl(const char* szName) const
{
  plHashedString sName;
  sName.Assign(szName);
  const plUInt32 uiIndex = m_Controls.Find(sName);
  return uiIndex != plInvalidIndex ? m_Controls.GetValue(uiIndex) : 0.0f;
}

void plRigLogicComponent::ResetControls()
{
  m_Controls.Clear();
}

void plRigLogicComponent::OnMsgSetFloatParameter(plMsgSetFloatParameter& ref_msg)
{
  SetControl(ref_msg.m_sParameterName, ref_msg.m_fValue);
}

plUInt32 plRigLogicComponent::Controls_GetCount() const
{
  return m_Controls.GetCount();
}

const plRangeView<const char*, plUInt32> plRigLogicComponent::GetControlNames() const
{
  return plRangeView<const char*, plUInt32>([]() -> plUInt32
    { return 0; },
    [this]() -> plUInt32
    { return m_Controls.GetCount(); },
    [](plUInt32& ref_uiIt)
    { ++ref_uiIt; },
    [this](const plUInt32& uiIt) -> const char*
    { return m_Controls.GetKey(uiIt).GetString().GetData(); });
}

void plRigLogicComponent::SetControlValue(const char* szKey, const plVariant& value)
{
  if (value.IsNumber())
    SetControl(szKey, value.ConvertTo<float>());
}

bool plRigLogicComponent::GetControlValue(const char* szKey, plVariant& out_value) const
{
  plHashedString sName;
  sName.Assign(szKey);
  const plUInt32 uiIndex = m_Controls.Find(sName);
  if (uiIndex == plInvalidIndex)
    return false;

  out_value = m_Controls.GetValue(uiIndex);
  return true;
}

void plRigLogicComponent::RemoveControlValue(const char* szKey)
{
  plHashedString sName;
  sName.Assign(szKey);
  m_Controls.RemoveAndCopy(sName);
}

//////////////////////////////////////////////////////////////////////////

bool plRigLogicComponent::EnsureInstance()
{
  if (!m_hRig.IsValid())
    return false;

  plResourceLock<plRigLogicResource> pRig(m_hRig, plResourceAcquireMode::BlockTillLoaded_NeverFail);
  if (pRig.GetAcquireResult() != plResourceAcquireResult::Final)
    return false;

  if (m_pInstance != nullptr && m_uiRigResourceChangeCounter == pRig->GetCurrentResourceChangeCounter())
    return true;

  m_pInstance.Clear();
  m_pMappedSkeleton = nullptr;
  m_uiRigResourceChangeCounter = pRig->GetCurrentResourceChangeCounter();

  plRigLogicRig* pRigData = pRig->GetRig();
  if (pRigData == nullptr)
  {
    if (!m_bReportedProblem)
    {
      m_bReportedProblem = true;
      plLog::Error("RigLogic component on '{}': rig '{}' could not be built and is not evaluated.", GetOwner()->GetName(), m_hRig.GetResourceID());
    }
    return false;
  }

  m_pInstance = PL_DEFAULT_NEW(plRigLogicInstance, *pRigData);

  // a body rig has no controls of its own: every raw control is a joint rotation
  plUInt32 uiDriverControls = 0;
  for (const plRigLogicRig::DriverJoint& driver : pRigData->GetDriverJoints())
  {
    for (plInt32 iControl : driver.m_iControl)
      uiDriverControls += iControl >= 0 ? 1 : 0;
  }
  m_bIsBodyRig = uiDriverControls > 0 && uiDriverControls == pRigData->GetRawControlCount();
  return true;
}

plUInt16 plRigLogicComponent::ResolveLod() const
{
  if (m_iLod >= 0)
    return static_cast<plUInt16>(m_iLod);

  plUInt16 uiLod = 0;
  plHybridArray<const plLodAnimatedMeshComponent*, 4> lodMeshes;
  GetOwner()->TryGetComponentsOfBaseType(lodMeshes);
  for (const plLodAnimatedMeshComponent* pLod : lodMeshes)
  {
    if (pLod->IsActiveAndInitialized())
      uiLod = plMath::Max(uiLod, static_cast<plUInt16>(plMath::Max(pLod->GetCurrentLod(), 0)));
  }
  return uiLod;
}

void plRigLogicComponent::ApplyControls()
{
  const plRigLogicRig& rig = m_pInstance->GetRig();

  if (m_ControlSet == plRigLogicControlSet::Gui)
  {
    for (plUInt16 i = 0; i < rig.GetGuiControlCount(); ++i)
      m_pInstance->SetGuiControl(i, 0.0f);

    for (plUInt32 i = 0; i < m_Controls.GetCount(); ++i)
    {
      const plUInt16 uiIndex = rig.FindGuiControl(m_Controls.GetKey(i));
      if (uiIndex != 0xFFFF)
        m_pInstance->SetGuiControl(uiIndex, m_Controls.GetValue(i));
    }

    m_pInstance->MapGuiToRaw();
    return;
  }

  m_pInstance->ResetRawControls();
  for (plUInt32 i = 0; i < m_Controls.GetCount(); ++i)
  {
    const plUInt16 uiIndex = rig.FindRawControl(m_Controls.GetKey(i));
    if (uiIndex != 0xFFFF)
      m_pInstance->SetRawControl(uiIndex, plMath::Clamp(m_Controls.GetValue(i), 0.0f, 1.0f));
  }
}

void plRigLogicComponent::BuildJointMapping(const plSkeleton& skeleton)
{
  if (m_pMappedSkeleton == &skeleton)
    return;

  m_pMappedSkeleton = &skeleton;

  const plRigLogicRig& rig = m_pInstance->GetRig();
  m_DnaToSkeleton.SetCount(rig.GetJointCount());

  plUInt32 uiMissing = 0;
  for (plUInt16 j = 0; j < rig.GetJointCount(); ++j)
  {
    m_DnaToSkeleton[j] = skeleton.FindJointByName(rig.GetJointName(j));
    if (m_DnaToSkeleton[j] == plInvalidJointIndex)
      ++uiMissing;
  }

  if (uiMissing > 0)
    plLog::Warning("RigLogic component on '{}': {} of the rig's {} joints are not in the skeleton and are not animated.", GetOwner()->GetName(), uiMissing, rig.GetJointCount());

  m_SharedWithBody.Clear();
}

void plRigLogicComponent::WriteDrivenJoints(plArrayPtr<ozz::math::SoaTransform> localTransforms, bool bSkipBodyJoints) const
{
  const plRigLogicRig& rig = m_pInstance->GetRig();
  const plArrayPtr<const float> neutral = rig.GetNeutralJointValues();
  const plArrayPtr<const float> deltas = m_pInstance->GetJointOutputs();
  const plUInt32 uiJointCount = localTransforms.GetCount() * 4;

  for (const plUInt16 uiDnaJoint : rig.GetDrivenJoints(m_pInstance->GetLod()))
  {
    const plUInt16 uiJoint = m_DnaToSkeleton[uiDnaJoint];
    if (uiJoint == plInvalidJointIndex || uiJoint >= uiJointCount)
      continue;

    if (bSkipBodyJoints && uiJoint < m_SharedWithBody.GetCount() && m_SharedWithBody[uiJoint])
      continue;

    const plUInt32 uiBase = uiDnaJoint * plRigLogicRig::s_uiAttributesPerJoint;
    float t[3], q[4], s[3];
    plRigLogicComposeJoint(&neutral[uiBase], &deltas[uiBase], t, q, s);
    SetSoaJoint(localTransforms, uiJoint, t, q, s);
  }
}

void plRigLogicComponent::ReadDriverJoints(const plArrayPtr<ozz::math::SoaTransform> localTransforms)
{
  const plRigLogicRig& rig = m_pInstance->GetRig();
  const plArrayPtr<const float> neutral = rig.GetNeutralJointValues();
  const plUInt32 uiJointCount = localTransforms.GetCount() * 4;

  for (const plRigLogicRig::DriverJoint& driver : rig.GetDriverJoints())
  {
    if (driver.m_uiDnaJoint == 0xFFFF)
      continue;

    const plUInt16 uiJoint = m_DnaToSkeleton[driver.m_uiDnaJoint];
    if (uiJoint == plInvalidJointIndex || uiJoint >= uiJointCount)
      continue;

    float l[4];
    GetSoaRotation(localTransforms, uiJoint, l);

    // the control is the rotation relative to the neutral pose: inverse(neutral) * local
    const float* n = &neutral[driver.m_uiDnaJoint * plRigLogicRig::s_uiAttributesPerJoint + 3];
    const float ax = -n[0], ay = -n[1], az = -n[2], aw = n[3];
    const float d[4] = {
      aw * l[0] + ax * l[3] + ay * l[2] - az * l[1],
      aw * l[1] - ax * l[2] + ay * l[3] + az * l[0],
      aw * l[2] + ax * l[1] - ay * l[0] + az * l[3],
      aw * l[3] - ax * l[0] - ay * l[1] - az * l[2],
    };

    for (plUInt32 c = 0; c < 4; ++c)
    {
      if (driver.m_iControl[c] >= 0)
        m_pInstance->SetRawControl(static_cast<plUInt16>(driver.m_iControl[c]), d[c]);
    }
  }
}

void plRigLogicComponent::Evaluate()
{
  m_bEvaluated = false;
  m_bJointsApplied = false;

  if (!EnsureInstance())
    return;

  m_pInstance->SetLod(ResolveLod());
}

void plRigLogicComponent::EvaluateWithPose(plArrayPtr<ozz::math::SoaTransform> localTransforms)
{
  PL_PROFILE_SCOPE("RigLogic Calculate");

  // controls first: driver joints overwrite the raw controls they own
  ApplyControls();
  ReadDriverJoints(localTransforms);
  m_pInstance->Evaluate();
  m_bEvaluated = true;
}

void plRigLogicComponent::OnAnimationPosePreparing(plMsgAnimationPosePreparing& ref_msg)
{
  if (m_pInstance == nullptr || !m_bApplyJoints || ref_msg.m_pSkeleton == nullptr)
    return;

  BuildJointMapping(*ref_msg.m_pSkeleton);
  EvaluateWithPose(ref_msg.m_LocalTransforms);
  WriteDrivenJoints(ref_msg.m_LocalTransforms, false);
  m_bJointsApplied = true;
}

void plRigLogicComponent::OnAnimationPoseUpdated(plMsgAnimationPoseUpdated& ref_msg)
{
  if (ref_msg.m_pSkeleton == nullptr)
    return;

  m_LastModelPose = ref_msg.m_ModelTransforms;
  m_pLastPoseSkeleton = ref_msg.m_pSkeleton;
  if (ref_msg.m_pRootTransform != nullptr)
    m_LastRootTransform = *ref_msg.m_pRootTransform;
}

void plRigLogicComponent::Apply()
{
  if (m_pInstance == nullptr)
    return;

  // without a pose generator on the object, a face builds and sends its pose itself; a body rig has nothing to
  // correct without one
  if (!m_bJointsApplied && !m_bIsBodyRig)
    SendOwnPose();

  if (!m_bEvaluated)
    return;

  if (m_bApplyBlendShapes)
    ApplyBlendShapes();

  if (m_bApplyAnimatedMaps)
    ApplyAnimatedMaps();
}

void plRigLogicComponent::SendOwnPose()
{
  plSkeletonResourceHandle hSkeleton = m_hSkeleton;
  if (!hSkeleton.IsValid())
  {
    // the skeleton the object's animated meshes are skinned to
    plMsgQueryAnimationSkeleton query;
    GetOwner()->SendMessage(query);
    hSkeleton = query.m_hSkeleton;
  }

  if (!hSkeleton.IsValid())
    return;

  plResourceLock<plSkeletonResource> pSkeleton(hSkeleton, plResourceAcquireMode::BlockTillLoaded_NeverFail);
  if (pSkeleton.GetAcquireResult() != plResourceAcquireResult::Final)
    return;

  const plSkeleton& skeleton = pSkeleton->GetDescriptor().m_Skeleton;
  const ozz::animation::Skeleton& ozzSkeleton = skeleton.GetOzzSkeleton();
  const plUInt32 uiNumJoints = skeleton.GetJointCount();
  if (uiNumJoints == 0)
    return;

  BuildJointMapping(skeleton);

  PL_PROFILE_SCOPE("RigLogic Pose");

  const auto restPose = ozzSkeleton.joint_rest_poses();
  plHybridArray<ozz::math::SoaTransform, 256, plAlignedAllocatorWrapper> local;
  local.SetCountUninitialized(static_cast<plUInt32>(restPose.size()));
  for (plUInt32 i = 0; i < local.GetCount(); ++i)
    local[i] = restPose[i];

  // joints the face shares with the body follow the body's last pose
  const plRigLogicComponent* pBody = nullptr;
  {
    plGameObject* pBodyObject = nullptr;
    if (!m_hBody.IsInvalidated() && GetWorld()->TryGetObject(m_hBody, pBodyObject))
      pBodyObject->TryGetComponentOfBaseType(pBody);
  }

  const bool bFollowBody = pBody != nullptr && pBody != this && pBody->GetLastPoseSkeleton() != nullptr && !pBody->GetLastModelPose().IsEmpty();
  if (bFollowBody)
  {
    const plSkeleton& bodySkeleton = *pBody->GetLastPoseSkeleton();
    const plArrayPtr<const plMat4> bodyPose = pBody->GetLastModelPose();

    if (m_SharedWithBody.GetCount() != uiNumJoints)
      m_SharedWithBody.SetCount(uiNumJoints, false);

    for (plUInt16 j = 0; j < uiNumJoints; ++j)
    {
      const plUInt16 uiBodyJoint = bodySkeleton.FindJointByName(skeleton.GetJointByIndex(j).GetName());
      m_SharedWithBody[j] = uiBodyJoint != plInvalidJointIndex && uiBodyJoint < bodyPose.GetCount();
      if (!m_SharedWithBody[j])
        continue;

      const plUInt16 uiParent = skeleton.GetJointByIndex(j).GetParentIndex();
      plMat4 mLocal = bodyPose[uiBodyJoint];

      if (uiParent != plInvalidJointIndex)
      {
        const plUInt16 uiBodyParent = bodySkeleton.FindJointByName(skeleton.GetJointByIndex(uiParent).GetName());
        if (uiBodyParent == plInvalidJointIndex || uiBodyParent >= bodyPose.GetCount())
        {
          m_SharedWithBody[j] = false;
          continue;
        }

        mLocal = bodyPose[uiBodyParent].GetInverse() * bodyPose[uiBodyJoint];
      }

      SetSoaFromMatrix(local.GetArrayPtr(), j, mLocal);
    }
  }

  EvaluateWithPose(local.GetArrayPtr());

  if (!m_bApplyJoints)
    return;

  WriteDrivenJoints(local.GetArrayPtr(), bFollowBody);

  plHybridArray<plMat4, 256, plAlignedAllocatorWrapper> model;
  model.SetCountUninitialized(uiNumJoints);
  {
    ozz::animation::LocalToModelJob job;
    job.input = ozz::span<const ozz::math::SoaTransform>(local.GetData(), local.GetCount());
    job.output = ozz::span<ozz::math::Float4x4>(reinterpret_cast<ozz::math::Float4x4*>(model.GetData()), model.GetCount());
    job.skeleton = &ozzSkeleton;
    if (!job.Run())
      return;
  }

  plMsgAnimationPoseUpdated msg;
  msg.m_pRootTransform = &pSkeleton->GetDescriptor().m_RootTransform;
  msg.m_pSkeleton = &skeleton;
  msg.m_ModelTransforms = model.GetArrayPtr();
  GetOwner()->SendMessageRecursive(msg);
}

void plRigLogicComponent::ApplyBlendShapes()
{
}

void plRigLogicComponent::ApplyAnimatedMaps()
{
}
