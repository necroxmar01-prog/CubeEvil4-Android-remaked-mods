// The remake branch of the mods (DevJunior, 20.12.2026: "con los modelos del remake que vengan de la herramienta no se
// haga conversor de huesos pero si su respectiva optimización"; port/docs/remake-leon-plan.md): an RE4 Remake model
// kept on its own skeleton, only made lighter, written as leon/remake.dat for runtime/remake_leon.cpp ("Leon visual
// del Remake"). No bone is turned, stretched or renamed; the game draws it with the remake's own clips.
//
// leon/remake.dat, little-endian (the runtime's own byte order; no disc data):
//   0   "RLD1", u32 version 1, u32 bones, vertices, triangles, materials, textures, u32 offsets of the bones, the
//       vertices, the triangles, the materials, the textures (all from the file's start, 32-aligned)
//   bones (112 bytes each): char name[60], s32 parent (-1 none; parents before children), f32 world[12] (the bind
//       pose in the world, 3 x 4 rows, metres; +y up, +z forward as the game's)
//   vertices (40 bytes each): f32 pos[3], nrm[3], uv[2] (metres, the bind pose), u8 bone[4], u8 weight[4] (sum 255)
//   triangles (16 bytes each): u32 a, b, c, material (sorted by material)
//   materials (4 bytes each): s32 texture (-1 none)
//   textures: u16 width, height, u32 bytes, then the GameCube's CMPR picture (32-aligned)

