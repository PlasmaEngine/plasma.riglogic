#pragma once

#include <Core/World/ComponentManager.h>
#include <Foundation/Math/Random.h>
#include <RigLogicPlugin/RigLogicDLL.h>

using plRigLogicPerformanceComponentManager = plComponentManagerSimple<class plRigLogicPerformanceComponent, plComponentUpdateType::Always>;

/// \brief What a plRigLogicPerformanceComponent plays: the procedural performance, or one held expression.
struct PL_RIGLOGICPLUGIN_DLL plRigLogicPerformanceMode
{
  using StorageType = plUInt8;

  enum Enum
  {
    Performance,
    Neutral,
    JawOpen,
    Blink,
    Smile,
    BrowsUp,
    LookLeft,
    Funnel,
    Sneer,

    Default = Performance
  };
};

PL_DECLARE_REFLECTABLE_TYPE(PL_RIGLOGICPLUGIN_DLL, plRigLogicPerformanceMode);

/// \brief Plays a procedural facial performance into the RigLogic component on the same object: blinks, speech-like jaw
/// and lip motion, a smile that comes and goes, brow raises and small eye saccades.
///
/// Drives MetaHuman raw expression controls (CTRL_expressions.*) by name. Deterministic for a given seed, so captures of
/// the same frame match. Meant for previewing a character and checking the rig and its materials in motion; real
/// performances come from animation curves or scripts through plRigLogicComponent::SetControl.
class PL_RIGLOGICPLUGIN_DLL plRigLogicPerformanceComponent : public plComponent
{
  PL_DECLARE_COMPONENT_TYPE(plRigLogicPerformanceComponent, plComponent, plRigLogicPerformanceComponentManager);

  //////////////////////////////////////////////////////////////////////////
  // plComponent

public:
  virtual void SerializeComponent(plWorldWriter& inout_stream) const override;
  virtual void DeserializeComponent(plWorldReader& inout_stream) override;

protected:
  virtual void OnSimulationStarted() override;

  //////////////////////////////////////////////////////////////////////////
  // plRigLogicPerformanceComponent

public:
  plRigLogicPerformanceComponent();
  ~plRigLogicPerformanceComponent();

  plEnum<plRigLogicPerformanceMode> m_Mode;                // [ property ]
  bool m_bBlink = true;                                    // [ property ]
  plTime m_BlinkInterval = plTime::MakeFromSeconds(3.5);  // [ property ] average time between blinks
  float m_fTalk = 0.6f;                                    // [ property ] amount of speech-like jaw and lip motion
  float m_fSmile = 0.7f;                                   // [ property ] peak of the smile that comes and goes
  plTime m_SmilePeriod = plTime::MakeFromSeconds(7.0);    // [ property ]
  float m_fBrows = 0.5f;                                   // [ property ]
  float m_fEyeMotion = 0.3f;                               // [ property ] size of the eye saccades
  plUInt32 m_uiSeed = 1;                                   // [ property ]

  /// \brief Fixed time step in seconds for deterministic playback (e.g. 1/30 for captures), 0 = the world clock.
  float m_fFixedTimeStep = 0.0f; // [ property ]

  void Update();

private:
  float Talk(double t) const;
  void HoldPose(class plRigLogicComponent& ref_rig) const;

  double m_fTime = 0.0;
  double m_fNextBlink = 1.0;
  double m_fBlinkStart = -1.0;
  double m_fNextSaccade = 0.5;
  plVec2 m_vEyeFrom = plVec2::MakeZero();
  plVec2 m_vEyeTo = plVec2::MakeZero();
  double m_fSaccadeStart = 0.0;
  plRandom m_Random;
};
