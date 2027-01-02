// CubeEvil4 Studio: RE4 Remake (RE Engine, PC) character mods onto Leon (wish of DevJunior, 20.11.2026: "Halo CE -
// Master Chief (Leon)", a Remake mod; "yes please" to reading such mods in the Studio). Included by
// studio_convert.cpp inside its anonymous namespace, after studio_dff.inc (DffMesh, kLeon, the GTA skins' way onto
// Leon, which these mods take too: their skeleton is the Remake's Leon, its bones renamed to a GTA ped's below).
//
// Read here (written from the file layouts, no code taken from other tools):
//  - .mesh.221108797 (the Remake's meshes): the header of that generation (names, the main mesh's LODs and groups,
//    the skeleton with its world matrices, the weighted bones' list), the first LOD of every group, the vertex
//    buffer by its elements (0 position 3 floats, 1 normal and tangent 2 x 4 signed bytes, 2 texture coordinates 2
//    halves, 4 weights 8 bone bytes + 8 weight bytes; the rest skipped), 16-bit triangle indices (32-bit too) relative
//    to each sub-mesh's first vertex. Streamed meshes (their data in a second file) are refused.
//  - .mdf2.32 (materials): per material its name and its textures by type; the colour map is the first of
//    BaseDielectricMap, BaseMetalMap, AlbedoMap, BaseAlphaMap, BaseMap (else one whose type says "Base" or "Albedo").
//  - .tex.143221013 (textures): the first level of the first image, BC1, BC2, BC3, BC7 (third_party/bcdec.h) or
//    8-bit RGBA, its rows padded to the file's scanline length; made opaque (the colour map's alpha says how metallic
//    it is). Without its colour map a material keeps its colour.
//
// Which meshes: those of Leon's own character folder cha0/cha000 (body, head pieces), else of the first folder
// with meshes; only meshes of at least 16 vertices (the mods empty the hair and the jacket with tiny meshes).

std::uint64_t le64(const Bytes &b, std::size_t p) { return std::uint64_t(le32(b, p)) | std::uint64_t(le32(b, p + 4)) << 32; }

float halfToFloat(std::uint16_t h) {
  const std::uint32_t s = std::uint32_t(h & 0x8000u) << 16, e = (h >> 10) & 31, m = h & 0x3FFu;
  std::uint32_t u;
  if (e == 0) {
    if (m == 0) {
      u = s;
    } else {  // a subnormal half: a normal float
      int ee = -1;
      std::uint32_t mm = m;
      do ++ee, mm <<= 1; while (!(mm & 0x400u));
      u = s | std::uint32_t(127 - 15 - ee) << 23 | (mm & 0x3FFu) << 13;
    }
  } else if (e == 31) {
    u = s | 0x7F800000u | m << 13;
  } else {
    u = s | (e + 127 - 15) << 23 | m << 13;
  }
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}

std::string lowerSlash(std::string s) {
  for (auto &c : s) c = c == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(c)));
  while (!s.empty() && s[0] == '/') s.erase(0, 1);
  return s;
}

std::string utf16At(const Bytes &b, std::size_t p) {
  std::string s;
  for (; p + 1 < b.size(); p += 2) {
    const unsigned c = unsigned(b[p] | b[p + 1] << 8);
    if (!c) break;
    s.push_back(c < 0x80 ? char(c) : '?');
  }
  return s;
}

// ---- textures ----------------------------------------------------------------------------------------------------

Rgba readReTex(const Bytes &b) {
  if (b.size() < 56 || le32(b, 0) != 0x00584554u) fail("not an RE Engine texture (.tex)");
  const int w = le16(b, 8), h = le16(b, 10);
  const unsigned format = le32(b, 16);
  if (w <= 0 || h <= 0 || w > 8192 || h > 8192) fail(fmt(".tex: %dx%d?", w, h));
  const std::size_t at = std::size_t(le64(b, 40)), scan = le32(b, 48);
  int block = 0;  // bytes per 4x4 block, 0: 8-bit RGBA pixels
  switch (format) {
  case 71: case 72: block = 8; break;           // BC1
  case 74: case 75: case 77: case 78: block = 16; break;  // BC2, BC3
  case 98: case 99: block = 16; break;          // BC7
  case 28: case 29: block = 0; break;           // R8G8B8A8
  default: fail(fmt(".tex: format %u is not read here", format));
  }
  Rgba img;
  img.w = w, img.h = h;
  img.px.assign(std::size_t(w) * std::size_t(h) * 4, 255);
  if (block == 0) {
    const std::size_t line = scan ? scan : std::size_t(w) * 4;
    if (at + line * std::size_t(h) > b.size()) fail(".tex: truncated");
    for (int y = 0; y < h; ++y)
      std::memcpy(&img.px[std::size_t(y) * std::size_t(w) * 4], &b[at + std::size_t(y) * line], std::size_t(w) * 4);
    return img;
  }
  const int bw = (w + 3) / 4, bh = (h + 3) / 4;
  const std::size_t line = scan ? scan : std::size_t(bw) * std::size_t(block);
  if (line < std::size_t(bw) * std::size_t(block) || at + line * std::size_t(bh) > b.size()) fail(".tex: truncated");
  std::uint8_t out[4 * 4 * 4];
  for (int by = 0; by < bh; ++by)
    for (int bx = 0; bx < bw; ++bx) {
      const std::uint8_t *src = &b[at + std::size_t(by) * line + std::size_t(bx) * std::size_t(block)];
      switch (format) {
      case 71: case 72: bcdec_bc1(src, out, 16); break;
      case 74: case 75: bcdec_bc2(src, out, 16); break;
      case 77: case 78: bcdec_bc3(src, out, 16); break;
      default: bcdec_bc7(src, out, 16); break;
      }
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
          const int px = bx * 4 + x, py = by * 4 + y;
          if (px < w && py < h) std::memcpy(&img.px[(std::size_t(py) * std::size_t(w) + std::size_t(px)) * 4], &out[(y * 4 + x) * 4], 4);
        }
    }
  return img;
}

// whether the hair layer `img` is far darker than the mod's main hair `main` (its mean brightness under 60 %)
bool darkerLayer(const Rgba &img, const Rgba &main) {
  auto lumOf = [](const Rgba &r) {
    double s = 0;
    std::size_t n = 0;
    for (std::size_t q = 0; q + 3 < r.px.size(); q += 4) s += 0.299 * r.px[q] + 0.587 * r.px[q + 1] + 0.114 * r.px[q + 2], ++n;
    return n ? s / double(n) : 0.0;
  };
  const double la = lumOf(img), lb = lumOf(main);
  return lb > 0.0 && la < 0.6 * lb;
}

// a material of hair or fur, by its name (English, German, Spanish). The Remake gives every material an opacity map, so the
// map alone says nothing (24.12.2026, the "Hound Wolf Canine" mod: its fur collar was left out as "the coat's inner shell",
// its helmet lightened as if it were hair)
bool hairName(const std::string &name) {
  std::string l = name;
  for (auto &c : l) c = char(std::tolower(static_cast<unsigned char>(c)));
  for (const char *w : {"hair", "haar", "fur", "fell", "pelo", "beard", "brow"})
    if (l.find(w) != std::string::npos) return true;
  return false;
}

