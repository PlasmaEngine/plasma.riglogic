#pragma once

// MetaHuman animated maps on the Human skin (HUMAN_SKIN_EXTENSION, see Shaders/Materials/Human/HumanSkin.h).
//
// A MetaHuman face rig has 82 animated maps: for 41 regions of the face, a weight for a wrinkle normal map (head_wmN_normal)
// and one for a colour map (head_cmN_color), in three sets (N = 1, 2, 3). plRigLogicComponent sets each map's output as
// the material parameter named after the map, with '.' written as '_'. The regions are Epic's region masks, four to a
// texture: within a set, the regions sorted by name fill msk_01 R G B A, msk_02 R G B A and so on. The lip regions
// (wm13) have their own mask and count for sets 1 and 3. The layout was checked against where each region's control
// moves the face (RigLogicTest --map-regions): every channel sits where its control acts, left regions at u > 0.5.
//
// A set's weight at a point is the sum of its regions' weights times their masks. The wrinkle normal maps replace the
// skin's normal by that weight, the colour maps its base colour.

Texture2D AnimatedMask_wm1_01 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm1_01_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedMask_wm1_02 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm1_02_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedMask_wm1_03 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm1_03_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedMask_wm1_04 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm1_04_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedMask_wm2_01 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm2_01_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedMask_wm2_02 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm2_02_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedMask_wm2_03 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm2_03_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedMask_wm3_01 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm3_01_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedMask_wm3_02 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm3_02_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedMask_wm13_01 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedMask_wm13_01_AutoSampler BIND_GROUP(BG_MATERIAL);

Texture2D AnimatedNormal_wm1 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedNormal_wm1_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedNormal_wm2 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedNormal_wm2_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedNormal_wm3 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedNormal_wm3_AutoSampler BIND_GROUP(BG_MATERIAL);

Texture2D AnimatedColor_cm1 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedColor_cm1_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedColor_cm2 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedColor_cm2_AutoSampler BIND_GROUP(BG_MATERIAL);
Texture2D AnimatedColor_cm3 BIND_GROUP(BG_MATERIAL);
SamplerState AnimatedColor_cm3_AutoSampler BIND_GROUP(BG_MATERIAL);

#define MH_WEIGHT(name) GetMaterialData(name)

struct MetaHumanRegionMasks
{
  float4 wm1_01; // blink_L, blink_R, browsRaiseInner_L, browsRaiseInner_R
  float4 wm1_02; // browsRaiseOuter_L, browsRaiseOuter_R, chinRaise_L, chinRaise_R
  float4 wm1_03; // jawOpen, purse_DL, purse_DR, purse_UL
  float4 wm1_04; // purse_UR, squintInner_L, squintInner_R
  float4 wm2_01; // browsDown_L, browsDown_R, browsLateral_L, browsLateral_R
  float4 wm2_02; // mouthStretch_L, mouthStretch_R, neckStretch_L, neckStretch_R
  float4 wm2_03; // noseWrinkler_L, noseWrinkler_R
  float4 wm3_01; // cheekRaiseInner_L, cheekRaiseInner_R, cheekRaiseOuter_L, cheekRaiseOuter_R
  float4 wm3_02; // cheekRaiseUpper_L, cheekRaiseUpper_R, smile_L, smile_R
  float4 wm13_01; // lips_DL, lips_DR, lips_UL, lips_UR
};

