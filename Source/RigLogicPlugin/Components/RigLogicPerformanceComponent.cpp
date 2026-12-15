#include <RigLogicPlugin/RigLogicPCH.h>

#include <Core/World/World.h>
#include <Core/WorldSerializer/WorldReader.h>
#include <Core/WorldSerializer/WorldWriter.h>
#include <GameEngine/Animation/Facial/FacialAnimationComponent.h>
#include <RigLogicPlugin/Components/RigLogicComponent.h>
#include <RigLogicPlugin/Components/RigLogicPerformanceComponent.h>

// clang-format off
PL_BEGIN_STATIC_REFLECTED_ENUM(plRigLogicPerformanceMode, 1)
  PL_ENUM_CONSTANTS(plRigLogicPerformanceMode::Performance, plRigLogicPerformanceMode::Neutral, plRigLogicPerformanceMode::JawOpen, plRigLogicPerformanceMode::Blink,
    plRigLogicPerformanceMode::Smile, plRigLogicPerformanceMode::BrowsUp, plRigLogicPerformanceMode::LookLeft, plRigLogicPerformanceMode::Funnel, plRigLogicPerformanceMode::Sneer)
PL_END_STATIC_REFLECTED_ENUM;

PL_BEGIN_COMPONENT_TYPE(plRigLogicPerformanceComponent, 1, plComponentMode::Static)
{
  PL_BEGIN_PROPERTIES
  {
    PL_ENUM_MEMBER_PROPERTY("Mode", plRigLogicPerformanceMode, m_Mode),
    PL_MEMBER_PROPERTY("Blink", m_bBlink)->AddAttributes(new plDefaultValueAttribute(true)),
    PL_MEMBER_PROPERTY("BlinkInterval", m_BlinkInterval)->AddAttributes(new plDefaultValueAttribute(plTime::MakeFromSeconds(3.5)), new plClampValueAttribute(plTime::MakeFromSeconds(0.5), plTime::MakeFromSeconds(20.0))),
    PL_MEMBER_PROPERTY("Talk", m_fTalk)->AddAttributes(new plDefaultValueAttribute(0.6f), new plClampValueAttribute(0.0f, 1.0f)),
    PL_MEMBER_PROPERTY("Smile", m_fSmile)->AddAttributes(new plDefaultValueAttribute(0.7f), new plClampValueAttribute(0.0f, 1.0f)),
    PL_MEMBER_PROPERTY("SmilePeriod", m_SmilePeriod)->AddAttributes(new plDefaultValueAttribute(plTime::MakeFromSeconds(7.0)), new plClampValueAttribute(plTime::MakeFromSeconds(1.0), plTime::MakeFromSeconds(60.0))),
    PL_MEMBER_PROPERTY("Brows", m_fBrows)->AddAttributes(new plDefaultValueAttribute(0.5f), new plClampValueAttribute(0.0f, 1.0f)),
    PL_MEMBER_PROPERTY("EyeMotion", m_fEyeMotion)->AddAttributes(new plDefaultValueAttribute(0.3f), new plClampValueAttribute(0.0f, 1.0f)),
    PL_MEMBER_PROPERTY("Seed", m_uiSeed)->AddAttributes(new plDefaultValueAttribute(1)),
    PL_MEMBER_PROPERTY("FixedTimeStep", m_fFixedTimeStep)->AddAttributes(new plDefaultValueAttribute(0.0f), new plClampValueAttribute(0.0f, 1.0f), new plSuffixAttribute(" s")),
  }
  PL_END_PROPERTIES;
  PL_BEGIN_ATTRIBUTES
  {
    new plCategoryAttribute("Animation"),
  }
  PL_END_ATTRIBUTES;
}
PL_END_COMPONENT_TYPE;
// clang-format on

plRigLogicPerformanceComponent::plRigLogicPerformanceComponent() = default;
plRigLogicPerformanceComponent::~plRigLogicPerformanceComponent() = default;

