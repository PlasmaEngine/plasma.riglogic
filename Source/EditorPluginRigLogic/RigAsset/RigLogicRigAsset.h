#pragma once

#include <EditorFramework/Assets/AssetDocumentGenerator.h>
#include <EditorFramework/Assets/SimpleAssetDocument.h>

/// \brief A MetaHuman RigLogic rig: the face or body behaviour of one DNA file.
class plRigLogicRigAssetProperties : public plReflectedClass
{
  PL_ADD_DYNAMIC_REFLECTION(plRigLogicRigAssetProperties, plReflectedClass);

public:
  plString m_sDnaFile;
};

/// \brief Transforms a DNA file into a RigLogic rig resource.
///
/// The output keeps only the layers the runtime evaluates (definition, behaviour, RBF, twist/swing, joint metadata):
/// geometry goes into Skeleton and Animated Mesh assets instead, and machine-learned behaviour is dropped. A report made
/// from the full DNA goes with it and is shown when the rig loads; the transform fails for a DNA RigLogic cannot evaluate.
///
/// The rig's raw expression controls are published as exposed parameters, so a RigLogic component's Controls list
/// offers them by name.
class plRigLogicRigAssetDocument : public plSimpleAssetDocument<plRigLogicRigAssetProperties>
{
  PL_ADD_DYNAMIC_REFLECTION(plRigLogicRigAssetDocument, plSimpleAssetDocument<plRigLogicRigAssetProperties>);

public:
  plRigLogicRigAssetDocument(plStringView sDocumentPath);

protected:
  virtual void UpdateAssetDocumentInfo(plAssetDocumentInfo* pInfo) const override;
  virtual plTransformStatus InternalTransformAsset(plStreamWriter& stream, plStringView sOutputTag, const plPlatformProfile* pAssetProfile,
    const plAssetFileHeader& AssetHeader, plBitflags<plTransformFlags> transformFlags) override;
};

/// \brief Imports .dna files as RigLogic Rig assets from the Asset Import dialog. Skeleton and Animated Mesh assets are
/// offered for .dna files by their own generators, through the DNA model importer.
class plRigLogicRigAssetDocumentGenerator : public plAssetDocumentGenerator
{
  PL_ADD_DYNAMIC_REFLECTION(plRigLogicRigAssetDocumentGenerator, plAssetDocumentGenerator);

public:
  plRigLogicRigAssetDocumentGenerator();
  ~plRigLogicRigAssetDocumentGenerator();

  virtual void GetImportModes(plStringView sAbsInputFile, plDynamicArray<plAssetDocumentGenerator::ImportMode>& out_modes) const override;
  virtual plStringView GetDocumentExtension() const override { return "plRigLogicRigAsset"; }
  virtual plStringView GetGeneratorGroup() const override { return "RigLogic"; }
  virtual plStatus Generate(plStringView sInputFileAbs, plStringView sMode, plDynamicArray<plDocument*>& out_generatedDocuments) override;
};
