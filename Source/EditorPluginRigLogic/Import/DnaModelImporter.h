#pragma once

#include <ModelImporter2/Importer/Importer.h>

/// \brief Reads MetaHuman DNA files (.dna) for the model importer registry, so Skeleton and Animated Mesh assets can be
/// made straight from a DNA file through the regular Asset Import dialog and transforms.
///
/// The work is done by plDnaMeshBuilder (see there for what is kept and how). Skeleton and skinned meshes stay in the
/// DNA's frame and units: the Skeleton asset's default import transform (Blender Y-up: right -X, up +Y) with a uniform
/// scaling of 0.01 maps a MetaHuman DNA (centimetres, left/up/front) onto Plasma's frame at runtime, for the skeleton and
/// every mesh skinned to it. Unskinned imports get the mesh asset's own transform applied instead.
///
/// Mesh selection: exact names (the asset's "Mesh Exact Include Names"), else include/exclude tags matching the start or
/// end of a DNA mesh name (e.g. "_lod1_mesh" for LOD 1), else the meshes of LOD 0. Each DNA mesh is one material slot,
/// named after the mesh without its LOD suffix ("head", "teeth", "eyeLeft", ...).
///
/// Not read: animations (a DNA has none) and textures (a DNA references none).
class plDnaModelImporter : public plModelImporter2::Importer
{
public:
  /// The provider id the importer is registered under, which is also the package id.
  static constexpr plStringView s_sProviderId = "plasma.riglogic"_plsv;

protected:
  virtual plResult DoImport() override;
};