void plRigLogicPerformanceComponent::SerializeComponent(plWorldWriter& inout_stream) const
{
  SUPER::SerializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();
  s << m_Mode;
  s << m_bBlink;
  s << m_BlinkInterval;
  s << m_fTalk;
  s << m_fSmile;
  s << m_SmilePeriod;
  s << m_fBrows;
  s << m_fEyeMotion;
  s << m_uiSeed;
  s << m_fFixedTimeStep;
}

void plRigLogicPerformanceComponent::DeserializeComponent(plWorldReader& inout_stream)
{
  SUPER::DeserializeComponent(inout_stream);
  auto& s = inout_stream.GetStream();
  s >> m_Mode;
  s >> m_bBlink;
  s >> m_BlinkInterval;
  s >> m_fTalk;
  s >> m_fSmile;
  s >> m_SmilePeriod;
  s >> m_fBrows;
  s >> m_fEyeMotion;
  s >> m_uiSeed;
  s >> m_fFixedTimeStep;
}

void plRigLogicPerformanceComponent::OnSimulationStarted()
{
  SUPER::OnSimulationStarted();

  // a face (on this object or above it) sets the same controls every frame, so one of the two would be invisible
  for (const plGameObject* pObject = GetOwner(); pObject != nullptr; pObject = pObject->GetParent())
  {
    const plFacialAnimationComponent* pFace = nullptr;
    if (pObject->TryGetComponentOfBaseType(pFace) && pFace->IsActive())
    {
      plLog::Warning("The RigLogic Performance component on '{}' and the Facial Animation component on '{}' both drive the face's controls. Remove the Performance component (it is a preview) to see the face.", GetOwner()->GetName(), pObject->GetName());
      break;
    }
  }

  m_Random.Initialize(m_uiSeed);
  m_fTime = 0.0;
  m_fNextBlink = 0.8 + m_Random.DoubleMinMax(0.0, m_BlinkInterval.GetSeconds());
  m_fBlinkStart = -1.0;
  m_fNextSaccade = 0.5;
  m_vEyeFrom.SetZero();
  m_vEyeTo.SetZero();
}

void plRigLogicPerformanceComponent::HoldPose(plRigLogicComponent& ref_rig) const
{
  ref_rig.ResetControls();

  auto Set = [&](std::initializer_list<const char*> controls, float fValue)
  {
    for (const char* sz : controls)
      ref_rig.SetControl(sz, fValue);
  };

  switch (m_Mode)
  {
    case plRigLogicPerformanceMode::JawOpen:
      Set({"CTRL_expressions.jawOpen"}, 1.0f);
      break;
    case plRigLogicPerformanceMode::Blink:
      Set({"CTRL_expressions.eyeBlinkL", "CTRL_expressions.eyeBlinkR"}, 1.0f);
      break;
    case plRigLogicPerformanceMode::Smile:
      // an open smile: the lips part over the teeth
      Set({"CTRL_expressions.mouthCornerPullL", "CTRL_expressions.mouthCornerPullR"}, 1.0f);
      Set({"CTRL_expressions.eyeCheekRaiseL", "CTRL_expressions.eyeCheekRaiseR"}, 0.6f);
      Set({"CTRL_expressions.eyeSquintInnerL", "CTRL_expressions.eyeSquintInnerR"}, 0.3f);
      Set({"CTRL_expressions.mouthUpperLipRaiseL", "CTRL_expressions.mouthUpperLipRaiseR"}, 0.45f);
      Set({"CTRL_expressions.mouthLowerLipDepressL", "CTRL_expressions.mouthLowerLipDepressR"}, 0.35f);
      Set({"CTRL_expressions.jawOpen"}, 0.12f);
      break;
    case plRigLogicPerformanceMode::BrowsUp:
      Set({"CTRL_expressions.browRaiseInL", "CTRL_expressions.browRaiseInR", "CTRL_expressions.browRaiseOuterL", "CTRL_expressions.browRaiseOuterR"}, 1.0f);
      break;
    case plRigLogicPerformanceMode::LookLeft:
      Set({"CTRL_expressions.eyeLookLeftL", "CTRL_expressions.eyeLookLeftR"}, 1.0f);
      break;
    case plRigLogicPerformanceMode::Funnel:
      Set({"CTRL_expressions.mouthFunnelUL", "CTRL_expressions.mouthFunnelUR", "CTRL_expressions.mouthFunnelDL", "CTRL_expressions.mouthFunnelDR"}, 0.8f);
      break;
    case plRigLogicPerformanceMode::Sneer:
      Set({"CTRL_expressions.noseWrinkleL"}, 1.0f);
      Set({"CTRL_expressions.noseWrinkleUpperL"}, 0.7f);
      Set({"CTRL_expressions.jawOpen"}, 0.3f);
      break;
    default:
      break;
  }
}

