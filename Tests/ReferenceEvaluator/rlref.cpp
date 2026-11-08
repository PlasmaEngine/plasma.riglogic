// Reference harness built only against pristine upstream OpenRigLogic.
// Usage:
//   rlref inspect <file.dna>
//   rlref eval <file.dna> <poses.txt> <out.bin> [lod]
// poses.txt: one pose per line: "<name> <rawControlName>=<value> ..." ("neutral" line has no assignments).
// out.bin: per pose: u32 nameLen, name, u32 jointCount, f32[...], u32 bsCount, f32[...], u32 amCount, f32[...]
#include <dna/BinaryStreamReader.h>
#include <riglogic/RigLogic.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

static const char* ArchetypeName(int v)
{
  static const char* names[] = {"asian", "black", "caucasian", "hispanic", "alien", "other"};
  return (v >= 0 && v < 6) ? names[v] : "?";
}

// The reader keeps a pointer to its stream: the stream is declared first so it is destroyed last.
struct LoadedDna
{
  rl4::ScopedPtr<rl4::FileStream> m_Stream;
  rl4::ScopedPtr<dna::BinaryStreamReader> m_Reader;

  dna::BinaryStreamReader* operator->() const { return m_Reader.get(); }
  dna::BinaryStreamReader* get() const { return m_Reader.get(); }
};

static LoadedDna Load(const char* path, dna::DataLayer layer)
{
  LoadedDna dna;
  dna.m_Stream = rl4::makeScoped<rl4::FileStream>(path, rl4::FileStream::AccessMode::Read, rl4::FileStream::OpenMode::Binary);
  dna.m_Reader = rl4::makeScoped<dna::BinaryStreamReader>(dna.m_Stream.get(), layer);
  dna.m_Reader->read();
  if (!rl4::Status::isOk())
  {
    std::printf("DNA read failed: %s\n", rl4::Status::get().message);
    std::exit(2);
  }
  return dna;
}

static int Inspect(const char* path)
{
  auto r = Load(path, dna::DataLayer::All);
  std::printf("name: %.*s\n", (int)r->getName().size(), r->getName().data());
  std::printf("archetype: %s gender: %d age: %u\n", ArchetypeName((int)r->getArchetype()), (int)r->getGender(), r->getAge());
  std::printf("fileFormatGeneration: %u version: %u\n", r->getFileFormatGeneration(), r->getFileFormatVersion());
  std::printf("translationUnit: %d (0=cm 1=m) rotationUnit: %d (0=deg 1=rad)\n", (int)r->getTranslationUnit(), (int)r->getRotationUnit());
  auto cs = r->getCoordinateSystem();
  std::printf("coordinateSystem: x=%d y=%d z=%d (0=left 1=right 2=up 3=down 4=front 5=back)\n", (int)cs.x, (int)cs.y, (int)cs.z);
  auto rs = r->getRotationSign();
  std::printf("rotationSequence: %d rotationSign: %d %d %d faceWinding: %d\n", (int)r->getRotationSequence(), (int)rs.x, (int)rs.y, (int)rs.z, (int)r->getFaceWindingOrder());
  std::printf("LODs: %u dbMaxLOD: %u dbComplexity: %.*s dbName: %.*s\n", r->getLODCount(), r->getDBMaxLOD(), (int)r->getDBComplexity().size(), r->getDBComplexity().data(), (int)r->getDBName().size(), r->getDBName().data());
  for (std::uint32_t i = 0; i < r->getMetaDataCount(); ++i)
  {
    auto k = r->getMetaDataKey(i);
    std::string key(k.data(), k.size());
    auto v = r->getMetaDataValue(key.c_str());
    std::printf("  meta %s = %.*s\n", key.c_str(), (int)v.size(), v.data());
  }
  std::printf("GUI controls: %u raw controls: %u PSD: %u joints: %u blendShapeChannels: %u animatedMaps: %u meshes: %u\n", r->getGUIControlCount(), r->getRawControlCount(), r->getPSDCount(), r->getJointCount(), r->getBlendShapeChannelCount(), r->getAnimatedMapCount(), r->getMeshCount());
  std::printf("jointGroups: %u ML types(neural nets): %u RBF solvers: %u twists: %u swings: %u\n", r->getJointGroupCount(), r->getNeuralNetworkCount(), r->getRBFSolverCount(), r->getTwistCount(), r->getSwingCount());
  for (std::uint16_t lod = 0; lod < r->getLODCount(); ++lod)
  {
    auto meshes = r->getMeshIndicesForLOD(lod);
    std::printf("LOD %u: joints %zu bs %zu am %zu meshes:", lod, r->getJointIndicesForLOD(lod).size(), r->getBlendShapeChannelIndicesForLOD(lod).size(), r->getAnimatedMapIndicesForLOD(lod).size());
    for (auto m : meshes)
      std::printf(" %u", m);
    std::printf("\n");
  }
  for (std::uint16_t m = 0; m < r->getMeshCount(); ++m)
  {
    auto n = r->getMeshName(m);
    std::printf("mesh %u %.*s: pos %u uv %u nrm %u layouts %u faces %u maxInfl %u skinW %u bsTargets %u\n", m, (int)n.size(), n.data(), r->getVertexPositionCount(m), r->getVertexTextureCoordinateCount(m), r->getVertexNormalCount(m), r->getVertexLayoutCount(m), r->getFaceCount(m), r->getMaximumInfluencePerVertex(m), r->getSkinWeightsCount(m), r->getBlendShapeTargetCount(m));
  }
  const std::uint16_t jc = r->getJointCount();
  for (std::uint16_t j = 0; j < jc && j < 12; ++j)
  {
    auto n = r->getJointName(j);
    auto t = r->getNeutralJointTranslation(j);
    auto rot = r->getNeutralJointRotation(j);
    std::printf("joint %u %.*s parent %u t(%g %g %g) r(%g %g %g)\n", j, (int)n.size(), n.data(), r->getJointParentIndex(j), t.x, t.y, t.z, rot.x, rot.y, rot.z);
  }
  for (std::uint16_t i = 0; i < r->getRawControlCount() && i < 8; ++i)
  {
    auto n = r->getRawControlName(i);
    std::printf("raw %u %.*s\n", i, (int)n.size(), n.data());
  }
  for (std::uint16_t i = 0; i < r->getAnimatedMapCount() && i < 8; ++i)
  {
    auto n = r->getAnimatedMapName(i);
    std::printf("am %u %.*s\n", i, (int)n.size(), n.data());
  }
  return 0;
}

