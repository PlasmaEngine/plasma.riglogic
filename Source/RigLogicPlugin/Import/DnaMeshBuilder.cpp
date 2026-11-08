#include <RigLogicPlugin/RigLogicPCH.h>

#include <Foundation/Containers/HashTable.h>
#include <Foundation/Logging/Log.h>
#include <RendererCore/AnimationSystem/EditableSkeleton.h>
#include <RendererCore/Meshes/MeshResourceDescriptor.h>
#include <RigLogicPlugin/Import/DnaMeshBuilder.h>
#include <RigLogicPlugin/Rig/RigLogicDnaFile.h>

#include <dna/Reader.h>
#include <mikktspace/mikktspace.h>
#include <tdm/TDM.h>

namespace
{
  plStringView View(dna::StringView s)
  {
    return plStringView(s.data(), static_cast<plUInt32>(s.size()));
  }

  bool StartsOrEndsWith(plStringView sName, const plDynamicArray<plString>& tags)
  {
    for (const plString& tag : tags)
    {
      if (!tag.IsEmpty() && (sName.StartsWith(tag) || sName.EndsWith(tag)))
        return true;
    }
    return false;
  }

  /// Neutral local transforms, exactly as RigLogic computes them (rl4 JointsFactory: Euler angles to quaternions with the
  /// DNA's rotation sequence and signs).
  void GetNeutralLocalTransforms(const dna::Reader& r, plDynamicArray<plTransform>& out_local)
  {
    const auto tx = r.getNeutralJointTranslationXs();
    const auto ty = r.getNeutralJointTranslationYs();
    const auto tz = r.getNeutralJointTranslationZs();
    const auto rx = r.getNeutralJointRotationXs();
    const auto ry = r.getNeutralJointRotationYs();
    const auto rz = r.getNeutralJointRotationZs();
    const bool bRadians = r.getRotationUnit() == dna::RotationUnit::radians;
    const auto seq = r.getRotationSequence();
    const auto signs = r.getRotationSign();

    auto toRad = [bRadians](float x)
    { return bRadians ? tdm::frad{x} : tdm::frad{tdm::fdeg{x}}; };

    out_local.SetCount(r.getJointCount());
    for (plUInt16 j = 0; j < r.getJointCount(); ++j)
    {
      const tdm::fquat q{tdm::frad3{toRad(rx[j]), toRad(ry[j]), toRad(rz[j])}, seq, signs};
      plTransform& t = out_local[j];
      t.m_vPosition.Set(tx[j], ty[j], tz[j]);
      t.m_qRotation = plQuat(q.x, q.y, q.z, q.w);
      t.m_vScale.Set(1.0f);
    }
  }

  void GetNeutralModelTransforms(const dna::Reader& r, const plDynamicArray<plTransform>& local, plDynamicArray<plTransform>& out_model)
  {
    const plUInt16 uiCount = r.getJointCount();
    out_model.SetCount(uiCount);
    plDynamicArray<bool> done;
    done.SetCount(uiCount, false);

    auto resolve = [&](auto& self, plUInt16 j) -> void
    {
      if (done[j])
        return;
      const plUInt16 p = r.getJointParentIndex(j);
      if (p == j || p >= uiCount)
      {
        out_model[j] = local[j];
      }
      else
      {
        self(self, p);
        out_model[j] = out_model[p] * local[j];
      }
      done[j] = true;
    };

    for (plUInt16 j = 0; j < uiCount; ++j)
      resolve(resolve, j);
  }

  plVec3 PolygonNormal(const plDynamicArray<plVec3>& positions, plArrayPtr<const plUInt32> polygon)
  {
    // Newell's method: area-weighted, works for quads that are not planar
    plVec3 n = plVec3::MakeZero();
    for (plUInt32 i = 0; i < polygon.GetCount(); ++i)
    {
      const plVec3& a = positions[polygon[i]];
      const plVec3& b = positions[polygon[(i + 1) % polygon.GetCount()]];
      n.x += (a.y - b.y) * (a.z + b.z);
      n.y += (a.z - b.z) * (a.x + b.x);
      n.z += (a.x - b.x) * (a.y + b.y);
    }
    return n * 0.5f;
  }