// the colour of `img` where `atoc` (its red: the opacity, any size) says see-through: grown outwards from the opaque
// texels, pass by pass (an untouched rest: their mean). Whether any texel changed.
bool bleedHair(Rgba &img, const Rgba &atoc, bool roots) {
  if (img.w <= 0 || img.h <= 0 || atoc.w <= 0 || atoc.h <= 0) return false;
  const int w = img.w, h = img.h;
  std::vector<std::uint8_t> have(std::size_t(w) * std::size_t(h));
  std::size_t holes = 0;
  double sum[3] = {0, 0, 0};
  std::size_t full = 0;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int ax = int(std::int64_t(x) * atoc.w / w), ay = int(std::int64_t(y) * atoc.h / h);
      const bool on = atoc.px[(std::size_t(ay) * std::size_t(atoc.w) + std::size_t(ax)) * 4] >= 128;
      have[std::size_t(y) * std::size_t(w) + std::size_t(x)] = on ? 1 : 0;
      if (!on) {
        ++holes;
      } else {
        const std::uint8_t *c = &img.px[(std::size_t(y) * std::size_t(w) + std::size_t(x)) * 4];
        sum[0] += c[0], sum[1] += c[1], sum[2] += c[2], ++full;
      }
    }
  if (!holes || !full) return false;
  for (int pass = 0; pass < 64 && holes; ++pass) {
    std::vector<std::uint8_t> next = have;
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const std::size_t i = std::size_t(y) * std::size_t(w) + std::size_t(x);
        if (have[i]) continue;
        int acc[3] = {0, 0, 0}, n = 0;
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx) {
            const int nx = x + dx, ny = y + dy;
            if ((dx || dy) && nx >= 0 && ny >= 0 && nx < w && ny < h && have[std::size_t(ny) * std::size_t(w) + std::size_t(nx)]) {
              const std::uint8_t *c = &img.px[(std::size_t(ny) * std::size_t(w) + std::size_t(nx)) * 4];
              acc[0] += c[0], acc[1] += c[1], acc[2] += c[2], ++n;
            }
          }
        if (n) {
          for (int k = 0; k < 3; ++k) img.px[i * 4 + std::size_t(k)] = std::uint8_t(acc[k] / n);
          next[i] = 1;
          --holes;
        }
      }
    have.swap(next);
  }
  for (std::size_t i = 0; i < have.size(); ++i)
    if (!have[i])
      for (int k = 0; k < 3; ++k) img.px[i * 4 + std::size_t(k)] = std::uint8_t(sum[k] / double(full));
  if (!roots) return true;
  // the dark roots: the Remake lays its cards over each other half see-through and lights them its own way; drawn
  // opaque in the game's light the root ends of the top cards stood out as dark blocks. The brightness drawn 60 % of
  // the way to the hair's mean, the colour and the strands' fine contrast kept
  const double mean = (0.299 * sum[0] + 0.587 * sum[1] + 0.114 * sum[2]) / double(full);
  for (std::size_t i = 0; i < have.size(); ++i) {
    std::uint8_t *c = &img.px[i * 4];
    const double l = 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2];
    if (l < 1.0) {
      for (int k = 0; k < 3; ++k) c[k] = std::uint8_t(sum[k] / double(full));
      continue;
    }
    const double f = std::min(4.0, (l + (mean - l) * 0.6) / l);
    for (int k = 0; k < 3; ++k) c[k] = std::uint8_t(std::min(255.0, c[k] * f));
  }
  return true;
}


// (DevJunior, 09.12.2026: "que permita visualizar el color y escoger cuál es el que quieres para los trajes") about
// `most` pixels of a .tex's first level, spread over the picture (a block in every so many): the outfits' colours for
// the Studio's list without decoding a 4K picture whole
void sampleReTex(const Bytes &b, std::vector<std::array<std::uint8_t, 3>> &out, std::size_t most) {
  if (b.size() < 56 || le32(b, 0) != 0x00584554u) return;
  const int w = le16(b, 8), h = le16(b, 10);
  const unsigned format = le32(b, 16);
  if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return;
  const std::size_t at = std::size_t(le64(b, 40)), scan = le32(b, 48);
  int block = 0;
  switch (format) {
  case 71: case 72: block = 8; break;
  case 74: case 75: case 77: case 78: case 98: case 99: block = 16; break;
  case 28: case 29: block = 0; break;
  default: return;
  }
  if (block == 0) {
    const std::size_t line = scan ? scan : std::size_t(w) * 4;
    if (at + line * std::size_t(h) > b.size()) return;
    const std::size_t all = std::size_t(w) * std::size_t(h), step = std::max<std::size_t>(1, all / most);
    for (std::size_t i = 0; i < all; i += step) {
      const std::uint8_t *q = &b[at + (i / std::size_t(w)) * line + (i % std::size_t(w)) * 4];
      out.push_back({q[0], q[1], q[2]});
    }
    return;
  }
  const int bw = (w + 3) / 4, bh = (h + 3) / 4;
  const std::size_t line = scan ? scan : std::size_t(bw) * std::size_t(block);
  if (line < std::size_t(bw) * std::size_t(block) || at + line * std::size_t(bh) > b.size()) return;
  const std::size_t blocks = std::size_t(bw) * std::size_t(bh), step = std::max<std::size_t>(1, blocks * 4 / most);
  std::uint8_t px[4 * 4 * 4];
  for (std::size_t i = 0; i < blocks; i += step) {
    const std::size_t bx = i % std::size_t(bw), by = i / std::size_t(bw);
    const std::uint8_t *src = &b[at + by * line + bx * std::size_t(block)];
    switch (format) {
    case 71: case 72: bcdec_bc1(src, px, 16); break;
    case 74: case 75: bcdec_bc2(src, px, 16); break;
    case 77: case 78: bcdec_bc3(src, px, 16); break;
    default: bcdec_bc7(src, px, 16); break;
    }
    for (int k : {0, 5, 10, 15}) out.push_back({px[k * 4], px[k * 4 + 1], px[k * 4 + 2]});
  }
}

// ---- materials: name -> the colour map's path (lower case, '/', without ".tex") ------------------------------------