static int Eval(const char* path, const char* posesPath, const char* outPath, int lod)
{
  // every behaviour layer the evaluator reads; learned behaviour is neither loaded nor evaluated
  auto r = Load(path, dna::DataLayer::RBFBehavior | dna::DataLayer::TwistSwingBehavior | dna::DataLayer::JointBehaviorMetadata);
  rl4::Configuration cfg;
  cfg.loadMachineLearnedBehavior = false;
  cfg.calculationType = rl4::CalculationType::Scalar;
  cfg.floatingPointType = rl4::FloatingPointType::Float;
  cfg.rotationType = rl4::RotationType::Quaternions;
  auto rigLogic = rl4::makeScoped<rl4::RigLogic>(r.get(), cfg);
  auto inst = rl4::makeScoped<rl4::RigInstance>(rigLogic.get());
  inst->setLOD((std::uint16_t)lod);

  std::map<std::string, std::uint16_t> rawIndex;
  for (std::uint16_t i = 0; i < r->getRawControlCount(); ++i)
  {
    auto n = r->getRawControlName(i);
    rawIndex[std::string(n.data(), n.size())] = i;
  }

  std::ifstream in(posesPath);
  std::ofstream out(outPath, std::ios::binary);
  std::string line;
  auto writeArr = [&](rl4::ConstArrayView<float> a)
  {
    std::uint32_t n = (std::uint32_t)a.size();
    out.write((const char*)&n, 4);
    out.write((const char*)a.data(), n * 4);
  };
  int poses = 0;
  while (std::getline(in, line))
  {
    if (line.empty() || line[0] == '#')
      continue;
    std::istringstream ls(line);
    std::string name, assign;
    ls >> name;
    // joint-rotation driver controls rest at the identity quaternion
    for (std::uint16_t i = 0; i < inst->getRawControlCount(); ++i)
    {
      auto n = r->getRawControlName(i);
      const bool bQw = n.size() > 3 && std::strncmp(n.data() + n.size() - 3, ".qw", 3) == 0;
      inst->setRawControl(i, bQw ? 1.0f : 0.0f);
    }
    while (ls >> assign)
    {
      auto eq = assign.find('=');
      auto it = rawIndex.find(assign.substr(0, eq));
      if (it == rawIndex.end())
      {
        std::printf("unknown raw control %s\n", assign.c_str());
        return 3;
      }
      inst->setRawControl(it->second, std::stof(assign.substr(eq + 1)));
    }
    rigLogic->calculate(inst.get());
    std::uint32_t nl = (std::uint32_t)name.size();
    out.write((const char*)&nl, 4);
    out.write(name.data(), nl);
    writeArr(inst->getJointOutputs());
    writeArr(inst->getBlendShapeOutputs());
    writeArr(inst->getAnimatedMapOutputs());
    ++poses;
  }
  std::printf("evaluated %d poses at LOD %d (scalar, float, quaternion, no ML)\n", poses, lod);
  return 0;
}