float plRigLogicPerformanceComponent::Talk(double t) const
{
  // a syllable rhythm of about 4 per second with phrase pauses
  const double phrase = plMath::Sin(plAngle::MakeFromRadian(static_cast<float>(t * 0.9)));
  const double syllable = 0.5 + 0.5 * plMath::Sin(plAngle::MakeFromRadian(static_cast<float>(t * 25.0)));
  const double accent = 0.5 + 0.5 * plMath::Sin(plAngle::MakeFromRadian(static_cast<float>(t * 9.3 + 1.3)));
  return static_cast<float>(plMath::Max(0.0, phrase) * syllable * (0.6 + 0.4 * accent));
}

void plRigLogicPerformanceComponent::Update()
{
  if (!GetWorld()->GetWorldSimulationEnabled())
    return;

  plRigLogicComponent* pRig = nullptr;
  if (!GetOwner()->TryGetComponentOfBaseType(pRig))
    return;

  if (m_Mode != plRigLogicPerformanceMode::Performance)
  {
    HoldPose(*pRig);
    return;
  }

  const double dt = m_fFixedTimeStep > 0.0f ? m_fFixedTimeStep : GetWorld()->GetClock().GetTimeDiff().GetSeconds();
  m_fTime += dt;
  const double t = m_fTime;

  // blinks: a fast close and a slower open, about 0.25 s
  float fBlink = 0.0f;
  if (m_bBlink)
  {
    if (m_fBlinkStart < 0.0 && t >= m_fNextBlink)
      m_fBlinkStart = t;

    if (m_fBlinkStart >= 0.0)
    {
      const double u = (t - m_fBlinkStart) / 0.25;
      if (u >= 1.0)
      {
        m_fBlinkStart = -1.0;
        m_fNextBlink = t + m_BlinkInterval.GetSeconds() * m_Random.DoubleMinMax(0.6, 1.4);
      }
      else
      {
        fBlink = static_cast<float>(u < 0.35 ? u / 0.35 : 1.0 - (u - 0.35) / 0.65);
      }
    }
  }
  pRig->SetControl("CTRL_expressions.eyeBlinkL", fBlink);
  pRig->SetControl("CTRL_expressions.eyeBlinkR", fBlink);

  const float fTalk = Talk(t) * m_fTalk;
  pRig->SetControl("CTRL_expressions.jawOpen", 0.45f * fTalk);
  const float fRound = 0.5f + 0.5f * plMath::Sin(plAngle::MakeFromRadian(static_cast<float>(t * 6.1)));
  pRig->SetControl("CTRL_expressions.mouthFunnelUL", 0.35f * fTalk * fRound);
  pRig->SetControl("CTRL_expressions.mouthFunnelUR", 0.35f * fTalk * fRound);
  pRig->SetControl("CTRL_expressions.mouthFunnelDL", 0.35f * fTalk * fRound);
  pRig->SetControl("CTRL_expressions.mouthFunnelDR", 0.35f * fTalk * fRound);
  // open vowels part the lips over the teeth
  pRig->SetControl("CTRL_expressions.mouthUpperLipRaiseL", 0.3f * fTalk * (1.0f - fRound));
  pRig->SetControl("CTRL_expressions.mouthUpperLipRaiseR", 0.3f * fTalk * (1.0f - fRound));
  pRig->SetControl("CTRL_expressions.mouthLowerLipDepressL", 0.3f * fTalk * (1.0f - fRound));
  pRig->SetControl("CTRL_expressions.mouthLowerLipDepressR", 0.3f * fTalk * (1.0f - fRound));

  const float fSmile = m_fSmile * static_cast<float>(plMath::Pow(0.5 + 0.5 * plMath::Sin(plAngle::MakeFromRadian(static_cast<float>(t * 2.0 * plMath::Pi<double>() / m_SmilePeriod.GetSeconds() - 1.2))), 2.0));
  pRig->SetControl("CTRL_expressions.mouthCornerPullL", fSmile);
  pRig->SetControl("CTRL_expressions.mouthCornerPullR", fSmile);
  pRig->SetControl("CTRL_expressions.eyeCheekRaiseL", 0.6f * fSmile);
  pRig->SetControl("CTRL_expressions.eyeCheekRaiseR", 0.6f * fSmile);
  pRig->SetControl("CTRL_expressions.eyeSquintInnerL", 0.3f * fSmile);
  pRig->SetControl("CTRL_expressions.eyeSquintInnerR", 0.3f * fSmile);

  const float fBrows = m_fBrows * plMath::Max(0.0f, plMath::Sin(plAngle::MakeFromRadian(static_cast<float>(t * 0.7 + 2.0))));
  pRig->SetControl("CTRL_expressions.browRaiseInL", fBrows);
  pRig->SetControl("CTRL_expressions.browRaiseInR", fBrows);
  pRig->SetControl("CTRL_expressions.browRaiseOuterL", 0.7f * fBrows);
  pRig->SetControl("CTRL_expressions.browRaiseOuterR", 0.7f * fBrows);

  // saccades: a quick jump to a new gaze point every second or two
  if (t >= m_fNextSaccade)
  {
    m_vEyeFrom = m_vEyeTo;
    m_vEyeTo.Set(static_cast<float>(m_Random.DoubleMinMax(-1.0, 1.0)), static_cast<float>(m_Random.DoubleMinMax(-0.6, 0.6)));
    m_vEyeTo *= m_fEyeMotion;
    m_fSaccadeStart = t;
    m_fNextSaccade = t + m_Random.DoubleMinMax(0.8, 2.2);
  }
  const float fS = static_cast<float>(plMath::Min(1.0, (t - m_fSaccadeStart) / 0.06));
  const plVec2 vEye = plMath::Lerp(m_vEyeFrom, m_vEyeTo, fS);
  pRig->SetControl("CTRL_expressions.eyeLookLeftL", plMath::Max(0.0f, vEye.x));
  pRig->SetControl("CTRL_expressions.eyeLookLeftR", plMath::Max(0.0f, vEye.x));
  pRig->SetControl("CTRL_expressions.eyeLookRightL", plMath::Max(0.0f, -vEye.x));
  pRig->SetControl("CTRL_expressions.eyeLookRightR", plMath::Max(0.0f, -vEye.x));
  pRig->SetControl("CTRL_expressions.eyeLookUpL", plMath::Max(0.0f, vEye.y));
  pRig->SetControl("CTRL_expressions.eyeLookUpR", plMath::Max(0.0f, vEye.y));
  pRig->SetControl("CTRL_expressions.eyeLookDownL", plMath::Max(0.0f, -vEye.y));
  pRig->SetControl("CTRL_expressions.eyeLookDownR", plMath::Max(0.0f, -vEye.y));
}