MetaHumanRegionMasks SampleRegionMasks(float2 uv)
{
  MetaHumanRegionMasks m;
  m.wm1_01 = AnimatedMask_wm1_01.Sample(AnimatedMask_wm1_01_AutoSampler, uv);
  m.wm1_02 = AnimatedMask_wm1_02.Sample(AnimatedMask_wm1_02_AutoSampler, uv);
  m.wm1_03 = AnimatedMask_wm1_03.Sample(AnimatedMask_wm1_03_AutoSampler, uv);
  m.wm1_04 = AnimatedMask_wm1_04.Sample(AnimatedMask_wm1_04_AutoSampler, uv);
  m.wm2_01 = AnimatedMask_wm2_01.Sample(AnimatedMask_wm2_01_AutoSampler, uv);
  m.wm2_02 = AnimatedMask_wm2_02.Sample(AnimatedMask_wm2_02_AutoSampler, uv);
  m.wm2_03 = AnimatedMask_wm2_03.Sample(AnimatedMask_wm2_03_AutoSampler, uv);
  m.wm3_01 = AnimatedMask_wm3_01.Sample(AnimatedMask_wm3_01_AutoSampler, uv);
  m.wm3_02 = AnimatedMask_wm3_02.Sample(AnimatedMask_wm3_02_AutoSampler, uv);
  m.wm13_01 = AnimatedMask_wm13_01.Sample(AnimatedMask_wm13_01_AutoSampler, uv);
  return m;
}

// The weights of wrinkle normal maps wm1, wm2, wm3 at a point.
float3 AnimatedNormalWeights(MetaHumanRegionMasks m)
{
  float3 w;
  w.x = dot(m.wm1_01, float4(MH_WEIGHT(head_wm1_normal_head_wm1_blink_L), MH_WEIGHT(head_wm1_normal_head_wm1_blink_R), MH_WEIGHT(head_wm1_normal_head_wm1_browsRaiseInner_L), MH_WEIGHT(head_wm1_normal_head_wm1_browsRaiseInner_R)))
      + dot(m.wm1_02, float4(MH_WEIGHT(head_wm1_normal_head_wm1_browsRaiseOuter_L), MH_WEIGHT(head_wm1_normal_head_wm1_browsRaiseOuter_R), MH_WEIGHT(head_wm1_normal_head_wm1_chinRaise_L), MH_WEIGHT(head_wm1_normal_head_wm1_chinRaise_R)))
      + dot(m.wm1_03, float4(MH_WEIGHT(head_wm1_normal_head_wm1_jawOpen), MH_WEIGHT(head_wm1_normal_head_wm1_purse_DL), MH_WEIGHT(head_wm1_normal_head_wm1_purse_DR), MH_WEIGHT(head_wm1_normal_head_wm1_purse_UL)))
      + dot(m.wm1_04.xyz, float3(MH_WEIGHT(head_wm1_normal_head_wm1_purse_UR), MH_WEIGHT(head_wm1_normal_head_wm1_squintInner_L), MH_WEIGHT(head_wm1_normal_head_wm1_squintInner_R)))
      + dot(m.wm13_01, float4(MH_WEIGHT(head_wm1_normal_head_wm13_lips_DL), MH_WEIGHT(head_wm1_normal_head_wm13_lips_DR), MH_WEIGHT(head_wm1_normal_head_wm13_lips_UL), MH_WEIGHT(head_wm1_normal_head_wm13_lips_UR)));
  w.y = dot(m.wm2_01, float4(MH_WEIGHT(head_wm2_normal_head_wm2_browsDown_L), MH_WEIGHT(head_wm2_normal_head_wm2_browsDown_R), MH_WEIGHT(head_wm2_normal_head_wm2_browsLateral_L), MH_WEIGHT(head_wm2_normal_head_wm2_browsLateral_R)))
      + dot(m.wm2_02, float4(MH_WEIGHT(head_wm2_normal_head_wm2_mouthStretch_L), MH_WEIGHT(head_wm2_normal_head_wm2_mouthStretch_R), MH_WEIGHT(head_wm2_normal_head_wm2_neckStretch_L), MH_WEIGHT(head_wm2_normal_head_wm2_neckStretch_R)))
      + dot(m.wm2_03.xy, float2(MH_WEIGHT(head_wm2_normal_head_wm2_noseWrinkler_L), MH_WEIGHT(head_wm2_normal_head_wm2_noseWrinkler_R)));
  w.z = dot(m.wm3_01, float4(MH_WEIGHT(head_wm3_normal_head_wm3_cheekRaiseInner_L), MH_WEIGHT(head_wm3_normal_head_wm3_cheekRaiseInner_R), MH_WEIGHT(head_wm3_normal_head_wm3_cheekRaiseOuter_L), MH_WEIGHT(head_wm3_normal_head_wm3_cheekRaiseOuter_R)))
      + dot(m.wm3_02, float4(MH_WEIGHT(head_wm3_normal_head_wm3_cheekRaiseUpper_L), MH_WEIGHT(head_wm3_normal_head_wm3_cheekRaiseUpper_R), MH_WEIGHT(head_wm3_normal_head_wm3_smile_L), MH_WEIGHT(head_wm3_normal_head_wm3_smile_R)))
      + dot(m.wm13_01, float4(MH_WEIGHT(head_wm3_normal_head_wm13_lips_DL), MH_WEIGHT(head_wm3_normal_head_wm13_lips_DR), MH_WEIGHT(head_wm3_normal_head_wm13_lips_UL), MH_WEIGHT(head_wm3_normal_head_wm13_lips_UR)));
  return saturate(w);
}