static int Weights(const char* path)
{
  auto r = Load(path, dna::DataLayer::All);
  for (std::uint16_t m = 0; m < r->getMeshCount(); ++m)
  {
    const std::uint32_t vc = r->getVertexPositionCount(m);
    std::uint32_t over4 = 0, over8 = 0;
    double maxDrop4 = 0, sumDrop4 = 0, maxDrop8 = 0;
    for (std::uint32_t v = 0; v < vc; ++v)
    {
      auto w = r->getSkinWeightsValues(m, v);
      std::vector<float> s(w.begin(), w.end());
      std::sort(s.begin(), s.end(), std::greater<float>());
      double total = 0, top4 = 0, top8 = 0;
      int nz = 0;
      for (size_t i = 0; i < s.size(); ++i)
      {
        total += s[i];
        if (s[i] > 0)
          ++nz;
        if (i < 4)
          top4 += s[i];
        if (i < 8)
          top8 += s[i];
      }
      if (nz > 4)
        ++over4;
      if (nz > 8)
        ++over8;
      const double d4 = total > 0 ? (total - top4) / total : 0;
      const double d8 = total > 0 ? (total - top8) / total : 0;
      maxDrop4 = std::max(maxDrop4, d4);
      maxDrop8 = std::max(maxDrop8, d8);
      sumDrop4 += d4;
    }
    auto n = r->getMeshName(m);
    std::printf("%.*s: verts %u >4infl %u (%.1f%%) >8infl %u maxDrop4 %.4f meanDrop4 %.6f maxDrop8 %.4f\n", (int)n.size(), n.data(), vc, over4, 100.0 * over4 / std::max(vc, 1u), over8, maxDrop4, sumDrop4 / std::max(vc, 1u), maxDrop8);
  }
  return 0;
}

static int Joints(const char* path)
{
  auto r = Load(path, dna::DataLayer::Behavior);
  std::vector<bool> driven(r->getJointCount(), false);
  for (std::uint16_t g = 0; g < r->getJointGroupCount(); ++g)
    for (auto j : r->getJointGroupJointIndices(g))
      driven[j] = true;
  for (std::uint16_t j = 0; j < r->getJointCount(); ++j)
  {
    auto n = r->getJointName(j);
    auto p = r->getJointName(r->getJointParentIndex(j));
    std::printf("%u\t%.*s\t%.*s\t%d\n", j, (int)n.size(), n.data(), (int)p.size(), p.data(), driven[j] ? 1 : 0);
  }
  for (std::uint16_t i = 0; i < r->getRawControlCount(); ++i)
  {
    auto n = r->getRawControlName(i);
    std::printf("RAW\t%u\t%.*s\n", i, (int)n.size(), n.data());
  }
  for (std::uint16_t i = 0; i < r->getGUIControlCount(); ++i)
  {
    auto n = r->getGUIControlName(i);
    std::printf("GUI\t%u\t%.*s\n", i, (int)n.size(), n.data());
  }
  for (std::uint16_t i = 0; i < r->getAnimatedMapCount(); ++i)
  {
    auto n = r->getAnimatedMapName(i);
    std::printf("AM\t%u\t%.*s\n", i, (int)n.size(), n.data());
  }
  return 0;
}