std::map<std::string, std::string> readMdf2(const Bytes &b) {
  std::map<std::string, std::string> out;
  if (b.size() < 16 || le32(b, 0) != 0x0046444Du) return out;  // "MDF\0"
  const unsigned count = le16(b, 6);
  static const char *const kColour[] = {"BaseDielectricMap", "BaseMetalMap", "AlbedoMap", "BaseAlphaMap", "BaseMap"};
  for (unsigned i = 0; i < count; ++i) {
    const std::size_t e = 16 + std::size_t(i) * 100;
    if (e + 100 > b.size()) break;
    const std::string name = utf16At(b, std::size_t(le64(b, e)));
    const unsigned textures = le32(b, e + 20);
    const std::size_t heads = std::size_t(le64(b, e + 60));
    std::string best;
    int rank = 99;
    for (unsigned t = 0; t < textures && heads + std::size_t(t + 1) * 32 <= b.size(); ++t) {
      const std::size_t h = heads + std::size_t(t) * 32;
      const std::string type = utf16At(b, std::size_t(le64(b, h))), path = utf16At(b, std::size_t(le64(b, h + 16)));
      if (path.empty() || path.find("systems/rendering/") != std::string::npos) continue;
      if (type == "AlphaTranslucentOcclusionCavityMap") {  // red: the opacity (hair cards)
        std::string a = lowerSlash(path);
        if (a.size() > 4 && a.compare(a.size() - 4, 4, ".tex") == 0) a.resize(a.size() - 4);
        out[name + "|atoc"] = a;
      }
      int r = 50;
      for (int k = 0; k < 5; ++k)
        if (type == kColour[k]) r = k;
      if (r == 50 && type.find("Base") == std::string::npos && type.find("Albedo") == std::string::npos) continue;
      if (r < rank) rank = r, best = path;
    }
    if (!best.empty()) {
      best = lowerSlash(best);
      if (best.size() > 4 && best.compare(best.size() - 4, 4, ".tex") == 0) best.resize(best.size() - 4);
      out[name] = best;
    }
  }
  return out;
}

// ---- meshes --------------------------------------------------------------------------------------------------------

struct ReMeshPart {
  std::vector<V3> pos, nrm;
  std::vector<std::array<double, 2>> uv;
  std::vector<std::array<unsigned, 4>> tris;  // a, b, c, the mesh's material
  std::vector<std::string> mats;              // the mesh's materials by name
  std::vector<std::array<std::uint8_t, 8>> bone;  // per vertex: skeleton bones
  std::vector<std::array<float, 8>> weight;
  std::vector<std::string> boneName;
  std::vector<int> boneParent;
  std::vector<V3> boneAt;
  std::vector<std::array<float, 12>> boneWorld;  // the bind pose in the world: 3 x 4 rows
};

ReMeshPart readReMesh(const Bytes &b) {
  if (b.size() < 0xB0 || le32(b, 0) != 0x4853454Du) fail("not an RE Engine mesh (.mesh)");  // "MESH"
  const unsigned nameCount = le16(b, 20);
  // the offsets of the 2022-2023 generation (Street Fighter 6, RE4 Remake): from 0x20
  const std::size_t oGroups = le64(b, 0x20), oSkeleton = le64(b, 0x68), oMatRemap = le64(b, 0x70),
                    oBoneRemap = le64(b, 0x78), oStreaming = le64(b, 0x88), oNames = le64(b, 0x90), oMesh = le64(b, 0x48);
  if (oStreaming && le32(b, oStreaming) != 0) fail(".mesh: its data is streamed from a second file (not read here)");
  std::vector<std::string> names(nameCount);
  for (unsigned i = 0; i < nameCount; ++i) {
    const std::size_t at = std::size_t(le64(b, oNames + std::size_t(i) * 8));
    std::size_t e = at;
    while (e < b.size() && b[e]) ++e;
    // (24.12.2026, the "Hound Wolf Canine" mod: "Körper_Mat" came out without its picture) in the .mdf2 the names are UTF-16,
    // here UTF-8 or a code page: a letter outside ASCII is one '?' in both (utf16At)
    for (std::size_t q = at; q < e; ++q) {
      if (b[q] < 0x80) names[i].push_back(char(b[q]));
      else if ((b[q] & 0xC0) != 0x80 || q == at || b[q - 1] < 0x80) names[i].push_back('?');
    }
  }
  ReMeshPart m;
  if (!oGroups || !oMesh) fail(".mesh: no main mesh");
  const unsigned lods = b[oGroups], materials = b[oGroups + 1], wide = b[oGroups + 6];
  if (!lods) fail(".mesh: no level of detail");
  for (unsigned i = 0; i < materials; ++i) m.mats.push_back(names.at(le16(b, oMatRemap + i * 2)));
  // the vertex buffer and its elements
  const std::size_t vElems = le64(b, oMesh), vBuf = le64(b, oMesh + 8);
  const std::size_t vSize = le32(b, oMesh + 28), nElems = le16(b, oMesh + 34);
  const std::size_t faceEnd = le32(b, oMesh + 36);  // the vertices and the triangles together
  const std::size_t fBuf = vBuf + vSize;
  std::size_t at[8] = {0};
  bool has[8] = {false};
  for (std::size_t i = 0; i < nElems; ++i) {
    const unsigned type = le16(b, vElems + i * 8);
    if (type < 8 && !has[type]) has[type] = true, at[type] = le32(b, vElems + i * 8 + 4);
  }
  if (!has[0]) fail(".mesh: no positions");
  const std::size_t total = ((has[1] && at[1] > at[0] ? at[1] : vSize) - at[0]) / 12;
  // the weighted bones: the skeleton's bones by the weights' numbers
  std::vector<int> weighted;
  if (oSkeleton) {
    const unsigned bones = le32(b, oSkeleton), remaps = le32(b, oSkeleton + 4);
    const std::size_t heads = le64(b, oSkeleton + 16), world = le64(b, oSkeleton + 32);
    for (unsigned i = 0; i < remaps; ++i) weighted.push_back(le16(b, oSkeleton + 48 + i * 2));
    weighted.push_back(0);  // one past the list: the root (some meshes weight it)
    for (unsigned i = 0; i < bones; ++i) {
      m.boneName.push_back(names.at(le16(b, oBoneRemap + i * 2)));
      m.boneParent.push_back(les16(b, heads + i * 16 + 2));
      const std::size_t w = world + std::size_t(i) * 64;
      m.boneAt.push_back({lef32(b, w + 48), lef32(b, w + 52), lef32(b, w + 56)});
      // column-major 4 x 4 (the RE Engine's): column c at w + 16 c; ours rows r = (m[0][r], m[1][r], m[2][r], m[3][r])
      std::array<float, 12> wm{};
      for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) wm[std::size_t(r * 4 + c)] = lef32(b, w + std::size_t(c * 16 + r * 4));
      m.boneWorld.push_back(wm);
    }
  }
  // every vertex the first LOD's groups use
  const std::size_t lod0 = le64(b, oGroups + 0x40);
  const unsigned groups = b[lod0];
  std::map<std::size_t, unsigned> taken;  // buffer vertex -> ours
  auto vertex = [&](std::size_t v) -> unsigned {
    auto it = taken.find(v);
    if (it != taken.end()) return it->second;
    if (v >= total) fail(".mesh: a triangle past the vertices");
    const unsigned k = unsigned(m.pos.size());
    taken.emplace(v, k);
    const std::size_t p = vBuf + at[0] + v * 12;
    m.pos.push_back({lef32(b, p), lef32(b, p + 4), lef32(b, p + 8)});
    if (has[1]) {
      const std::size_t q = vBuf + at[1] + v * 8;
      m.nrm.push_back(unit(V3{double(std::int8_t(b[q])) / 127.0, double(std::int8_t(b[q + 1])) / 127.0,
                              double(std::int8_t(b[q + 2])) / 127.0}));
    } else {
      m.nrm.push_back({0, 1, 0});
    }
    if (has[2]) {
      const std::size_t q = vBuf + at[2] + v * 4;
      m.uv.push_back({halfToFloat(le16(b, q)), halfToFloat(le16(b, q + 2))});
    } else {
      m.uv.push_back({0, 0});
    }
    std::array<std::uint8_t, 8> bi{};
    std::array<float, 8> bw{};
    if (has[4] && !weighted.empty()) {
      const std::size_t q = vBuf + at[4] + v * 16;
      for (int j = 0; j < 8; ++j) {
        const unsigned idx = b[q + std::size_t(j)];
        bi[std::size_t(j)] = std::uint8_t(idx < weighted.size() ? weighted[idx] : 0);
        bw[std::size_t(j)] = float(b[q + 8 + std::size_t(j)]) / 255.0f;
      }
    } else {
      bw[0] = 1;  // no weights: on the root
    }
    m.bone.push_back(bi), m.weight.push_back(bw);
    return k;
  };
  for (unsigned g = 0; g < groups; ++g) {
    const std::size_t go = le64(b, lod0 + 16 + g * 8);
    const unsigned subs = b[go + 1];
    for (unsigned s = 0; s < subs; ++s) {
      const std::size_t e = go + 16 + std::size_t(s) * 24;
      const unsigned mat = b[e], buffer = b[e + 2];
      const std::size_t faces = le32(b, e + 4), first = le32(b, e + 8), base = le32(b, e + 12);
      if (buffer != 0) continue;  // a streamed buffer
      for (std::size_t f = 0; f + 2 < faces; f += 3) {
        std::array<unsigned, 4> t{};
        for (int c = 0; c < 3; ++c) {
          const std::size_t i = first + f + std::size_t(c);
          const std::size_t idx = wide ? le32(b, fBuf + i * 4) : le16(b, fBuf + i * 2);
          if (fBuf + (i + 1) * (wide ? 4 : 2) > vBuf + faceEnd + 16) fail(".mesh: triangles past their buffer");
          t[std::size_t(c)] = vertex(base + idx);
        }
        t[3] = mat;
        m.tris.push_back(t);
      }
    }
  }
  return m;
}