// The weights of colour maps cm1, cm2, cm3 at a point.
float3 AnimatedColorWeights(MetaHumanRegionMasks m)
{
  float3 w;
  w.x = dot(m.wm1_01, float4(MH_WEIGHT(head_cm1_color_head_wm1_blink_L), MH_WEIGHT(head_cm1_color_head_wm1_blink_R), MH_WEIGHT(head_cm1_color_head_wm1_browsRaiseInner_L), MH_WEIGHT(head_cm1_color_head_wm1_browsRaiseInner_R)))
      + dot(m.wm1_02, float4(MH_WEIGHT(head_cm1_color_head_wm1_browsRaiseOuter_L), MH_WEIGHT(head_cm1_color_head_wm1_browsRaiseOuter_R), MH_WEIGHT(head_cm1_color_head_wm1_chinRaise_L), MH_WEIGHT(head_cm1_color_head_wm1_chinRaise_R)))
      + dot(m.wm1_03, float4(MH_WEIGHT(head_cm1_color_head_wm1_jawOpen), MH_WEIGHT(head_cm1_color_head_wm1_purse_DL), MH_WEIGHT(head_cm1_color_head_wm1_purse_DR), MH_WEIGHT(head_cm1_color_head_wm1_purse_UL)))
      + dot(m.wm1_04.xyz, float3(MH_WEIGHT(head_cm1_color_head_wm1_purse_UR), MH_WEIGHT(head_cm1_color_head_wm1_squintInner_L), MH_WEIGHT(head_cm1_color_head_wm1_squintInner_R)))
      + dot(m.wm13_01, float4(MH_WEIGHT(head_cm1_color_head_wm13_lips_DL), MH_WEIGHT(head_cm1_color_head_wm13_lips_DR), MH_WEIGHT(head_cm1_color_head_wm13_lips_UL), MH_WEIGHT(head_cm1_color_head_wm13_lips_UR)));
  w.y = dot(m.wm2_01, float4(MH_WEIGHT(head_cm2_color_head_wm2_browsDown_L), MH_WEIGHT(head_cm2_color_head_wm2_browsDown_R), MH_WEIGHT(head_cm2_color_head_wm2_browsLateral_L), MH_WEIGHT(head_cm2_color_head_wm2_browsLateral_R)))
      + dot(m.wm2_02, float4(MH_WEIGHT(head_cm2_color_head_wm2_mouthStretch_L), MH_WEIGHT(head_cm2_color_head_wm2_mouthStretch_R), MH_WEIGHT(head_cm2_color_head_wm2_neckStretch_L), MH_WEIGHT(head_cm2_color_head_wm2_neckStretch_R)))
      + dot(m.wm2_03.xy, float2(MH_WEIGHT(head_cm2_color_head_wm2_noseWrinkler_L), MH_WEIGHT(head_cm2_color_head_wm2_noseWrinkler_R)));
  w.z = dot(m.wm3_01, float4(MH_WEIGHT(head_cm3_color_head_wm3_cheekRaiseInner_L), MH_WEIGHT(head_cm3_color_head_wm3_cheekRaiseInner_R), MH_WEIGHT(head_cm3_color_head_wm3_cheekRaiseOuter_L), MH_WEIGHT(head_cm3_color_head_wm3_cheekRaiseOuter_R)))
      + dot(m.wm3_02, float4(MH_WEIGHT(head_cm3_color_head_wm3_cheekRaiseUpper_L), MH_WEIGHT(head_cm3_color_head_wm3_cheekRaiseUpper_R), MH_WEIGHT(head_cm3_color_head_wm3_smile_L), MH_WEIGHT(head_cm3_color_head_wm3_smile_R)))
      + dot(m.wm13_01, float4(MH_WEIGHT(head_cm3_color_head_wm13_lips_DL), MH_WEIGHT(head_cm3_color_head_wm13_lips_DR), MH_WEIGHT(head_cm3_color_head_wm13_lips_UL), MH_WEIGHT(head_cm3_color_head_wm13_lips_UR)));
  return saturate(w);
}