// Texture coordinates of a mesh region, as stored in the DNA: the mean UV of the vertices that are frontmost (largest z)
// in the upper and lower half of the mesh. For checking the V convention against a texture whose layout is known.
static int MeshUV(const char* path, std::uint16_t mesh)
{
  auto r = Load(path, dna::DataLayer::Geometry);
  if (mesh >= r->getMeshCount())
    return 1;

  auto name = r->getMeshName(mesh);
  const auto xs = r->getVertexPositionXs(mesh);
  const auto ys = r->getVertexPositionYs(mesh);
  const auto zs = r->getVertexPositionZs(mesh);
  const auto us = r->getVertexTextureCoordinateUs(mesh);
  const auto vs = r->getVertexTextureCoordinateVs(mesh);
  const auto posIdx = r->getVertexLayoutPositionIndices(mesh);
  const auto uvIdx = r->getVertexLayoutTextureCoordinateIndices(mesh);

  float yMin = 1e30f, yMax = -1e30f, zMax = -1e30f;
  for (std::size_t i = 0; i < ys.size(); ++i)
  {
    yMin = std::min(yMin, ys[i]);
    yMax = std::max(yMax, ys[i]);
    zMax = std::max(zMax, zs[i]);
  }
  const float yMid = 0.5f * (yMin + yMax);
  std::printf("mesh %u %.*s: %zu positions, %zu uvs, %zu layouts, y %.2f..%.2f, z max %.2f\n", mesh, (int)name.size(), name.data(), xs.size(), us.size(), posIdx.size(), yMin, yMax, zMax);

  for (int upper = 1; upper >= 0; --upper)
  {
    double su = 0, sv = 0;
    int n = 0;
    for (std::size_t l = 0; l < posIdx.size(); ++l)
    {
      const std::uint32_t p = posIdx[l];
      if ((ys[p] > yMid) != (upper == 1) || zs[p] < zMax - 0.4f)
        continue;
      su += us[uvIdx[l]];
      sv += vs[uvIdx[l]];
      ++n;
    }
    if (n > 0)
      std::printf("  %s front: %d layouts, mean uv (%.3f, %.3f)\n", upper ? "upper" : "lower", n, su / n, sv / n);
  }
  return 0;
}

// Every vertex layout of a mesh as "x y z u v", one per line, for working out how a texture maps onto it.
static int MeshDump(const char* path, std::uint16_t mesh)
{
  auto r = Load(path, dna::DataLayer::Geometry);
  if (mesh >= r->getMeshCount())
    return 1;

  const auto xs = r->getVertexPositionXs(mesh);
  const auto ys = r->getVertexPositionYs(mesh);
  const auto zs = r->getVertexPositionZs(mesh);
  const auto us = r->getVertexTextureCoordinateUs(mesh);
  const auto vs = r->getVertexTextureCoordinateVs(mesh);
  const auto posIdx = r->getVertexLayoutPositionIndices(mesh);
  const auto uvIdx = r->getVertexLayoutTextureCoordinateIndices(mesh);

  for (std::size_t l = 0; l < posIdx.size(); ++l)
    std::printf("%f %f %f %f %f\n", xs[posIdx[l]], ys[posIdx[l]], zs[posIdx[l]], us[uvIdx[l]], vs[uvIdx[l]]);
  return 0;
}

int main(int argc, char** argv)
{
  if (argc >= 4 && std::strcmp(argv[1], "meshdump") == 0)
    return MeshDump(argv[2], static_cast<std::uint16_t>(std::atoi(argv[3])));
  if (argc >= 4 && std::strcmp(argv[1], "meshuv") == 0)
    return MeshUV(argv[2], static_cast<std::uint16_t>(std::atoi(argv[3])));
  if (argc >= 3 && std::strcmp(argv[1], "joints") == 0)
    return Joints(argv[2]);
  if (argc >= 3 && std::strcmp(argv[1], "weights") == 0)
    return Weights(argv[2]);
  if (argc >= 3 && std::strcmp(argv[1], "inspect") == 0)
    return Inspect(argv[2]);
  if (argc >= 5 && std::strcmp(argv[1], "eval") == 0)
    return Eval(argv[2], argv[3], argv[4], argc >= 6 ? std::atoi(argv[5]) : 0);
  std::printf("usage: rlref inspect <dna> | rlref eval <dna> <poses> <out> [lod]\n");
  return 1;
}