  struct MikkData
  {
    const plDynamicArray<plVec3>* m_pPositions = nullptr;
    const plDynamicArray<plVec3>* m_pNormals = nullptr;
    const plDynamicArray<plVec2>* m_pTexCoords = nullptr;
    const plDynamicArray<plUInt32>* m_pIndices = nullptr;
    plDynamicArray<plVec4>* m_pTangents = nullptr;
  };

  int MikkNumFaces(const SMikkTSpaceContext* pContext)
  {
    return static_cast<int>(static_cast<MikkData*>(pContext->m_pUserData)->m_pIndices->GetCount() / 3);
  }
  int MikkNumVerts(const SMikkTSpaceContext*, const int) { return 3; }
  plUInt32 MikkVertex(const SMikkTSpaceContext* pContext, int iFace, int iVert)
  {
    return (*static_cast<MikkData*>(pContext->m_pUserData)->m_pIndices)[iFace * 3 + iVert];
  }
  void MikkPosition(const SMikkTSpaceContext* pContext, float out[], const int iFace, const int iVert)
  {
    const plVec3& v = (*static_cast<MikkData*>(pContext->m_pUserData)->m_pPositions)[MikkVertex(pContext, iFace, iVert)];
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
  }
  void MikkNormal(const SMikkTSpaceContext* pContext, float out[], const int iFace, const int iVert)
  {
    const plVec3& v = (*static_cast<MikkData*>(pContext->m_pUserData)->m_pNormals)[MikkVertex(pContext, iFace, iVert)];
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
  }
  void MikkTexCoord(const SMikkTSpaceContext* pContext, float out[], const int iFace, const int iVert)
  {
    const plVec2& v = (*static_cast<MikkData*>(pContext->m_pUserData)->m_pTexCoords)[MikkVertex(pContext, iFace, iVert)];
    out[0] = v.x;
    out[1] = v.y;
  }
  void MikkSetTangent(const SMikkTSpaceContext* pContext, const float tangent[], const float fSign, const int iFace, const int iVert)
  {
    (*static_cast<MikkData*>(pContext->m_pUserData)->m_pTangents)[MikkVertex(pContext, iFace, iVert)] = plVec4(tangent[0], tangent[1], tangent[2], fSign);
  }
} // namespace

plString plDnaMeshBuilder::GetMaterialName(plStringView sMeshName)
{
  plStringBuilder s = sMeshName;
  if (s.EndsWith("_mesh"))
    s.Shrink(0, 5);

  const char* szLod = s.FindLastSubString("_lod");
  if (szLod != nullptr)
    s.SetSubString_FromTo(s.GetData(), szLod);

  return s;
}

plResult plDnaMeshBuilder::ListMeshes(plArrayPtr<const plUInt8> dnaBytes, plDynamicArray<plDynamicArray<plString>>& out_meshesPerLod)
{
  plRigLogicDnaFile file;
  plString sError;
  if (file.Load(dnaBytes, plRigLogicDnaFile::GetGeometryLayers(), sError).Failed())
  {
    plLog::Error("{}", sError);
    return PL_FAILURE;
  }

  const dna::Reader& r = file.Get();
  out_meshesPerLod.SetCount(r.getLODCount());
  for (plUInt16 lod = 0; lod < r.getLODCount(); ++lod)
  {
    out_meshesPerLod[lod].Clear();
    for (plUInt16 m : r.getMeshIndicesForLOD(lod))
      out_meshesPerLod[lod].PushBack(View(r.getMeshName(m)));
  }
  return PL_SUCCESS;
}

