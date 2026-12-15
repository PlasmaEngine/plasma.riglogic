#pragma once

#include <Core/Messages/CommonMessages.h>
#include <Core/World/ComponentManager.h>
#include <Foundation/Containers/ArrayMap.h>
#include <Foundation/Types/RangeView.h>
#include <RendererCore/AnimationSystem/Declarations.h>
#include <RendererCore/AnimationSystem/SkeletonResource.h>
#include <RendererCore/Material/MaterialResource.h>
#include <RigLogicPlugin/Rig/RigLogicResource.h>

struct plMsgAnimationPosePreparing;
struct plMsgAnimationPoseUpdated;
class plRigLogicComponent;

class PL_RIGLOGICPLUGIN_DLL plRigLogicComponentManager : public plComponentManager<plRigLogicComponent>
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
/// Blend shape weights go to the animated meshes on the object and its children (plMsgSetMorphWeights), which apply the
/// channels their meshes have. Animated-map (wrinkle) weights go to the materials of those meshes: each material that
/// has float parameters named after the rig's animated maps, with '.' written as '_' (head_cm1_color.head_wm1_jawOpen
/// is the parameter head_cm1_color_head_wm1_jawOpen), gets a copy private to this character, whose parameters follow
/// the rig, while the world simulates (the copies are never part of a saved or exported scene). Materials without such
/// parameters are left alone.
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

  /// \brief Animation curves (e.g. from a clip played on the object) set the controls of the active control set that
  /// they are named after, all in one go. Curves the rig has no control for are ignored.
  void OnMsgSetAnimationCurves(plMsgSetAnimationCurves& ref_msg); // [ msg handler ]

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
  plResult BindAnimatedMapMaterials();
  void RestoreMaterials();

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
  const plSkeleton* m_pBodyMappedSkeleton = nullptr;
  const plSkeleton* m_pBodyMappedBodySkeleton = nullptr;
  plDynamicArray<plUInt16> m_BodyJoint;       ///< per skeleton joint: the Body skeleton's joint of that name
  plDynamicArray<plUInt16> m_BodyParentJoint; ///< per skeleton joint: the Body skeleton's joint named like its parent
  bool m_bIsBodyRig = false;

  bool m_bEvaluated = false;     ///< the rig was evaluated this frame
  bool m_bJointsApplied = false; ///< a pose generator on the object received this frame's joints

  plDynamicArray<plMat4> m_LastModelPose;
  const plSkeleton* m_pLastPoseSkeleton = nullptr;
  plTransform m_LastRootTransform = plTransform::MakeIdentity();

  plDynamicArray<float> m_LastBlendShapeWeights; ///< what the meshes were last sent

  /// A material slot of a mesh on the object, given a copy that this character's animated maps drive.
  struct MapMaterial
  {
    plComponentHandle m_hMesh;
    plUInt32 m_uiSlot = 0;
    bool m_bWasOverride = false;           ///< the component set the slot's material (otherwise the mesh's own)
    plMaterialResourceHandle m_hOriginal;
    plMaterialResourceHandle m_hInstance;
    plDynamicArray<plUInt16> m_Maps;       ///< animated maps the material has parameters for
  };
  plDynamicArray<plHashedString> m_AnimatedMapParameters; ///< per animated map: its material parameter name
  plDynamicArray<MapMaterial> m_MapMaterials;
  bool m_bMapMaterialsBound = false;
  plDynamicArray<float> m_LastAnimatedMapValues; ///< what the materials were last given
};