Bytes buildRemakeLeon(const DffMesh &m, const std::map<std::string, Rgba> &images, int maxTex, std::string &log) {
  const std::size_t nb = m.boneName.size(), nv = m.pos.size();
  if (!nb || !nv) fail("the remake model has no skeleton or no vertices");
  if (m.boneRe.size() != nb || m.boneWorld.size() != nb) fail("the remake model's skeleton was not read whole");
  // parents before children (the runtime poses the bones in one pass)
  std::vector<int> order, placed(nb, -1);
  for (int round = 0; order.size() < nb && round < 512; ++round)
    for (std::size_t i = 0; i < nb; ++i)
      if (placed[i] < 0 && (m.boneParent[i] < 0 || placed[std::size_t(m.boneParent[i])] >= 0))
        placed[i] = int(order.size()), order.push_back(int(i));
  if (order.size() != nb) fail("the remake model's skeleton has a loop");
  // the triangles by material, the degenerate ones out
  std::vector<std::array<unsigned, 4>> tris;
  for (const auto &t : m.tris)
    if (t[0] != t[1] && t[1] != t[2] && t[0] != t[2]) tris.push_back(t);
  std::stable_sort(tris.begin(), tris.end(), [](const auto &a, const auto &b) { return a[3] < b[3]; });
  // only the vertices the kept triangles use (the left-out layers' ones are skinned for nothing otherwise)
  std::vector<int> vmap(nv, -1);
  std::vector<unsigned> keep;
  for (auto &t : tris)
    for (int k = 0; k < 3; ++k) {
      unsigned &v = t[std::size_t(k)];
      if (vmap[v] < 0) vmap[v] = int(keep.size()), keep.push_back(v);
      v = unsigned(vmap[v]);
    }
  // the textures: each picture once, at most maxTex a side (power of two sides; the GameCube's largest is 1024)
  std::vector<int> matTex(m.matTex.size(), -1);
  std::vector<std::string> texName;
  std::vector<Bytes> texData;
  std::vector<std::array<int, 2>> texSize;
  for (std::size_t i = 0; i < m.matTex.size(); ++i) {
    const std::string &name = m.matTex[i];
    if (!images.count(name)) continue;
    auto it = std::find(texName.begin(), texName.end(), name);
    if (it != texName.end()) {
      matTex[i] = int(it - texName.begin());
      continue;
    }
    const Rgba &img = images.at(name);
    const int lim = std::min(1024, std::max(8, maxTex));
    const double sc = std::min(1.0, double(lim) / double(std::max(img.w, img.h)));
    const int tw = std::max(8, 1 << int(pyround(std::log2(std::max(1.0, img.w * sc)))));
    const int th = std::max(8, 1 << int(pyround(std::log2(std::max(1.0, img.h * sc)))));
    matTex[i] = int(texName.size());
    texName.push_back(name);
    texData.push_back(encCmpr(resize(img, tw, th)));
    texSize.push_back({tw, th});
    log += fmt("  texture %zu: %s %dx%d -> %dx%d\n", texName.size() - 1, name.c_str(), img.w, img.h, tw, th);
  }
  Bytes out;
  auto align = [&]() {
    while (out.size() & 31) out.push_back(0);
  };
  auto u32le = [&](std::uint32_t v) {
    for (int k = 0; k < 4; ++k) out.push_back(std::uint8_t(v >> (8 * k)));
  };
  auto f32le = [&](float f) {
    std::uint32_t v;
    std::memcpy(&v, &f, 4);
    u32le(v);
  };
  out.insert(out.end(), {'R', 'L', 'D', '1'});
  u32le(1), u32le(std::uint32_t(nb)), u32le(std::uint32_t(keep.size())), u32le(std::uint32_t(tris.size())),
      u32le(std::uint32_t(m.matTex.size())), u32le(std::uint32_t(texName.size()));
  const std::size_t offs = out.size();
  for (int k = 0; k < 5; ++k) u32le(0);
  auto patch = [&](int k) {
    align();
    const std::uint32_t at = std::uint32_t(out.size());
    for (int j = 0; j < 4; ++j) out[offs + std::size_t(k) * 4 + std::size_t(j)] = std::uint8_t(at >> (8 * j));
  };
  patch(0);
  for (int bi : order) {
    const std::size_t i = std::size_t(bi);
    char name[60] = {};
    std::snprintf(name, sizeof name, "%s", m.boneRe[i].c_str());
    out.insert(out.end(), name, name + 60);
    u32le(std::uint32_t(m.boneParent[i] < 0 ? -1 : placed[std::size_t(m.boneParent[i])]));
    for (float f : m.boneWorld[i]) f32le(f);
  }
  patch(1);
  for (unsigned v : keep) {
    for (int k = 0; k < 3; ++k) f32le(float(k == 0 ? m.pos[v].x : k == 1 ? m.pos[v].y : m.pos[v].z));
    for (int k = 0; k < 3; ++k) f32le(float(k == 0 ? m.nrm[v].x : k == 1 ? m.nrm[v].y : m.nrm[v].z));
    f32le(float(m.uv[v][0])), f32le(float(m.uv[v][1]));
    // the 4 weights as bytes summing to 255 (the largest takes the rounding)
    std::array<int, 4> w{};
    int sum = 0, big = 0;
    for (int k = 0; k < 4; ++k) {
      w[std::size_t(k)] = int(pyround(double(m.weight[v][std::size_t(k)]) * 255.0));
      sum += w[std::size_t(k)];
      if (w[std::size_t(k)] > w[std::size_t(big)]) big = k;
    }
    w[std::size_t(big)] += 255 - sum;
    for (int k = 0; k < 4; ++k) out.push_back(std::uint8_t(placed[m.bone[v][std::size_t(k)] < nb ? m.bone[v][std::size_t(k)] : 0]));
    for (int k = 0; k < 4; ++k) out.push_back(std::uint8_t(std::clamp(w[std::size_t(k)], 0, 255)));
  }
  patch(2);
  for (const auto &t : tris) u32le(t[0]), u32le(t[1]), u32le(t[2]), u32le(t[3]);
  patch(3);
  for (int t : matTex) u32le(std::uint32_t(t));
  patch(4);
  for (std::size_t i = 0; i < texName.size(); ++i) {
    out.push_back(std::uint8_t(texSize[i][0])), out.push_back(std::uint8_t(texSize[i][0] >> 8));
    out.push_back(std::uint8_t(texSize[i][1])), out.push_back(std::uint8_t(texSize[i][1] >> 8));
    u32le(std::uint32_t(texData[i].size()));
    align();
    out.insert(out.end(), texData[i].begin(), texData[i].end());
    align();
  }
  log += fmt("leon/remake.dat: %zu bones (the remake's own), %zu vertices, %zu triangles, %zu materials, %zu textures, "
             "%zu bytes\n", nb, keep.size(), tris.size(), m.matTex.size(), texName.size(), out.size());
  return out;
}