plResult plDnaMeshBuilder::BuildSkeleton(plArrayPtr<const plUInt8> dnaBytes, plEditableSkeleton& out_skeleton)
{
  plRigLogicDnaFile file;
  plString sError;
  if (file.Load(dnaBytes, static_cast<plUInt32>(dna::DataLayer::Definition), sError).Failed())
  {
    plLog::Error("{}", sError);
    return PL_FAILURE;
  }

  const dna::Reader& r = file.Get();
  if (r.getJointCount() == 0)
  {
    plLog::Error("The DNA has no joints.");
    return PL_FAILURE;
  }

  plDynamicArray<plTransform> local;
  GetNeutralLocalTransforms(r, local);

  out_skeleton.ClearJoints();

  plDynamicArray<plEditableSkeletonJoint*> joints;
  joints.SetCount(r.getJointCount());
  for (plUInt16 j = 0; j < r.getJointCount(); ++j)
  {
    joints[j] = PL_DEFAULT_NEW(plEditableSkeletonJoint);
    joints[j]->m_sName.Assign(View(r.getJointName(j)));
    joints[j]->m_LocalTransform = local[j];
  }

  for (plUInt16 j = 0; j < r.getJointCount(); ++j)
  {
    const plUInt16 p = r.getJointParentIndex(j);
    if (p == j || p >= r.getJointCount())
      out_skeleton.m_Children.PushBack(joints[j]);
    else
      joints[p]->m_Children.PushBack(joints[j]);
  }

  return PL_SUCCESS;
}

