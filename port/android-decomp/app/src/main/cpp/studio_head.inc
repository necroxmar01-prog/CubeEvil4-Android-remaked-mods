// CubeEvil4 Studio's model editor: room in an outfit and heads of other outfits (included by studio_convert.cpp).
// DevJunior, 01.01.2027: what is taken off gives its room back, a picture made half as large, the head of any installed
// model on the outfit being edited.

namespace {
std::string charStem(const std::string &name) {
  std::string s = name;
  if (auto slash = s.find_last_of("/\\"); slash != std::string::npos) s = s.substr(slash + 1);
  return lower(s.substr(0, s.find('.')));
}

bool tplEntry(const Archive &a, std::size_t i) {
  if (i >= a.count()) return false;
  const Bytes b = a.entry(i);
  return b.size() >= 12 && be32(b, 0) == 0x0020AF30;
}
bool modelEntry(const Archive &a, std::size_t i) { return i < a.count() && a.kind(i) == "BIN" && a.entry(i).size() >= 0x60; }
bool isFolded(const Bytes &m) { return m.size() > 0x29 && m[0x29] == 0xF0; }

// the pictures a model's parts draw: of the parts that draw something, or (`empty`) of the emptied ones
std::set<unsigned> partPictures(const Bytes &m, bool empty) {
  std::set<unsigned> out;
  for (auto p : modelParts(m)) {
    if (partEmpty(m, p) != empty) continue;
    std::vector<std::size_t> fields{0xC, 0xD, 0xE};
    if (m[p + 0xB] & 0x10) fields.push_back(0x17);
    for (auto f : fields)
      if (m[p + f] != 0xFF) out.insert(m[p + f]);
  }
  return out;
}

// a model that can be built anew without losing anything: no colours baked into its corners
bool rebuildable(const Bytes &m) {
  if (m.size() < 0x60) return false;
  if (!(be32(m, 0x20) & 0x80000000u)) return true;
  const std::size_t from = be32(m, 0x0C), to = be32(m, 0x10);
  if (!from || to <= from || to > m.size()) return false;
  // the section is padded to 32 bytes: its zeros at the end are no colours
  std::size_t end = to;
  while (end >= from + 4 && be32(m, end - 4) == 0) end -= 4;
  for (std::size_t p = from; p + 4 <= end; p += 4)
    if (be32(m, p) != 0xFFFFFFFFu) return false;
  return true;
}

// the parts' own flags and other textures again (buildModel gives every part the plain header)
void partHeaders(Bytes &model, const ReadBack &rb) {
  for (auto p : modelParts(model)) {
    auto it = rb.header.find(model[p + 0xC]);
    if (it == rb.header.end()) continue;
    const auto &h = it->second;
    model[p + 0xB] = h[0xB], model[p + 0xD] = h[0xD], model[p + 0xE] = h[0xE], model[p + 0xF] = h[0xF];
    for (std::size_t k = 0x10; k <= 0x17; ++k) model[p + k] = h[k];
  }
}

Bytes modelOf(const Bytes &body, const ReadBack &rb, std::size_t pictures, std::string *stats) {
  std::size_t corners = 0;
  std::map<unsigned, unsigned> slot;
  for (const auto &[c, list] : rb.byMat) corners += list.size() * 3, slot[c] = c;
  if (corners > kModelCorners) fail(fmt("together %zu corners, one model holds %zu", corners, kModelCorners));
  // (a model whose face was taken off has no shapes any more: the game would copy its corners each frame for nothing)
  bool moves = false;
  if (!rb.shapes.empty()) {
    std::set<unsigned> used;
    for (const auto &[c, list] : rb.byMat)
      for (const auto &t : list) used.insert(t.begin(), t.end());
    for (const auto &sh : rb.shapes)
      for (const auto &[v, d] : sh) moves = moves || used.count(v);
  }
  Converted conv = buildModel(body, rb.byMat, rb.P, rb.N, rb.uv, rb.W, slot, pictures, 2048, moves ? &rb.shapes : nullptr);
  partHeaders(conv.blob, rb);
  if (stats) *stats = conv.stats;
  return conv.blob;
}

// a model that draws nothing and takes next to no room, on the same skeleton (`mark`: folded, 0xF0 in byte 0x29)
Bytes emptyModel(const Bytes &old, std::size_t pictures, bool mark) {
  ReadBack rb;
  const auto bones = gcBoneRecords(old);
  const int bone = bones.size() > 4 ? 4 : bones.empty() ? 0 : int(bones[0][0]);
  const auto ps = modelParts(old);
  const unsigned colour = ps.empty() || old[ps[0] + 0xC] == 0xFF ? 0 : old[ps[0] + 0xC];
  rb.P = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, rb.N.assign(3, V3{0, 0, 1}), rb.uv.assign(3, {0, 0});
  rb.W.assign(3, Weight{{bone, 100}});
  rb.byMat[colour].push_back({0, 1, 2});
  Bytes m = modelOf(old, rb, pictures);
  for (auto p : modelParts(m)) std::fill(m.begin() + long(p + 0x20), m.begin() + long(p + 0x20 + be32(m, p + 0x18)), 0);
  m[0x29] = mark ? 0xF0 : old[0x29];
  return m;
}

// model `m` without what its emptied parts left behind (their corners); as it is when that saves nothing
Bytes compacted(const Bytes &m, std::size_t pictures) {
  bool any = false, draws = false;
  for (auto p : modelParts(m)) (partEmpty(m, p) ? any : draws) = true;
  if (!any || !rebuildable(m)) return m;
  Bytes out;
  if (!draws) {
    out = emptyModel(m, pictures, false);
  } else {
    ReadBack rb;
    readBack(m, nullptr, false, rb);
    for (auto it = rb.byMat.begin(); it != rb.byMat.end();) it = it->second.empty() ? rb.byMat.erase(it) : std::next(it);
    if (rb.byMat.empty()) return m;
    std::size_t corners = 0;
    for (const auto &[c, list] : rb.byMat) corners += list.size() * 3;
    if (corners > kModelCorners) return m;  // (strips share corners; a triangle list would not fit)
    out = modelOf(m, rb, pictures);
  }
  return out.size() < m.size() ? out : m;
}

// the palettes of an archive and the models that draw with each
std::vector<std::pair<std::size_t, std::vector<std::size_t>>> palettes(const Archive &a, const std::string &stem) {
  std::vector<std::pair<std::size_t, std::vector<std::size_t>>> out;
  const auto ch = CharacterTplUsers().find(stem);
  const bool leon = stem == "pl00" || stem == "pl08" || stem == "pl09" || stem == "pl10";
  if (ch == CharacterTplUsers().end() && !leon) return out;
  TplUsers users = leon ? PlayerTplUsers() : ch->second;
  if (leon) users[3].push_back(7), users[13] = {14, 15, 16, 17, 18, 19, 20, 21};  // (setHead's other head; the hands)
  for (const auto &[t, who] : users) {
    if (!tplEntry(a, std::size_t(t))) continue;
    std::vector<std::size_t> w;
    for (int u : who)
      if (modelEntry(a, std::size_t(u))) w.push_back(std::size_t(u));
    out.push_back({std::size_t(t), w});
  }
  return out;
}

// the pictures of palette `t` nothing draws any more made 8x8 (`only`: no others than these)
std::size_t thinUnused(std::vector<Bytes> &entries, const Archive &a, const std::string &stem, std::size_t t,
                       const std::set<unsigned> *only, std::size_t &pictures) {
  for (const auto &[tpl, who] : palettes(a, stem)) {
    if (tpl != t) continue;
    std::set<unsigned> used, drop;
    for (auto u : who)
      if (!isFolded(entries[u])) {
        const auto s = partPictures(entries[u], false);
        used.insert(s.begin(), s.end());
      }
    const std::uint32_t n = be32(entries[t], 4), table = be32(entries[t], 8);
    for (unsigned i = 0; i < n; ++i) {
      if (used.count(i) || (only && !only->count(i))) continue;
      const std::uint32_t ih = be32(entries[t], table + i * 8);
      if (ih && be16(entries[t], ih) * be16(entries[t], ih + 2) > 64) drop.insert(i);
    }
    if (drop.empty()) return 0;
    std::size_t freed = 0;
    entries[t] = thinTpl(entries[t], drop, freed);
    if (freed) pictures += drop.size();
    return freed;
  }
  return 0;
}

std::vector<Bytes> allEntries(const Archive &a) {
  std::vector<Bytes> out;
  for (std::size_t i = 0; i < a.count(); ++i) out.push_back(a.entry(i));
  return out;
}

// ---- heads

struct HeadPlace {
  std::size_t model, tpl;
};
struct HeadPlan {
  int kind;  // the same kind: the same character, the lists below in the same order (Ashley's two archives number them apart)
  std::vector<HeadPlace> head;  // the head's own models (the head first)
  std::vector<HeadPlace> wear;  // the body and what it wears (a converted skin's head lies there)
  long hair;                    // the model with the hair (the game draws it as such); -1 none of its own
  bool hairInWear;              // Ashley: her hair is in one model with her skirt
  std::vector<std::size_t> along;  // other entries drawn with the head's palette, taken with it
};
// (studio_model.cpp Characters: entry = PL_ARC - 4)
const HeadPlan *headPlan(const std::string &stem) {
  static const std::map<std::string, HeadPlan> plans = {
      {"pl00", {0, {{2, 3}, {5, 3}, {4, 3}}, {{0, 1}, {6, 1}}, 5, false, {7}}},
      {"pl08", {0, {{2, 3}, {5, 3}, {4, 3}}, {{0, 1}, {6, 1}, {12, 1}}, 5, false, {7}}},
      {"pl01", {1, {{2, 7}, {3, 5}}, {{0, 1}, {4, 1}, {6, 1}}, 4, true, {}}},
      {"pl11", {1, {{2, 4}, {3, 7}}, {{0, 1}, {5, 1}, {6, 1}}, 5, true, {}}},
      {"pl0b", {3, {{2, 3}, {5, 6}, {4, 3}}, {{0, 1}}, 5, false, {7}}},
      {"pl06", {4, {{2, 3}}, {{0, 1}}, -1, false, {}}},
      {"pl0a", {5, {{4, 5}, {2, 3}}, {{0, 1}, {6, 7}, {11, 12}, {20, 21}}, -1, false, {}}},
      {"pl0d", {6, {{2, 3}, {4, 3}}, {{0, 1}, {6, 1}}, -1, false, {}}},
  };
  static const std::map<std::string, std::string> as = {{"pl09", "pl08"}, {"pl10", "pl08"}, {"pl05", "pl01"}, {"pl0c", "pl0b"}};
  const auto a = as.find(stem);
  const auto it = plans.find(a == as.end() ? stem : a->second);
  return it == plans.end() ? nullptr : &it->second;
}

// per bone: 1 the head (4) or below it, 2 the neck (3, 110), else 0
std::vector<char> headBones(const Bytes &model) {
  std::map<int, int> parent;
  int most = 0;
  for (const auto &r : gcBoneRecords(model)) parent[r[0]] = r[1] == 0xFF ? -1 : int(r[1]), most = std::max(most, int(r[0]));
  std::vector<char> out(std::size_t(most) + 1, 0);
  for (const auto &[id, p] : parent) {
    int at = id;
    for (int guard = 0; guard < 64 && at >= 0; ++guard) {
      if (at == 4) {
        out[std::size_t(id)] = 1;
        break;
      }
      auto it = parent.find(at);
      at = it == parent.end() ? -1 : it->second;
    }
    if (!out[std::size_t(id)] && (id == 3 || id == 110)) out[std::size_t(id)] = 2;
  }
  return out;
}

// how much of a triangle hangs on bones of that kind (0..1)
double share(const ReadBack &rb, const std::array<unsigned, 3> &t, const std::vector<char> &bones, char kind) {
  double on = 0, all = 0;
  for (unsigned v : t)
    for (const auto &[b, r] : rb.W[v]) {
      all += r;
      if (b >= 0 && std::size_t(b) < bones.size() && bones[std::size_t(b)] == kind) on += r;
    }
  return all > 0 ? on / all : 0;
}

std::size_t triangles(const ReadBack &rb) {
  std::size_t n = 0;
  for (const auto &[c, l] : rb.byMat) n += l.size();
  return n;
}

// the head's triangles of a body or clothes taken out of `rb` (with the neck's skin when `neck`: only of the pictures
// the head itself draws, so a collar stays)
ReadBack cutHead(ReadBack &rb, const std::vector<char> &bones, bool neck) {
  ReadBack head = rb;
  head.byMat.clear();
  for (auto it = rb.byMat.begin(); it != rb.byMat.end();) {
    std::vector<std::array<unsigned, 3>> stay, go, maybe;
    for (const auto &t : it->second) {
      if (share(rb, t, bones, 1) >= 0.5) go.push_back(t);
      else if (neck && share(rb, t, bones, 1) + share(rb, t, bones, 2) >= 0.6) maybe.push_back(t);
      else stay.push_back(t);
    }
    (go.size() >= 20 ? go : stay).insert((go.size() >= 20 ? go : stay).end(), maybe.begin(), maybe.end());
    if (!go.empty()) head.byMat[it->first] = std::move(go);
    if (stay.empty()) it = rb.byMat.erase(it);
    else it->second = std::move(stay), ++it;
  }
  return head;
}

// one model to go onto the outfit: its triangles and the palette they draw with
struct HeadPart {
  ReadBack rb;
  Bytes tpl;
  std::size_t from = 0;  // the source's entry
  bool hair = false, wear = false;  // the hair; cut out of the body or the clothes
};
}  // namespace