// The Remake's bone names as a GTA ped's (kLeon): the bones the conversion turns and stretches; the rest keep their
// own names and move with their parent
const char *reBoneAsGta(const std::string &n) {
  static const std::pair<const char *, const char *> kMap[] = {
      {"Hip", "pelvis"},        {"Spine_1", "spine"},          {"Spine_2", "spine1"},         {"Neck_0", "neck"},
      {"Head", "head"},         {"L_Shoulder", "l clavicle"},  {"L_UpperArm", "l upperarm"},  {"L_Forearm", "l forearm"},
      {"L_Hand", "l hand"},     {"R_Shoulder", "r clavicle"},  {"R_UpperArm", "r upperarm"},  {"R_Forearm", "r forearm"},
      {"R_Hand", "r hand"},     {"L_Thigh", "l thigh"},        {"L_Shin", "l calf"},          {"L_Foot", "l foot"},
      {"L_Toe", "l toe0"},      {"R_Thigh", "r thigh"},        {"R_Shin", "r calf"},          {"R_Foot", "r foot"},
      {"R_Toe", "r toe0"},      {"root", "root"},
  };
  for (const auto &[re, gta] : kMap)
    if (n == re) return gta;
  return nullptr;
}

// The mod's files (their paths below natives/STM in lower case with '/', the variant's laid over the base) as one
// skinned mesh in the GTA skins' terms, and its textures
// The meshes of an RE4 Remake mod in one piece: a character's (`weapon` false: natives/.../character/ch/cha0/chaNNN,
// Leon's cha000 first) or a weapon's (true: .../character/wp/wpNN/wpNNNN; `want` that one, "" the first). A weapon
// keeps its muzzle bones (vfx_muzzle*, no vertex on them) for the placing.
// (DevJunior, 16.12.2026: "trae partes que no puedo desactivar desde ese momento para evitar errores") an outfit's
// pieces the user leaves out before converting: "<mesh file>" (all of it) or "<mesh file>|<material>", in small
// letters, the mesh file's name without its folders (cha000_20.mesh.221108797)
std::string rePieceKey(const std::string &path, const std::string &mat = "") {
  std::string k = path.substr(path.find_last_of('/') + 1);
  if (!mat.empty()) k += "|" + mat;
  for (auto &c : k) c = char(std::tolower(static_cast<unsigned char>(c)));
  return k;
}

// <name>.mesh.<version digits> and nothing after (16.12.2026)
bool reMeshFile(const std::string &path) {
  const auto dot = path.find(".mesh.");
  if (dot == std::string::npos || dot + 6 >= path.size()) return false;
  for (std::size_t i = dot + 6; i < path.size(); ++i)
    if (!std::isdigit(static_cast<unsigned char>(path[i]))) return false;
  return true;
}