plResult plDnaMeshBuilder::BuildMesh(plArrayPtr<const plUInt8> dnaBytes, const plDnaMeshBuildOptions& options, plMeshResourceDescriptor& out_mesh, plDnaMeshBuildResult* out_pResult)
{
  plRigLogicDnaFile file;
  plString sError;
  if (file.Load(dnaBytes, plRigLogicDnaFile::GetGeometryLayers(), sError).Failed())
  {
    plLog::Error("{}", sError);
    return PL_FAILURE;
  }

  const dna::Reader& r = file.Get();
  plDnaMeshBuildResult result;

  // ---- which meshes ----
  plDynamicArray<plUInt16> meshes;
  {
    const bool bAnyFilter = !options.m_ExactNames.IsEmpty() || !options.m_IncludeTags.IsEmpty();
    plDynamicArray<plUInt16> lod0;
    if (r.getLODCount() > 0)
    {
      for (plUInt16 m : r.getMeshIndicesForLOD(0))
        lod0.PushBack(m);
    }

    for (plUInt16 m = 0; m < r.getMeshCount(); ++m)
    {
      const plStringView sName = View(r.getMeshName(m));
      bool bTake = false;
      if (!options.m_ExactNames.IsEmpty())
        bTake = options.m_ExactNames.Contains(sName);
      else if (!options.m_IncludeTags.IsEmpty())
        bTake = StartsOrEndsWith(sName, options.m_IncludeTags);
      else
        bTake = !bAnyFilter && lod0.Contains(m);

      if (bTake && options.m_ExactNames.IsEmpty() && StartsOrEndsWith(sName, options.m_ExcludeTags))
        bTake = false;

      if (bTake && r.getVertexLayoutCount(m) > 0 && r.getFaceCount(m) > 0)
        meshes.PushBack(m);
    }
  }

  if (meshes.IsEmpty())
  {
    plLog::Error("None of the DNA's meshes match the selection.");
    return PL_FAILURE;
  }

  // ---- joints and bones ----
  plDynamicArray<plTransform> local, model;
  GetNeutralLocalTransforms(r, local);
  GetNeutralModelTransforms(r, local, model);

  plDynamicArray<plUInt32> jointToBone;
  jointToBone.SetCount(r.getJointCount(), plInvalidIndex);
  plDynamicArray<plUInt16> boneToJoint;
  plDynamicArray<plMat4> boneInverseBind;

  if (options.m_bSkinned)
  {
    if (r.getJointCount() == 0)
    {
      plLog::Error("The DNA has no joints to skin to.");
      return PL_FAILURE;
    }

    plDynamicArray<bool> used;
    used.SetCount(r.getJointCount(), false);
    for (plUInt16 m : meshes)
    {
      for (plUInt32 p = 0; p < r.getVertexPositionCount(m); ++p)
      {
        const auto w = r.getSkinWeightsValues(m, p);
        const auto j = r.getSkinWeightsJointIndices(m, p);
        for (size_t i = 0; i < w.size() && i < j.size(); ++i)
        {
          if (w[i] > 0.0f && j[i] < used.GetCount())
            used[j[i]] = true;
        }
      }
    }

    for (plUInt16 j = 0; j < r.getJointCount(); ++j)
    {
      if (!used[j])
        continue;

      jointToBone[j] = boneToJoint.GetCount();
      boneToJoint.PushBack(j);
      boneInverseBind.PushBack(model[j].GetAsMat4().GetInverse(0.0f));

      plHashedString sJoint;
      sJoint.Assign(View(r.getJointName(j)));
      plMeshResourceDescriptor::BoneData& bone = out_mesh.m_Bones[sJoint];
      bone.m_uiBoneIndex = static_cast<plUInt16>(jointToBone[j]);
      bone.m_GlobalInverseRestPoseMatrix = boneInverseBind.PeekBack();
    }

    if (boneToJoint.GetCount() >= 0xFFFF)
    {
      plLog::Error("The selected meshes are skinned to {} joints, more than a mesh can address.", boneToJoint.GetCount());
      return PL_FAILURE;
    }
  }

  // ---- vertices and triangles ----
  plUInt32 uiVertices = 0, uiTriangles = 0;
  for (plUInt16 m : meshes)
  {
    uiVertices += r.getVertexLayoutCount(m);
    for (plUInt32 f = 0; f < r.getFaceCount(m); ++f)
    {
      const plUInt32 n = static_cast<plUInt32>(r.getFaceVertexLayoutIndices(m, f).size());
      uiTriangles += n >= 3 ? n - 2 : 0;
    }
  }

  plDynamicArray<plVec3> positions, normals;
  plDynamicArray<plVec2> texCoords;
  plDynamicArray<plUInt32> indices;
  plDynamicArray<plUInt32> vertexPosition; // per vertex, its DNA position index within its mesh
  positions.Reserve(uiVertices);
  normals.Reserve(uiVertices);
  texCoords.Reserve(uiVertices);
  vertexPosition.Reserve(uiVertices);
  indices.Reserve(uiTriangles * 3);

  const plMat3 mStatic = options.m_StaticTransform;
  plMat3 mStaticNormal = mStatic;
  mStaticNormal.Invert(0.0f).IgnoreResult();
  mStaticNormal.Transpose();

  struct SubMeshRange
  {
    plUInt16 m_uiMesh = 0;
    plUInt32 m_uiFirstVertex = 0;
    plUInt32 m_uiVertexCount = 0;
    plUInt32 m_uiFirstTriangle = 0;
    plUInt32 m_uiTriangleCount = 0;
  };
  plDynamicArray<SubMeshRange> ranges;

  for (plUInt16 m : meshes)
  {
    SubMeshRange& range = ranges.ExpandAndGetRef();
    range.m_uiMesh = m;
    range.m_uiFirstVertex = positions.GetCount();
    range.m_uiFirstTriangle = indices.GetCount() / 3;

    const auto px = r.getVertexPositionXs(m), py = r.getVertexPositionYs(m), pz = r.getVertexPositionZs(m);
    const auto nx = r.getVertexNormalXs(m), ny = r.getVertexNormalYs(m), nz = r.getVertexNormalZs(m);
    const auto tu = r.getVertexTextureCoordinateUs(m), tv = r.getVertexTextureCoordinateVs(m);
    const auto lp = r.getVertexLayoutPositionIndices(m);
    const auto lt = r.getVertexLayoutTextureCoordinateIndices(m);
    const auto ln = r.getVertexLayoutNormalIndices(m);

    for (plUInt32 l = 0; l < lp.size(); ++l)
    {
      plVec3 p(px[lp[l]], py[lp[l]], pz[lp[l]]);
      plVec3 n = ln[l] < nx.size() ? plVec3(nx[ln[l]], ny[ln[l]], nz[ln[l]]) : plVec3(0, 0, 1);
      const plVec2 uv = lt[l] < tu.size() ? plVec2(tu[lt[l]], 1.0f - tv[lt[l]]) : plVec2::MakeZero();

      if (!options.m_bSkinned)
      {
        p = mStatic * p;
        n = mStaticNormal * n;
      }

      n.NormalizeIfNotZero(plVec3(0, 0, 1)).IgnoreResult();
      positions.PushBack(p);
      normals.PushBack(n);
      texCoords.PushBack(uv);
      vertexPosition.PushBack(lp[l]);
    }

    for (plUInt32 f = 0; f < r.getFaceCount(m); ++f)
    {
      const auto face = r.getFaceVertexLayoutIndices(m, f);
      for (plUInt32 i = 1; i + 1 < face.size(); ++i)
      {
        indices.PushBack(range.m_uiFirstVertex + face[0]);
        indices.PushBack(range.m_uiFirstVertex + face[i]);
        indices.PushBack(range.m_uiFirstVertex + face[i + 1]);
      }
    }

    range.m_uiVertexCount = positions.GetCount() - range.m_uiFirstVertex;
    range.m_uiTriangleCount = indices.GetCount() / 3 - range.m_uiFirstTriangle;
  }

  // ---- tangents ----
  plDynamicArray<plVec4> tangents;
  tangents.SetCount(positions.GetCount(), plVec4(1, 0, 0, 1));
  {
    MikkData data;
    data.m_pPositions = &positions;
    data.m_pNormals = &normals;
    data.m_pTexCoords = &texCoords;
    data.m_pIndices = &indices;
    data.m_pTangents = &tangents;

    SMikkTSpaceInterface mi = {};
    mi.m_getNumFaces = MikkNumFaces;
    mi.m_getNumVerticesOfFace = MikkNumVerts;
    mi.m_getPosition = MikkPosition;
    mi.m_getNormal = MikkNormal;
    mi.m_getTexCoord = MikkTexCoord;
    mi.m_setTSpaceBasic = MikkSetTangent;

    SMikkTSpaceContext ctx = {};
    ctx.m_pInterface = &mi;
    ctx.m_pUserData = &data;
    if (!genTangSpaceDefault(&ctx))
      plLog::Warning("Tangents could not be generated for the DNA meshes.");
  }

  // ---- mesh buffer ----
  plMeshBufferResourceDescriptor& mb = out_mesh.MeshBufferDesc();
  mb.AddCommonStreams(options.m_bHighPrecision);
  if (options.m_bSkinned)
    mb.AddStream(plMeshVertexStreamType::SkinningData, options.m_bHighPrecision);
  mb.AllocateStreams(positions.GetCount(), plGALPrimitiveTopology::Triangles, indices.GetCount() / 3, true);

  for (plUInt32 v = 0; v < positions.GetCount(); ++v)
  {
    mb.SetPosition(v, positions[v]);
    mb.SetNormal(v, normals[v]);
    mb.SetTangent(v, tangents[v]);
    mb.SetTexCoord0(v, texCoords[v]);
  }

  for (plUInt32 t = 0; t < indices.GetCount() / 3; ++t)
    mb.SetTriangleIndices(t, indices[t * 3 + 0], indices[t * 3 + 1], indices[t * 3 + 2]);

  for (plUInt32 s = 0; s < ranges.GetCount(); ++s)
  {
    out_mesh.AddSubMesh(ranges[s].m_uiTriangleCount, ranges[s].m_uiFirstTriangle, s);
    out_mesh.SetMaterial(s, "");

    const plString sMeshName = View(r.getMeshName(ranges[s].m_uiMesh));
    result.m_MeshNames.PushBack(sMeshName);
    result.m_MaterialNames.PushBack(GetMaterialName(sMeshName));
  }

  // ---- skinning ----
  if (options.m_bSkinned)
  {
    plMeshDeformationData& deformation = out_mesh.DeformationData();
    deformation.m_InfluenceOffsets.Reserve(positions.GetCount() + 1);
    deformation.m_InfluenceOffsets.PushBack(0);

    plUInt32 uiZeroWeights = 0;
    plHybridArray<plMeshDeformationData::Influence, 16> influences;

    for (const SubMeshRange& range : ranges)
    {
      for (plUInt32 v = range.m_uiFirstVertex; v < range.m_uiFirstVertex + range.m_uiVertexCount; ++v)
      {
        const auto w = r.getSkinWeightsValues(range.m_uiMesh, vertexPosition[v]);
        const auto j = r.getSkinWeightsJointIndices(range.m_uiMesh, vertexPosition[v]);

        influences.Clear();
        float fSum = 0.0f;
        for (size_t i = 0; i < w.size() && i < j.size(); ++i)
        {
          if (w[i] <= 0.0f || j[i] >= jointToBone.GetCount() || jointToBone[j[i]] == plInvalidIndex)
            continue;
          influences.PushBack({jointToBone[j[i]], w[i]});
          fSum += w[i];
        }

        influences.Sort([](const plMeshDeformationData::Influence& a, const plMeshDeformationData::Influence& b)
          { return a.m_fWeight > b.m_fWeight; });

        if (fSum <= 0.0f)
        {
          ++uiZeroWeights;
          influences.Clear();
          influences.PushBack({0, 1.0f});
          fSum = 1.0f;
        }

        for (auto& inf : influences)
          inf.m_fWeight /= fSum;

        result.m_uiMaxInfluences = plMath::Max(result.m_uiMaxInfluences, influences.GetCount());
        if (influences.GetCount() > 4)
          ++result.m_uiVerticesOverFourInfluences;

        // the four strongest, renormalised, for vertex skinning
        plVec4U16 boneIndices(0, 0, 0, 0);
        plVec4 boneWeights(0, 0, 0, 0);
        float fTop = 0.0f;
        for (plUInt32 i = 0; i < 4 && i < influences.GetCount(); ++i)
        {
          boneIndices.GetData()[i] = static_cast<plUInt16>(influences[i].m_uiBone);
          boneWeights.GetData()[i] = influences[i].m_fWeight;
          fTop += influences[i].m_fWeight;
        }
        if (fTop > 0.0f)
          boneWeights /= fTop;
        mb.SetBoneIndices(v, boneIndices);
        mb.SetBoneWeights(v, boneWeights);

        deformation.m_Influences.PushBackRange(influences);
        deformation.m_InfluenceOffsets.PushBack(deformation.m_Influences.GetCount());

        // how far the vertex is from its strongly weighted joints, for the bounds of posed meshes
        for (const auto& inf : influences)
        {
          if (inf.m_fWeight < 0.2f)
            continue;
          const plVec3 vLocal = boneInverseBind[inf.m_uiBone] * positions[v];
          out_mesh.m_fMaxBoneVertexOffset = plMath::Max(out_mesh.m_fMaxBoneVertexOffset, vLocal.GetLength());
        }
      }
    }

    if (uiZeroWeights > 0)
      plLog::Warning("{} vertices of the DNA meshes have no skin weight and were bound to the first joint.", uiZeroWeights);

    // ---- morph targets ----
    plDynamicArray<plDynamicArray<plMeshDeformationData::MorphDelta>> perVertex;
    bool bAnyMorph = false;

    for (const SubMeshRange& range : ranges)
    {
      const plUInt16 m = range.m_uiMesh;
      const plUInt16 uiTargets = r.getBlendShapeTargetCount(m);
      if (uiTargets == 0)
        continue;

      if (!bAnyMorph)
      {
        bAnyMorph = true;
        perVertex.SetCount(positions.GetCount());
        deformation.m_MorphChannels.SetCount(r.getBlendShapeChannelCount());
        for (plUInt16 c = 0; c < r.getBlendShapeChannelCount(); ++c)
          deformation.m_MorphChannels[c].Assign(View(r.getBlendShapeChannelName(c)));
      }

      // the mesh's DNA positions and polygons over them
      const plUInt32 uiPositions = r.getVertexPositionCount(m);
      plDynamicArray<plVec3> basePos;
      basePos.SetCountUninitialized(uiPositions);
      {
        const auto px = r.getVertexPositionXs(m), py = r.getVertexPositionYs(m), pz = r.getVertexPositionZs(m);
        for (plUInt32 p = 0; p < uiPositions; ++p)
          basePos[p].Set(px[p], py[p], pz[p]);
      }

      const auto layoutPos = r.getVertexLayoutPositionIndices(m);
      plDynamicArray<plUInt32> faceStart, faceVerts; // polygons over position indices
      plDynamicArray<plUInt32> posFaceStart, posFaces; // position -> polygons
      {
        faceStart.Reserve(r.getFaceCount(m) + 1);
        for (plUInt32 f = 0; f < r.getFaceCount(m); ++f)
        {
          faceStart.PushBack(faceVerts.GetCount());
          for (plUInt32 l : r.getFaceVertexLayoutIndices(m, f))
            faceVerts.PushBack(layoutPos[l]);
        }
        faceStart.PushBack(faceVerts.GetCount());

        posFaceStart.SetCount(uiPositions + 1, 0);
        for (plUInt32 p : faceVerts)
          ++posFaceStart[p + 1];
        for (plUInt32 p = 0; p < uiPositions; ++p)
          posFaceStart[p + 1] += posFaceStart[p];
        posFaces.SetCountUninitialized(faceVerts.GetCount());
        plDynamicArray<plUInt32> fill = posFaceStart;
        for (plUInt32 f = 0; f + 1 < faceStart.GetCount(); ++f)
          for (plUInt32 i = faceStart[f]; i < faceStart[f + 1]; ++i)
            posFaces[fill[faceVerts[i]]++] = f;
      }

      auto FaceNormal = [&](const plDynamicArray<plVec3>& pos, plUInt32 f)
      { return PolygonNormal(pos, faceVerts.GetArrayPtr().GetSubArray(faceStart[f], faceStart[f + 1] - faceStart[f])); };

      plDynamicArray<plVec3> baseAccum;
      baseAccum.SetCount(uiPositions, plVec3::MakeZero());
      for (plUInt32 f = 0; f + 1 < faceStart.GetCount(); ++f)
      {
        const plVec3 n = FaceNormal(basePos, f);
        for (plUInt32 i = faceStart[f]; i < faceStart[f + 1]; ++i)
          baseAccum[faceVerts[i]] += n;
      }

      // layout vertices of each position, in this sub-mesh's vertex range
      plDynamicArray<plUInt32> posVertStart, posVerts;
      {
        posVertStart.SetCount(uiPositions + 1, 0);
        for (plUInt32 l = 0; l < layoutPos.size(); ++l)
          ++posVertStart[layoutPos[l] + 1];
        for (plUInt32 p = 0; p < uiPositions; ++p)
          posVertStart[p + 1] += posVertStart[p];
        posVerts.SetCountUninitialized(static_cast<plUInt32>(layoutPos.size()));
        plDynamicArray<plUInt32> fill = posVertStart;
        for (plUInt32 l = 0; l < layoutPos.size(); ++l)
          posVerts[fill[layoutPos[l]]++] = range.m_uiFirstVertex + l;
      }

      plDynamicArray<plVec3> morphedPos = basePos;
      plHashTable<plUInt32, plVec3> accumDelta;
      plDynamicArray<plUInt32> touchedFaces;
      plDynamicArray<bool> faceTouched;
      faceTouched.SetCount(faceStart.GetCount() - 1, false);

      for (plUInt16 t = 0; t < uiTargets; ++t)
      {
        const plUInt32 uiChannel = r.getBlendShapeChannelIndex(m, t);
        const auto dx = r.getBlendShapeTargetDeltaXs(m, t), dy = r.getBlendShapeTargetDeltaYs(m, t), dz = r.getBlendShapeTargetDeltaZs(m, t);
        const auto dv = r.getBlendShapeTargetVertexIndices(m, t);
        if (dv.size() == 0)
          continue;

        ++result.m_uiMorphTargets;

        // shaped positions and the polygons they touch
        touchedFaces.Clear();
        for (size_t i = 0; i < dv.size(); ++i)
        {
          if (dv[i] >= uiPositions)
            continue;
          morphedPos[dv[i]] = basePos[dv[i]] + plVec3(dx[i], dy[i], dz[i]);
          for (plUInt32 k = posFaceStart[dv[i]]; k < posFaceStart[dv[i] + 1]; ++k)
          {
            if (!faceTouched[posFaces[k]])
            {
              faceTouched[posFaces[k]] = true;
              touchedFaces.PushBack(posFaces[k]);
            }
          }
        }

        accumDelta.Clear();
        for (plUInt32 f : touchedFaces)
        {
          const plVec3 d = FaceNormal(morphedPos, f) - FaceNormal(basePos, f);
          for (plUInt32 i = faceStart[f]; i < faceStart[f + 1]; ++i)
          {
            plVec3* pAcc = nullptr;
            if (accumDelta.TryGetValue(faceVerts[i], pAcc))
              *pAcc += d;
            else
              accumDelta.Insert(faceVerts[i], d);
          }
          faceTouched[f] = false;
        }

        // one delta per layout vertex of every position whose position or smooth normal changes
        for (auto it : accumDelta)
        {
          const plUInt32 p = it.Key();
          plVec3 nBase = baseAccum[p];
          plVec3 nShaped = baseAccum[p] + it.Value();
          nBase.NormalizeIfNotZero(plVec3::MakeZero()).IgnoreResult();
          nShaped.NormalizeIfNotZero(plVec3::MakeZero()).IgnoreResult();

          plMeshDeformationData::MorphDelta delta;
          delta.m_vPosition = morphedPos[p] - basePos[p];
          delta.m_vNormal = nShaped - nBase;
          delta.m_uiChannel = uiChannel;
          if (delta.m_vPosition.GetLengthSquared() < 1e-14f && delta.m_vNormal.GetLengthSquared() < 1e-10f)
            continue;

          deformation.m_fMaxMorphOffset = plMath::Max(deformation.m_fMaxMorphOffset, delta.m_vPosition.GetLength());
          for (plUInt32 k = posVertStart[p]; k < posVertStart[p + 1]; ++k)
            perVertex[posVerts[k]].PushBack(delta);
        }

        for (size_t i = 0; i < dv.size(); ++i)
        {
          if (dv[i] < uiPositions)
            morphedPos[dv[i]] = basePos[dv[i]];
        }
      }
    }

    if (bAnyMorph)
    {
      deformation.m_MorphOffsets.Reserve(positions.GetCount() + 1);
      deformation.m_MorphOffsets.PushBack(0);
      for (plUInt32 v = 0; v < positions.GetCount(); ++v)
      {
        deformation.m_MorphDeltas.PushBackRange(perVertex[v]);
        deformation.m_MorphOffsets.PushBack(deformation.m_MorphDeltas.GetCount());
      }
      result.m_uiMorphDeltas = deformation.m_MorphDeltas.GetCount();
    }

    if (deformation.Validate(positions.GetCount(), boneToJoint.GetCount()).Failed())
    {
      plLog::Error("The DNA's skinning or blend shape data does not fit its meshes.");
      return PL_FAILURE;
    }
  }

  out_mesh.ComputeBounds();

  result.m_uiVertices = positions.GetCount();
  result.m_uiTriangles = indices.GetCount() / 3;
  result.m_uiBones = boneToJoint.GetCount();

  plLog::Info("DNA meshes: {} vertices, {} triangles, {} bones, up to {} influences ({} vertices with more than 4), {} morph targets ({} deltas)",
    result.m_uiVertices, result.m_uiTriangles, result.m_uiBones, result.m_uiMaxInfluences, result.m_uiVerticesOverFourInfluences, result.m_uiMorphTargets,
    result.m_uiMorphDeltas);

  if (out_pResult)
    *out_pResult = std::move(result);

  return PL_SUCCESS;
}