std::size_t DataBytes(const Bytes &archive) { return archive.size() >= 0x28 ? be32(archive, 0x24) : 0; }

bool Tidy(const Bytes &archive, const std::string &name, Bytes &out, std::string &log, std::string *why) {
  try {
    const Archive a(archive, true);
    const std::string stem = charStem(name);
    auto entries = allEntries(a);
    const auto pals = palettes(a, stem);
    if (pals.empty()) fail("not a character the Studio knows (" + stem + ")");
    std::size_t pictures = 0, freed = 0, models = 0;
    for (const auto &[t, who] : pals) {
      for (auto u : who) {
        const Bytes m = compacted(entries[u], be32(entries[t], 4));
        if (m.size() < entries[u].size()) ++models, entries[u] = m;
      }
      freed += thinUnused(entries, a, stem, t, nullptr, pictures);
    }
    out = rebuilt(a, entries);
    if (out.size() >= archive.size()) out = archive;
    log += fmt("%zu pictures nothing draws (%zu bytes) and the remains of %zu models let go: %zu bytes, %zu before\n",
               pictures, freed, models, DataBytes(out), DataBytes(archive));
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool PieceRemove(const Bytes &archive, const std::string &name, unsigned entry, unsigned tpl, const std::set<unsigned> &colours,
                 Bytes &out, std::string &log, std::string *why) {
  Bytes hidden;
  if (!PieceHide(archive, entry, colours, hidden, log, why)) return false;
  try {
    const Archive a(hidden, true);
    auto entries = allEntries(a);
    // what the parts taken off drew, and nothing else, is let go
    std::set<unsigned> was;
    for (auto p : modelParts(entries[entry])) {
      if (!colours.count(entries[entry][p + 0xC])) continue;
      for (std::size_t f : {std::size_t(0xC), std::size_t(0xD), std::size_t(0xE)})
        if (entries[entry][p + f] != 0xFF) was.insert(entries[entry][p + f]);
    }
    std::size_t pictures = 0, freed = 0;
    if (tplEntry(a, tpl)) {
      entries[entry] = compacted(entries[entry], be32(entries[tpl], 4));
      freed = thinUnused(entries, a, charStem(name), tpl, &was, pictures);
    }
    out = rebuilt(a, entries);
    if (out.size() > hidden.size()) out = hidden;
    log += fmt("room given back: %zu bytes (%zu pictures, %zu bytes of it)\n",
               DataBytes(archive) > DataBytes(out) ? DataBytes(archive) - DataBytes(out) : 0, pictures, freed);
  } catch (const std::exception &x) {
    out = hidden;  // taken off as before, its room not given back
    log += std::string("its room could not be given back: ") + x.what() + "\n";
  }
  return true;
}

bool PictureHalf(const Bytes &archive, unsigned tpl, unsigned image, Bytes &out, std::string &log, std::string *why) {
  try {
    const Archive a(archive, true);
    if (!tplEntry(a, tpl)) fail("entry " + std::to_string(tpl) + " is not a TPL");
    const Bytes t = a.entry(tpl);
    auto images = tplImages(t);
    if (image >= images.size()) fail("picture " + std::to_string(image) + " is not in the palette");
    // the pieces PieceSplit made of one picture share its data: halved together, or the copy would cost more than it gives
    const auto whole = images[image];
    auto &[hd, data] = images[image];
    const unsigned h = be16(hd, 0), w = be16(hd, 2), f = be32(hd, 4);
    if (w < 32 || h < 32) fail(fmt("the picture is %ux%u already", w, h));
    const unsigned levels = hd[0x22] > hd[0x21] ? hd[0x22] + 1u : 1u;
    const std::size_t before = data.size();
    if (levels > 1) {  // its next smaller level becomes the picture: nothing is encoded again
      data.erase(data.begin(), data.begin() + long(gxLevelBytes(w, h, f)));
      hd[0x22] = std::uint8_t(hd[0x22] - 1);
      if (hd[0x22] == hd[0x21] && be32(hd, 0x14) > 1) set32(hd, 0x14, 1);  // one level left: no mipmap filter
    } else {
      const re4::Texture px = re4::DecodeTpl(t, image);
      if (px.rgba.size() != std::size_t(w) * h * 4) fail("the picture cannot be read");
      Rgba img;
      img.w = int(w), img.h = int(h), img.px = px.rgba;
      data = encodeLevel(f, resize(img, int(w / 2), int(h / 2)));
      if (data.empty()) fail(std::string("the picture is ") + formatName(f) + ", a format the Studio does not write");
    }
    hd[0] = std::uint8_t((h / 2) >> 8), hd[1] = std::uint8_t(h / 2), hd[2] = std::uint8_t((w / 2) >> 8), hd[3] = std::uint8_t(w / 2);
    const auto halved = images[image];
    for (auto &i : images)
      if (i == whole) i = halved;
    auto entries = allEntries(a);
    entries[tpl] = buildTplFrom(images);
    if (gxImageBytes(entries[tpl], 12 + images.size() * 8 + image * 0x24) != data.size()) fail("the smaller picture has another size than its header says");
    out = rebuilt(a, entries);
    log += fmt("picture %u of entry %u: %ux%u to %ux%u, %zu bytes less\n", image, tpl, w, h, w / 2, h / 2, before - data.size());
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

std::vector<SizeItem> SizeList(const Bytes &archive) {
  std::vector<SizeItem> out;
  const Archive a(archive, true);
  for (std::size_t i = 0; i < a.count(); ++i) {
    const Bytes b = a.entry(i);
    if (modelEntry(a, i)) {
      out.push_back({b.size(), unsigned(i), -1, 0, 0});
    } else if (tplEntry(a, i)) {
      try {
        const auto images = tplImages(b);
        std::set<Bytes> seen;  // (data several pictures share is there once)
        for (std::size_t k = 0; k < images.size(); ++k)
          if (seen.insert(images[k].second).second) out.push_back({images[k].second.size(), unsigned(i), int(k), be16(images[k].first, 2), be16(images[k].first, 0)});
      } catch (const std::exception &) {
        out.push_back({b.size(), unsigned(i), -1, 0, 0});
      }
    }
  }
  std::stable_sort(out.begin(), out.end(), [](const SizeItem &x, const SizeItem &y) { return x.bytes > y.bytes; });
  return out;
}

bool HeadTake(const Bytes &target, const std::string &targetName, const Bytes &source, const std::string &sourceName, Bytes &out,
              std::string &log, std::string *why) {
  try {
    const Archive tgt(target, true), src(source, true);
    const std::string ts = charStem(targetName);
    const HeadPlan *tp = headPlan(ts), *sp = headPlan(charStem(sourceName));
    if (!tp) fail("the outfit is not a character the Studio knows (" + ts + ")");
    if (!sp) sp = tp;  // a file under another name: read as the outfit's own kind
    auto there = [](const Archive &a, const HeadPlan &p) {
      return modelEntry(a, 0) && modelEntry(a, p.head[0].model) && tplEntry(a, p.head[0].tpl);
    };
    if (!there(tgt, *tp)) fail("the outfit has no head where the game looks for it");
    if (!there(src, *sp)) fail("the source has no head where the game looks for it");
    auto entries = allEntries(tgt);
    const auto tBones = headBones(entries[0]), sBones = headBones(src.entry(0));
    const auto tSkel = discSkeleton(entries[0]), sSkel = discSkeleton(src.entry(0));
    if (!tSkel.count(4) || !sSkel.count(4)) fail("no head bone in the skeleton");

    // whether an outfit's own head models draw anything (a converted skin has them folded, its head on the body)
    auto ownHead = [](const Archive &a, const HeadPlan &p) {
      for (const auto &h : p.head)
        if (modelEntry(a, h.model) && !isFolded(a.entry(h.model)) && !partPictures(a.entry(h.model), false).empty()) return true;
      return false;
    };
    const bool sOwn = ownHead(src, *sp), tOwn = ownHead(tgt, *tp);
    bool sameSkeleton = sp->kind == tp->kind;
    for (int b : {2, 3, 4})
      if (sameSkeleton && sSkel.count(b) && tSkel.count(b)) sameSkeleton = len(sSkel.at(b).at - tSkel.at(b).at) < 1.0;

    // the source's head: its own models as they are, and what of it lies on the body or in the clothes
    std::vector<HeadPart> parts;
    std::size_t taken = 0;
    const bool whole = sameSkeleton && sOwn;
    if (sOwn && !whole)
      for (const auto &h : sp->head) {
        if (!modelEntry(src, h.model) || isFolded(src.entry(h.model)) || !tplEntry(src, h.tpl)) continue;
        HeadPart p;
        readBack(src.entry(h.model), nullptr, false, p.rb);
        p.tpl = src.entry(h.tpl), p.from = h.model, p.hair = long(h.model) == sp->hair;
        if (triangles(p.rb)) taken += triangles(p.rb), parts.push_back(std::move(p));
      }
    if (!sOwn || sp->hairInWear)
      for (const auto &w : sp->wear) {
        if (!modelEntry(src, w.model) || isFolded(src.entry(w.model)) || !tplEntry(src, w.tpl)) continue;
        ReadBack rb;
        readBack(src.entry(w.model), nullptr, false, rb);
        HeadPart p;
        p.rb = cutHead(rb, sBones, !sOwn);
        p.tpl = src.entry(w.tpl), p.from = w.model, p.wear = true, p.hair = long(w.model) == sp->hair;
        if (triangles(p.rb)) taken += triangles(p.rb), parts.push_back(std::move(p));
      }
    if (!whole && taken < 20) fail("no head found in " + sourceName);

    // the outfit's own head goes
    std::size_t gone = 0;
    std::vector<std::pair<std::size_t, std::set<unsigned>>> letGo;  // palette, the pictures the old head drew
    if (!tOwn || tp->hairInWear)
      for (const auto &w : tp->wear) {
        if (!modelEntry(tgt, w.model) || isFolded(entries[w.model]) || !tplEntry(tgt, w.tpl)) continue;
        ReadBack rb;
        readBack(entries[w.model], nullptr, false, rb);
        const ReadBack head = cutHead(rb, tBones, !tOwn && !sOwn);  // (its neck too when the new head brings one)
        const std::size_t n = triangles(head);
        if (!n) continue;
        gone += n;
        const std::size_t pictures = be32(entries[w.tpl], 4);
        std::set<unsigned> drew = partPictures(entries[w.model], false);
        entries[w.model] = rb.byMat.empty() ? emptyModel(entries[w.model], pictures, false) : modelOf(entries[w.model], rb, pictures);
        letGo.push_back({w.tpl, drew});
      }

    std::set<std::size_t> palettesDone;
    bool talks = whole;
    if (whole) {
      std::size_t models = 0;
      for (std::size_t i = 0; i < tp->head.size() && i < sp->head.size(); ++i) {
        const HeadPlace &h = tp->head[i], &from = sp->head[i];
        if (!modelEntry(tgt, h.model)) continue;
        if (modelEntry(src, from.model)) entries[h.model] = src.entry(from.model), ++models;
        if (tplEntry(src, from.tpl) && palettesDone.insert(h.tpl).second) entries[h.tpl] = src.entry(from.tpl);
      }
      for (auto e : tp->along)
        if (modelEntry(tgt, e) && modelEntry(src, e)) entries[e] = src.entry(e);
      log += fmt("the head of %s as it is: %zu models with their palette; its face keeps its movements\n", sourceName.c_str(), models);
    } else {
      // folded away: the head's places are filled anew below
      for (const auto &h : tp->head)
        if (modelEntry(tgt, h.model) && tplEntry(tgt, h.tpl))
          entries[h.model] = emptyModel(entries[h.model], be32(entries[h.tpl], 4), true);
    }

    if (!parts.empty()) {
      // onto the outfit's skeleton: the head's joint on the head's joint; a bone it lacks: the head
      V3 move = tSkel.at(4).at - sSkel.at(4).at;
      if (len(move) < 0.5) move = V3{0, 0, 0};  // (the same neck but for rounding: every corner as it was)
      const bool keepBones = sameSkeleton;
      auto boneTo = [&](int b) {
        if (keepBones) return b;
        if (b >= 0 && b < 26 && tSkel.count(b)) return b;
        if (b == 110 && tSkel.count(3)) return 3;
        return 4;
      };
      // Where each goes: the hair to the outfit's hair (beside Ashley's skirt), the rest to the head's first place, what
      // one model cannot hold to the next. Between two outfits of Ashley's (or Ada's) kind a head that lies in a body's or
      // clothes' model goes to the same model here: the skin it came from talks in the cutscenes from there. (Leon's talks
      // from the head's own place.)
      std::vector<HeadPlace> heads;
      if (!whole)
        for (const auto &h : tp->head)
          if (modelEntry(tgt, h.model) && tplEntry(tgt, h.tpl)) heads.push_back(h);
      std::optional<HeadPlace> hairPlace;
      for (const auto *list : {&tp->head, &tp->wear})
        for (const auto &h : *list)
          if (long(h.model) == tp->hair && modelEntry(tgt, h.model) && tplEntry(tgt, h.tpl)) hairPlace = h;
      // the pictures of the old head's own palettes let go first, so the new ones follow in a palette with room
      if (!whole)
        for (const auto &h : heads)
          if (palettesDone.insert(h.tpl).second) {
            std::size_t freed = 0;
            std::set<unsigned> all;
            for (unsigned i = 0; i < be32(entries[h.tpl], 4); ++i) all.insert(i);
            entries[h.tpl] = thinTpl(entries[h.tpl], all, freed);
          }
      std::map<std::size_t, std::vector<std::pair<Bytes, Bytes>>> images;  // palette -> its pictures
      std::map<std::size_t, std::pair<HeadPlace, ReadBack>> built;          // model -> what it will draw
      const std::size_t kOne = kModelCorners / 3;
      auto open = [&](const HeadPlace &p) -> ReadBack & {
        auto it = built.find(p.model);
        if (it == built.end()) {
          it = built.emplace(p.model, std::make_pair(p, ReadBack{})).first;
          const Bytes &m = entries[p.model];  // what it draws already (the skirt, the arms) stays
          if (!isFolded(m) && !partPictures(m, false).empty()) readBack(m, nullptr, false, it->second.second);
          if (!images.count(p.tpl)) images[p.tpl] = tplImages(entries[p.tpl]);
        }
        return it->second.second;
      };
      std::stable_sort(parts.begin(), parts.end(), [](const HeadPart &x, const HeadPart &y) { return x.rb.shapes.size() > y.rb.shapes.size(); });
      std::size_t faces = 0;
      for (const auto &p : parts) {
        const auto from = tplImages(p.tpl);
        std::vector<HeadPlace> order;
        if (p.hair && hairPlace) order.push_back(*hairPlace);
        if (!p.hair && p.wear && sameSkeleton && tp->kind != 0)
          for (std::size_t i = 0; i < tp->wear.size() && i < sp->wear.size(); ++i)
            if (sp->wear[i].model == p.from && modelEntry(tgt, tp->wear[i].model) && tplEntry(tgt, tp->wear[i].tpl))
              order.push_back(tp->wear[i]);
        order.insert(order.end(), heads.begin(), heads.end());
        // a head that talks is not torn in two: the first place that holds it whole
        const std::size_t n = triangles(p.rb);
        std::size_t at = 0;
        if (!p.rb.shapes.empty()) {
          while (at < order.size() && triangles(open(order[at])) + n > kOne) ++at;
          if (at == order.size()) fail(fmt("the head has %zu triangles, more than one model holds", n));
          ++faces;
        }
        std::map<std::pair<std::size_t, unsigned>, unsigned> slot;  // (palette, the source's picture) -> its number there
        auto picture = [&](std::size_t t, unsigned i) -> unsigned {
          if (i == 0xFF) return 0xFF;
          auto it = slot.find({t, i});
          if (it != slot.end()) return it->second;
          if (i >= from.size()) return 0xFF;
          images[t].push_back(from[i]);
          if (images[t].size() > 0xF7) fail("the palette would hold too many pictures");
          return slot[{t, i}] = unsigned(images[t].size() - 1);
        };
        for (const auto &[c, list] : p.rb.byMat) {
          std::size_t k = 0;
          while (k < list.size()) {
            while (at < order.size() && triangles(open(order[at])) >= kOne) ++at;
            if (at >= order.size()) fail(fmt("the head has %zu triangles, more than its places hold", taken));
            ReadBack &now = open(order[at]);
            const std::size_t t = order[at].tpl, room = kOne - triangles(now);
            const unsigned to = picture(t, c);
            if (to == 0xFF) fail("the head draws a picture its palette lacks");
            auto head = p.rb.header.at(c);
            head[0xC] = std::uint8_t(to), head[0xD] = std::uint8_t(picture(t, head[0xD])), head[0xE] = std::uint8_t(picture(t, head[0xE]));
            if (head[0xB] & 0x10) head[0x17] = std::uint8_t(picture(t, head[0x17]));
            now.header[to] = head;
            if (now.shapes.size() < p.rb.shapes.size()) now.shapes.resize(p.rb.shapes.size());
            auto &dst = now.byMat[to];
            std::map<unsigned, unsigned> corner;
            for (std::size_t n2 = 0; k < list.size() && n2 < room; ++k, ++n2) {
              std::array<unsigned, 3> tri{};
              for (std::size_t j = 0; j < 3; ++j) {
                const unsigned v = list[k][j];
                auto it = corner.find(v);
                if (it == corner.end()) {
                  it = corner.emplace(v, unsigned(now.P.size())).first;
                  for (std::size_t sh = 0; sh < p.rb.shapes.size(); ++sh)
                    if (const auto d = p.rb.shapes[sh].find(v); d != p.rb.shapes[sh].end()) now.shapes[sh][it->second] = d->second;
                  now.P.push_back(p.rb.P[v] + move), now.N.push_back(p.rb.N[v]), now.uv.push_back(p.rb.uv[v]);
                  std::map<int, int> w;
                  for (const auto &[b, r] : p.rb.W[v]) w[boneTo(b)] += r;
                  Weight nw(w.begin(), w.end());
                  std::stable_sort(nw.begin(), nw.end(), [](const auto &x, const auto &y) { return x.second > y.second; });
                  now.W.push_back(nw);
                }
                tri[j] = it->second;
              }
              dst.push_back(tri);
            }
          }
        }
      }
      for (const auto &[t, list] : images) entries[t] = buildTplFrom(list);
      Bytes body = tgt.entry(0);
      body[0x29] = 0;
      for (const auto &[model, pr] : built) {
        if (!triangles(pr.second)) continue;
        std::string stats;
        const bool own = !isFolded(entries[model]) && entries[model][0x19] >= body[0x19];
        entries[model] = modelOf(own ? entries[model] : body, pr.second, images.at(pr.first.tpl).size(), &stats);
        log += fmt("model %zu: %s\n", model, stats.c_str());
      }
      log += fmt("%zu triangles of the head of %s, moved %.0f / %.0f / %.0f mm onto this neck\n", taken, sourceName.c_str(), move.x,
                 move.y, move.z);
      talks = whole || faces > 0;
      log += talks ? "the face keeps its movements\n" : "the source's face has no movements: the mouth stays still in the cutscenes\n";
    }
    std::size_t pictures = 0;
    for (const auto &[t, drew] : letGo) thinUnused(entries, tgt, ts, t, &drew, pictures);
    if (gone) log += fmt("the outfit's own head: %zu triangles off the body and clothes\n", gone);
    out = rebuilt(tgt, entries);
    log += fmt("%zu bytes (%zu before)\n", DataBytes(out), DataBytes(target));
    if (!talks) log.insert(0, "still\n");
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

namespace {
// what a character's archive draws: models (those of the same place in the same order) and palettes
struct OutfitPlan {
  int kind;
  std::vector<std::size_t> models, tpls;
  std::size_t hands;  // from this model on: the hands, which a file may leave to the game's
};
const OutfitPlan *outfitPlan(const std::string &stem) {
  static const OutfitPlan leon{0, {0, 2, 4, 5, 6, 7, 12, 14, 15, 16, 17, 18, 19, 20, 21}, {1, 3, 13}, 7},
      ashley{1, {0, 2, 3, 4, 6, 13, 14, 15, 16, 17}, {1, 7, 5}, 5}, partner{1, {0, 2, 3, 5, 6, 8, 9, 10, 11, 12}, {1, 4, 7}, 5},
      ada{3, {0, 2, 4, 5, 7, 13, 14, 15, 16, 17}, {1, 3, 6}, 5};
  static const std::map<std::string, const OutfitPlan *> plans = {
      {"pl00", &leon}, {"pl08", &leon}, {"pl09", &leon}, {"pl10", &leon}, {"pl01", &ashley}, {"pl05", &ashley},
      {"pl11", &partner}, {"pl15", &partner}, {"pl0b", &ada}, {"pl0c", &ada}};
  const auto it = plans.find(stem);
  return it == plans.end() ? nullptr : it->second;
}

bool sameBones(const Bytes &a, const Bytes &b) {
  const auto x = gcBoneRecords(a), y = gcBoneRecords(b);
  if (x.size() != y.size()) return false;
  for (std::size_t i = 0; i < x.size(); ++i)
    if (x[i][0] != y[i][0] || x[i][1] != y[i][1]) return false;
  return true;
}
}  // namespace

bool OutfitOnto(const Bytes &source, const std::string &sourceName, const Bytes &base, const std::string &baseName, Bytes &out,
                std::string &log, std::string *why) {
  try {
    const Archive src(source, true), tgt(base, true);
    const std::string ts = charStem(baseName);
    const OutfitPlan *sp = outfitPlan(charStem(sourceName)), *tp = outfitPlan(ts);
    if (!sp || !tp) fail("not a character with several outfits (" + sourceName + ", " + baseName + ")");
    if (sp->kind != tp->kind) fail("another character (" + sourceName + ", " + baseName + ")");
    if (!modelEntry(src, 0) || !modelEntry(tgt, 0)) fail("no body where the game looks for it");
    auto entries = allEntries(tgt);
    const Bytes sBody = src.entry(0), tBody = tgt.entry(0);
    const bool same = sameBones(sBody, tBody);
    const auto from = discSkeleton(sBody), to = discSkeleton(tBody);
    // a bone the other body lacks, or has elsewhere (cloth): the nearest one above it that both have
    auto boneTo = [&](int b) {
      for (int guard = 0; guard < 64; ++guard) {
        const auto f = from.find(b), t = to.find(b);
        if (f != from.end() && t != to.end() && len(f->second.at - t->second.at) < 40.0) return b;
        if (f == from.end() || f->second.parent < 0) return 0;
        b = f->second.parent;
      }
      return 0;
    };
    for (std::size_t i = 0; i < sp->tpls.size(); ++i)
      if (tplEntry(src, sp->tpls[i]) && tplEntry(tgt, tp->tpls[i])) entries[tp->tpls[i]] = src.entry(sp->tpls[i]);
    std::map<std::size_t, std::size_t> tplOf;
    for (const auto &[t, who] : palettes(tgt, ts))
      for (auto u : who) tplOf[u] = t;
    std::size_t asIs = 0, anew = 0, off = 0;
    std::set<std::size_t> done;
    for (std::size_t i = 0; i < sp->models.size(); ++i) {
      const std::size_t a = sp->models[i], b = tp->models[i];
      if (!modelEntry(src, a)) continue;
      const Bytes m = src.entry(a);
      if (!modelEntry(tgt, b)) {
        if (!isFolded(m) && !partPictures(m, false).empty() && i < sp->hands)
          fail(fmt("%s has no place for what %s draws as model %zu", baseName.c_str(), sourceName.c_str(), a));
        continue;
      }
      done.insert(b);
      if (same || (i >= 1 && sameBones(m, tgt.entry(b)))) {
        entries[b] = m, ++asIs;
        continue;
      }
      // onto the base's bones: a model of the whole skeleton on the body's, a small one (a hand) on its own
      const Bytes &onto = m[0x19] >= sBody[0x19] ? tBody : entries[b];
      ReadBack rb;
      readBack(m, nullptr, false, rb);
      if (isFolded(m) || !triangles(rb)) {
        entries[b] = emptyModel(onto, be32(m, 0x24), isFolded(m)), ++anew;
        continue;
      }
      for (auto &w : rb.W) {
        std::map<int, int> n;
        for (const auto &[bone, r] : w) n[boneTo(bone)] += r;
        w.assign(n.begin(), n.end());
        std::stable_sort(w.begin(), w.end(), [](const auto &x, const auto &y) { return x.second > y.second; });
      }
      std::set<int> has;
      for (const auto &r : gcBoneRecords(onto)) has.insert(r[0]);
      bool all = true;
      for (const auto &w : rb.W)
        for (const auto &[bone, r] : w) all = all && has.count(bone);
      Bytes t = all ? onto : tBody;
      t[0x29] = 0;
      entries[b] = modelOf(t, rb, be32(m, 0x24)), ++anew;
    }
    // what the base would still draw of its own: clothes go, a hand stays while the new palette has its pictures
    for (const auto &[m, t] : tplOf) {
      if (done.count(m) || isFolded(entries[m])) continue;
      const std::uint32_t pictures = be32(entries[t], 4);
      bool keeps = false;
      for (std::size_t i = tp->hands; i < tp->models.size(); ++i) keeps = keeps || tp->models[i] == m;
      for (unsigned p : partPictures(entries[m], false)) keeps = keeps && p < pictures;
      if (!keeps) entries[m] = emptyModel(entries[m], pictures, false), ++off;
    }
    out = rebuilt(tgt, entries);
    if (DataBytes(out) > kPlayerMax) fail(fmt("%zu bytes, the game loads at most %zu", DataBytes(out), kPlayerMax));
    log += fmt("%s as %s: %zu models as they are, %zu built on its skeleton, %zu of its own off, %zu bytes\n", sourceName.c_str(),
               baseName.c_str(), asIs, anew, off, DataBytes(out));
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool LegWeights(const Bytes &archive, const std::string &name, Bytes &out, std::string &log, std::string *why) {
  try {
    const Archive a(archive, true);
    const OutfitPlan *plan = outfitPlan(charStem(name));
    if (!plan || !modelEntry(a, 0)) fail("not a character the Studio knows (" + name + ")");
    auto entries = allEntries(a);
    const auto bones = discSkeleton(entries[0]);
    for (int b : {17, 18, 19, 22, 23})
      if (!bones.count(b)) fail(fmt("the skeleton has no bone %d", b));
    const V3 rHip = bones.at(18).at, lHip = bones.at(22).at, rKnee = bones.at(19).at;
    const double thigh = rHip.y - rKnee.y, unit = thigh / 420.0;  // (Ashley's thigh: 420 mm)
    if (!(thigh > 50)) fail("the skeleton's legs do not hang down");
    const double side = lHip.x > rHip.x ? 1.0 : -1.0, mid = (lHip.x + rHip.x) * 0.5;
    auto smooth = [](double t) { t = std::max(0.0, std::min(1.0, t)); return t * t * (3 - 2 * t); };
    auto isLeg = [](int b) { return (b >= 17 && b <= 19) || b == 22 || b == 23; };
    // a cloth bone (skirt, coat) hung on these: the one it hangs on
    auto under = [&](int b) {
      for (int guard = 0; guard < 16 && b >= 26; ++guard) {
        const auto it = bones.find(b);
        if (it == bones.end() || it->second.parent < 0) break;
        b = it->second.parent;
      }
      return b;
    };
    std::size_t models = 0, corners = 0;
    for (std::size_t i = 0; i < plan->hands; ++i) {
      const std::size_t e = plan->models[i];
      if (!modelEntry(a, e) || isFolded(entries[e]) || !rebuildable(entries[e]) || entries[e][0x19] < 26) continue;
      ReadBack rb;
      readBack(entries[e], nullptr, false, rb);
      if (!triangles(rb)) continue;
      std::size_t changed = 0;
      for (std::size_t v = 0; v < rb.P.size(); ++v) {
        const V3 p = rb.P[v];
        if (p.y < rKnee.y - 90 * unit || p.y > rHip.y + 60 * unit) continue;
        std::map<int, double> rest;
        double leg = 0, cloth = 0, total = 0;
        for (const auto &[b, r] : rb.W[v]) {
          total += r;
          if (isLeg(b)) leg += r;
          else if (b >= 26 && isLeg(under(b))) cloth += r, rest[b] += r;
          else rest[b] += r;
        }
        if (!(total > 0) || cloth > 0.6 * total) continue;
        if (cloth > 0) {  // a little sway only: with the legs, or the skin under it comes through
          for (auto it = rest.begin(); it != rest.end();) it = it->first >= 26 && isLeg(under(it->first)) ? rest.erase(it) : std::next(it);
          leg += cloth;
        }
        if (leg < 0.55 * total) continue;
        const double hip = smooth((p.y - (rHip.y - 170 * unit)) / (200 * unit)), knee = 1 - smooth((p.y - (rKnee.y - 55 * unit)) / (110 * unit));
        // which leg: soft over the seat and in front of and behind the legs (a skirt), sharp between them
        const double soft = std::max(4 + 26 * smooth((p.y - (rHip.y - 120 * unit)) / (100 * unit)), 40 * smooth((std::fabs(p.z - rHip.z) - 70 * unit) / (40 * unit))) * unit;
        const double left = smooth(0.5 + (p.x - mid) * side / (2 * soft));
        rest[17] += leg * hip;
        rest[18] += leg * (1 - hip) * (1 - left) * (1 - knee), rest[19] += leg * (1 - hip) * (1 - left) * knee;
        rest[22] += leg * (1 - hip) * left * (1 - knee), rest[23] += leg * (1 - hip) * left * knee;
        // three bones a corner, in hundredths
        std::vector<std::pair<double, int>> w;
        for (const auto &[b, r] : rest) if (r / total >= 0.01) w.push_back({r / total, b});
        std::sort(w.rbegin(), w.rend());
        if (w.size() > 3) w.resize(3);
        double sum = 0;
        for (const auto &x : w) sum += x.first;
        Weight now;
        int given = 0;
        for (std::size_t j = 1; j < w.size(); ++j) {
          const int r = int(std::lround(w[j].first / sum * 20)) * 5;  // (steps of 5: the game's table of weight sets is small)
          if (r > 0) now.push_back({w[j].second, r}), given += r;
        }
        now.insert(now.begin(), {w[0].second, 100 - given});
        if (now != rb.W[v]) rb.W[v] = now, ++changed;
      }
      if (!changed) continue;
      Bytes body = entries[e];
      entries[e] = modelOf(body, rb, be32(body, 0x24));
      ++models, corners += changed;
    }
    out = models ? rebuilt(a, entries) : archive;
    if (DataBytes(out) > kPlayerMax) fail(fmt("%zu bytes, the game loads at most %zu", DataBytes(out), kPlayerMax));
    log += fmt("legs and hips: %zu corners of %zu models hung anew, %zu bytes\n", corners, models, DataBytes(out));
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

Bytes OntoSkeleton(const Bytes &model, const Bytes &body, const Bytes &onto, bool *changed) {
  if (changed) *changed = false;
  if (model.size() < 0x60 || body.size() < 0x60 || onto.size() < 0x60) return model;
  const auto from = discSkeleton(body), to = discSkeleton(onto);
  // alike: the same bones under the same parents as far as both go, and the body's joints in the same places
  bool alike = true;
  {
    const auto a = gcBoneRecords(body), b = gcBoneRecords(onto);
    for (std::size_t i = 0; alike && i < std::min(a.size(), b.size()); ++i) alike = a[i][0] == b[i][0] && a[i][1] == b[i][1];
    for (const auto &[id, j] : from)
      if (alike && id < 26 && to.count(id)) alike = len(j.at - to.at(id).at) < 1.0;
  }
  if (alike) return model;
  ReadBack rb;
  readBack(model, nullptr, false, rb);
  auto boneTo = [&](int b) {
    for (int guard = 0; guard < 64; ++guard) {
      if (b >= 0 && b < 26 && to.count(b) && from.count(b)) return b;
      const auto it = from.find(b);
      if (it == from.end() || it->second.parent < 0) return 0;
      b = it->second.parent;
    }
    return 0;
  };
  // a limb's or the back's bone and the one it reaches to
  static const std::map<int, int> reach = {{7, 8}, {8, 10}, {13, 14}, {14, 16}, {18, 19}, {19, 20}, {22, 23}, {23, 24}, {1, 2}, {2, 3}, {3, 4}};
  auto place = [&](const V3 &p, int b) {
    const V3 j = from.at(b).at, q = p - j;
    V3 out = to.at(b).at + q;
    const auto r = reach.find(b);
    if (r != reach.end() && from.count(r->second) && to.count(r->second)) {
      const V3 s = from.at(r->second).at - j, t = to.at(r->second).at - to.at(b).at;
      const double ls = len(s), lt = len(t);
      if (ls > 1 && lt > 1) out = out + t * (std::max(0.0, std::min(ls, dot(q, unit(s)))) / lt * (lt / ls - 1));
    }
    return out;
  };
  for (std::size_t v = 0; v < rb.P.size(); ++v) {
    std::map<int, int> w;
    for (const auto &[b, r] : rb.W[v]) w[boneTo(b)] += r;
    V3 p{0, 0, 0};
    double all = 0;
    for (const auto &[b, r] : w)
      if (from.count(b) && to.count(b)) p = p + place(rb.P[v], b) * double(r), all += r;
    if (all > 0) rb.P[v] = p * (1.0 / all);
    Weight nw(w.begin(), w.end());
    std::stable_sort(nw.begin(), nw.end(), [](const auto &x, const auto &y) { return x.second > y.second; });
    rb.W[v] = nw;
  }
  Bytes on = onto;
  on[0x29] = 0;
  if (changed) *changed = true;
  return modelOf(on, rb, be32(model, 0x24));
}