DffMesh readReMod(const std::map<std::string, Bytes> &files, std::map<std::string, Rgba> &images,
                  std::vector<std::string> &notes, std::string &log, bool weapon = false, const std::string &want = "",
                  std::string *picked = nullptr, const std::set<std::string> *hide = nullptr,
                  std::vector<std::string> *pieces = nullptr, const std::string &variant = "",
                  const std::set<std::string> *only = nullptr) {
  // the meshes, by their character (weapon) folder
  std::map<std::string, std::vector<std::string>> byChar;
  for (const auto &[path, data] : files) {
    const auto dot = path.find(".mesh.");
    if (dot == std::string::npos) continue;
    // (16.12.2026, the Classic Ghost mod) only <name>.mesh.<version>: a mod's copies beside (.mesh.221108797.1, .2)
    // and its sources (.mesh.fbx) are no meshes of the game; read as well they drew the head twice over itself
    if (!reMeshFile(path)) continue;
    if (!weapon) {
      // character/ch/chaN/chaNNN: Leon 0, Ashley 1, Ada 2; (17.12.2026) chcN/chcNNN the enemies (chc000 Dr. Salvador)
      const auto ch = path.find("character/ch/ch");
      if (ch != std::string::npos && path.size() > ch + 24 && path[ch + 17] == '/')
        byChar[path.substr(ch + 18, 6)].push_back(path);
    } else {
      const auto wp = path.find("character/wp/wp");
      if (wp != std::string::npos && path.size() > wp + 24 && path[wp + 17] == '/') byChar[path.substr(wp + 18, 6)].push_back(path);
    }
  }
  if (byChar.empty())
    fail(weapon ? "no weapon meshes of the RE4 Remake (natives/STM/_Chainsaw/Character/wp/wpNN/wpNNNN/...)"
                : "no character meshes of the RE4 Remake (natives/STM/_Chainsaw/Character/ch/chaN/...)");
  // `want`: a folder (wp4000, cha101), or a character's first letters (cha0 Leon, cha1 Ashley, cha2 Ada): its NN0 first
  std::string chr;
  if (byChar.count(want)) {
    chr = want;
  } else if (!want.empty()) {
    for (const auto &[key, list] : byChar)
      if (key.compare(0, want.size(), want) == 0 && (chr.empty() || key.compare(4, 2, "00") == 0)) chr = key;
    if (chr.empty() && !weapon) {  // another character's outfit on this one
      chr = byChar.count("cha000") ? "cha000" : byChar.begin()->first;
      log += "no outfit of " + want + "... in the mod: " + chr + " (another character's) taken\n";
    }
    if (chr.empty()) fail("the mod has no meshes of " + want);
  } else {
    chr = byChar.count("cha000") ? "cha000" : byChar.begin()->first;
  }
  if (picked) *picked = chr;
  // (DevJunior, 16.12.2026, the Classic Ghost mod: cha000 the outfit, cha001 its jacket body, cha002 another body) a
  // costume asked by its folder (cha001) that has not all of the character's parts: the main costume's (chaN00) of
  // the parts it lacks (the head 10, the hair 20/21, the arms 50: the folder under it) come with it, as the Remake
  // puts its costumes together
  std::vector<std::string> meshes = byChar.at(chr);
  if (!weapon && chr.size() == 6 && chr.compare(4, 2, "00") != 0) {
    const std::string main = chr.substr(0, 4) + "00";
    auto partOf = [](const std::string &path) {  // character/ch/chaN/chaNNN/<part>/...
      const auto at = path.find("character/ch/ch");
      return at == std::string::npos || path.size() < at + 27 ? std::string() : path.substr(at + 25, 2);
    };
    std::set<std::string> own;
    for (const auto &path : meshes) own.insert(partOf(path));
    if (byChar.count(main))
      for (const auto &path : byChar.at(main))
        if (!own.count(partOf(path))) {
          meshes.push_back(path);
          log += "  " + path.substr(path.find_last_of('/') + 1) + ": " + main + "'s, " + chr + " has no part " +
                 partOf(path) + "\n";
        }
  }
  DffMesh m;
  std::map<std::string, unsigned> boneOf;  // by the Remake's name
  std::map<std::string, unsigned> matOf;   // by the colour map's path, or the material's name without one
  std::vector<std::string> used;
  for (const auto &path : meshes) {
    if (hide && hide->count(rePieceKey(path))) {
      log += "  " + path.substr(path.find_last_of('/') + 1) + ": left out (Convert: its piece off)\n";
      continue;
    }
    ReMeshPart p;
    try {
      p = readReMesh(files.at(path));
    } catch (const std::exception &e) {
      notes.push_back("  " + path + ": " + e.what() + " (left out)");
      continue;
    }
    if (p.pos.size() < 16) continue;  // an emptied piece (hair, jacket)
    // the pieces to pick from: each material with its triangles ("mesh|material|triangles")
    if (pieces) {
      std::vector<std::size_t> tri(p.mats.size(), 0);
      for (const auto &t : p.tris)
        if (t[3] < tri.size()) ++tri[t[3]];
      for (std::size_t i = 0; i < p.mats.size(); ++i)
        if (tri[i]) pieces->push_back(rePieceKey(path) + "|" + p.mats[i] + "|" + std::to_string(tri[i]));
      continue;
    }
    // its materials' colour maps: the .mdf2 beside it (the same name)
    std::map<std::string, std::string> colourOf;
    const std::string stem = path.substr(0, path.find(".mesh."));
    bool hasMdf2 = false;
    for (const auto &[fp, fd] : files)
      if (fp.compare(0, stem.size() + 6, stem + ".mdf2.") == 0) colourOf = readMdf2(fd), hasMdf2 = true;
    // (17.12.2026, DevJunior's "Sadist" for Dr. Salvador: chc000_10_72.mesh beside chc000_10_72_00.mdf2, the Remake's
    // first material set of a body named with _00) <stem>_00.mdf2 when there is no <stem>.mdf2
    if (!hasMdf2)
      for (const auto &[fp, fd] : files)
        if (fp.compare(0, stem.size() + 9, stem + "_00.mdf2.") == 0) colourOf = readMdf2(fd), hasMdf2 = true;
    // (16.12.2026) a colour variant the user picked: the Remake's other material sets of a mesh, <stem>b.mdf2 ...
    // (the game's costume colours), over the base one where the mod has it
    if (!variant.empty())
      for (const auto &[fp, fd] : files)
        if (fp.compare(0, stem.size() + variant.size() + 6, stem + variant + ".mdf2.") == 0) {
          colourOf = readMdf2(fd), hasMdf2 = true;
          log += "  " + path.substr(path.find_last_of('/') + 1) + ": colour variant " + variant + "\n";
        }
    // a mesh the mod ships without its materials draws with the game's own textures (the Claire outfit's head is
    // Ashley's): left out, the character's own part stays
    // (Mods, 26.11.2026, DevJunior's "Hybrid face" head: cha000_10.mesh with its face pictures, no .mdf2) a head
    // mesh without materials but with its face picture beside it (<stem>_face_albd): the face and the mouth on it,
    // the eyes dark (their pictures are the game's), the brows' and lashes' cards and the eyes' wet and shade layers
    // left out (the face picture has the brows painted)
    std::set<std::string> dropMat;
    if (hide)
      for (const auto &name : p.mats)
        if (hide->count(rePieceKey(path, name))) dropMat.insert(name);
    std::map<std::string, std::array<std::uint8_t, 4>> flatMat;
    if (!hasMdf2) {
      std::string face;
      for (const auto &[fp, fd] : files)
        if (fp.compare(0, stem.size() + 15, stem + "_face_albd.tex.") == 0) face = stem + "_face_albd";
      // (16.12.2026, the Hybrid face mod: cha000_10b_face_albd .. g) the face's colour variant picked
      if (!variant.empty())
        for (const auto &[fp, fd] : files)
          if (fp.compare(0, stem.size() + variant.size() + 15, stem + variant + "_face_albd.tex.") == 0) {
            face = stem + variant + "_face_albd";
            log += "  " + path.substr(path.find_last_of('/') + 1) + ": face variant " + variant + "\n";
          }
      if (face.empty()) {
        log += "  " + path.substr(path.find_last_of('/') + 1) + ": no materials in the mod (the game's own), left out\n";
        continue;
      }
      for (const auto &name : p.mats) {
        std::string n = name;
        for (auto &ch : n) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        if (n.find("face") != std::string::npos || n.find("mouth") != std::string::npos ||
            n.find("skin") != std::string::npos || n.find("head") != std::string::npos)
          colourOf[name] = face;
        else if (n.find("eye_inside") != std::string::npos || n.find("eyeball") != std::string::npos ||
                 n.find("iris") != std::string::npos)
          flatMat[name] = {58, 52, 48, 255};
        else
          dropMat.insert(name);
      }
      log += "  " + path.substr(path.find_last_of('/') + 1) + ": no materials in the mod: the face picture " + face +
             " on the face and the mouth, the eyes dark, the other layers left out\n";
    }
    std::vector<unsigned> matMap;
    for (const auto &name : p.mats) {
      std::string tex = colourOf.count(name) ? colourOf.at(name) : "";
      // (DevJunior, 20.12.2026, "OG Leon S. Kennedy": white forearms) a material its own .mdf2 leaves without a colour
      // map (cha000_50's "Arms") takes that of the same name in another of the mod's .mdf2 (cha000_00's: the skin)
      if (tex.empty())
        for (const auto &[fp, fd] : files) {
          if (fp.find(".mdf2.") == std::string::npos) continue;
          const auto other = readMdf2(fd);
          if (auto it = other.find(name); it != other.end()) {
            tex = it->second;
            break;
          }
        }
      // (DevJunior, 20.12.2026: dark steps in the "OG Leon S. Kennedy" hair) a hair layer (with an ATOC map) far darker
      // than the mod's main hair: the Remake's inner shell (Hair2, a 64 x 128 dark map), drawn see-through under the
      // cards there; opaque in the game it lay in the same place as the outer cards and came through in dark steps
      if (!tex.empty() && hairName(name) && colourOf.count(name + "|atoc"))
        for (const auto &[on, ot] : colourOf) {
          if (on == name || ot == tex || !hairName(on) || !colourOf.count(on + "|atoc")) continue;
          const Bytes *mine = nullptr, *other = nullptr;
          for (const auto &[fp, fd] : files) {
            if (fp.compare(0, tex.size() + 5, tex + ".tex.") == 0) mine = &fd;
            if (fp.compare(0, ot.size() + 5, ot + ".tex.") == 0) other = &fd;
          }
          if (!mine || !other) continue;
          try {
            if (darkerLayer(readReTex(*mine), readReTex(*other))) {
              dropMat.insert(name);
              const std::string note = "  " + name + ": a hair layer far darker than " + on + " (its inner shell): left out";
              if (std::find(notes.begin(), notes.end(), note) == notes.end()) notes.push_back(note);
            }
          } catch (const std::exception &) {
          }
          break;
        }
      // (17.12.2026, the "Leon Classic Shirt" mod) a stitching layer without a colour map (HolsterStitch_Mat: the
      // Remake draws its thread from the normal map alone): in a flat colour it ran as white piping along the seams
      if (tex.empty()) {
        std::string ln = name;
        for (auto &ch : ln) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        if (ln.find("stitch") != std::string::npos) dropMat.insert(name);
      }
      // (DevJunior, 20.12.2026, the "OG Leon S. Kennedy" mod: white arms, a white gun on the thigh) layers whose
      // picture the mod does not bring and the game draws otherwise: the eyes' wet, shadow and outer shells and the
      // lashes (grey sheets over the eyes; in that mod 28 000 triangles, so the arms were cut to a few hundred and
      // the skin's inner layer came through them white), and a weapon's own parts (wpNNNN: the game draws its guns)
      if (!tex.empty() && !images.count(tex)) {
        bool inMod = false;
        for (const auto &[fp, fd] : files)
          if (fp.compare(0, tex.size() + 5, tex + ".tex.") == 0) inMod = true;
        std::string ln = name;
        for (auto &ch : ln) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        const bool weaponMat = ln.size() > 6 && ln.compare(0, 2, "wp") == 0 && std::isdigit(static_cast<unsigned char>(ln[2]));
        if (!inMod && (ln.find("eyewet") != std::string::npos || ln.find("eyeao") != std::string::npos ||
                       ln.find("eyeout") != std::string::npos || ln.find("lash") != std::string::npos || weaponMat)) {
          dropMat.insert(name);
          const std::string note = "  " + name + ": its picture " + tex + " is not in the mod: left out (the game draws it otherwise)";
          if (std::find(notes.begin(), notes.end(), note) == notes.end()) notes.push_back(note);
        }
      }
      const std::string key = tex.empty() ? "material " + name : tex;
      // (DevJunior, 01.01.2027: one piece of a mod not converted yet) the pieces picked apart from the rest, which is
      // read only to measure the body with
      const bool keep = !only || only->count(rePieceKey(path, name));
      const std::string apart = keep ? key : "\x01" + key;
      auto it = matOf.find(apart);
      if (it == matOf.end()) {
        it = matOf.emplace(apart, unsigned(m.matTex.size())).first;
        if (only) m.matKeep.push_back(keep ? 1 : 0);
        m.matTex.push_back(key);
        m.matColour.push_back(flatMat.count(name) ? flatMat.at(name) : std::array<std::uint8_t, 4>{160, 160, 160, 255});
        m.matName.push_back(name);
        notes.push_back("  material " + name + ": " + (tex.empty() ? std::string("no colour map") : tex));
        if (!tex.empty() && !images.count(key)) {
          bool found = false;
          for (const auto &[fp, fd] : files)
            if (fp.compare(0, tex.size() + 5, tex + ".tex.") == 0) {
              try {
                Rgba img = readReTex(fd);
                // the colour maps' alpha is no opacity (BaseDielectricMap: how metallic; the opacity is in the ATOC
                // map): opaque, or the blending of the downscale and the game would eat the armour (seen in the
                // Studio's view: a camouflage)
                for (std::size_t q = 3; q < img.px.size(); q += 4) img.px[q] = 255;
                // (DevJunior, 20.12.2026: black blocks in the "OG Leon S. Kennedy" hair) a hair card's see-through part
                // (its ATOC map's red under half) carries black in the colour map: drawn opaque it showed as black
                // patches. Those texels take the colour of the nearest hair (grown outwards from it), still opaque
                if (auto at = colourOf.find(name + "|atoc"); at != colourOf.end())
                  for (const auto &[ap, ad] : files)
                    if (ap.compare(0, at->second.size() + 5, at->second + ".tex.") == 0) {
                      try {
                        const Rgba a = readReTex(ad);
                        const bool hair = hairName(name);
                        // fur is a few loose tufts over a coat, not a head's closed layers: cut out by its opacity map, the
                        // strands widened (they are a texel wide and would be gone in a small picture)
                        std::string low = name;
                        for (auto &c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
                        const bool fur = low.find("fur") != std::string::npos || low.find("fell") != std::string::npos;
                        if (bleedHair(img, a, hair))
                          notes.push_back("  " + name + (hair ? ": the hair's see-through parts coloured as the hair, its dark roots lightened"
                                                              : ": the see-through parts of its picture coloured as their surroundings"));
                        if (fur && a.w > 0 && a.h > 0) {
                          const int reach = std::max(1, img.w / 512);
                          for (int y = 0; y < img.h; ++y)
                            for (int x = 0; x < img.w; ++x) {
                              int most = 0;
                              for (int d = -reach; d <= reach; ++d) {
                                const int sx = std::min(std::max(x + d, 0), img.w - 1);
                                const int ax = int(std::int64_t(sx) * a.w / img.w), ay = int(std::int64_t(y) * a.h / img.h);
                                most = std::max<int>(most, a.px[(std::size_t(ay) * std::size_t(a.w) + std::size_t(ax)) * 4]);
                              }
                              img.px[(std::size_t(y) * std::size_t(img.w) + std::size_t(x)) * 4 + 3] = std::uint8_t(std::min(255, most * 2));
                            }
                          // (near black with a cast: lightened, the cast came out as a colour)
                          for (std::size_t q = 0; q + 3 < img.px.size(); q += 4) {
                            const double l = 0.299 * img.px[q] + 0.587 * img.px[q + 1] + 0.114 * img.px[q + 2];
                            for (std::size_t k = 0; k < 3; ++k) img.px[q + k] = std::uint8_t(l + (img.px[q + k] - l) * 0.2);
                          }
                          notes.push_back("  " + name + ": fur, cut out by its opacity map");
                        }
                      } catch (const std::exception &e) {
                        notes.push_back("  " + ap + ": " + e.what());
                      }
                      break;
                    }
                images[key] = std::move(img);
                found = true;
              } catch (const std::exception &e) {
                notes.push_back("  " + fp + ": " + e.what());
              }
              break;
            }
          if (!found) {
            // (17.12.2026, DevJunior: the "Leon Classic Shirt" mod, whose bare arms draw with the game's own
            // cha000_00_upperbody_albd) a skin material without its picture: a skin tone, not grey
            std::string ln = name;
            for (auto &ch : ln) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            const bool skinMat = ln.find("skin") != std::string::npos;
            if (skinMat) m.matColour.back() = {172, 124, 104, 255};  // (17.12.2026: 188,148,124 came out yellow in the game's light)
            notes.push_back("  " + name + ": its texture " + tex + " is not in the mod (" + (skinMat ? "skin tone" : "grey") +
                            ")");
          }
        }
      }
      matMap.push_back(it->second);
    }
    for (std::size_t i = 0; i < p.mats.size(); ++i) {
      if (dropMat.count(p.mats[i])) continue;
      std::size_t n = 0;
      for (const auto &t : p.tris) n += t[3] == i ? 1 : 0;
      if (n) m.looks.push_back({path.substr(path.find_last_of('/') + 1) + "|" + p.mats[i], n, matMap[i]});
    }
    // its bones into the shared list (by name; the first mesh's place wins): those its vertices hang on, the ones
    // the conversion turns, and their parents (a head's face rig has hundreds no vertex uses)
    // a real face (Ashley's head: 231 bones) rigs its skin to hundreds of face bones the disc has no use for: those
    // under the head (not a bone the conversion knows) hand their vertices to the head
    if (!weapon) {
      int head = -1;
      for (std::size_t i = 0; i < p.boneName.size(); ++i)
        if (p.boneName[i] == "Head") head = int(i);
      if (head >= 0) {
        std::vector<int> to(p.boneName.size(), -1);
        for (std::size_t i = 0; i < p.boneName.size(); ++i) {
          if (int(i) == head || reBoneAsGta(p.boneName[i])) continue;
          for (int q = p.boneParent[i], hops = 0; q >= 0 && std::size_t(q) < p.boneName.size() && hops < 256;
               q = p.boneParent[std::size_t(q)], ++hops)
            if (q == head) {
              to[i] = head;
              break;
            }
        }
        std::size_t moved = 0;
        for (std::size_t v = 0; v < p.pos.size(); ++v) {
          auto &bv = p.bone[v];
          auto &wv = p.weight[v];
          for (std::size_t j = 0; j < 8; ++j)
            if (bv[j] < to.size() && to[bv[j]] >= 0 && wv[j] > 0)
              bv[j] = static_cast<std::remove_reference_t<decltype(bv[j])>>(to[bv[j]]), ++moved;
          for (std::size_t j = 0; j < 8; ++j)  // one weight per bone
            for (std::size_t k = j + 1; k < 8; ++k)
              if (wv[j] > 0 && wv[k] > 0 && bv[k] == bv[j]) wv[j] += wv[k], wv[k] = 0;
        }
        if (moved) log += fmt("  %s: %zu weights of face bones on the head\n", path.c_str(), moved);
      }
    }
    std::vector<char> need(p.boneName.size(), 0);
    for (std::size_t v = 0; v < p.pos.size(); ++v)
      for (int j = 0; j < 8; ++j)
        if (p.weight[v][std::size_t(j)] > 0 && p.bone[v][std::size_t(j)] < need.size()) need[p.bone[v][std::size_t(j)]] = 1;
    for (std::size_t i = 0; i < p.boneName.size(); ++i)
      if (weapon ? p.boneName[i].rfind("vfx_muzzle", 0) == 0 : reBoneAsGta(p.boneName[i]) != nullptr) need[i] = 1;
    for (std::size_t i = 0; i < p.boneName.size(); ++i)
      if (need[i])
        for (int q = p.boneParent[i], hops = 0; q >= 0 && std::size_t(q) < need.size() && hops < 256; q = p.boneParent[std::size_t(q)], ++hops)
          need[std::size_t(q)] = 1;
    std::vector<unsigned> boneMap(p.boneName.size(), 0);
    for (std::size_t i = 0; i < p.boneName.size(); ++i) {
      if (!need[i]) continue;
      const std::string &n = p.boneName[i];
      auto it = boneOf.find(n);
      if (it == boneOf.end()) {
        it = boneOf.emplace(n, unsigned(m.boneName.size())).first;
        const char *gta = weapon ? nullptr : reBoneAsGta(n);
        m.boneName.push_back(gta ? gta : n);
        m.boneAt.push_back(p.boneAt[i]);
        m.boneParent.push_back(-1);
        m.boneRe.push_back(n);
        m.boneWorld.push_back(i < p.boneWorld.size() ? p.boneWorld[i] : std::array<float, 12>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0});
      }
      boneMap[i] = it->second;
    }
    for (std::size_t i = 0; i < p.boneName.size(); ++i)
      if (need[i] && p.boneParent[i] >= 0 && std::size_t(p.boneParent[i]) < p.boneName.size() && m.boneParent[boneMap[i]] < 0 &&
          boneMap[std::size_t(p.boneParent[i])] != boneMap[i])
        m.boneParent[boneMap[i]] = int(boneMap[std::size_t(p.boneParent[i])]);
    if (m.boneName.size() > 255) fail("more than 255 bones in the mod's meshes");
    // its vertices and triangles
    const unsigned first = unsigned(m.pos.size());
    for (std::size_t v = 0; v < p.pos.size(); ++v) {
      m.pos.push_back(p.pos[v]), m.nrm.push_back(p.nrm[v]), m.uv.push_back(p.uv[v]);
      // the 4 heaviest of its 8 weights
      std::array<int, 8> order{0, 1, 2, 3, 4, 5, 6, 7};
      std::stable_sort(order.begin(), order.end(), [&](int a, int c) { return p.weight[v][std::size_t(a)] > p.weight[v][std::size_t(c)]; });
      std::array<std::uint8_t, 4> bi{};
      std::array<float, 4> bw{};
      float sum = 0;
      for (int j = 0; j < 4; ++j) {
        const int k = order[std::size_t(j)];
        const unsigned sb = p.bone[v][std::size_t(k)];
        bi[std::size_t(j)] = std::uint8_t(sb < boneMap.size() ? boneMap[sb] : 0);
        bw[std::size_t(j)] = p.weight[v][std::size_t(k)];
        sum += bw[std::size_t(j)];
      }
      if (sum <= 0) bw = {1, 0, 0, 0}, sum = 1;
      for (auto &x : bw) x /= sum;
      m.bone.push_back(bi), m.weight.push_back(bw);
    }
    for (const auto &t : p.tris)
      if (t[3] >= p.mats.size() || !dropMat.count(p.mats[t[3]]))
        m.tris.push_back({t[0] + first, t[1] + first, t[2] + first, matMap.at(t[3])});
    used.push_back(fmt("%s (%zu vertices, %zu triangles)", path.substr(path.find_last_of('/') + 1).c_str(), p.pos.size(),
                       p.tris.size()));
  }
  if (m.pos.empty()) fail("the mod's meshes of " + chr + " are empty");
  // (17.12.2026, the "Leon Classic Shirt" mod) a skin material drawn with the game's own picture the mod lacks
  // (Skin_Mat, cha000_00_upperbody_albd: the bare arms and the shoulder harness in one picture): the arms keep the skin
  // tone, its triangles on the trunk (the harness's leather) a dark brown
  if (!weapon) {
    auto low = [](std::string x) {
      for (auto &ch : x) ch = char(std::tolower(static_cast<unsigned char>(ch)));
      return x;
    };
    auto limb = [&](unsigned b) {
      if (b >= m.boneName.size()) return false;
      const std::string n = low(m.boneName[b]);
      for (const char *k : {"arm", "hand", "palm", "wrist", "elbow", "thumb", "index", "middle", "ring", "pinky"})
        if (n.find(k) != std::string::npos) return true;
      return false;
    };
    // a leather picture (17.12.2026): the colour r, g, b with a fine grain, darker creases and worn lighter patches,
    // the same however the UVs lie (tiles over 128)
    auto leatherPicture = [](double r, double g, double b) {
        Rgba img;
        img.w = img.h = 128;
        img.px.assign(128 * 128 * 4, 255);
        auto hash = [](int x, int y, int s) {
          unsigned h = unsigned(x) * 374761393u + unsigned(y) * 668265263u + unsigned(s) * 2246822519u;
          h = (h ^ (h >> 13)) * 1274126177u;
          return double((h ^ (h >> 16)) & 0xFFFF) / 65535.0;
        };
        auto noise = [&](double x, double y, int cell, int s) {  // value noise, wrapping over 128
          const int n = 128 / cell;
          const int x0 = int(x / cell), y0 = int(y / cell);
          const double fx = x / cell - x0, fy = y / cell - y0;
          const double sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
          auto v = [&](int a, int b) { return hash(((a % n) + n) % n, ((b % n) + n) % n, s); };
          return (v(x0, y0) * (1 - sx) + v(x0 + 1, y0) * sx) * (1 - sy) + (v(x0, y0 + 1) * (1 - sx) + v(x0 + 1, y0 + 1) * sx) * sy;
        };
        for (int y = 0; y < 128; ++y)
          for (int x = 0; x < 128; ++x) {
            const double wear = noise(x, y, 32, 1), grain = noise(x, y, 4, 2), fine = hash(x, y, 3);
            const double crease = std::abs(noise(x, y, 16, 4) - 0.5) < 0.04 ? 0.7 : 1.0;
            const double k = (0.72 + 0.4 * wear + 0.16 * grain + 0.08 * fine) * crease;
            std::uint8_t *o = &img.px[std::size_t(y * 128 + x) * 4];
            o[0] = std::uint8_t(std::min(255.0, r * k)), o[1] = std::uint8_t(std::min(255.0, g * k)),
            o[2] = std::uint8_t(std::min(255.0, b * k));
          }
        return img;
    };
    auto handBone = [&](unsigned b) {
      if (b >= m.boneName.size()) return false;
      const std::string n = low(m.boneName[b]);
      for (const char *k : {"hand", "palm", "thumb", "index", "middle", "ring", "pinky"})
        if (n.find(k) != std::string::npos) return true;
      return false;
    };
    const std::size_t mats = m.matTex.size();
    long leather = -1, glove = -1;
    std::size_t moved = 0, gloved = 0;
    for (auto &t : m.tris) {
      const unsigned mi = t[3];
      if (mi >= mats || images.count(m.matTex[mi]) || low(m.matName[mi]).find("skin") == std::string::npos) continue;
      int onLimb = 0, onHand = 0;
      for (int c = 0; c < 3; ++c)
        onLimb += limb(m.bone[t[std::size_t(c)]][0]) ? 1 : 0, onHand += handBone(m.bone[t[std::size_t(c)]][0]) ? 1 : 0;
      // (17.12.2026, DevJunior: "los brazos tienen huecos": Leon's short gloves on the Remake's arms left a torn gap at
      // the wrist) the hands of a skin material without its picture: black leather gloves of the model itself
      if (onHand >= 2) {
        if (glove < 0) {
          glove = long(m.matTex.size());
          m.matTex.push_back("material " + m.matName[mi] + " (gloves)");
          m.matColour.push_back({30, 30, 32, 255});
          m.matName.push_back(m.matName[mi] + " (gloves)");
          if (!m.matKeep.empty()) m.matKeep.push_back(m.matKeep[mi]);
          images[m.matTex.back()] = leatherPicture(34, 33, 36);
        }
        t[3] = unsigned(glove), ++gloved;
        continue;
      }
      if (onLimb >= 2) continue;
      if (leather < 0) {
        leather = long(m.matTex.size());
        m.matTex.push_back("material " + m.matName[mi] + " (trunk)");
        m.matColour.push_back({74, 50, 36, 255});
        m.matName.push_back(m.matName[mi] + " (trunk)");
        if (!m.matKeep.empty()) m.matKeep.push_back(m.matKeep[mi]);
        // (17.12.2026, DevJunior: "el arnés no se ve bien", flat brown) a leather picture instead of the flat colour
        images[m.matTex.back()] = leatherPicture(92, 58, 38);
      }
      t[3] = unsigned(leather), ++moved;
    }
    if (moved) log += fmt("  %zu triangles of a skin material without its picture on the trunk: leather brown\n", moved);
    if (gloved) log += fmt("  %zu triangles of it on the hands: black leather gloves\n", gloved);
  }
  std::string list;
  for (const auto &u : used) list += (list.empty() ? "" : ", ") + u;
  log += std::string("RE4 Remake mod, ") + (weapon ? "weapon " : "character ") + chr + ": " + list + "\n";
  return m;
}
