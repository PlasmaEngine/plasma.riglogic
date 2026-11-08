#pragma once

#include <Foundation/Containers/DynamicArray.h>
#include <Foundation/Math/Mat3.h>
#include <Foundation/Strings/String.h>
#include <RigLogicPlugin/RigLogicDLL.h>

class plEditableSkeleton;
class plMeshResourceDescriptor;

/// \brief Which meshes of a DNA file to build, and how.
struct PL_RIGLOGICPLUGIN_DLL plDnaMeshBuildOptions
{
  /// Mesh names to build. Takes priority over the tags.
  plDynamicArray<plString> m_ExactNames;

  /// Build meshes whose names start or end with one of these. With no names and no include tags, the meshes of LOD 0.
  plDynamicArray<plString> m_IncludeTags;
  plDynamicArray<plString> m_ExcludeTags;

  /// Skinned meshes stay in the DNA's frame and units, like the skeleton (whose asset converts both at runtime).
  /// Unskinned meshes get m_StaticTransform (the mesh asset's axis and scale) applied instead.
  bool m_bSkinned = true;
  plMat3 m_StaticTransform = plMat3::MakeIdentity();

  bool m_bHighPrecision = true;
};

/// \brief What a build produced, for the importer's material slots and for diagnostics.
struct PL_RIGLOGICPLUGIN_DLL plDnaMeshBuildResult
{
  plDynamicArray<plString> m_MeshNames;     ///< the DNA meshes built, one sub-mesh each, in sub-mesh order
  plDynamicArray<plString> m_MaterialNames; ///< per sub-mesh: the mesh's name without its LOD suffix, e.g. "head", "teeth"

  plUInt32 m_uiVertices = 0;
  plUInt32 m_uiTriangles = 0;
  plUInt32 m_uiBones = 0;
  plUInt32 m_uiMaxInfluences = 0;
  plUInt32 m_uiVerticesOverFourInfluences = 0; ///< these need the compute deformation path to deform exactly
  plUInt32 m_uiMorphTargets = 0;
  plUInt32 m_uiMorphDeltas = 0;
};

/// \brief Builds Plasma meshes and skeletons straight from a MetaHuman DNA file's geometry and definition layers.
///
/// Vertices are the DNA's vertex layouts (position, texture coordinate and normal index triplets), so UV seams and hard
/// edges are kept exactly. Polygons are triangulated as fans. Texture coordinates are flipped to a top-left origin.
/// Tangents are generated with MikkTSpace from the DNA's normals and coordinates.
///
/// Skinning: every influence the DNA stores goes into the mesh's deformation data; the four strongest, renormalised, go
/// into its SkinningData stream for devices without compute deformation. Bind matrices are the inverse of each joint's
/// neutral model-space transform, so the mesh binds to the skeleton built by BuildSkeleton exactly.
///
/// Blend shapes become morph targets: position deltas from the DNA, and normal deltas from the smooth normals of the
/// shaped mesh minus those of the neutral mesh. Morph channels are the DNA's blend shape channel names, which is how
/// a RigLogic rig's blend shape outputs find them.
class PL_RIGLOGICPLUGIN_DLL plDnaMeshBuilder
{
public:
  /// \brief The names of the meshes in the DNA, per LOD.
  static plResult ListMeshes(plArrayPtr<const plUInt8> dnaBytes, plDynamicArray<plDynamicArray<plString>>& out_meshesPerLod);

  /// \brief The DNA's joints with their neutral local transforms, in the DNA's frame and units.
  static plResult BuildSkeleton(plArrayPtr<const plUInt8> dnaBytes, plEditableSkeleton& out_skeleton);

  /// \brief The selected meshes, one sub-mesh each.
  static plResult BuildMesh(plArrayPtr<const plUInt8> dnaBytes, const plDnaMeshBuildOptions& options, plMeshResourceDescriptor& out_mesh, plDnaMeshBuildResult* out_pResult = nullptr);

  /// \brief The material name a DNA mesh gets: its name without the "_lod<N>_mesh" suffix.
  static plString GetMaterialName(plStringView sMeshName);
};