// The wrinkle normal maps replace the skin's normal map by their weights, as slopes on top of it.
float2 HumanSkinExtensionDetailSlope(float2 uv, float mipBias)
{
  float2 slope = float2(0.0, 0.0);

  [branch]
  if (GetMaterialData(UseAnimatedMaps) && GetMaterialData(UseAnimatedNormals))
  {
    const float3 w = AnimatedNormalWeights(SampleRegionMasks(uv));

    [branch]
    if (any(w > 0.0))
    {
      float2 baseSlope = float2(0.0, 0.0);

      [branch]
      if (GetMaterialData(UseNormalTexture))
      {
        baseSlope = DecodeNormalTexture(NormalTexture.SampleBias(NormalTexture_AutoSampler, uv, mipBias)).xy * GetMaterialData(NormalStrength);
      }

      slope += w.x * (DecodeNormalTexture(AnimatedNormal_wm1.SampleBias(AnimatedNormal_wm1_AutoSampler, uv, mipBias)).xy - baseSlope);
      slope += w.y * (DecodeNormalTexture(AnimatedNormal_wm2.SampleBias(AnimatedNormal_wm2_AutoSampler, uv, mipBias)).xy - baseSlope);
      slope += w.z * (DecodeNormalTexture(AnimatedNormal_wm3.SampleBias(AnimatedNormal_wm3_AutoSampler, uv, mipBias)).xy - baseSlope);
      slope *= GetMaterialData(AnimatedNormalStrength);
    }
  }

  return slope;
}

// The colour maps replace the base colour by their weights. AnimatedMapsDebug shows the wrinkle normal weights instead:
// red wm1, green wm2, blue wm3.
float3 HumanSkinExtensionBaseColor(float3 baseColor, float2 uv)
{
  [branch]
  if (GetMaterialData(UseAnimatedMaps))
  {
    const MetaHumanRegionMasks m = SampleRegionMasks(uv);

    [branch]
    if (GetMaterialData(UseAnimatedColors))
    {
      const float3 w = AnimatedColorWeights(m);
      baseColor = lerp(baseColor, AnimatedColor_cm1.Sample(AnimatedColor_cm1_AutoSampler, uv).rgb, w.x);
      baseColor = lerp(baseColor, AnimatedColor_cm2.Sample(AnimatedColor_cm2_AutoSampler, uv).rgb, w.y);
      baseColor = lerp(baseColor, AnimatedColor_cm3.Sample(AnimatedColor_cm3_AutoSampler, uv).rgb, w.z);
    }

    [branch]
    if (GetMaterialData(AnimatedMapsDebug) > 0.0)
    {
      baseColor = lerp(baseColor, AnimatedNormalWeights(m), GetMaterialData(AnimatedMapsDebug));
    }
  }

  return baseColor;
}
