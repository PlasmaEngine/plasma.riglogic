#include <EditorPluginRigLogic/EditorPluginRigLogicPCH.h>

#include <EditorPluginRigLogic/Import/DnaModelImporter.h>
#include <Foundation/IO/FileSystem/FileReader.h>
#include <RendererCore/AnimationSystem/EditableSkeleton.h>
#include <RendererCore/Meshes/MeshResourceDescriptor.h>
#include <RigLogicPlugin/Import/DnaMeshBuilder.h>

plResult plDnaModelImporter::DoImport()
{
  plDynamicArray<plUInt8> bytes;
  {
    plFileReader file;
    if (file.Open(m_Options.m_sSourceFile).Failed())
    {
      plLog::Error("Could not open DNA file '{}'.", m_Options.m_sSourceFile);
      return PL_FAILURE;
    }

    bytes.SetCountUninitialized(static_cast<plUInt32>(file.GetFileSize()));
    if (file.ReadBytes(bytes.GetData(), bytes.GetCount()) != bytes.GetCount())
    {
      plLog::Error("Could not read DNA file '{}'.", m_Options.m_sSourceFile);
      return PL_FAILURE;
    }
  }

  if (m_Options.m_pSkeletonOutput != nullptr)
  {
    PL_SUCCEED_OR_RETURN(plDnaMeshBuilder::BuildSkeleton(bytes, *m_Options.m_pSkeletonOutput));
  }

  // the mesh names, for the import dialog and split imports
  {
    plDynamicArray<plDynamicArray<plString>> meshesPerLod;
    if (plDnaMeshBuilder::ListMeshes(bytes, meshesPerLod).Succeeded())
    {
      for (const auto& lod : meshesPerLod)
        m_OutputMeshNames.PushBackRange(lod);
    }
  }

  if (m_Options.m_pMeshOutput != nullptr)
  {
    plDnaMeshBuildOptions options;
    options.m_ExactNames = m_Options.m_MeshExactIncludeNames;
    options.m_IncludeTags = m_Options.m_MeshIncludeTags;
    options.m_ExcludeTags = m_Options.m_MeshExcludeTags;
    options.m_bSkinned = m_Options.m_bImportSkinningData;
    options.m_bHighPrecision = m_Options.m_bHighPrecision;

    // skinned meshes stay in the skeleton's frame; only a uniform scale of the root transform applies to unskinned ones
    options.m_StaticTransform = m_Options.m_RootTransform;

    plDnaMeshBuildResult result;
    PL_SUCCEED_OR_RETURN(plDnaMeshBuilder::BuildMesh(bytes, options, *m_Options.m_pMeshOutput, &result));

    if (m_Options.m_bImportSkinningData && result.m_uiVerticesOverFourInfluences > 0)
    {
      plLog::Info("{} of {} vertices have more than four skin influences (up to {}). All are kept and used where the device deforms meshes in "
                  "compute; vertex skinning uses the four strongest.",
        result.m_uiVerticesOverFourInfluences, result.m_uiVertices, result.m_uiMaxInfluences);
    }

    for (plUInt32 i = 0; i < result.m_MaterialNames.GetCount(); ++i)
    {
      plModelImporter2::OutputMaterial& mat = m_OutputMaterials.ExpandAndGetRef();
      mat.m_sName = result.m_MaterialNames[i];
      mat.m_iReferencedByMesh = static_cast<plInt32>(i);
    }
  }

  return PL_SUCCESS;
}
