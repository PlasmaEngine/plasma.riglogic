#pragma once

#include <Core/Messages/CommonMessages.h>
#include <Core/World/ComponentManager.h>
#include <Foundation/Containers/ArrayMap.h>
#include <Foundation/Types/RangeView.h>
#include <RendererCore/AnimationSystem/Declarations.h>
#include <RendererCore/AnimationSystem/SkeletonResource.h>
#include <RigLogicPlugin/Rig/RigLogicResource.h>

struct plMsgAnimationPosePreparing;
struct plMsgAnimationPoseUpdated;
class plRigLogicComponent;

class PL_RIGLOGICPLUGIN_DLL plRigLogicComponentManager : public plComponentManager<plRigLogicComponent, plBlockStorageType::FreeList>
{
public:
  plRigLogicComponentManager(plWorld* pWorld);

  virtual void Initialize() override;

private:
  void Evaluate(const plWorldModule::UpdateContext& context);
  void Apply(const plWorldModule::UpdateContext& context);
};

/// \brief Which controls a component's Controls map and SetControl address.
struct PL_RIGLOGICPLUGIN_DLL plRigLogicControlSet
{
  using StorageType = plUInt8;

  enum Enum
  {
    Raw, ///< The rig's raw controls, e.g. CTRL_expressions.jawOpen (0..1). What animation curves usually drive.
    Gui, ///< The rig's GUI controls, e.g. CTRL_L_mouth_corner.ty, mapped onto the raw controls by the rig's own curves.

    Default = Raw
  };
};

PL_DECLARE_REFLECTABLE_TYPE(PL_RIGLOGICPLUGIN_DLL, plRigLogicControlSet);

/// \brief Evaluates a MetaHuman RigLogic rig for one character and applies it to the character's skeleton.
///
/// Put it on the object whose animated meshes use the rig's skeleton (the face, or the body).
///
/// Face rigs: the evaluated joints are written into the pose. When something on the object generates a pose (an
/// animation controller, a simple animation), they are written while it generates it, so they propagate to child
/// joints like any other animation. Otherwise this component sends the pose itself: the skeleton's rest pose, then
/// the joints the face shares with the Body (neck, head, spine), then the rig's joints.
///
/// Body rigs (rigs whose raw controls are joint rotations, "<joint>.qx" ...): the rig reads the joints' rotations from
/// the pose being generated and writes its corrective joints back into it. This needs a pose generator on the object.
///
/// Blend shape weights go to every animated mesh on the object whose mesh has morph targets with the rig's channel
/// names; animated-map (wrinkle) weights go to the materials of those meshes, as parameters named after the maps.
///
/// Each component owns its own rig instance, so characters sharing a rig asset never affect each other.
class PL_RIGLOGICPLUGIN_DLL plRigLogicComponent : public plComponent
{
  PL_DECLARE_COMPONENT_TYPE(plRigLogicComponent, plComponent, plRigLogicComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

protected:
  virtual void OnActivated() override;
  virtual void OnDeactivated() override;

  //////////////////////////////////////////////////////////////////////////
  // plRigLogicComponent

public:
  plRigLogicComponent();
  ~plRigLogicComponent();

  void SetRig(const plRigLogicResourceHandle& hRig);         // [ property ]
  const plRigLogicResourceHandle& GetRig() const { return m_hRig; } // [ property ]

  void SetSkeleton(const plSkeletonResourceHandle& hSkeleton);         // [ property ]
  const plSkeletonResourceHandle& GetSkeleton() const { return m_hSkeleton; } // [ property ]

  void SetBodyReference(const char* szReference); // [ property ]

  plEnum<plRigLogicControlSet> m_ControlSet;   // [ property ]
  plInt8 m_iLod = -1;                          // [ property ] -1 = the LOD the object's LOD mesh draws
  bool m_bApplyJoints = true;                  // [ property ]
  bool m_bApplyBlendShapes = true;             // [ property ]
  bool m_bApplyAnimatedMaps = true;            // [ property ]

  /// \brief Sets a control of the active control set by name. Unknown names are ignored. Values persist until changed.
  void SetControl(const char* szName, float fValue); // [ scriptable ]
  float GetControl(const char* szName) const;        // [ scriptable ]

  /// \brief Sets every control back to 0.
  void ResetControls(); // [ scriptable ]

  void OnMsgSetFloatParameter(plMsgSetFloatParameter& ref_msg); // [ msg handler ]

  /// The rig instance, valid while the component is active and its rig loaded.
  const plRigLogicInstance* GetInstance() const { return m_pInstance.Borrow(); }

  /// The last pose the object's meshes received, in model space of the skeleton, and its skeleton. Empty before the
  /// first pose. A face uses these from its Body to follow the joints both rigs share.
  plArrayPtr<const plMat4> GetLastModelPose() const { return m_LastModelPose; }
  const plSkeleton* GetLastPoseSkeleton() const { return m_pLastPoseSkeleton; }

  plUInt32 Controls_GetCount() const;                       // [ property ]
  const plRangeView<const char*, plUInt32> GetControlNames() const; // [ property ]
  void SetControlValue(const char* szKey, const plVariant& value);  // [ property ]
  bool GetControlValue(const char* szKey, plVariant& out_value) const; // [ property ]
  void RemoveControlValue(const char* szKey);                       // [ property ]

private:
  const char* DummyGetter() const { return nullptr; }

  void OnAnimationPosePreparing(plMsgAnimationPosePreparing& ref_msg); // [ msg handler ]
  void OnAnimationPoseUpdated(plMsgAnimationPoseUpdated& ref_msg);     // [ msg handler ]

  friend class plRigLogicComponentManager;
  void Evaluate();
  void EvaluateWithPose(plArrayPtr<ozz::math::SoaTransform> localTransforms);
  void Apply();

  bool EnsureInstance();
  void BuildJointMapping(const plSkeleton& skeleton);
  plUInt16 ResolveLod() const;
  void ApplyControls();
  void WriteDrivenJoints(plArrayPtr<ozz::math::SoaTransform> localTransforms, bool bSkipBodyJoints) const;
  void ReadDriverJoints(const plArrayPtr<ozz::math::SoaTransform> localTransforms);
  void SendOwnPose();
  void ApplyBlendShapes();
  void ApplyAnimatedMaps();

  plRigLogicResourceHandle m_hRig;
  plSkeletonResourceHandle m_hSkeleton;
  plGameObjectHandle m_hBody;

  plArrayMap<plHashedString, float> m_Controls; ///< by name, for the active control set

  plUniquePtr<plRigLogicInstance> m_pInstance;
  plUInt32 m_uiRigResourceChangeCounter = 0;
  bool m_bReportedProblem = false;

  // DNA joint -> skeleton joint, built for one skeleton
  const plSkeleton* m_pMappedSkeleton = nullptr;
  plDynamicArray<plUInt16> m_DnaToSkeleton;
  plDynamicArray<bool> m_SharedWithBody; ///< per skeleton joint: taken from the Body's pose when there is one
  bool m_bIsBodyRig = false;

  bool m_bEvaluated = false;     ///< the rig was evaluated this frame
  bool m_bJointsApplied = false; ///< a pose generator on the object received this frame's joints

  plDynamicArray<plMat4> m_LastModelPose;
  const plSkeleton* m_pLastPoseSkeleton = nullptr;
  plTransform m_LastRootTransform = plTransform::MakeIdentity();
};
