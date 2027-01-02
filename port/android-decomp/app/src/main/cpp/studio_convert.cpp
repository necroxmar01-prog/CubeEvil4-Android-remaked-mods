// CubeEvil4 Studio's converter of UHD skins (studio_convert.h): port/tools/uhd_skin_convert.py and re4lfs.py in C++.
// The names follow the Python tool's, so the two can be read side by side.
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "third_party/bcdec.h"  // BC1..BC7 blocks (Sergii Kudlai, MIT or Unlicense): the RE4 Remake's textures
#include "third_party/meshoptimizer/meshoptimizer.h"  // the simplifier (Arseny Kapoulkine, MIT): too dense skins
#include <cctype>
#include "studio_convert.h"
#include "model_skin.h"  // the disc models read back (the pieces added together)
#include "texture.h"  // DecodeTpl: the disc's pictures (the PC HUD: only the changed ones)

#include <algorithm>
#include <array>
#include <cfenv>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <cctype>
#include <stdexcept>
#include <tuple>

namespace re4::studio::convert {
namespace {

// ---- bytes --------------------------------------------------------------------------------------------------------

[[noreturn]] void fail(const std::string &what) { throw std::runtime_error(what); }

std::uint32_t le32(const Bytes &b, std::size_t p) {
  if (p + 4 > b.size()) fail("truncated (offset " + std::to_string(p) + ")");
  return std::uint32_t(b[p]) | std::uint32_t(b[p + 1]) << 8 | std::uint32_t(b[p + 2]) << 16 |
         std::uint32_t(b[p + 3]) << 24;
}
std::uint16_t le16(const Bytes &b, std::size_t p) {
  if (p + 2 > b.size()) fail("truncated (offset " + std::to_string(p) + ")");
  return std::uint16_t(b[p] | b[p + 1] << 8);
}
std::int16_t les16(const Bytes &b, std::size_t p) { return std::int16_t(le16(b, p)); }
float lef32(const Bytes &b, std::size_t p) {
  const std::uint32_t u = le32(b, p);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
std::uint32_t be32(const Bytes &b, std::size_t p) {
  if (p + 4 > b.size()) fail("truncated (offset " + std::to_string(p) + ")");
  return std::uint32_t(b[p]) << 24 | std::uint32_t(b[p + 1]) << 16 | std::uint32_t(b[p + 2]) << 8 | b[p + 3];
}
std::uint16_t be16(const Bytes &b, std::size_t p) {
  if (p + 2 > b.size()) fail("truncated (offset " + std::to_string(p) + ")");
  return std::uint16_t(b[p] << 8 | b[p + 1]);
}
float bef32(const Bytes &b, std::size_t p) {
  const std::uint32_t u = be32(b, p);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
std::uint8_t at8(const Bytes &b, std::size_t p) {
  if (p >= b.size()) fail("truncated (offset " + std::to_string(p) + ")");
  return b[p];
}

void put8(Bytes &o, unsigned v) { o.push_back(std::uint8_t(v)); }
void put16(Bytes &o, unsigned v) { o.push_back(std::uint8_t(v >> 8)), o.push_back(std::uint8_t(v)); }
void put32(Bytes &o, std::uint32_t v) { put16(o, v >> 16), put16(o, v & 0xFFFF); }
void putf(Bytes &o, float f) {
  std::uint32_t u;
  std::memcpy(&u, &f, 4);
  put32(o, u);
}
void set32(Bytes &o, std::size_t p, std::uint32_t v) {
  o[p] = std::uint8_t(v >> 24), o[p + 1] = std::uint8_t(v >> 16), o[p + 2] = std::uint8_t(v >> 8),
  o[p + 3] = std::uint8_t(v);
}
std::size_t align(std::size_t n, std::size_t a = 32) { return (n + a - 1) / a * a; }
void pad(Bytes &o, std::size_t a = 32) { o.resize(align(o.size(), a), 0); }

// Python's int(round(x)): to the nearest, halves to even
long long pyround(double x) {
  const int mode = std::fegetround();
  std::fesetround(FE_TONEAREST);
  const double r = std::nearbyint(x);
  std::fesetround(mode);
  return (long long)r;
}
int quant(double v, double scale, int lo = -32768, int hi = 32767) {
  const long long q = pyround(v * scale);
  return int(std::max<long long>(lo, std::min<long long>(hi, q)));
}

std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *f, ...) {
  char buf[512];
  va_list a;
  va_start(a, f);
  std::vsnprintf(buf, sizeof(buf), f, a);
  va_end(a);
  return buf;
}

// ---- .lfs: XMemCompress LZX (re4lfs.py) -------------------------------------------------------------------------

struct Huff {
  std::vector<std::int32_t> t;  // (symbol << 8 | length), -1 none; indexed by the next 16 bits
};

Huff table(const std::vector<int> &lengths) {
  Huff h;
  h.t.assign(1 << 16, -1);
  unsigned code = 0;
  for (int length = 1; length <= 16; ++length) {
    for (std::size_t sym = 0; sym < lengths.size(); ++sym) {
      if (lengths[sym] != length) continue;
      const unsigned span = 1u << (16 - length), start = code << (16 - length);
      if (start + span > h.t.size()) fail("LZX: Huffman table overflow");
      for (unsigned k = start; k < start + span; ++k) h.t[k] = std::int32_t(sym << 8 | unsigned(length));
      ++code;
    }
    code <<= 1;
  }
  return h;
}

struct Bits {
  const Bytes &d;
  std::size_t pos, end;
  std::uint32_t buf = 0;
  int left = 0;
  Bits(const Bytes &data, std::size_t p, std::size_t e) : d(data), pos(p), end(e) {}
  void fill() {
    while (left <= 16) {
      const unsigned w = pos + 1 < end ? unsigned(d[pos] | d[pos + 1] << 8) : 0u;
      pos += 2;
      buf |= std::uint32_t(w) << (16 - left);
      left += 16;
    }
  }
  unsigned peek16() {
    if (left < 16) fill();
    return (buf >> 16) & 0xFFFF;
  }
  void drop(int n) {
    buf = n >= 32 ? 0 : buf << n;
    left -= n;
  }
  unsigned read(int n) {
    if (n == 0) return 0;
    if (n > 16) {
      const unsigned hi = read(16);
      return hi << (n - 16) | read(n - 16);
    }
    if (left < n) fill();
    const unsigned v = buf >> (32 - n);
    drop(n);
    return v;
  }
  unsigned decode(const Huff &t) {
    const std::int32_t e = t.t[peek16()];
    if (e < 0) fail("LZX: bad Huffman code");
    drop(e & 0xFF);
    return unsigned(e >> 8);
  }
  void alignWord() {
    const int skip = left % 16 ? left % 16 : 16;
    if (left < skip) {
      pos += 2;
    } else {
      left -= skip;
    }
    pos -= 2 * std::size_t(left / 16);
    buf = 0;
    left = 0;
  }
};

const std::array<int, 51> &Extra() {
  static const std::array<int, 51> e = [] {
    std::array<int, 51> a{};
    // EXTRA = [0, 0, 0, 0] + [min(17, i // 2) for i in range(2, 50)][:46]
    for (int i = 4; i < 50; ++i) a[std::size_t(i)] = std::min(17, (i - 2) / 2);
    return a;
  }();
  return e;
}

class Lzx {
public:
  explicit Lzx(int windowBits = 17)
      : wsize_(1u << windowBits), window_(wsize_), slots_(windowBits == 17 ? 34 : 32),
        mainLengths_(256 + std::size_t(slots_) * 8, 0), lenLengths_(249, 0) {
    for (int i = 0; i <= 50; ++i) base_[std::size_t(i)] = i == 0 ? 0 : base_[std::size_t(i - 1)] + (1u << Extra()[std::size_t(i - 1)]);
  }

  Bytes frame(const Bytes &data, std::size_t pos, std::size_t end, unsigned frameSize) {
    Bits bits(data, pos, end);
    if (!header_) {
      header_ = true;
      if (bits.read(1)) e8_ = bits.read(16) << 16 | bits.read(16);
    }
    const std::uint64_t start = wpos_;
    target_ += frameSize;
    const std::uint64_t wmask = wsize_ - 1;
    while (wpos_ < target_) {
      if (blockLeft_ <= 0) {
        const long long carry = -blockLeft_;
        blockType_ = int(bits.read(3));
        blockLeft_ = (long long)(bits.read(16) << 8 | bits.read(8)) - carry;
        if (blockType_ == 2) {
          std::vector<int> al(8);
          for (auto &x : al) x = int(bits.read(3));
          aligned_ = table(al);
        }
        if (blockType_ == 1 || blockType_ == 2) {
          lengths(bits, mainLengths_, 0, 256);
          lengths(bits, mainLengths_, 256, mainLengths_.size());
          main_ = table(mainLengths_);
          lengths(bits, lenLengths_, 0, 249);
          hasLens_ = std::any_of(lenLengths_.begin(), lenLengths_.end(), [](int l) { return l != 0; });
          if (hasLens_) lens_ = table(lenLengths_);
        } else if (blockType_ == 3) {
          bits.alignWord();
          const std::size_t p = bits.pos;
          r_ = {le32(data, p), le32(data, p + 4), le32(data, p + 8)};
          bits.pos = p + 12;
          rawOdd_ = (blockLeft_ + carry) & 1;
        } else {
          fail("LZX: block type " + std::to_string(blockType_));
        }
      }
      const long long run = std::min<long long>(blockLeft_, (long long)(target_ - wpos_));
      if (blockType_ == 3) {
        const std::size_t p = bits.pos;
        for (long long k = 0; k < run; ++k) window_[(wpos_ + std::uint64_t(k)) & wmask] = at8(data, p + std::size_t(k));
        bits.pos = p + std::size_t(run);
        wpos_ += std::uint64_t(run);
        blockLeft_ -= run;
        if (blockLeft_ == 0 && rawOdd_) bits.pos += 1;
        continue;
      }
      std::uint32_t r0 = r_[0], r1 = r_[1], r2 = r_[2];
      const bool aligned = blockType_ == 2;
      const std::uint64_t stop = wpos_ + std::uint64_t(run);
      const std::uint64_t before = wpos_;
      while (wpos_ < stop) {
        unsigned sym = bits.decode(main_);
        if (sym < 256) {
          window_[wpos_ & wmask] = std::uint8_t(sym);
          ++wpos_;
          continue;
        }
        sym -= 256;
        unsigned length = sym & 7;
        if (length == 7) {
          if (!hasLens_) fail("LZX: length tree missing");
          length += bits.decode(lens_);
        }
        length += 2;
        const unsigned slot = sym >> 3;
        std::uint32_t off;
        if (slot > 2) {
          const int extra = Extra()[slot];
          off = base_[slot] - 2;
          if (aligned && extra >= 3) {
            if (extra > 3) off += bits.read(extra - 3) << 3;
            off += bits.decode(aligned_);
          } else if (extra) {
            off += bits.read(extra);
          }
          r2 = r1, r1 = r0, r0 = off;
        } else if (slot == 0) {
          off = r0;
        } else if (slot == 1) {
          off = r1;
          r1 = r0, r0 = off;
        } else {
          off = r2;
          r2 = r0, r0 = off;
        }
        const long long src = (long long)wpos_ - (long long)off;
        if (src < 0 && wpos_ < wsize_) fail("LZX: match before the start");
        for (unsigned k = 0; k < length; ++k)
          window_[(wpos_ + k) & wmask] = window_[std::uint64_t(src + (long long)k) & wmask];
        wpos_ += length;
      }
      r_ = {r0, r1, r2};
      blockLeft_ -= (long long)(wpos_ - before);
    }
    const std::uint64_t n = wpos_ - start;
    if (n > wsize_) fail("LZX: frame larger than the window");
    Bytes out(n);
    for (std::uint64_t k = 0; k < n; ++k) out[k] = window_[(start + k) & wmask];
    if (e8_ && n > 10) {
      for (std::uint64_t i = 0; i < n - 10;) {
        if (out[i] == 0xE8) {
          const long long cur = (long long)(start + i);
          std::int32_t absv;
          std::memcpy(&absv, &out[i + 1], 4);
          if (-cur <= absv && absv < (long long)e8_) {
            const std::int32_t rel = std::int32_t(absv >= 0 ? absv - cur : absv + (long long)e8_);
            std::memcpy(&out[i + 1], &rel, 4);
          }
          i += 5;
        } else {
          ++i;
        }
      }
    }
    return out;
  }

private:
  void lengths(Bits &bits, std::vector<int> &lens, std::size_t first, std::size_t last) {
    std::vector<int> pre(20);
    for (auto &x : pre) x = int(bits.read(4));
    const Huff pt = table(pre);
    std::size_t x = first;
    while (x < last) {
      const unsigned z = bits.decode(pt);
      if (z == 17) {
        const unsigned y = bits.read(4) + 4;
        for (unsigned k = 0; k < y && x + k < lens.size(); ++k) lens[x + k] = 0;
        x += y;
      } else if (z == 18) {
        const unsigned y = bits.read(5) + 20;
        for (unsigned k = 0; k < y && x + k < lens.size(); ++k) lens[x + k] = 0;
        x += y;
      } else if (z == 19) {
        const unsigned y = bits.read(1) + 4;
        const unsigned z2 = bits.decode(pt);
        if (x >= lens.size()) fail("LZX: lengths past the end");
        const int v = (lens[x] + 17 - int(z2)) % 17;
        for (unsigned k = 0; k < y && x + k < lens.size(); ++k) lens[x + k] = v;
        x += y;
      } else {
        lens[x] = (lens[x] + 17 - int(z)) % 17;
        ++x;
      }
    }
  }

  std::uint64_t wsize_;
  std::vector<std::uint8_t> window_;
  std::uint64_t wpos_ = 0;
  int slots_;
  std::vector<int> mainLengths_, lenLengths_;
  std::array<std::uint32_t, 3> r_{1, 1, 1};
  bool header_ = false;
  std::uint32_t e8_ = 0;
  int blockType_ = 0;
  long long blockLeft_ = 0;
  std::uint64_t target_ = 0;
  long long rawOdd_ = 0;
  Huff main_, lens_, aligned_;
  bool hasLens_ = false;
  std::array<std::uint32_t, 51> base_{};
};

Bytes xmemDecompress(const Bytes &data, std::size_t pos, std::size_t end, std::size_t outSize) {
  Lzx lzx(17);
  Bytes out;
  while (out.size() < outSize && pos < end) {
    const unsigned hi = at8(data, pos);
    unsigned frameSize, block;
    if (hi == 0xFF) {
      frameSize = unsigned(at8(data, pos + 1) << 8 | at8(data, pos + 2));
      block = unsigned(at8(data, pos + 3) << 8 | at8(data, pos + 4));
      pos += 5;
    } else {
      frameSize = 0x8000;
      block = hi << 8 | at8(data, pos + 1);
      pos += 2;
    }
    if (block == 0 || frameSize == 0) break;
    const Bytes f = lzx.frame(data, pos, pos + block, frameSize);
    out.insert(out.end(), f.begin(), f.end());
    pos += block;
  }
  if (out.size() < outSize) fail("LZX: chunk ended after " + std::to_string(out.size()) + " bytes");
  out.resize(outSize);
  return out;
}

}  // namespace


namespace {

// ---- archives (.das/.drs/.udas): part table at 0x20, part 0 a DAT archive ----------------------------------------

struct Archive {
  Bytes data;
  bool big = true;
  struct Part {
    std::uint32_t type, size, x, off;
    std::array<std::uint8_t, 16> tail;
  };
  std::vector<Part> parts;
  Bytes body;
  std::vector<std::uint32_t> offsets;
  std::size_t rel = 0;
  std::vector<std::array<std::uint8_t, 4>> types;

  std::uint32_t u(const Bytes &b, std::size_t p) const { return big ? be32(b, p) : le32(b, p); }

  Archive(Bytes d, bool bigEndian) : data(std::move(d)), big(bigEndian) {
    for (int i = 0; i < 31; ++i) {
      const std::size_t r = 0x20 + std::size_t(i) * 0x20;
      Part p{u(data, r), u(data, r + 4), u(data, r + 8), u(data, r + 12), {}};
      if (p.type == 0xFFFFFFFFu) break;
      std::memcpy(p.tail.data(), &data.at(r + 0x10), 16);
      parts.push_back(p);
    }
    if (parts.empty() || parts[0].type != 0) fail("part 0 is not the data archive");
    if (std::size_t(parts[0].off) + parts[0].size > data.size()) fail("the data archive runs past the file");
    body.assign(data.begin() + parts[0].off, data.begin() + parts[0].off + parts[0].size);
    const std::uint32_t n = u(body, 0);
    if (n > 4096) fail("not an archive");
    for (std::uint32_t i = 0; i < n; ++i) offsets.push_back(u(body, 16 + i * 4));
    const std::uint32_t r = u(body, 4);
    rel = 16 + std::size_t(n) * 8 <= r && r < body.size() && r % 32 == 0 ? r : 0;
    for (std::uint32_t i = 0; i < n; ++i) {
      std::array<std::uint8_t, 4> t{};
      std::memcpy(t.data(), &body.at(16 + std::size_t(n) * 4 + i * 4), 4);
      types.push_back(t);
    }
  }
  std::size_t count() const { return offsets.size(); }
  Bytes entry(std::size_t i) const {
    const std::size_t start = offsets[i];
    const std::size_t stop = i + 1 < offsets.size() ? offsets[i + 1] : (rel ? rel : body.size());
    if (start == 0 || start >= stop || stop > body.size()) return {};
    return Bytes(body.begin() + long(start), body.begin() + long(stop));
  }
  std::string kind(std::size_t i) const {
    std::string k(types[i].begin(), types[i].end());
    while (!k.empty() && k.back() == 0) k.pop_back();
    for (auto &c : k) c = char(std::toupper(static_cast<unsigned char>(c)));
    return k;
  }
};

// The PC archive seen with the disc's entries (Aligned): a mod's archive may hold entries the disc's lacks
struct PcView {
  const Archive *pc = nullptr;
  std::vector<long> map;  // per disc entry: the PC entry, -1 none
  std::vector<std::size_t> dropped;
  std::string kind(std::size_t i) const { return map[i] >= 0 ? pc->kind(std::size_t(map[i])) : ""; }
  Bytes entry(std::size_t i) const { return map[i] >= 0 ? pc->entry(std::size_t(map[i])) : Bytes{}; }
};

// difflib.SequenceMatcher(None, a, b, autojunk=False).get_matching_blocks(), for the kinds
void matching(const std::vector<std::string> &a, const std::vector<std::string> &b, std::size_t alo, std::size_t ahi,
              std::size_t blo, std::size_t bhi, std::vector<std::array<std::size_t, 3>> &out) {
  // find_longest_match: the longest equal run, earliest in a, then in b
  std::size_t besti = alo, bestj = blo, bestsize = 0;
  std::map<std::size_t, std::size_t> j2len;
  for (std::size_t i = alo; i < ahi; ++i) {
    std::map<std::size_t, std::size_t> next;
    for (std::size_t j = blo; j < bhi; ++j) {
      if (a[i] != b[j]) continue;
      const auto it = j > 0 ? j2len.find(j - 1) : j2len.end();
      const std::size_t k = (it != j2len.end() ? it->second : 0) + 1;
      next[j] = k;
      if (k > bestsize) besti = i - k + 1, bestj = j - k + 1, bestsize = k;
    }
    j2len.swap(next);
  }
  if (!bestsize) return;
  if (alo < besti && blo < bestj) matching(a, b, alo, besti, blo, bestj, out);
  out.push_back({besti, bestj, bestsize});
  if (besti + bestsize < ahi && bestj + bestsize < bhi) matching(a, b, besti + bestsize, ahi, bestj + bestsize, bhi, out);
}

PcView align(const Archive &gc, const Archive &pc) {
  PcView v;
  v.pc = &pc;
  const std::size_t n = gc.count();
  std::vector<std::string> gk, pk;
  for (std::size_t i = 0; i < n; ++i) gk.push_back(gc.kind(i));
  for (std::size_t i = 0; i < pc.count(); ++i) pk.push_back(pc.kind(i));
  v.map.assign(n, -1);
  if (pc.count() == n) {
    for (std::size_t i = 0; i < n; ++i) v.map[i] = long(i);
    return v;
  }
  bool sameLayout = pk.size() >= gk.size();
  for (std::size_t i = 0; sameLayout && i < gk.size(); ++i)
    sameLayout = gk[i] == pk[i] || gk[i].empty() || pk[i].empty();
  std::vector<bool> used(pk.size(), false);
  if (sameLayout) {
    for (std::size_t i = 0; i < n; ++i)
      if (!gk[i].empty() && !pk[i].empty()) v.map[i] = long(i), used[i] = true;
  } else {
    std::vector<std::array<std::size_t, 3>> blocks;
    matching(gk, pk, 0, gk.size(), 0, pk.size(), blocks);
    blocks.push_back({gk.size(), pk.size(), 0});
    // the opcodes: "equal" blocks map entry by entry, so does a "replace" of equal lengths
    std::size_t i = 0, j = 0;
    for (const auto &blk : blocks) {
      const std::size_t ai = blk[0], bj = blk[1], size = blk[2];
      if (i < ai && j < bj && ai - i == bj - j)
        for (std::size_t k = 0; k < ai - i; ++k) v.map[i + k] = long(j + k);
      for (std::size_t k = 0; k < size; ++k) v.map[ai + k] = long(bj + k);
      i = ai + size, j = bj + size;
    }
    for (long m : v.map)
      if (m >= 0) used[std::size_t(m)] = true;
  }
  for (std::size_t j = 0; j < pk.size(); ++j)
    if (!used[j] && (!sameLayout || !pk[j].empty())) v.dropped.push_back(j);
  return v;
}

Bytes buildBody(const std::vector<Bytes> &entries, const std::vector<std::array<std::uint8_t, 4>> &types) {
  const std::size_t n = entries.size();
  Bytes out(align(16 + n * 8), 0);
  set32(out, 0, std::uint32_t(n));
  for (std::size_t i = 0; i < n; ++i) {
    std::memcpy(&out[16 + n * 4 + i * 4], types[i].data(), 4);
    set32(out, 16 + i * 4, std::uint32_t(out.size()));
    if (entries[i].empty()) continue;
    out.insert(out.end(), entries[i].begin(), entries[i].end());
    pad(out);
  }
  return out;
}

Bytes buildArchive(const Archive &gc, Bytes body) {
  if (gc.rel && be32(body, 4) == 0) {
    pad(body);
    set32(body, 4, std::uint32_t(body.size()));
    body.insert(body.end(), gc.body.begin() + long(gc.rel), gc.body.end());
  }
  Bytes out(gc.data.begin(), gc.data.begin() + 0x20);
  Bytes table(0x3E0, 0);
  std::size_t pos = 0x400 + align(body.size());
  std::vector<Bytes> rest;
  for (std::size_t i = 0; i < gc.parts.size(); ++i) {
    const auto &p = gc.parts[i];
    std::uint32_t recOff, recSize;
    if (i == 0) {
      recOff = 0x400, recSize = std::uint32_t(body.size());
    } else {
      recOff = std::uint32_t(pos), recSize = p.size;
      rest.emplace_back(gc.data.begin() + p.off, gc.data.begin() + p.off + p.size);
      pos = align(pos + p.size);
    }
    set32(table, i * 0x20, p.type), set32(table, i * 0x20 + 4, recSize), set32(table, i * 0x20 + 8, p.x),
        set32(table, i * 0x20 + 12, recOff);
    std::memcpy(&table[i * 0x20 + 0x10], p.tail.data(), 16);
  }
  set32(table, gc.parts.size() * 0x20, 0xFFFFFFFFu);
  out.insert(out.end(), table.begin(), table.end());
  out.insert(out.end(), body.begin(), body.end());
  pad(out);
  for (const auto &r : rest) {
    out.insert(out.end(), r.begin(), r.end());
    pad(out);
  }
  return out;
}

// ---- models --------------------------------------------------------------------------------------------------------

int prim(unsigned type) {
  switch (type) {
  case 6: return 0x98;  // strip
  case 8: return 0x80;  // quads
  case 5: return 0x90;  // triangles
  default: return -1;
  }
}

using Weight = std::vector<std::pair<int, int>>;  // (bone, rate)

struct Run {
  Bytes raw;  // the part header's bytes 0..0x17
  std::uint32_t npoly;
  std::vector<std::pair<unsigned, unsigned>> runs;  // (type, count)
};

struct Model {  // a PC model (little-endian, the fields of cModelData)
  const Bytes &b;
  std::uint32_t head, x04, x08, clr, tex, wgt, parts, flags, ntex, shape, vtx, nrm, version, blend = 0, flip = 0,
      vidx = 0, nidx = 0;
  unsigned wpal, nparts, nlist, shift, x29, wext, nvtx, nnrm;
  std::vector<std::map<unsigned, std::array<int, 3>>> shapes;

  // `corners`: a model built here with more corners than the header's 16 bits count (0: the header's); its face shapes
  // then number the corners in 32 bits
  explicit Model(const Bytes &blob, std::size_t corners = 0) : b(blob) {
    if (blob.size() < 0x50) fail("not a model (too short)");
    head = le32(b, 0), x04 = le32(b, 4), x08 = le32(b, 8), clr = le32(b, 0xC), tex = le32(b, 0x10), wgt = le32(b, 0x14);
    wpal = b[0x18], nparts = b[0x19], nlist = le16(b, 0x1A);
    parts = le32(b, 0x1C), flags = le32(b, 0x20), ntex = le32(b, 0x24);
    shift = b[0x28], x29 = b[0x29], wext = le16(b, 0x2A);
    shape = le32(b, 0x2C), vtx = le32(b, 0x30), nrm = le32(b, 0x34);
    nvtx = le16(b, 0x38), nnrm = le16(b, 0x3A), version = le32(b, 0x3C);
    if (corners) nvtx = nnrm = unsigned(corners);
    if (version == 0x20030818) blend = le32(b, 0x40), flip = le32(b, 0x44), vidx = le32(b, 0x48), nidx = le32(b, 0x4C);
    if (version != 0x20010801 && version != 0x20030817 && version != 0x20030818)
      fail(fmt("not a model (version %#x)", version));
    if (shape) {
      const std::uint32_t n = le32(b, shape);
      for (std::uint32_t k = 0; k < n; ++k) {
        const std::uint32_t ofs = le32(b, shape + 4 + k * 8);
        const std::int32_t cnt = std::int32_t(le32(b, shape + 8 + k * 8));
        std::map<unsigned, std::array<int, 3>> d;
        for (std::int32_t j = 0; j < cnt; ++j) {
          const std::size_t q = shape + 4 + ofs + std::size_t(j) * (corners ? 10 : 8) + (corners ? 2 : 0);
          d[corners ? le32(b, q - 2) : le16(b, q)] = {les16(b, q + 2), les16(b, q + 4), les16(b, q + 6)};
        }
        shapes.push_back(std::move(d));
      }
    }
    if (nvtx != nnrm) fail(fmt("vertices %u, normals %u: the PC layout has one of each", nvtx, nnrm));
  }
  std::array<double, 3> f3(std::uint32_t off, unsigned i) const {
    return {lef32(b, off + i * 12), lef32(b, off + i * 12 + 4), lef32(b, off + i * 12 + 8)};
  }
  std::vector<Run> runs() const {
    std::vector<Run> out;
    std::size_t p = parts;
    for (unsigned k = 0; k < nlist; ++k) {
      const std::uint32_t size = le32(b, p + 0x18), npoly = le32(b, p + 0x1C);
      const std::uint32_t cnt = size >= 4 ? le32(b, p + 0x20) : 0;
      Run r;
      r.raw.assign(b.begin() + long(p), b.begin() + long(p + 0x18));
      r.npoly = npoly;
      for (std::uint32_t i = 0; i < cnt; ++i) r.runs.push_back({le16(b, p + 0x24 + i * 4), le16(b, p + 0x26 + i * 4)});
      out.push_back(std::move(r));
      p += 0x20 + size;
    }
    return out;
  }
  std::vector<Weight> weights() const {
    const unsigned n = wext > 0xFF ? wext : wpal;
    std::vector<Weight> out;
    for (unsigned i = 0; i < n; ++i) {
      const std::size_t w = wgt + std::size_t(i) * 8;
      const unsigned k = std::min<unsigned>(at8(b, w + 3), 3);
      Weight e;
      for (unsigned j = 0; j < k; ++j) e.push_back({at8(b, w + j), at8(b, w + 4 + j)});
      out.push_back(e);
    }
    return out;
  }
  // (raw 4 bytes, position) per part
  std::vector<std::pair<std::array<std::uint8_t, 4>, std::array<float, 3>>> bones() const {
    std::vector<std::pair<std::array<std::uint8_t, 4>, std::array<float, 3>>> out;
    for (unsigned i = 0; i < nparts; ++i) {
      const std::size_t r = head + std::size_t(i) * 16;
      std::array<std::uint8_t, 4> raw{at8(b, r), at8(b, r + 1), at8(b, r + 2), at8(b, r + 3)};
      out.push_back({raw, {lef32(b, r + 4), lef32(b, r + 8), lef32(b, r + 12)}});
    }
    return out;
  }
};

struct Merged {
  std::vector<Weight> entries;
  std::vector<int> remap;
  int step = 1;
};

Merged mergeWeights(const std::vector<Weight> &entries, std::size_t cap) {
  for (int step : {1, 2, 5, 10, 15, 20, 25, 34, 50, 100}) {
    std::map<Weight, int> index;
    Merged m;
    m.step = step;
    for (const auto &e : entries) {
      Weight key;
      if (e.empty()) {
        key = {{0, 100}};
      } else {
        std::vector<std::pair<int, int>> infl;
        for (const auto &[bone, w] : e) {
          const long long r = std::max<long long>(0, pyround(double(w) / double(step)) * step);
          if (r > 0) infl.push_back({bone, int(r)});
        }
        if (infl.empty()) {
          // max(e, key=rate): the first of the largest
          auto best = e.begin();
          for (auto it = e.begin(); it != e.end(); ++it)
            if (it->second > best->second) best = it;
          infl = {{best->first, 100}};
        }
        long long total = 0;
        for (const auto &x : infl) total += x.second;
        std::vector<std::pair<int, double>> scaled;
        for (const auto &x : infl) scaled.push_back({x.first, double(x.second) * 100.0 / double(total)});
        std::stable_sort(scaled.begin(), scaled.end(), [](const auto &a, const auto &b) { return -a.second < -b.second; });
        std::vector<int> rates;
        long long sum = 0;
        for (const auto &x : scaled) rates.push_back(int(pyround(x.second))), sum += rates.back();
        rates[0] += int(100 - sum);
        for (std::size_t k = 0; k < scaled.size(); ++k) key.push_back({scaled[k].first, rates[k]});
        std::sort(key.begin(), key.end());
      }
      auto it = index.find(key);
      if (it == index.end()) {
        it = index.emplace(key, int(m.entries.size())).first;
        m.entries.push_back(key);
      }
      m.remap.push_back(it->second);
    }
    if (m.entries.size() <= cap) return m;
  }
  fail("weights do not fit " + std::to_string(cap) + " entries");
}

// the disc model's parts records (16 bytes each, big-endian as they are)
std::vector<Bytes> gcBoneRecords(const Bytes &gcModel) {
  std::vector<Bytes> out;
  const unsigned n = at8(gcModel, 0x19);
  for (unsigned i = 0; i < n; ++i)
    out.emplace_back(gcModel.begin() + long(0x60 + i * 16), gcModel.begin() + long(0x70 + i * 16));
  return out;
}

// Per PC part: the disc's part it is drawn with (rebind_map); `moved` the PC parts that are not alike on the disc
std::map<int, int> rebindMap(const Bytes &gcModel, const Bytes &pcModel, std::vector<int> *moved) {
  std::map<int, std::pair<int, std::array<float, 3>>> gb;
  for (const auto &r : gcBoneRecords(gcModel)) gb[r[0]] = {r[1], {bef32(r, 4), bef32(r, 8), bef32(r, 12)}};
  std::map<int, std::pair<int, std::array<float, 3>>> pc;
  for (const auto &[raw, xyz] : Model(pcModel).bones()) pc[raw[0]] = {raw[1], xyz};
  std::set<int> same;
  for (const auto &[bone, v] : pc) {
    auto it = gb.find(bone);
    if (it == gb.end() || it->second.first != v.first) continue;
    float d = 0;
    for (int k = 0; k < 3; ++k) d = std::max(d, std::fabs(it->second.second[std::size_t(k)] - v.second[std::size_t(k)]));
    if (d <= 0.5f) same.insert(bone);
  }
  if (same.empty()) fail("the skeletons have no part in common");
  std::map<int, int> out;
  for (const auto &[bone, v] : pc) {
    int a = bone, hops = 0;
    while (!same.count(a) && pc.count(a) && hops < 256) a = pc[a].first, ++hops;
    out[bone] = same.count(a) ? a : *same.begin();
    if (!same.count(bone) && moved) moved->push_back(bone);
  }
  return out;
}

std::string checkSkeleton(const Bytes &gcModel, const Bytes &pcModel, const Options &o, std::string &log) {
  std::vector<std::tuple<int, int, std::array<float, 3>>> gb, pb;
  for (const auto &r : gcBoneRecords(gcModel)) gb.push_back({r[0], r[1], {bef32(r, 4), bef32(r, 8), bef32(r, 12)}});
  for (const auto &[raw, xyz] : Model(pcModel).bones()) pb.push_back({raw[0], raw[1], xyz});
  if (gb.size() != pb.size()) return fmt("parts %zu (disc) and %zu (PC)", gb.size(), pb.size());
  std::vector<int> moved;
  for (std::size_t i = 0; i < gb.size(); ++i) {
    const auto &[ga, gp, gx] = gb[i];
    const auto &[pa, pp, px] = pb[i];
    float d = 0;
    for (int k = 0; k < 3; ++k) d = std::max(d, std::fabs(gx[std::size_t(k)] - px[std::size_t(k)]));
    if (ga != pa || gp != pp || d > 0.5f) {
      if ((o.allFree || o.bonesFree.count(int(i))) && ga == pa && gp == pp) {
        moved.push_back(int(i));
        continue;
      }
      return fmt("part %zu differs (disc %d/%d, PC %d/%d)", i, ga, gp, pa, pp);
    }
  }
  if (!moved.empty()) {
    std::string list;
    for (int m : moved) list += (list.empty() ? "" : ", ") + std::to_string(m);
    log += "the PC skeleton's parts " + list + " lie elsewhere: the model keeps them, the disc's motions drive them\n";
  }
  return "";
}

struct Converted {
  Bytes blob;
  std::string stats;
};

Converted convertModel(const Bytes &blob, std::size_t cap, const Bytes *rebind, std::size_t corners = 0) {
  const Model m(blob, corners);
  const unsigned nv = m.nvtx;
  std::vector<std::array<double, 3>> pos(nv), nrm(nv);
  std::vector<std::array<double, 2>> uv(nv);
  for (unsigned i = 0; i < nv; ++i) {
    pos[i] = m.f3(m.vtx, i);
    auto n = m.f3(m.nrm, i);
    double l = std::hypot(n[0], n[1], n[2]);
    if (l == 0) l = 1.0;
    nrm[i] = {n[0] / l, n[1] / l, n[2] / l};
    uv[i] = {lef32(blob, m.tex + i * 8), lef32(blob, m.tex + i * 8 + 4)};
  }
  const bool hasClr = (m.flags & 0x80000000u) != 0;
  std::vector<std::array<std::uint8_t, 4>> clr;
  double uvScale;
  int uvLo, uvHi;
  if (hasClr) {
    for (unsigned i = 0; i < nv; ++i)
      clr.push_back({at8(blob, m.clr + i * 4), at8(blob, m.clr + i * 4 + 1), at8(blob, m.clr + i * 4 + 2),
                     at8(blob, m.clr + i * 4 + 3)});
    uvScale = 256.0, uvLo = -32768, uvHi = 32767;
  } else {
    uvScale = 32768.0, uvLo = 0, uvHi = 65535;
  }
  std::vector<unsigned> vw(nv, 0);
  if (m.vidx)
    for (unsigned i = 0; i < nv; ++i) vw[i] = le16(blob, m.vidx + i * 2);
  std::vector<Weight> weights = m.weights();
  if (rebind) {
    const auto bmap = rebindMap(*rebind, blob, nullptr);
    for (auto &e : weights) {
      std::vector<std::pair<int, int>> acc;  // insertion order, as Python's dict
      for (const auto &[bone, w] : e) {
        auto f = bmap.find(bone);
        const int to = f != bmap.end() ? f->second : bone;
        auto it = std::find_if(acc.begin(), acc.end(), [to](const auto &x) { return x.first == to; });
        if (it == acc.end()) acc.push_back({to, w});
        else it->second += w;
      }
      std::stable_sort(acc.begin(), acc.end(), [](const auto &a, const auto &b) { return -a.second < -b.second; });
      e = acc;
    }
  }
  Merged merged;
  if (!weights.empty()) {
    merged = mergeWeights(weights, cap);
  } else {
    merged.entries = {{{0, 100}}};
    merged.remap = {0};
  }
  for (auto &w : vw) w = w < merged.remap.size() ? unsigned(merged.remap[w]) : 0u;
  const bool s8 = merged.entries.size() <= 0xFF;
  double big = 1.0;
  for (const auto &p : pos)
    for (double c : p) big = std::max(big, std::fabs(c));
  int shift = std::max(0, std::min(15, int(std::floor(std::log2(32767.0 / big)))));
  if (m.shift && big * double(1 << m.shift) <= 32767) shift = int(m.shift);
  const double ps = double(1 << shift);

  // shapes: the deltas in the new shift; a vertex keeps its own position when its deltas differ (the lips)
  const double dscale = double(1 << shift) / double(1 << m.shift);
  std::vector<std::map<unsigned, std::array<int, 3>>> deltas;
  for (const auto &sd : m.shapes) {
    std::map<unsigned, std::array<int, 3>> d;
    for (const auto &[v, c] : sd)
      d[v] = {int(pyround(c[0] * dscale)), int(pyround(c[1] * dscale)), int(pyround(c[2] * dscale))};
    deltas.push_back(std::move(d));
  }
  // positions: (x, y, z, weight) unique, with the shape signature in the key
  std::map<std::vector<int>, unsigned> pIndex;
  std::vector<std::array<int, 4>> P;
  std::vector<unsigned> pref(nv);
  for (unsigned v = 0; v < nv; ++v) {
    std::vector<int> key = {quant(pos[v][0], ps), quant(pos[v][1], ps), quant(pos[v][2], ps), int(vw[v])};
    for (const auto &sd : deltas) {
      auto it = sd.find(v);
      if (it == sd.end()) key.insert(key.end(), {0, 0, 0, 0});
      else key.insert(key.end(), {1, it->second[0], it->second[1], it->second[2]});
    }
    auto it = pIndex.find(key);
    if (it == pIndex.end()) {
      it = pIndex.emplace(key, unsigned(P.size())).first;
      P.push_back({key[0], key[1], key[2], key[3]});
    }
    pref[v] = it->second;
  }
  std::map<std::array<int, 4>, unsigned> nIndex;
  std::vector<std::array<int, 4>> N;
  std::vector<unsigned> nref(nv);
  for (unsigned v = 0; v < nv; ++v) {
    std::array<int, 4> key = s8 ? std::array<int, 4>{quant(nrm[v][0], 64, -128, 127), quant(nrm[v][1], 64, -128, 127),
                                                    quant(nrm[v][2], 64, -128, 127), int(vw[v])}
                                : std::array<int, 4>{quant(nrm[v][0], 16384), quant(nrm[v][1], 16384),
                                                    quant(nrm[v][2], 16384), int(vw[v])};
    auto it = nIndex.find(key);
    if (it == nIndex.end()) {
      it = nIndex.emplace(key, unsigned(N.size())).first;
      N.push_back(key);
    }
    nref[v] = it->second;
  }
  std::map<std::array<int, 2>, unsigned> tIndex;
  std::vector<std::array<int, 2>> T;
  std::vector<unsigned> tref(nv);
  for (unsigned v = 0; v < nv; ++v) {
    std::array<int, 2> key{quant(uv[v][0], uvScale, uvLo, uvHi), quant(uv[v][1], uvScale, uvLo, uvHi)};
    auto it = tIndex.find(key);
    if (it == tIndex.end()) {
      it = tIndex.emplace(key, unsigned(T.size())).first;
      T.push_back(key);
    }
    tref[v] = it->second;
  }
  std::map<std::array<std::uint8_t, 4>, unsigned> cIndex;
  std::vector<std::array<std::uint8_t, 4>> C;
  std::vector<unsigned> cref(nv);
  if (hasClr) {
    for (unsigned v = 0; v < nv; ++v) {
      auto it = cIndex.find(clr[v]);
      if (it == cIndex.end()) {
        it = cIndex.emplace(clr[v], unsigned(C.size())).first;
        C.push_back(clr[v]);
      }
      cref[v] = it->second;
    }
  }
  if (std::max({P.size(), N.size(), T.size()}) > 0xFFFF)
    fail(fmt("more than 65535 vertices after merging (%zu), too many corners for one model", std::max({P.size(), N.size(), T.size()})));

  const std::uint32_t flags = (m.flags & ~0x20000000u) | (s8 ? 0x20000000u : 0u);
  Bytes out(0x60, 0);
  std::map<std::string, std::uint32_t> sec;
  auto put = [&](const std::string &name, const Bytes &data, std::size_t a) {
    pad(out, a);
    sec[name] = std::uint32_t(out.size());
    out.insert(out.end(), data.begin(), data.end());
  };
  Bytes head;
  if (rebind) {
    for (const auto &r : gcBoneRecords(*rebind)) head.insert(head.end(), r.begin(), r.end());
  } else {
    for (const auto &[raw, xyz] : m.bones()) {
      head.insert(head.end(), raw.begin(), raw.end());
      for (float f : xyz) putf(head, f);
    }
  }
  put("head", head, 16);
  Bytes vb;
  for (const auto &p : P) put16(vb, unsigned(p[0] & 0xFFFF)), put16(vb, unsigned(p[1] & 0xFFFF)),
      put16(vb, unsigned(p[2] & 0xFFFF)), put16(vb, unsigned(p[3]));
  put("vtx", vb, 32);
  Bytes nb;
  for (const auto &n : N) {
    if (s8) put8(nb, unsigned(n[0] & 0xFF)), put8(nb, unsigned(n[1] & 0xFF)), put8(nb, unsigned(n[2] & 0xFF)),
        put8(nb, unsigned(n[3]));
    else put16(nb, unsigned(n[0] & 0xFFFF)), put16(nb, unsigned(n[1] & 0xFFFF)), put16(nb, unsigned(n[2] & 0xFFFF)),
        put16(nb, unsigned(n[3]));
  }
  put("nrm", nb, 32);
  if (!C.empty()) {
    Bytes cb;
    for (const auto &c : C) cb.insert(cb.end(), c.begin(), c.end());
    put("clr", cb, 32);
  }
  Bytes tb;
  for (const auto &t : T) put16(tb, unsigned(t[0] & 0xFFFF)), put16(tb, unsigned(t[1] & 0xFFFF));
  put("tex", tb, 32);
  Bytes wb;
  for (const auto &e : merged.entries) {
    std::array<int, 3> ids{0, 0, 0}, rates{0, 0, 0};
    for (std::size_t k = 0; k < e.size() && k < 3; ++k) ids[k] = e[k].first, rates[k] = e[k].second;
    if (merged.entries.size() <= 0xFF) {
      put8(wb, unsigned(ids[0])), put8(wb, unsigned(ids[1])), put8(wb, unsigned(ids[2])), put8(wb, unsigned(e.size()));
    } else {
      put16(wb, unsigned(ids[0])), put16(wb, unsigned(ids[1])), put16(wb, unsigned(ids[2])), put16(wb, unsigned(e.size()));
    }
    put8(wb, unsigned(rates[0])), put8(wb, unsigned(rates[1])), put8(wb, unsigned(rates[2])), put8(wb, 0);
  }
  put("wgt", wb, 32);
  Bytes pb;
  unsigned first = 0;
  std::uint64_t totalPolys = 0;
  for (const auto &r : m.runs()) {
    Bytes stream;
    for (const auto &[type, cnt] : r.runs) {
      const int op = prim(type);
      if (op < 0) fail("unknown primitive type " + std::to_string(type));
      put8(stream, unsigned(op)), put16(stream, cnt);
      for (unsigned v = first; v < first + cnt; ++v) {
        if (v >= nv) fail("a run past the vertices");
        put16(stream, pref[v]), put16(stream, nref[v]);
        if (!C.empty()) put16(stream, cref[v]);
        put16(stream, tref[v]);
      }
      first += cnt;
    }
    pad(stream);
    pb.insert(pb.end(), r.raw.begin(), r.raw.end());
    put32(pb, std::uint32_t(stream.size())), put32(pb, r.npoly);
    pb.insert(pb.end(), stream.begin(), stream.end());
    totalPolys += r.npoly;
  }
  if (first != nv) fail(fmt("the runs use %u of %u vertices", first, nv));
  put("parts", pb, 32);
  if (rebind && be32(*rebind, 0x3C) == 0x20030818 && be32(*rebind, 0x40)) {
    const std::uint32_t at = be32(*rebind, 0x40), n = be32(*rebind, at);
    put("blend", Bytes(rebind->begin() + at, rebind->begin() + at + 4 + n * 8), 4);
  } else if (!rebind && m.blend) {
    const std::uint32_t n = le32(blob, m.blend);
    Bytes bl;
    put32(bl, n);
    for (std::uint32_t k = 0; k < n * 4; ++k) put16(bl, le16(blob, m.blend + 4 + k * 2));
    put("blend", bl, 4);
  }
  std::string shapeNote;
  if (!m.shapes.empty()) {
    std::vector<std::vector<std::pair<unsigned, std::array<int, 3>>>> lists;
    for (const auto &sd : deltas) {
      std::map<unsigned, std::array<int, 3>> seen;
      for (const auto &[v, d] : sd)
        if (v < nv && (d[0] || d[1] || d[2])) seen.emplace(pref[v], d);
      lists.emplace_back(seen.begin(), seen.end());
    }
    Bytes table;
    put32(table, std::uint32_t(lists.size()));
    Bytes data;
    const std::uint32_t ofs = std::uint32_t(8 * lists.size());
    for (const auto &lst : lists) {
      put32(table, ofs + std::uint32_t(data.size())), put32(table, std::uint32_t(lst.size()));
      for (const auto &[v, d] : lst) {
        put16(data, v);
        for (int c : d) put16(data, unsigned(std::max(-32768, std::min(32767, c)) & 0xFFFF));
      }
    }
    table.insert(table.end(), data.begin(), data.end());
    put("shape", table, 4);
    std::size_t bad = 0;
    std::string counts;
    for (std::size_t k = 0; k < deltas.size(); ++k) {
      std::map<unsigned, std::array<int, 3>> got(lists[k].begin(), lists[k].end());
      for (unsigned v = 0; v < nv; ++v) {
        auto a = deltas[k].find(v);
        auto g = got.find(pref[v]);
        const std::array<int, 3> d = a != deltas[k].end() ? a->second : std::array<int, 3>{0, 0, 0};
        const std::array<int, 3> gv = g != got.end() ? g->second : std::array<int, 3>{0, 0, 0};
        bad += d != gv;
      }
      counts += (counts.empty() ? "" : "/") + std::to_string(lists[k].size());
    }
    shapeNote = fmt(", %zu shapes (%s deltas), %zu vertices off", lists.size(), counts.c_str(), bad);
    if (bad) fail(fmt("shape deltas do not survive the merge (%zu vertices)", bad));
  }
  if (rebind) {
    if (be32(*rebind, 0x3C) == 0x20030818 && be32(*rebind, 0x44)) {
      const std::uint32_t at = be32(*rebind, 0x44), n = be32(*rebind, at);
      put("flip", Bytes(rebind->begin() + at, rebind->begin() + at + 4 + n * 2), 4);
    }
  } else if (m.flip) {
    const std::uint32_t n = be32(blob, m.flip);  // the PC keeps it big-endian, as on the disc
    put("flip", Bytes(blob.begin() + m.flip, blob.begin() + m.flip + 4 + n * 2), 4);
  }
  pad(out);
  auto get = [&](const char *k) { auto it = sec.find(k); return it != sec.end() ? it->second : 0u; };
  Bytes hdr;
  put32(hdr, sec["head"]), put32(hdr, m.x04), put32(hdr, m.version == 0x20030818 ? 0x50u : m.x08);
  put32(hdr, get("clr")), put32(hdr, sec["tex"]), put32(hdr, sec["wgt"]);
  put8(hdr, unsigned(merged.entries.size() & 0xFF)), put8(hdr, rebind ? at8(*rebind, 0x19) : m.nparts),
      put16(hdr, m.nlist);
  put32(hdr, sec["parts"]), put32(hdr, flags), put32(hdr, m.ntex);
  put8(hdr, unsigned(shift)), put8(hdr, m.x29), put16(hdr, unsigned(merged.entries.size() & 0xFFFF));
  put32(hdr, get("shape")), put32(hdr, sec["vtx"]), put32(hdr, sec["nrm"]);
  put16(hdr, unsigned(P.size())), put16(hdr, unsigned(N.size())), put32(hdr, m.version);
  if (m.version == 0x20030818) put32(hdr, get("blend")), put32(hdr, get("flip"));
  std::copy(hdr.begin(), hdr.end(), out.begin());
  Converted c;
  c.stats = fmt("%zu vertices (PC %u), %zu normals, %zu texture coordinates, %llu polygons, weights %zu -> %zu "
                "(step %d%%), shift %d, %s normals%s, %zu bytes (PC %zu)",
                P.size(), nv, N.size(), T.size(), (unsigned long long)totalPolys, weights.size(),
                merged.entries.size(), merged.step, shift, s8 ? "s8" : "s16", shapeNote.c_str(), out.size(),
                blob.size());
  c.blob = std::move(out);
  return c;
}

}  // namespace


namespace {

// ---- textures ------------------------------------------------------------------------------------------------------

struct Rgba {
  int w = 0, h = 0;
  std::vector<std::uint8_t> px;  // w * h * 4
};

void rgb565(unsigned c, std::uint8_t *o) {
  o[0] = std::uint8_t(((c >> 11) & 31) * 255 / 31), o[1] = std::uint8_t(((c >> 5) & 63) * 255 / 63),
  o[2] = std::uint8_t((c & 31) * 255 / 31);
}

// Pillow's 565 expansion (bcn decoder: the top bits repeated)
void pil565(unsigned v, std::uint8_t *c) {
  const unsigned r = (v & 0xF800) >> 8, g = (v & 0x07E0) >> 3, b = (v & 0x001F) << 3;
  c[0] = std::uint8_t(r | r >> 5), c[1] = std::uint8_t(g | g >> 6), c[2] = std::uint8_t(b | b >> 5);
}

// A DDS file (DXT1, DXT3, DXT5 or uncompressed RGB(A) with masks) as RGBA, as Pillow reads it
bool decodeDds(const Bytes &d, Rgba &img, std::string *why) {
  if (d.size() < 128 || std::memcmp(d.data(), "DDS ", 4) != 0) {
    if (why) *why = "not a DDS file";
    return false;
  }
  const std::uint32_t h = le32(d, 12), w = le32(d, 16), pfFlags = le32(d, 80), four = le32(d, 84),
                      bits = le32(d, 88);
  if (!w || !h || w > 8192 || h > 8192) {
    if (why) *why = "bad size";
    return false;
  }
  img.w = int(w), img.h = int(h);
  img.px.assign(std::size_t(w) * h * 4, 0);
  const std::size_t base = 128;
  if (pfFlags & 4) {
    const bool dxt1 = four == 0x31545844u, dxt3 = four == 0x33545844u, dxt5 = four == 0x35545844u;
    if (!dxt1 && !dxt3 && !dxt5) {
      if (why) *why = fmt("DDS kind %c%c%c%c", char(four), char(four >> 8), char(four >> 16), char(four >> 24));
      return false;
    }
    const std::size_t blockBytes = dxt1 ? 8 : 16;
    const std::uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
    if (base + std::size_t(bw) * bh * blockBytes > d.size()) {
      if (why) *why = "truncated DDS";
      return false;
    }
    for (std::uint32_t by = 0; by < bh; ++by)
      for (std::uint32_t bx = 0; bx < bw; ++bx) {
        const std::size_t b = base + (std::size_t(by) * bw + bx) * blockBytes;
        std::uint8_t alpha[16];
        std::fill(alpha, alpha + 16, 255);
        std::size_t cb = b;
        if (dxt3) {
          for (int k = 0; k < 16; ++k) alpha[k] = std::uint8_t(((d[b + std::size_t(k / 2)] >> (4 * (k % 2))) & 15) * 17);
          cb = b + 8;
        } else if (dxt5) {
          const unsigned a0 = d[b], a1 = d[b + 1];
          std::uint64_t ab = 0;
          for (int k = 0; k < 6; ++k) ab |= std::uint64_t(d[b + 2 + std::size_t(k)]) << (8 * k);
          unsigned pal[8];
          pal[0] = a0, pal[1] = a1;
          if (a0 > a1)
            for (int k = 1; k < 7; ++k) pal[k + 1] = ((7 - unsigned(k)) * a0 + unsigned(k) * a1) / 7;
          else {
            for (int k = 1; k < 5; ++k) pal[k + 1] = ((5 - unsigned(k)) * a0 + unsigned(k) * a1) / 5;
            pal[6] = 0, pal[7] = 255;
          }
          for (int k = 0; k < 16; ++k) alpha[k] = std::uint8_t(pal[(ab >> (3 * k)) & 7]);
          cb = b + 8;
        }
        const unsigned c0 = unsigned(d[cb] | d[cb + 1] << 8), c1 = unsigned(d[cb + 2] | d[cb + 3] << 8);
        const std::uint32_t idx = le32(d, cb + 4);
        std::uint8_t pal[4][4];
        pil565(c0, pal[0]), pil565(c1, pal[1]);
        pal[0][3] = pal[1][3] = 255;
        if (c0 > c1 || !dxt1) {
          for (int k = 0; k < 3; ++k) {
            pal[2][k] = std::uint8_t((2 * pal[0][k] + pal[1][k]) / 3);
            pal[3][k] = std::uint8_t((pal[0][k] + 2 * pal[1][k]) / 3);
          }
          pal[2][3] = pal[3][3] = 255;
        } else {
          for (int k = 0; k < 3; ++k) pal[2][k] = std::uint8_t((pal[0][k] + pal[1][k]) / 2), pal[3][k] = 0;
          pal[2][3] = 255, pal[3][3] = 0;
        }
        for (int k = 0; k < 16; ++k) {
          const std::uint32_t x = bx * 4 + std::uint32_t(k % 4), y = by * 4 + std::uint32_t(k / 4);
          if (x >= w || y >= h) continue;
          const auto *c = pal[(idx >> (2 * k)) & 3];
          auto *o = &img.px[(std::size_t(y) * w + x) * 4];
          o[0] = c[0], o[1] = c[1], o[2] = c[2], o[3] = dxt1 ? c[3] : alpha[k];
        }
      }
    return true;
  }
  if (pfFlags & 0x40) {  // RGB with masks
    const std::uint32_t rm = le32(d, 92), gm = le32(d, 96), bm = le32(d, 100), am = (pfFlags & 1) ? le32(d, 104) : 0;
    if (bits != 32 && bits != 24) {
      if (why) *why = fmt("DDS %u-bit colour", bits);
      return false;
    }
    const std::size_t step = bits / 8;
    if (base + std::size_t(w) * h * step > d.size()) {
      if (why) *why = "truncated DDS";
      return false;
    }
    auto chan = [](std::uint32_t v, std::uint32_t mask) -> std::uint8_t {
      if (!mask) return 255;
      int sh = 0;
      while (!((mask >> sh) & 1)) ++sh;
      const std::uint32_t max = mask >> sh;
      return std::uint8_t(((v & mask) >> sh) * 255 / max);
    };
    for (std::uint32_t i = 0; i < w * h; ++i) {
      std::uint32_t v = 0;
      for (std::size_t k = 0; k < step; ++k) v |= std::uint32_t(d[base + i * step + k]) << (8 * k);
      auto *o = &img.px[std::size_t(i) * 4];
      o[0] = chan(v, rm), o[1] = chan(v, gm), o[2] = chan(v, bm), o[3] = am ? chan(v, am) : 255;
    }
    return true;
  }
  if (why) *why = "DDS kind not read here";
  return false;
}

// A TGA image (true colour, 24 or 32 bits, plain or run-length; the PC packs hold some among the DDS) as Pillow reads it
bool decodeTga(const Bytes &d, Rgba &img, std::string *why) {
  if (d.size() < 18) return false;
  const unsigned idLen = d[0], cmap = d[1], type = d[2], w = le16(d, 12), h = le16(d, 14), bpp = d[16], desc = d[17];
  if (cmap || (type != 2 && type != 10) || (bpp != 24 && bpp != 32) || !w || !h || w > 8192 || h > 8192) {
    if (why) *why = "not a DDS or TGA image this reads";
    return false;
  }
  const std::size_t step = bpp / 8, count = std::size_t(w) * h;
  std::size_t p = 18 + idLen;
  std::vector<std::uint8_t> raw(count * 4);
  auto pixel = [&](std::size_t i, std::size_t at) {
    raw[i * 4] = d[at + 2], raw[i * 4 + 1] = d[at + 1], raw[i * 4 + 2] = d[at], raw[i * 4 + 3] = step == 4 ? d[at + 3] : 255;
  };
  if (type == 2) {
    if (p + count * step > d.size()) {
      if (why) *why = "truncated TGA";
      return false;
    }
    for (std::size_t i = 0; i < count; ++i) pixel(i, p + i * step);
  } else {
    std::size_t i = 0;
    while (i < count) {
      if (p >= d.size()) {
        if (why) *why = "truncated TGA";
        return false;
      }
      const unsigned head = d[p++], n = (head & 0x7F) + 1;
      if (head & 0x80) {
        if (p + step > d.size()) return false;
        for (unsigned k = 0; k < n && i < count; ++k) pixel(i++, p);
        p += step;
      } else {
        if (p + n * step > d.size()) return false;
        for (unsigned k = 0; k < n && i < count; ++k) pixel(i++, p + k * step);
        p += n * step;
      }
    }
  }
  img.w = int(w), img.h = int(h);
  img.px.resize(count * 4);
  const bool top = desc & 0x20, right = desc & 0x10;
  for (unsigned y = 0; y < h; ++y)
    for (unsigned x = 0; x < w; ++x) {
      const unsigned sy = top ? y : h - 1 - y, sx = right ? w - 1 - x : x;
      std::memcpy(&img.px[(std::size_t(y) * w + x) * 4], &raw[(std::size_t(sy) * w + sx) * 4], 4);
    }
  return true;
}

// Pillow's resize of an RGBA image (bicubic, a = -0.5, its support widened when shrinking; premultiplied alpha)
double cubic(double x) {
  const double a = -0.5;
  x = std::fabs(x);
  if (x < 1) return ((a + 2) * x - (a + 3)) * x * x + 1;
  if (x < 2) return (((x - 5) * x + 8) * x - 4) * a;
  return 0;
}

std::vector<double> resample1d(const std::vector<double> &src, int inSize, int outSize, int stride, int lines,
                               bool horizontal) {
  // src: horizontal: lines rows of inSize * 4 values; vertical: inSize rows of stride values (stride = lines * 4)
  std::vector<double> out(horizontal ? std::size_t(lines) * outSize * 4 : std::size_t(outSize) * stride);
  const double scale = double(inSize) / outSize, filterscale = std::max(1.0, scale), support = 2.0 * filterscale;
  for (int o = 0; o < outSize; ++o) {
    const double center = (o + 0.5) * scale;
    const int xmin = std::max(0, int(std::floor(center - support + 0.5)));
    const int xmax = std::min(inSize, int(std::floor(center + support + 0.5)));
    std::vector<double> k;
    double ww = 0;
    for (int x = xmin; x < xmax; ++x) {
      const double v = cubic((x - center + 0.5) / filterscale);
      k.push_back(v);
      ww += v;
    }
    if (ww != 0)
      for (auto &v : k) v /= ww;
    if (horizontal) {
      for (int l = 0; l < lines; ++l)
        for (int c = 0; c < 4; ++c) {
          double acc = 0;
          for (int x = xmin; x < xmax; ++x) acc += src[(std::size_t(l) * inSize + std::size_t(x)) * 4 + std::size_t(c)] * k[std::size_t(x - xmin)];
          out[(std::size_t(l) * outSize + std::size_t(o)) * 4 + std::size_t(c)] = acc;
        }
    } else {
      for (int i = 0; i < stride; ++i) {
        double acc = 0;
        for (int x = xmin; x < xmax; ++x) acc += src[std::size_t(x) * std::size_t(stride) + std::size_t(i)] * k[std::size_t(x - xmin)];
        out[std::size_t(o) * std::size_t(stride) + std::size_t(i)] = acc;
      }
    }
  }
  return out;
}

Rgba resize(const Rgba &in, int tw, int th) {
  if (in.w == tw && in.h == th) return in;
  std::vector<double> src(in.px.size());
  for (std::size_t i = 0; i < in.px.size(); i += 4) {
    const double a = in.px[i + 3] / 255.0;
    src[i] = in.px[i] * a, src[i + 1] = in.px[i + 1] * a, src[i + 2] = in.px[i + 2] * a, src[i + 3] = in.px[i + 3];
  }
  const auto hor = resample1d(src, in.w, tw, 0, in.h, true);
  const auto ver = resample1d(hor, in.h, th, tw * 4, tw, false);
  Rgba out;
  out.w = tw, out.h = th;
  out.px.resize(std::size_t(tw) * th * 4);
  auto clip = [](double v) { return std::uint8_t(std::max(0.0, std::min(255.0, std::floor(v + 0.5)))); };
  for (std::size_t i = 0; i < out.px.size(); i += 4) {
    const double a = std::max(0.0, std::min(255.0, ver[i + 3]));
    const std::uint8_t ab = clip(a);
    out.px[i + 3] = ab;
    for (int c = 0; c < 3; ++c) out.px[i + std::size_t(c)] = ab ? clip(ver[i + std::size_t(c)] * 255.0 / std::max(1.0, a)) : 0;
  }
  return out;
}

unsigned c565(const std::uint8_t *c) { return unsigned((c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3); }

Bytes encCmpr(const Rgba &img) {
  Bytes out;
  const int w = img.w, h = img.h;
  for (int ty = 0; ty < h; ty += 8)
    for (int tx = 0; tx < w; tx += 8)
      for (auto [sx, sy] : {std::pair{0, 0}, std::pair{4, 0}, std::pair{0, 4}, std::pair{4, 4}}) {
        std::array<const std::uint8_t *, 16> cols;
        for (int y = 0; y < 4; ++y)
          for (int x = 0; x < 4; ++x) cols[std::size_t(y * 4 + x)] = &img.px[(std::size_t(ty + sy + y) * w + std::size_t(tx + sx + x)) * 4];
        bool transparent = false;
        std::vector<const std::uint8_t *> opaque;
        for (auto *c : cols) {
          if (c[3] < 128) transparent = true;
          else opaque.push_back(c);
        }
        if (opaque.empty()) opaque.assign(cols.begin(), cols.end());
        auto lum = [](const std::uint8_t *c) { return c[0] * 3 + c[1] * 6 + c[2]; };
        const std::uint8_t *a = opaque[0], *b = opaque[0];
        for (auto *c : opaque) {  // Python's max / min: the first of the largest / smallest
          if (lum(c) > lum(a)) a = c;
          if (lum(c) < lum(b)) b = c;
        }
        unsigned c0 = c565(a), c1 = c565(b);
        if (transparent) {
          if (c0 > c1) std::swap(c0, c1);
        } else {
          if (c0 < c1) std::swap(c0, c1);
          if (c0 == c1) {
            c1 = c0 ? c0 - 1 : 0;
            if (c0 == 0) c0 = 1;
          }
        }
        std::uint8_t p0[3], p1[3];
        rgb565(c0, p0), rgb565(c1, p1);
        int pal[4][3];
        int n;
        for (int k = 0; k < 3; ++k) pal[0][k] = p0[k], pal[1][k] = p1[k];
        if (c0 > c1) {
          for (int k = 0; k < 3; ++k) pal[2][k] = (2 * p0[k] + p1[k]) / 3, pal[3][k] = (p0[k] + 2 * p1[k]) / 3;
          n = 4;
        } else {
          for (int k = 0; k < 3; ++k) pal[2][k] = (p0[k] + p1[k]) / 2;
          n = 3;
        }
        std::uint32_t bits = 0;
        for (auto *c : cols) {
          int k;
          if (transparent && c[3] < 128) {
            k = 3;
          } else {
            k = 0;
            long best = -1;
            for (int i = 0; i < n; ++i) {
              long dd = 0;
              for (int j = 0; j < 3; ++j) dd += long(c[j] - pal[i][j]) * long(c[j] - pal[i][j]);
              if (best < 0 || dd < best) best = dd, k = i;
            }
          }
          bits = bits << 2 | unsigned(k);
        }
        put16(out, c0), put16(out, c1), put32(out, bits);
      }
  return out;
}

Bytes encI8(const Rgba &img) {
  bool useAlpha = false;
  for (std::size_t i = 3; i < img.px.size(); i += 4) useAlpha = useAlpha || img.px[i] < 255;
  Bytes out;
  for (int by = 0; by < img.h; by += 4)
    for (int bx = 0; bx < img.w; bx += 8)
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 8; ++x) {
          const auto *c = &img.px[(std::size_t(by + y) * img.w + std::size_t(bx + x)) * 4];
          out.push_back(useAlpha ? c[3] : std::uint8_t((c[0] * 3 + c[1] * 6 + c[2]) / 10));
        }
  return out;
}

Bytes encIa8(const Rgba &img) {
  Bytes out;
  for (int by = 0; by < img.h; by += 4)
    for (int bx = 0; bx < img.w; bx += 4)
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
          const auto *c = &img.px[(std::size_t(by + y) * img.w + std::size_t(bx + x)) * 4];
          out.push_back(c[3]), out.push_back(std::uint8_t((c[0] * 3 + c[1] * 6 + c[2]) / 10));
        }
  return out;
}

// ENCODERS: the PC format -> the GX format and its encoder
int gxFormat(std::uint32_t pcFormat) {
  switch (pcFormat) {
  case 0x0:
  case 0x1: return 0x1;  // I8
  case 0x3: return 0x3;  // IA8
  default: return 0xE;   // CMPR
  }
}
Bytes encode(int gx, const Rgba &img) { return gx == 0x1 ? encI8(img) : gx == 0x3 ? encIa8(img) : encCmpr(img); }

const std::map<int, int> &GxBits() {
  static const std::map<int, int> m = {{0x0, 4}, {0x1, 8}, {0x2, 8}, {0x3, 16}, {0x4, 16}, {0x5, 16}, {0x6, 32},
                                       {0xE, 4}};
  return m;
}

struct DiscImage {
  unsigned h, w, f;
  Bytes data;
};

std::vector<DiscImage> discTextures(const Bytes &tpl) {
  std::vector<DiscImage> out;
  if (tpl.size() < 12 || be32(tpl, 0) != 0x0020AF30) return out;
  const std::uint32_t n = be32(tpl, 4);
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::uint32_t ho = be32(tpl, 12 + i * 8);
    const unsigned h = be16(tpl, ho), w = be16(tpl, ho + 2), f = be32(tpl, ho + 4), data = be32(tpl, ho + 8);
    auto it = GxBits().find(int(f));
    if (it == GxBits().end()) continue;
    const std::size_t len = std::size_t(w) * h * std::size_t(it->second) / 8;
    if (data + len > tpl.size()) continue;
    out.push_back({h, w, f, Bytes(tpl.begin() + data, tpl.begin() + long(data + len))});
  }
  return out;
}

std::size_t tplFound(const Bytes &blob, const Packs &packs) {
  const std::uint32_t n = le32(blob, 4);
  std::size_t found = 0;
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::uint32_t ho = le32(blob, 12 + i * 8), data = le32(blob, ho + 8);
    if (data + 8 <= blob.size() && packs.has(le32(blob, data))) ++found;
  }
  return found;
}

Bytes convertTpl(const Bytes &blob, const Packs &packs, const Options &o, std::vector<std::string> &stats,
                 std::vector<std::string> &notes, const Bytes &gcTpl, const std::set<int> &colourOnly) {
  const std::uint32_t n = le32(blob, 4);
  const auto disc = discTextures(gcTpl);
  const DiscImage *discColour = nullptr;
  for (const auto &t : disc)
    if (t.f == 0xE && (!discColour || t.h * t.w > discColour->h * discColour->w)) discColour = &t;
  struct Out {
    unsigned h, w, gx;
    Bytes data;
    std::uint32_t ws, wt;
    float bias;
  };
  std::vector<Out> images;
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::uint32_t ho = le32(blob, 12 + i * 8);
    const unsigned h = le16(blob, ho), w = le16(blob, ho + 2);
    const std::uint32_t pcFmt = le32(blob, ho + 4), data = le32(blob, ho + 8), ws = le32(blob, ho + 12),
                        wt = le32(blob, ho + 16);
    const float bias = lef32(blob, ho + 28);
    std::uint32_t ref = 0, idx = 0;
    if (data + 8 <= blob.size()) ref = le32(blob, data), idx = le32(blob, data + 4);
    Packs::Image pi;
    std::string why;
    bool got = packs.size() && packs.image(ref, idx, pi, &why);
    if (!got && !why.empty() && packs.has(ref)) notes.push_back(fmt("  texture %#x/%u: %s", ref, idx, why.c_str()));
    int gx = gxFormat(pcFmt);
    if (gx == 0x1 && colourOnly.count(int(i))) gx = 0xE;
    if (!got && gx == 0xE && discColour) {
      images.push_back({discColour->h, discColour->w, discColour->f, discColour->data, ws, wt, bias});
      stats.push_back(fmt("  texture %u: missing (%#x/%u), the disc's %ux%u", i, ref, idx, discColour->w,
                          discColour->h));
      continue;
    }
    Rgba img;
    bool missing = false;
    if (!got) {
      img.w = img.h = 8;
      img.px.assign(8 * 8 * 4, 0);
      for (std::size_t k = 0; k < img.px.size(); k += 4) {
        const std::uint8_t g = gx == 0xE ? 128 : 255;
        img.px[k] = img.px[k + 1] = img.px[k + 2] = g, img.px[k + 3] = 255;
      }
      missing = true;
    } else {
      img.w = pi.width, img.h = pi.height, img.px = std::move(pi.rgba);
    }
    const int limitSet = gx == 0xE ? o.texColour : o.texOther;
    const int limit = limitSet ? limitSet : o.tex;
    const double scale = std::min(1.0, double(limit) / double(std::max(img.w, img.h)));
    const int tw = std::max(8, 1 << int(pyround(std::log2(std::max(1.0, img.w * scale)))));
    const int th = std::max(8, 1 << int(pyround(std::log2(std::max(1.0, img.h * scale)))));
    const Rgba scaled = resize(img, tw, th);
    images.push_back({unsigned(th), unsigned(tw), unsigned(gx), encode(gx, scaled), ws, wt, bias});
    if (missing)
      stats.push_back(fmt("  texture %u: missing (%#x/%u), %s %ux%u -> %dx%d format %#x", i, ref, idx,
                          gx == 0xE ? "grey" : "white", w, h, tw, th, unsigned(gx)));
    else
      stats.push_back(fmt("  texture %u: %#x/%u %ux%u -> %dx%d format %#x", i, ref, idx, w, h, tw, th, unsigned(gx)));
  }
  const std::size_t head = 12 + std::size_t(n) * 8;
  Bytes out(align(head + std::size_t(n) * 0x24), 0);
  set32(out, 0, 0x0020AF30), set32(out, 4, n), set32(out, 8, 12);
  for (std::size_t i = 0; i < images.size(); ++i) {
    const auto &im = images[i];
    pad(out);
    set32(out, 12 + i * 8, std::uint32_t(head + i * 0x24)), set32(out, 16 + i * 8, 0);
    Bytes hd;
    put16(hd, im.h), put16(hd, im.w), put32(hd, im.gx), put32(hd, std::uint32_t(out.size())), put32(hd, im.ws),
        put32(hd, im.wt), put32(hd, 1), put32(hd, 1), putf(hd, im.bias), put32(hd, 0);
    std::copy(hd.begin(), hd.end(), out.begin() + long(head + i * 0x24));
    out.insert(out.end(), im.data.begin(), im.data.end());
  }
  return out;
}

// ---- the archive ---------------------------------------------------------------------------------------------------

using TplUsers = std::map<int, std::vector<int>>;
const TplUsers &PlayerTplUsers() {
  static const TplUsers m = {{1, {0, 6, 9, 12}}, {3, {2, 4, 5}}};
  return m;
}
const std::map<std::string, TplUsers> &CharacterTplUsers() {
  static const std::map<std::string, TplUsers> m = {
      {"pl01", {{1, {0, 4, 6, 13, 16, 17}}, {5, {3}}, {7, {2}}}},
      {"pl05", {{1, {0, 4, 6, 13, 16, 17}}, {5, {3}}, {7, {2}}}},
      {"pl11", {{1, {0, 5, 6, 8, 9, 10, 11, 12}}, {4, {2}}, {7, {3}}}},
      {"pl15", {{1, {0, 5, 6, 8, 9, 10, 11, 12}}, {4, {2}}, {7, {3}}}},
      {"pl0b", {{1, {0, 13, 14, 15, 16, 17}}, {3, {2, 4, 7}}, {6, {5}}, {9, {8}}, {103, {102}}, {119, {118}}, {122, {121}}}},
      {"pl0c", {{1, {0, 13, 14, 15, 16, 17}}, {3, {2, 4, 7}}, {6, {5}}, {9, {8}}, {103, {102}}, {119, {118}}, {122, {121}}}},
  };
  return m;
}

std::set<int> colourSlots(const PcView &pc, std::size_t count, int t, const TplUsers &users, bool player) {
  std::vector<int> list;
  if (count >= 100 || !player) {
    auto it = users.find(t);
    if (it != users.end()) list = it->second;
  } else {
    list = {t - 1};
  }
  std::set<int> colour, other;
  for (int k : list) {
    if (k < 0 || std::size_t(k) >= count || pc.kind(std::size_t(k)) != "BIN") continue;
    const Bytes e = pc.entry(std::size_t(k));
    if (e.empty()) continue;
    try {
      const Model m(e);
      for (const auto &r : m.runs()) {
        colour.insert(r.raw[0xC]);
        for (int x : {int(r.raw[0xD]), int(r.raw[0xE])})
          if (x != 0xFF) other.insert(x);
        if (r.raw[0xB] & 0x10) other.insert(r.raw[0x17]);
      }
    } catch (const std::exception &) {
    }
  }
  std::set<int> out;
  for (int c : colour)
    if (!other.count(c)) out.insert(c);
  return out;
}

Bytes readFile(const std::string &path, std::uint64_t at, std::uint64_t len) {
  std::ifstream in(path, std::ios::binary);
  if (!in) fail("cannot read " + path);
  in.seekg(std::streamoff(at));
  Bytes b(len);
  in.read(reinterpret_cast<char *>(b.data()), std::streamsize(len));
  b.resize(std::size_t(in.gcount()));
  return b;
}

#include "studio_dff.inc"
#include "studio_remesh.inc"
#include "studio_fbx.inc"
#include "studio_remake_leon.inc"

// A model takes at most 65535 corners (the header's count is 16-bit): 21845 triangles. A skin with more (the RE4
// Remake's Leons have 40 000 to 80 000; DevJunior, 20.11.2026: "the Remake's models do not always work") is reduced
// to `target` triangles by edge collapses (meshoptimizer's simplifier, attribute-aware: the UVs and normals keep
// their seams). First each vertex is made one material's (a vertex two materials share is split): every collapse
// stays within a material, so a triangle's material is its first corner's. Unused vertices are dropped after.
//
// `images` given (Options.seenFirst): first the triangles nobody sees go (dropUnseen), and what hangs on the head counts as
// if it were twice as large.
void dropUnseen(DffMesh &m, const std::map<std::string, Rgba> &images, std::string &log) {
  const std::size_t nt = m.tris.size(), nv = m.pos.size();
  constexpr int kSize = 900, kViews = 64;
  V3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
  for (const auto &p : m.pos)
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)},
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
  const V3 mid{(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2};
  const double half = 0.5 * std::sqrt((hi.x - lo.x) * (hi.x - lo.x) + (hi.y - lo.y) * (hi.y - lo.y) + (hi.z - lo.z) * (hi.z - lo.z));
  if (!(half > 0)) return;
  const double scale = kSize / (2.02 * half), near = 0.0025 * 2 * half;
  // a picture with holes (fur, hair) hides nothing
  std::vector<char> covers(m.matTex.size(), 1);
  for (std::size_t k = 0; k < covers.size(); ++k)
    if (const auto it = images.find(m.matTex[k]); it != images.end()) {
      std::size_t clear = 0, n = 0;
      for (std::size_t q = 3; q < it->second.px.size(); q += 28) clear += it->second.px[q] < 128, ++n;
      covers[k] = clear * 50 < n;
    }
  std::vector<char> seen(nt, 0);
  std::vector<float> sx(nv), sy(nv), sz(nv), depth(std::size_t(kSize) * kSize);
  for (int view = 0; view < kViews; ++view) {
    const double y = 1 - 2 * (view + 0.5) / kViews, r = std::sqrt(1 - y * y), a = view * 2.399963;
    const V3 d{r * std::cos(a), y, r * std::sin(a)};  // towards the eye
    const double l = std::sqrt(d.x * d.x + d.z * d.z);
    const V3 right{d.z / l, 0, -d.x / l}, up{d.y * right.z, d.z * right.x - d.x * right.z, -d.y * right.x};
    for (std::size_t v = 0; v < nv; ++v) {
      const V3 p{m.pos[v].x - mid.x, m.pos[v].y - mid.y, m.pos[v].z - mid.z};
      sx[v] = float((p.x * right.x + p.z * right.z) * scale + kSize / 2.0);
      sy[v] = float((p.x * up.x + p.y * up.y + p.z * up.z) * scale + kSize / 2.0);
      sz[v] = float(p.x * d.x + p.y * d.y + p.z * d.z);
    }
    std::fill(depth.begin(), depth.end(), -1e30f);
    for (const auto &t : m.tris) {
      if (t[3] < covers.size() && !covers[t[3]]) continue;
      const float ax = sx[t[0]], ay = sy[t[0]], bx = sx[t[1]], by = sy[t[1]], cx = sx[t[2]], cy = sy[t[2]];
      const float den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
      if (std::fabs(den) < 1e-6f) continue;
      const int x0 = std::max(0, int(std::floor(std::min({ax, bx, cx})))), x1 = std::min(kSize - 1, int(std::max({ax, bx, cx})) + 1);
      const int y0 = std::max(0, int(std::floor(std::min({ay, by, cy})))), y1 = std::min(kSize - 1, int(std::max({ay, by, cy})) + 1);
      for (int yy = y0; yy <= y1; ++yy)
        for (int xx = x0; xx <= x1; ++xx) {
          const float px = float(xx) + 0.5f, py = float(yy) + 0.5f;
          const float u = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / den, w = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / den;
          if (u < 0 || w < 0 || u + w > 1) continue;
          float &z = depth[std::size_t(yy) * kSize + std::size_t(xx)];
          z = std::max(z, u * sz[t[0]] + w * sz[t[1]] + (1 - u - w) * sz[t[2]]);
        }
    }
    for (std::size_t i = 0; i < nt; ++i) {
      if (seen[i]) continue;
      const auto &t = m.tris[i];
      for (int c = 0; c < 4 && !seen[i]; ++c) {  // its middle, then a point near each corner
        const float w0 = c == 1 ? 0.7f : c ? 0.15f : 1 / 3.f, w1 = c == 2 ? 0.7f : c ? 0.15f : 1 / 3.f, w2 = 1 - w0 - w1;
        const int xx = int(w0 * sx[t[0]] + w1 * sx[t[1]] + w2 * sx[t[2]]), yy = int(w0 * sy[t[0]] + w1 * sy[t[1]] + w2 * sy[t[2]]);
        if (xx < 0 || yy < 0 || xx >= kSize || yy >= kSize) continue;
        seen[i] = w0 * sz[t[0]] + w1 * sz[t[1]] + w2 * sz[t[2]] > depth[std::size_t(yy) * kSize + std::size_t(xx)] - float(near);
      }
    }
  }
  // their neighbours too, three rings: a sleeve's inside, a coat's edge that swings
  std::map<std::tuple<float, float, float>, unsigned> placeOf;
  std::vector<unsigned> place(nv);
  for (std::size_t v = 0; v < nv; ++v)
    place[v] = placeOf.emplace(std::make_tuple(float(m.pos[v].x), float(m.pos[v].y), float(m.pos[v].z)), unsigned(placeOf.size())).first->second;
  for (int ring = 0; ring < 3; ++ring) {
    std::vector<char> on(placeOf.size(), 0);
    for (std::size_t i = 0; i < nt; ++i)
      if (seen[i])
        for (int c = 0; c < 3; ++c) on[place[m.tris[i][std::size_t(c)]]] = 1;
    for (std::size_t i = 0; i < nt; ++i)
      if (on[place[m.tris[i][0]]] || on[place[m.tris[i][1]]] || on[place[m.tris[i][2]]]) seen[i] = 1;
  }
  std::size_t kept = 0;
  for (std::size_t i = 0; i < nt; ++i)
    if (seen[i]) m.tris[kept++] = m.tris[i];
  m.tris.resize(kept);
  log += fmt("unseen from outside: %zu of %zu triangles left out\n", nt - kept, nt);
}

void reduceSkin(DffMesh &m, std::size_t target, std::string &log, const std::map<std::string, Rgba> *images = nullptr) {
  if (images && m.tris.size() > target) dropUnseen(m, *images, log);
  const std::size_t before = m.tris.size();
  if (before <= target) return;
  // one material per vertex
  std::map<std::pair<unsigned, unsigned>, unsigned> split;  // (vertex, material) -> vertex
  std::vector<unsigned> vmat(m.pos.size(), ~0u);
  auto copyVertex = [&](unsigned v) {
    m.pos.push_back(m.pos[v]);
    if (v < m.nrm.size()) m.nrm.push_back(m.nrm[v]);
    if (v < m.uv.size()) m.uv.push_back(m.uv[v]);
    if (v < m.bone.size()) m.bone.push_back(m.bone[v]);
    if (v < m.weight.size()) m.weight.push_back(m.weight[v]);
    if (v < m.cloth.size()) m.cloth.push_back(m.cloth[v]);
    if (v < m.vertPart.size()) m.vertPart.push_back(m.vertPart[v]);
    return unsigned(m.pos.size() - 1);
  };
  std::vector<std::array<unsigned, 4>> tris;
  for (auto t : m.tris) {
    if (t[0] >= m.pos.size() || t[1] >= m.pos.size() || t[2] >= m.pos.size()) continue;
    for (int c = 0; c < 3; ++c) {
      const unsigned v = t[c];
      if (vmat[v] == ~0u) vmat[v] = t[3];
      if (vmat[v] == t[3]) continue;
      auto it = split.find({v, t[3]});
      if (it == split.end()) {
        it = split.emplace(std::make_pair(v, t[3]), copyVertex(v)).first;
        vmat.push_back(t[3]);
      }
      t[c] = it->second;
    }
    tris.push_back(t);
  }
  const std::size_t nv = m.pos.size();
  m.nrm.resize(nv, V3{0, 1, 0}), m.uv.resize(nv, {0.0, 0.0});
  std::vector<float> P(nv * 3), A(nv * 5);
  for (std::size_t v = 0; v < nv; ++v) {
    const double p[3] = {m.pos[v].x, m.pos[v].y, m.pos[v].z};
    for (int k = 0; k < 3; ++k) P[v * 3 + k] = float(p[k]);
    A[v * 5] = float(m.uv[v][0]), A[v * 5 + 1] = float(m.uv[v][1]);
    A[v * 5 + 2] = float(m.nrm[v].x), A[v * 5 + 3] = float(m.nrm[v].y), A[v * 5 + 4] = float(m.nrm[v].z);
  }
  if (images) {
    std::size_t head = m.boneName.size();
    for (std::size_t b = 0; b < m.boneName.size(); ++b)
      if (gtaKey(m.boneName[b]) == "head") head = b;
    if (head < m.boneAt.size())
      for (std::size_t v = 0; v < nv && v < m.bone.size(); ++v) {
        double w = 0;
        for (std::size_t k = 0; k < 4; ++k)
          if (m.bone[v][k] == head) w += m.weight[v][k];
        for (std::size_t k = 0; k < 3; ++k) {
          const double c = k == 0 ? m.boneAt[head].x : k == 1 ? m.boneAt[head].y : m.boneAt[head].z;
          P[v * 3 + k] = float(c + (P[v * 3 + k] - c) * (1 + w));
        }
      }
  }
  std::vector<unsigned> in, out(tris.size() * 3);
  in.reserve(tris.size() * 3);
  for (const auto &t : tris) in.insert(in.end(), {t[0], t[1], t[2]});
  const float weights[5] = {1.0f, 1.0f, 0.5f, 0.5f, 0.5f};
  float err = 0;
  // the borders of the mesh (a sleeve's open end, a cut at the neck) keep their place; seams between materials and
  // UV islands collapse on both sides together
  std::size_t n = meshopt_simplifyWithAttributes(out.data(), in.data(), in.size(), P.data(), nv, sizeof(float) * 3,
                                                 A.data(), sizeof(float) * 5, weights, 5, nullptr, target * 3, 1.0f,
                                                 meshopt_SimplifyLockBorder, &err);
  if (n > target * 3) {  // the locked borders hold too many: let them move too
    n = meshopt_simplifyWithAttributes(out.data(), in.data(), in.size(), P.data(), nv, sizeof(float) * 3, A.data(),
                                       sizeof(float) * 5, weights, 5, nullptr, target * 3, 1.0f, 0, &err);
  }
  if (n > target * 3) {  // still too many (many small separate pieces): the plain simplifier
    n = meshopt_simplify(out.data(), in.data(), in.size(), P.data(), nv, sizeof(float) * 3, target * 3, 1.0f, 0, &err);
  }
  if (n > target * 3) {
    // (DevJunior, 11.12.2026, the "Halo Campaign Evolved Shotgun" mod: 217 266 triangles on 376 013 vertices, but only
    // 108 399 places: every place 3.5 times, one per face or UV island; the simplifier holds such seams in place, so
    // nothing collapsed and the first 4000 triangles were kept: a few specks of the gun) the vertices at one place (of
    // one material) taken as one for the simplifier; then each corner of a kept triangle gets back the copy at its place
    // whose picture coordinates lie nearest the triangle's others (its UV island), so the texture stays on
    // (the simplifier takes vertices at one place as a seam: the places alone, packed, or it locks them all)
    std::map<std::tuple<float, float, float, unsigned>, unsigned> repOf;  // -> its place
    std::vector<unsigned> place(nv, 0);
    std::vector<std::vector<unsigned>> copies;  // a place's vertices
    std::vector<float> PP;
    std::vector<char> usedV(nv, 0);  // only the vertices the triangles use (an unused twin at a place locks it too)
    for (unsigned v : in) usedV[v] = 1;
    for (std::size_t v = 0; v < nv; ++v) {
      if (!usedV[v]) continue;
      const auto key = std::make_tuple(P[v * 3], P[v * 3 + 1], P[v * 3 + 2], vmat[v]);
      const auto it = repOf.emplace(key, unsigned(copies.size()));
      if (it.second) copies.emplace_back(), PP.insert(PP.end(), {P[v * 3], P[v * 3 + 1], P[v * 3 + 2]});
      place[v] = it.first->second;
      copies[place[v]].push_back(unsigned(v));
    }
    std::vector<unsigned> shadow(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) shadow[i] = place[in[i]];
    const std::size_t np = copies.size();
    n = meshopt_simplify(out.data(), shadow.data(), shadow.size(), PP.data(), np, sizeof(float) * 3, target * 3, 1.0f, 0,
                         &err);
    if (n > target * 3 * 115 / 100) {  // the rest (its odd edges stay): by grid cells, from what it reached
      // (12.12.2026: grid cells undershoot: asked for 4800 the M90 came out with 2948, a melted shape; the count asked
      // for raised step by step to the most that stays at the target)
      const std::vector<unsigned> mid(out.begin(), out.begin() + long(n));
      std::vector<unsigned> best;
      std::size_t lo = target * 3, hi = mid.size();
      for (int step = 0; step < 8 && lo < hi; ++step) {
        const std::size_t ask = (lo + hi) / 2;
        std::vector<unsigned> tryOut(mid.size());
        const std::size_t got = meshopt_simplifySloppy(tryOut.data(), mid.data(), mid.size(), PP.data(), np,
                                                       sizeof(float) * 3, ask, 1.0f, &err);
        if (got <= target * 3) {
          if (got > best.size()) best.assign(tryOut.begin(), tryOut.begin() + long(got));
          lo = ask + 1;
        } else {
          hi = ask;
        }
      }
      if (best.empty())
        best.resize(meshopt_simplifySloppy(out.data(), mid.data(), mid.size(), PP.data(), np, sizeof(float) * 3,
                                           target * 3, 1.0f, &err)),
            std::copy(out.begin(), out.begin() + long(best.size()), best.begin());
      std::copy(best.begin(), best.end(), out.begin());
      n = best.size();
    }
    // (a little over the target from the simplifier stays: the rounds outside make it smaller if it does not fit)
    if (n > target * 3 * 115 / 100) n = target * 3;
    auto uvd = [&](unsigned a, unsigned b) {
      const double du = m.uv[a][0] - m.uv[b][0], dv = m.uv[a][1] - m.uv[b][1];
      return du * du + dv * dv;
    };
    std::size_t kept = 0;
    for (std::size_t i = 0; i + 2 < n; i += 3) {
      const unsigned a = out[i], b = out[i + 1], c = out[i + 2];
      if (a == b || b == c || a == c) continue;
      // the first corner's copy nearest the other two's nearest copies, then theirs nearest it
      unsigned ca = copies[a][0];
      double best = 1e300;
      for (unsigned x : copies[a]) {
        double db = 1e300, dc = 1e300;
        for (unsigned y : copies[b]) db = std::min(db, uvd(x, y));
        for (unsigned y : copies[c]) dc = std::min(dc, uvd(x, y));
        if (db + dc < best) best = db + dc, ca = x;
      }
      auto nearest = [&](unsigned p) {
        unsigned w = copies[p][0];
        double bd = 1e300;
        for (unsigned y : copies[p])
          if (uvd(ca, y) < bd) bd = uvd(ca, y), w = y;
        return w;
      };
      out[kept] = ca, out[kept + 1] = nearest(b), out[kept + 2] = nearest(c);
      kept += 3;
    }
    n = kept;
    log += fmt("the skin's faces are separate at their corners (%zu places for %zu vertices): reduced by places\n",
               np, nv);
  }
  // the vertices still used, renumbered
  std::vector<unsigned> remap(nv, ~0u);
  DffMesh r = m;
  r.pos.clear(), r.nrm.clear(), r.uv.clear(), r.bone.clear(), r.weight.clear(), r.cloth.clear(), r.tris.clear();
  r.vertPart.clear();
  for (std::size_t i = 0; i < n; i += 3) {
    std::array<unsigned, 4> t{out[i], out[i + 1], out[i + 2], vmat[out[i]]};
    for (int c = 0; c < 3; ++c) {
      unsigned &w = remap[t[c]];
      if (w == ~0u) {
        w = unsigned(r.pos.size());
        r.pos.push_back(m.pos[t[c]]), r.nrm.push_back(m.nrm[t[c]]), r.uv.push_back(m.uv[t[c]]);
        if (t[c] < m.bone.size()) r.bone.push_back(m.bone[t[c]]);
        if (t[c] < m.weight.size()) r.weight.push_back(m.weight[t[c]]);
        if (t[c] < m.cloth.size()) r.cloth.push_back(m.cloth[t[c]]);
        if (t[c] < m.vertPart.size()) r.vertPart.push_back(m.vertPart[t[c]]);
      }
      t[c] = w;
    }
    r.tris.push_back(t);
  }
  log += fmt("the skin reduced from %zu to %zu triangles, %zu vertices (deviation %.2f%% of its size; one model holds "
             "21845 triangles, with the inner layer at the joints)\n", before, r.tris.size(), r.pos.size(),
             double(err) * 100.0);
  m = std::move(r);
}

}  // namespace

bool Packs::add(const std::string &path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) return false;
  const auto size = std::uint64_t(in.tellg());
  if (size < 8) return false;
  in.seekg(0);
  std::uint8_t h[8];
  in.read(reinterpret_cast<char *>(h), 8);
  const std::uint32_t id = std::uint32_t(h[0] | h[1] << 8 | h[2] << 16 | std::uint32_t(h[3]) << 24);
  const std::uint32_t n = std::uint32_t(h[4] | h[5] << 8 | h[6] << 16 | std::uint32_t(h[7]) << 24);
  if (n > 65536 || 8 + std::uint64_t(n) * 4 > size) return false;
  std::vector<std::uint8_t> raw(std::size_t(n) * 4);
  in.read(reinterpret_cast<char *>(raw.data()), std::streamsize(raw.size()));
  Pack p{id, path, {}, size};
  for (std::uint32_t i = 0; i < n; ++i)
    p.offsets.push_back(std::uint32_t(raw[i * 4] | raw[i * 4 + 1] << 8 | raw[i * 4 + 2] << 16 |
                                      std::uint32_t(raw[i * 4 + 3]) << 24));
  // a later pack of the same id replaces the earlier (Python's dict)
  for (auto &q : packs_)
    if (q.id == id) {
      q = std::move(p);
      return true;
    }
  packs_.push_back(std::move(p));
  return true;
}

const Packs::Pack *Packs::find(std::uint32_t ref) const {
  for (const auto &p : packs_)
    if (p.id == ref) return &p;
  const Pack *only = nullptr;
  int same = 0;
  for (const auto &p : packs_)
    if (p.id >> 24 == ref >> 24) only = &p, ++same;
  return same == 1 ? only : nullptr;
}

bool Packs::image(std::uint32_t ref, std::uint32_t index, Image &out, std::string *why) const {
  const Pack *p = find(ref);
  if (!p || index >= p->offsets.size()) return false;
  const std::uint64_t start = std::uint64_t(p->offsets[index]) + 16;
  std::uint64_t stop = p->fileSize;
  for (std::uint32_t o : p->offsets)
    if (o > p->offsets[index] && o < stop) stop = o;
  if (start >= stop) return false;
  try {
    const Bytes dds = readFile(p->path, start, stop - start);
    Rgba img;
    const bool dds_ = dds.size() >= 4 && std::memcmp(dds.data(), "DDS ", 4) == 0;
    if (!(dds_ ? decodeDds(dds, img, why) : decodeTga(dds, img, why))) return false;
    out.width = img.w, out.height = img.h, out.rgba = std::move(img.px);
    return true;
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
}

bool ConvertSkin(const Bytes &gcData, const std::string &gcName, const Bytes &pcData, const Packs &packs,
                 const Options &o, Bytes &result, std::string &log, std::string *why) {
  try {
    const Archive gc(gcData, true);
    const Bytes pcBytes = IsLfs(pcData) ? UnpackLfs(pcData) : pcData;
    const Archive pc(pcBytes, false);
    std::string stem = gcName;
    if (auto slash = stem.find_last_of("/\\"); slash != std::string::npos) stem = stem.substr(slash + 1);
    stem = stem.substr(0, stem.find('.'));
    for (auto &c : stem) c = char(std::tolower(static_cast<unsigned char>(c)));
    const auto ch = CharacterTplUsers().find(stem);
    const bool player = ch == CharacterTplUsers().end();
    const TplUsers &users = player ? PlayerTplUsers() : ch->second;
    const PcView view = align(gc, pc);
    if (pc.count() != gc.count()) {
      std::string dropped;
      for (auto j : view.dropped) dropped += (dropped.empty() ? "" : ", ") + std::to_string(j);
      log += fmt("the archives differ: %zu entries on the disc, %zu in the PC file; matched by kind, PC entries left "
                 "out: [%s]\n", gc.count(), pc.count(), dropped.c_str());
    }
    std::optional<Bytes> rebind0;
    if (gc.kind(0) == "BIN" && view.kind(0) == "BIN") {
      const std::string differs = checkSkeleton(gc.entry(0), view.entry(0), o, log);
      if (!differs.empty() && o.rebind) {
        std::vector<int> moved;
        rebindMap(gc.entry(0), view.entry(0), &moved);
        rebind0 = gc.entry(0);
        log += fmt("the skeletons differ (%s): drawn with the disc's %u parts; %zu PC parts move with their nearest "
                   "common part\n", differs.c_str(), unsigned(gc.entry(0)[0x19]), moved.size());
      } else if (!differs.empty()) {
        fail("the skeletons differ: " + differs + "; the disc's motions would not fit this model");
      }
    }
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < gc.count(); ++i) {
      const std::string kindGc = gc.kind(i), kindPc = view.kind(i);
      const Bytes blobPc = view.entry(i);
      if (view.map[i] < 0) {
        entries.push_back(gc.entry(i));
        continue;
      }
      if (kindGc != kindPc) fail(fmt("entry %zu: %s on the disc, %s in the PC file", i, kindGc.c_str(), kindPc.c_str()));
      if (blobPc.empty()) {
        entries.push_back(gc.entry(i));
        continue;
      }
      if (kindPc == "BIN") {
        const Converted c = convertModel(blobPc, std::size_t(o.palette), i == 0 && rebind0 ? &*rebind0 : nullptr);
        log += fmt("entry %3zu BIN: %s\n", i, c.stats.c_str());
        entries.push_back(c.blob);
      } else if (kindPc == "TPL" && tplFound(blobPc, packs) == 0 && !gc.entry(i).empty()) {
        entries.push_back(gc.entry(i));
        log += fmt("entry %3zu TPL: none of its textures in the mod's packs, the disc's\n", i);
      } else if (kindPc == "TPL") {
        std::vector<std::string> stats, notes;
        const Bytes t = convertTpl(blobPc, packs, o, stats, notes, gc.entry(i),
                                   colourSlots(view, gc.count(), int(i), users, player));
        log += fmt("entry %3zu TPL: %zu textures, %zu bytes\n", i, stats.size(), t.size());
        for (const auto &st : stats) log += st + "\n";
        for (const auto &st : notes) log += st + "\n";
        entries.push_back(t);
      } else {
        entries.push_back(gc.entry(i));
      }
    }
    const Bytes body = buildBody(entries, gc.types);
    result = buildArchive(gc, body);
    log += fmt("%s: %zu bytes, data part %zu bytes (disc %zu; the game's place for Leon holds %d)\n", gcName.c_str(),
               result.size(), body.size(), gc.body.size(), 0x118000);
    return true;
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
}

namespace {

// A skinned mesh (a GTA skin's, an RE4 Remake mod's: its bones named as a GTA ped's, kLeon) with its textures, onto
// Leon's archive `gcData`: the work of ConvertDff below the reading.
// A new model in the PC release's layout on a disc model's skeleton and settings (`body`: its header, bone records
// and first part record), then the disc's (convertModel): the triangles by material (`byMat`, corners into P, N, uv,
// W), each material's texture index (`matSlot`), the palette's size (`texCount`, header 0x24). GTA skins, RE4 Remake
// outfits and weapons.
// (DevJunior's screenshot, 02.01.2027: "together 79362 corners, one model holds 65535") What a model of the editor may
// hold: 65535 positions, normals and texture coordinates after the merging (convertModel checks), which a list of
// triangles reaches long after 65535 corners; the triangles themselves for the phone's sake
constexpr std::size_t kModelCorners = 40000 * 3;
Converted buildModel(const Bytes &body, const std::map<unsigned, std::vector<std::array<unsigned, 3>>> &byMat,
                     const std::vector<V3> &P, const std::vector<V3> &N, const std::vector<std::array<double, 2>> &uv,
                     const std::vector<Weight> &W, const std::map<unsigned, unsigned> &matSlot, std::size_t texCount,
                     std::size_t palette, const std::vector<std::map<unsigned, V3>> *shapes = nullptr) {
    const Bytes &posed = body;
    std::size_t corners = 0;
    for (const auto &[mat, list] : byMat) corners += list.size() * 3;
    std::map<Weight, unsigned> wIndex;
    std::vector<Weight> wList;
    Bytes vtx, nrm, tex, clr, vidx;
    for (const auto &[mat, list] : byMat)
      for (const auto &t : list)
        for (unsigned v : t) {
          lefw(vtx, float(P[v].x)), lefw(vtx, float(P[v].y)), lefw(vtx, float(P[v].z));
          lefw(nrm, float(N[v].x)), lefw(nrm, float(N[v].y)), lefw(nrm, float(N[v].z));
          lefw(tex, float(uv[v][0])), lefw(tex, float(uv[v][1]));
          le32w(clr, 0xFFFFFFFFu);
          auto wi = wIndex.find(W[v]);
          if (wi == wIndex.end()) wi = wIndex.emplace(W[v], unsigned(wList.size())).first, wList.push_back(W[v]);
          le16w(vidx, wi->second);
        }
    Bytes wgt;
    for (const auto &e : wList) {
      for (std::size_t k = 0; k < 3; ++k) wgt.push_back(std::uint8_t(k < e.size() ? e[k].first : 0));
      wgt.push_back(std::uint8_t(e.size()));
      for (std::size_t k = 0; k < 3; ++k) wgt.push_back(std::uint8_t(k < e.size() ? e[k].second : 0));
      wgt.push_back(0);
    }
    Bytes parts;
    const std::uint32_t partsAt0 = be32(body, 0x1C);
    Bytes raw(body.begin() + long(partsAt0), body.begin() + long(partsAt0 + 0x18));
    raw[0xB] = 0, raw[0xD] = raw[0xE] = raw[0xF] = 0xFF, raw[0x17] = 0xFF;
    for (std::size_t k = 0x10; k < 0x17; ++k) raw[k] = 0;
    for (const auto &[mat, list] : byMat) {
      Bytes r = raw;
      r[0xC] = std::uint8_t(matSlot.at(mat));
      parts.insert(parts.end(), r.begin(), r.end());
      std::vector<unsigned> runs;
      for (std::size_t left = list.size() * 3; left;) {
        const std::size_t c = std::min<std::size_t>(left, 65535 - 65535 % 3);
        runs.push_back(unsigned(c));
        left -= c;
      }
      le32w(parts, std::uint32_t(4 + runs.size() * 4)), le32w(parts, std::uint32_t(list.size()));
      le32w(parts, std::uint32_t(runs.size()));
      for (unsigned c : runs) le16w(parts, 5), le16w(parts, c);
    }
    Bytes blob(0x50, 0);
    auto section = [&](const Bytes &d) {
      while (blob.size() % 32) blob.push_back(0);
      const std::uint32_t at2 = std::uint32_t(blob.size());
      blob.insert(blob.end(), d.begin(), d.end());
      return at2;
    };
    Bytes head;
    for (const auto &rec : gcBoneRecords(posed)) {
      head.insert(head.end(), rec.begin(), rec.begin() + 4);
      for (int k = 0; k < 3; ++k) lefw(head, bef32(rec, std::size_t(4 + k * 4)));
    }
    const std::uint32_t oHead = section(head), oVtx = section(vtx), oNrm = section(nrm), oTex = section(tex),
                        oClr = section(clr), oWgt = section(wgt), oVidx = section(vidx), oParts = section(parts);
    le32at(blob, 0x00, oHead), le32at(blob, 0x04, be32(body, 4)), le32at(blob, 0x08, be32(body, 8));
    le32at(blob, 0x0C, oClr), le32at(blob, 0x10, oTex), le32at(blob, 0x14, oWgt);
    blob[0x18] = std::uint8_t(wList.size() <= 0xFF ? wList.size() : 0), blob[0x19] = body[0x19];
    le16at(blob, 0x1A, unsigned(byMat.size())), le32at(blob, 0x1C, oParts);
    le32at(blob, 0x20, be32(body, 0x20) | 0x80000000u), le32at(blob, 0x24, std::uint32_t(texCount));
    blob[0x28] = 0, blob[0x29] = body[0x29], le16at(blob, 0x2A, unsigned(wList.size() > 0xFF ? wList.size() : 0));
    le32at(blob, 0x2C, 0), le32at(blob, 0x30, oVtx), le32at(blob, 0x34, oNrm);
    le16at(blob, 0x38, unsigned(corners)), le16at(blob, 0x3A, unsigned(corners)), le32at(blob, 0x3C, 0x20030818u);
    le32at(blob, 0x40, 0), le32at(blob, 0x44, 0), le32at(blob, 0x48, oVidx), le32at(blob, 0x4C, 0);
    // the face's shapes (DevJunior, 01.01.2027: a head "con cabello y caras de cinemática"): per shape how far each
    // corner goes, in the positions' own steps
    if (shapes && !shapes->empty()) {
      double big = 1.0;
      std::vector<unsigned> order;
      for (const auto &[mat, list] : byMat)
        for (const auto &t : list)
          for (unsigned v : t) {
            order.push_back(v);
            for (double c : {P[v].x, P[v].y, P[v].z}) big = std::max(big, std::fabs(c));
          }
      const int shift = std::max(0, std::min(15, int(std::floor(std::log2(32767.0 / big)))));
      blob[0x28] = std::uint8_t(shift);
      Bytes table, data;
      le32w(table, std::uint32_t(shapes->size()));
      for (const auto &sh : *shapes) {
        const std::size_t from = data.size();
        std::uint32_t n = 0;
        for (std::size_t i = 0; i < order.size(); ++i) {
          const auto it = sh.find(order[i]);
          if (it == sh.end()) continue;
          const int d[3] = {int(std::lround(it->second.x * (1 << shift))), int(std::lround(it->second.y * (1 << shift))),
                            int(std::lround(it->second.z * (1 << shift)))};
          if (!d[0] && !d[1] && !d[2]) continue;
          if (corners > 0xFFFF) le32w(data, std::uint32_t(i));
          else le16w(data, unsigned(i));
          for (int c : d) le16w(data, unsigned(std::max(-32768, std::min(32767, c))) & 0xFFFF);
          ++n;
        }
        le32w(table, std::uint32_t(8 * shapes->size() + from)), le32w(table, n);
      }
      table.insert(table.end(), data.begin(), data.end());
      const std::uint32_t oShape = section(table);
      le32at(blob, 0x2C, oShape);
    }
    return convertModel(blob, palette, &posed, corners > 0xFFFF ? corners : 0);
}

// The character's own skin in its archive (entry = PL_ARC - 4 of setModel): body, head, face, hands; with
// `outfit` its outfit too (Leon's jacket in pl00)
std::vector<std::size_t> ownSkin(const std::string &stem, bool outfit) {
  if (stem == "pl01" || stem == "pl05") return outfit ? std::vector<std::size_t>{0, 2, 3, 4, 13, 16} : std::vector<std::size_t>{0, 2, 3, 13, 16};
  if (stem == "pl11") return outfit ? std::vector<std::size_t>{0, 2, 3, 5, 8, 11} : std::vector<std::size_t>{0, 2, 3, 8, 11};
  if (stem == "pl0b" || stem == "pl0c") return outfit ? std::vector<std::size_t>{0, 2, 4, 5, 13, 14} : std::vector<std::size_t>{0, 2, 4, 13, 14};
  return outfit ? std::vector<std::size_t>{0, 2, 4, 6, 14, 17} : std::vector<std::size_t>{0, 2, 4, 14, 17};
}

void skinOnLeon(const Bytes &gcData, const std::string &gcName, DffMesh m, const std::map<std::string, Rgba> &images,
                std::vector<std::string> notes, const Options &oIn, Bytes &result, std::string &log, const char *what,
                bool shoulderFit = false) {
    Options o = oIn;
    // remakeRig: the Remake's own weights by its bones' names (no transfer of Leon's); rigMove: also the skeleton moved
    // onto the mod's joints (nothing of the skin fitted then)
    const bool rigMove = o.remakeRig && o.rigMove;
    if (o.remakeRig) {
      o.transfer = 0, o.crotch = false;
      o.fingers = false;  // the Remake's finger bones by name (rigDisc)
    }
    if (rigMove) o.fitBody = 0, o.fitRef.clear(), o.trunkToHead = false, o.shoulderLift = 0;
    const Archive gc(gcData, true);
    std::string stem = gcName;
    if (auto slash = stem.find_last_of("/\\"); slash != std::string::npos) stem = stem.substr(slash + 1);
    stem = lower(stem.substr(0, stem.find('.')));
    static const std::set<std::string> kOn = {"pl00", "pl08", "pl09", "pl10", "pl01", "pl05", "pl11", "pl0b", "pl0c",
                                              "em20"};  // em20: Dr. Salvador's body seen as a character (ConvertReMod)
    if (!kOn.count(stem))
      fail(std::string(what) + "s go on Leon (pl00, pl08..pl10), Ashley (pl01, pl05, pl11) or Ada (pl0b, pl0c), not on " +
           stem);
    if (gc.count() < 22 || gc.kind(0) != "BIN" || gc.kind(1) != "TPL") fail("not Leon's archive");
    const Bytes body = gc.entry(0);
    auto skel = discSkeleton(body);
    const auto discSkel = skel;  // the disc's rest pose (the hybrid rig moves skel)
    // (17.12.2026) the fingers 40 / 55 only on the characters: an enemy's hand is one bone (em20)
    for (int need : {0, 2, 3, 4, 5, 7, 8, 10, 11, 13, 14, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 27, 28, 40, 55})
      if (!skel.count(need) && !(stem.compare(0, 2, "em") == 0 && (need == 40 || need == 55)))
        fail(fmt("the disc's skeleton has no bone %d", need));

    log += fmt("%s: %zu vertices, %zu triangles, %zu materials, %zu bones, %zu textures\n", what, m.pos.size(),
               m.tris.size(), m.matTex.size(), m.boneAt.size(), images.size());
    // the inner layer doubles the triangles: half the model's room for the skin then. The character lends the skin
    // more models, those drawn with the body's TPL (studio_model.cpp Characters; not the hands, which the weapons
    // swap): the outfit (6), Ashley's hair and skirt (pl01/pl05 4, pl11 5) when the skin brings its own head, Leon's
    // costume (pl08..pl10 12). DevJunior, 25.11.2026: "the Studio does not convert the skins well" / "still too much
    // is lost": a 62798-triangle skin cut to 10900 lost 8.4 % of its shape; in two models 21800, 3.0 %; in three
    // 32700.
    std::size_t skinHead = 0;  // the skin's vertices its own skeleton puts on its head (as ownHead below)
    for (std::size_t v = 0; v < m.pos.size(); ++v) {
      int best = 0;
      for (int k = 1; k < 4; ++k)
        if (m.weight[v][std::size_t(k)] > m.weight[v][std::size_t(best)]) best = k;
      const std::size_t b = m.bone[v][std::size_t(best)];
      if (b < m.boneName.size()) {
        const std::string key = gtaKey(m.boneName[b]);
        if (key == "head" || key == "jaw" || key == "l brow" || key == "r brow") ++skinHead;
      }
    }
    const bool headOwn = !o.keepHead && skinHead >= 60;
    std::vector<std::size_t> extra;
    if (stem == "pl01" || stem == "pl05") extra = headOwn ? std::vector<std::size_t>{6, 4} : std::vector<std::size_t>{6};
    else if (stem == "pl11") extra = headOwn ? std::vector<std::size_t>{6, 5} : std::vector<std::size_t>{6};
    else if (stem == "pl00") extra = {6};
    else if (stem == "pl08" || stem == "pl09" || stem == "pl10") extra = {6, 12};
    for (auto it = extra.begin(); it != extra.end();)
      it = (*it < gc.count() && gc.kind(*it) == "BIN" && !gc.entry(*it).empty()) ? it + 1 : extra.erase(it);
    // the inner layer only at the bending joints (DevJunior, 25.11.2026, Leon Requiem: the whole skin once more cost
    // half the room and its copy of the mouth, the eyelids and the coat's lining came out through the face and the
    // coat): an eighth of the room kept for it (a Leon Requiem: 2815 triangles of it)
    const bool picked = !m.matKeep.empty();
    if (picked) {
      // some pieces only: all in one model (so they are taken in one go), the rest coarse, for measuring
      extra.clear(), o.innerLayer = false;
      DffMesh rest = m;
      rest.tris.clear();
      std::vector<std::array<unsigned, 4>> mine;
      for (const auto &t : m.tris) (t[3] < m.matKeep.size() && m.matKeep[t[3]] ? mine : rest.tris).push_back(t);
      if (mine.empty()) fail("the pieces picked have no triangles");
      m.tris.swap(mine);
      reduceSkin(m, 12000, log);
      reduceSkin(rest, 8000, log);
      const unsigned base = unsigned(m.pos.size());
      m.pos.insert(m.pos.end(), rest.pos.begin(), rest.pos.end()), m.nrm.insert(m.nrm.end(), rest.nrm.begin(), rest.nrm.end());
      m.uv.insert(m.uv.end(), rest.uv.begin(), rest.uv.end()), m.bone.insert(m.bone.end(), rest.bone.begin(), rest.bone.end());
      m.weight.insert(m.weight.end(), rest.weight.begin(), rest.weight.end());
      m.cloth.insert(m.cloth.end(), rest.cloth.begin(), rest.cloth.end());
      m.vertPart.insert(m.vertPart.end(), rest.vertPart.begin(), rest.vertPart.end());
      for (const auto &t : rest.tris) m.tris.push_back({t[0] + base, t[1] + base, t[2] + base, t[3]});
    }
    const std::size_t room = (o.innerLayer ? 19100 : 21800) * (1 + extra.size());
    reduceSkin(m, o.maxSkinTris ? std::min(o.maxSkinTris, room) : room, log, o.seenFirst ? &images : nullptr);
    const std::size_t nb = m.boneAt.size(), nv = m.pos.size();

    // Seams (DevJunior, 10.12.2026: "quisiera que no tuviera huecos"; Dante's coat opened at his left hip, his skin
    // showing): corners in the same place within kWeld of the model's size (the two halves of a seam of a part cut along
    // its texture, two parts meeting) take the average of their weights, so the seam bends as one.
    if (o.weld && !m.pos.empty()) {
      V3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
      for (const auto &p : m.pos)
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)},
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
      const double kWeld = 0.0015 * std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
      std::map<std::array<long, 3>, std::vector<std::size_t>> at;
      for (std::size_t v = 0; v < m.pos.size(); ++v)
        at[{long(std::lround(m.pos[v].x / kWeld)), long(std::lround(m.pos[v].y / kWeld)), long(std::lround(m.pos[v].z / kWeld))}]
            .push_back(v);
      std::size_t welded = 0;
      for (const auto &[key, vs] : at) {
        if (vs.size() < 2) continue;
        std::map<unsigned, double> mix;
        for (auto v : vs)
          for (int j = 0; j < 4; ++j)
            if (m.weight[v][std::size_t(j)] > 0) mix[m.bone[v][std::size_t(j)]] += m.weight[v][std::size_t(j)];
        std::vector<std::pair<unsigned, double>> list(mix.begin(), mix.end());
        std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        if (list.size() > 4) list.resize(4);
        double sum = 0;
        for (const auto &x : list) sum += x.second;
        if (sum <= 0) continue;
        std::array<std::uint8_t, 4> bi{};
        std::array<float, 4> bw{};
        for (std::size_t j = 0; j < list.size(); ++j) bi[j] = std::uint8_t(list[j].first), bw[j] = float(list[j].second / sum);
        for (auto v : vs) m.bone[v] = bi, m.weight[v] = bw;
        welded += vs.size();
      }
      log += fmt("seams: %zu corners sharing a place share their weights\n", welded);
    }
    // Hidden skin (DevJunior, 10.12.2026, Dante: in the arms-down pose the skin under his coat came out through it at
    // the chest): a triangle whose corners and middle all look (along their normals) onto another, solid part within
    // kCover (5 %) of the model's size is never seen; it is left out. Solid: not see-through (its picture less than 2 % clear:
    // hair strands are not) and not gear (a chain, an amulet: the skin shows between them).
    if (o.hidden && m.vertPart.size() == m.pos.size() && m.partName.size() > 1 && m.nrm.size() == m.pos.size()) {
      const std::size_t n0 = m.pos.size();
      V3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
      for (const auto &p : m.pos)
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)},
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
      const double kCover = 0.05 * std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
      std::vector<char> solid(m.partName.size(), 1);
      for (std::size_t k = 0; k < m.partName.size(); ++k) {
        const std::string n = lower(m.partName[k]);
        for (const char *w : {"chain", "amulet", "pendant", "strap", "belt", "holster", "gun", "sword", "hair", "eye",
                              "lash", "brow", "teeth", "tongue"})
          if (n.find(w) != std::string::npos) solid[k] = 0;
      }
      for (const auto &t : m.tris) {
        if (t[0] >= n0 || t[3] >= m.matTex.size() || !images.count(m.matTex[t[3]])) continue;
        const Rgba &img = images.at(m.matTex[t[3]]);
        std::size_t clear = 0, px = img.px.size() / 4;
        for (std::size_t q = 0; q < px; q += 7) clear += img.px[q * 4 + 3] < 128;
        if (px && clear * 7 > px * 2 / 100) solid[m.vertPart[t[0]]] = 0;
      }
      // only skin is ever hidden or pressed in (DevJunior, 10.12.2026, "falta el hueco del pecho": the coat's own
      // triangles under its woven strap went, the chest showed through): a part named or textured as a body
      std::vector<char> skinPart(m.partName.size(), 0);
      for (std::size_t k = 0; k < m.partName.size(); ++k) {
        std::string n = lower(m.partName[k]);
        if (auto bar = n.find('|'); bar != std::string::npos)
          if (auto dot = n.find('.', bar); dot != std::string::npos) n = n.substr(dot + 1);
        for (const char *w : {"body", "skin", "torso", "chest", "naked", "nude", "arm", "leg", "base"})
          if (n.find(w) != std::string::npos) skinPart[k] = 1;
      }
      for (const auto &t : m.tris)
        if (t[0] < n0 && t[3] < m.matTex.size()) {
          const std::string tx = lower(m.matTex[t[3]]);
          if (tx.find("body") != std::string::npos || tx.find("skin") != std::string::npos) skinPart[m.vertPart[t[0]]] = 1;
        }
      // the solid parts' triangles in a grid of kCover cells
      std::map<std::array<long, 3>, std::vector<std::size_t>> grid;
      auto cellOf = [&](const V3 &p) {
        return std::array<long, 3>{long(std::floor(p.x / kCover)), long(std::floor(p.y / kCover)), long(std::floor(p.z / kCover))};
      };
      for (std::size_t i = 0; i < m.tris.size(); ++i) {
        const auto &t = m.tris[i];
        if (t[0] >= n0 || t[1] >= n0 || t[2] >= n0 || !solid[m.vertPart[t[0]]]) continue;
        std::set<std::array<long, 3>> cells;
        for (int c = 0; c < 3; ++c) cells.insert(cellOf(m.pos[t[std::size_t(c)]]));
        for (const auto &c : cells) grid[c].push_back(i);
      }
      std::size_t hitTri = 0;
      double hitU = 0, hitW = 0;
      auto covered = [&](const V3 &o0, const V3 &dir, unsigned part) {
        const V3 d = unit(dir);
        std::set<std::size_t> seen;
        for (double s = 0; s <= kCover; s += kCover * 0.5) {
          const auto c = cellOf(o0 + d * s);
          for (long dx = -1; dx <= 1; ++dx)
            for (long dy = -1; dy <= 1; ++dy)
              for (long dz = -1; dz <= 1; ++dz) {
                auto it = grid.find({c[0] + dx, c[1] + dy, c[2] + dz});
                if (it == grid.end()) continue;
                for (std::size_t i : it->second) {
                  if (!seen.insert(i).second) continue;
                  const auto &t = m.tris[i];
                  if (m.vertPart[t[0]] == part) continue;
                  // Moeller-Trumbore, both faces
                  const V3 a = m.pos[t[0]], e1 = m.pos[t[1]] - a, e2 = m.pos[t[2]] - a, pv = cross(d, e2);
                  const double det = dot(e1, pv);
                  if (std::fabs(det) < 1e-12) continue;
                  const V3 tv = o0 - a;
                  const double u = dot(tv, pv) / det;
                  if (u < 0 || u > 1) continue;
                  const V3 qv = cross(tv, e1);
                  const double w = dot(d, qv) / det;
                  if (w < 0 || u + w > 1) continue;
                  const double dist = dot(e2, qv) / det;
                  if (dist > 1e-6 && dist <= kCover) {
                    hitTri = i, hitU = u, hitW = w;
                    return true;
                  }
                }
              }
        }
        return false;
      };
      std::vector<std::array<unsigned, 4>> kept;
      std::size_t dropped = 0;
      for (const auto &t : m.tris) {
        bool hid = t[0] < n0 && t[1] < n0 && t[2] < n0 && skinPart[m.vertPart[t[0]]] && !grid.empty();
        if (hid) {
          const unsigned part = m.vertPart[t[0]];
          const V3 mid = (m.pos[t[0]] + m.pos[t[1]] + m.pos[t[2]]) * (1.0 / 3.0);
          const V3 nm = m.nrm[t[0]] + m.nrm[t[1]] + m.nrm[t[2]];
          hid = covered(mid, nm, part);
          int seen = 0;
          for (int c = 0; c < 3 && hid; ++c) seen += !covered(m.pos[t[std::size_t(c)]], m.nrm[t[std::size_t(c)]], part);
          // a covered middle with corners in the open: left out only on the shoulders (skin there turns with the
          // arm and comes out between a coat's lapel and its sleeve when the arms come down, DevJunior 10.12.2026:
          // "falta el hueco del pecho"); elsewhere (the open chest) it stays
          if (hid && seen) {
            double arm = 0, all = 0;
            for (int c = 0; c < 3; ++c)
              for (int j = 0; j < 4; ++j) {
                const double x = m.weight[t[std::size_t(c)]][std::size_t(j)];
                const unsigned b = m.bone[t[std::size_t(c)]][std::size_t(j)];
                if (x <= 0 || b >= m.boneName.size()) continue;
                const std::string key = gtaKey(m.boneName[b]);
                all += x;
                if (key.find("clavicle") != std::string::npos || key.find("upperarm") != std::string::npos) arm += x;
              }
            hid = all > 0 && arm >= 0.25 * all;
          }
        }
        if (hid) ++dropped;
        else kept.push_back(t);
      }
      if (dropped) {
        m.tris.swap(kept);
        log += fmt("hidden skin: %zu triangles under another part (within %.3f) left out\n", dropped, kCover);
      }
      // The edge of what is covered (DevJunior, 10.12.2026: "falta el hueco del pecho": in Leon's pose, arms down,
      // the coat's lapel moved off the chest near the armpit and the skin under it showed): every corner of a solid
      // part still drawn that looks onto another part within kCover is pressed kTuck in along its normal, so the
      // skin at a covered edge slips under the lapel instead of standing at its height. Corners in the open (the
      // middle of the chest) stay where they are.
      const double kTuck = 0.01 * std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
      std::vector<char> used(n0, 0);
      for (const auto &t : m.tris)
        for (int c = 0; c < 3; ++c)
          if (t[std::size_t(c)] < n0) used[t[std::size_t(c)]] = 1;
      std::vector<V3> moved = m.pos;
      auto newBone = m.bone;
      auto newWeight = m.weight;
      std::size_t tucked = 0;
      for (std::size_t v = 0; v < n0; ++v) {
        if (!used[v] || !skinPart[m.vertPart[v]] || len(m.nrm[v]) < 1e-9) continue;
        if (!covered(m.pos[v], m.nrm[v], m.vertPart[v])) continue;
        moved[v] = m.pos[v] - unit(m.nrm[v]) * kTuck;
        // and it moves as the part over it (its weights where the ray met it): the armpit's skin followed the arm
        // out through the coat when the arms came down
        const auto &h = m.tris[hitTri];
        std::map<unsigned, double> mix;
        const double bary[3] = {1 - hitU - hitW, hitU, hitW};
        for (int c = 0; c < 3; ++c)
          for (int j = 0; j < 4; ++j)
            if (m.weight[h[std::size_t(c)]][std::size_t(j)] > 0)
              mix[m.bone[h[std::size_t(c)]][std::size_t(j)]] += bary[c] * m.weight[h[std::size_t(c)]][std::size_t(j)];
        std::vector<std::pair<unsigned, double>> list(mix.begin(), mix.end());
        std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        if (list.size() > 4) list.resize(4);
        double sum = 0;
        for (const auto &x : list) sum += x.second;
        if (sum > 0) {
          std::array<std::uint8_t, 4> bi{};
          std::array<float, 4> bw{};
          for (std::size_t j = 0; j < list.size(); ++j) bi[j] = std::uint8_t(list[j].first), bw[j] = float(list[j].second / sum);
          newBone[v] = bi, newWeight[v] = bw;
        }
        ++tucked;
      }
      m.pos.swap(moved);
      m.bone.swap(newBone), m.weight.swap(newWeight);
      if (tucked) log += fmt("covered edges: %zu corners pressed %.3f under the part over them, moving with it\n", tucked, kTuck);
    }
    // Layers (DevJunior, 10.12.2026, Dante: the chest's skin came out through the coat's lapels and collar): the parts
    // of a rigged model are weighted each on its own; turned from its T-pose into Leon's the coat followed the arms
    // and the chest the spine (in the arms-down pose its lapels folded in, the skin showed). Where a corner lies within
    // kNear (of the model's size) outside another part (in front of that part's nearest corner, along its normal), it
    // takes that corner's weights: the outer layer moves as the one under it.
    if (o.layers && m.vertPart.size() == nv && m.partName.size() > 1) {
      V3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
      for (const auto &p : m.pos)
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)},
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
      const double kNear = 0.02 * std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
      std::map<std::array<long, 3>, std::vector<unsigned>> grid;
      auto cell = [&](const V3 &p) {
        return std::array<long, 3>{long(std::floor(p.x / kNear)), long(std::floor(p.y / kNear)), long(std::floor(p.z / kNear))};
      };
      for (std::size_t v = 0; v < nv; ++v) grid[cell(m.pos[v])].push_back(unsigned(v));
      auto weights = [&](std::size_t v) {
        std::map<unsigned, double> w;
        for (int j = 0; j < 4; ++j)
          if (m.weight[v][std::size_t(j)] > 0) w[m.bone[v][std::size_t(j)]] += m.weight[v][std::size_t(j)];
        return w;
      };
      std::vector<std::array<std::uint8_t, 4>> nbone = m.bone;
      std::vector<std::array<float, 4>> nweight = m.weight;
      std::size_t joined = 0;
      for (std::size_t v = 0; v < nv; ++v) {
        const auto c = cell(m.pos[v]);
        double best = kNear * kNear;
        std::size_t u = nv;
        for (long dx = -1; dx <= 1; ++dx)
          for (long dy = -1; dy <= 1; ++dy)
            for (long dz = -1; dz <= 1; ++dz) {
              auto it = grid.find({c[0] + dx, c[1] + dy, c[2] + dz});
              if (it == grid.end()) continue;
              for (unsigned k : it->second) {
                if (m.vertPart[k] == m.vertPart[v]) continue;
                const V3 d = m.pos[k] - m.pos[v];
                const double dd = dot(d, d);
                if (dd < best) best = dd, u = k;
              }
            }
        if (u >= nv || u >= m.nrm.size() || dot(m.pos[v] - m.pos[u], m.nrm[u]) <= 0) continue;  // not outside it
        const auto mix = weights(u);
        if (mix.empty()) continue;
        // not over the legs: a coat's tails keep their own (taking the trousers' they went with the legs); over the
        // chest, the shoulders and the arms the layer under leads (the lapels at the armpits followed the arms and opened)
        double legs = 0, all = 0;
        for (const auto &[b, x] : mix) {
          const std::string key = b < m.boneName.size() ? gtaKey(m.boneName[b]) : "";
          all += x;
          if (key.find("thigh") != std::string::npos || key.find("calf") != std::string::npos ||
              key.find("foot") != std::string::npos || key.find("toe") != std::string::npos)
            legs += x;
        }
        if (all <= 0 || legs > 0.2 * all) continue;
        std::vector<std::pair<unsigned, double>> list(mix.begin(), mix.end());
        std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        if (list.size() > 4) list.resize(4);
        double sum = 0;
        for (const auto &x : list) sum += x.second;
        std::array<std::uint8_t, 4> bi{};
        std::array<float, 4> bw{};
        for (std::size_t j = 0; j < list.size(); ++j) bi[j] = std::uint8_t(list[j].first), bw[j] = float(list[j].second / sum);
        nbone[v] = bi, nweight[v] = bw, ++joined;
      }
      m.bone.swap(nbone), m.weight.swap(nweight);
      log += fmt("layers: %zu corners lying on another part (within %.3f) share its weights\n", joined, kNear);
    }

    // Some rigs name the back "Spine 1" / "Spine 2" for GTA's "Spine" / "Spine1" (DevJunior, 25.11.2026: Sergio Van
    // Dyk's Ashley: the back then moved with the hips, stiff)
    {
      bool spine = false, spine1 = false;
      for (const auto &n : m.boneName) spine |= gtaKey(n) == "spine", spine1 |= gtaKey(n) == "spine 1";
      if (!spine && spine1)
        for (auto &n : m.boneName)
          if (gtaKey(n) == "spine 1") n = "spine";
          else if (gtaKey(n) == "spine 2") n = "spine1";
    }
    // the bones by name, each to its disc bone
    std::map<std::string, int> byName;
    for (std::size_t k = 0; k < nb; ++k)
      if (!m.boneName[k].empty()) byName[gtaKey(m.boneName[k])] = int(k);
    for (const char *need : {"pelvis", "head", "l foot", "r foot", "l upperarm", "r upperarm"})
      if (!byName.count(need)) fail(std::string("the skin has no bone \"") + need + "\": not a GTA SA ped skeleton");
    auto at = [&](const char *n) { return m.boneAt[std::size_t(byName.at(n))]; };

    // The whole skin into Leon's space (up, forward, its left) at the size of his trunk: hips to head as long as his.
    // Leon's skeleton stays as it is (his motions, his grips on the weapons and the knife are made for it): the trunk
    // (hips, back, neck, head) keeps the skin's own shape and sits on his hips; the limbs are turned at his joints to
    // point as his bones do and stretched to his bones' lengths, so the hands are where his are.
    const V3 feet = (at("l foot") + at("r foot")) * 0.5;
    const bool toes = byName.count("l toe0") && byName.count("r toe0");
    const V3 toeMid = toes ? (at("l toe0") + at("r toe0")) * 0.5 : feet;
    const V3 up = unit(at("head") - feet);
    V3 fwd = toes ? toeMid - feet : V3{};
    if (len(fwd - up * dot(fwd, up)) < 1e-6) fwd = cross(up, at("l upperarm") - at("r upperarm"));
    fwd = unit(fwd - up * dot(fwd, up));
    V3 left = cross(up, fwd);
    bool mirror = false;
    if (dot(at("l upperarm") - at("r upperarm"), left) < 0) left = left * -1.0, mirror = true;
    // GTA skins: hips to head as long as his, on his hips. RE4 Remake mods (Leon himself, his bones not placed as on
    // the disc: the Remake's hip joint is at the thighs, the disc's pelvis bone at the waist): the thighs to the
    // shoulders as his, the thighs' middle on his (their head and feet then within a few cm of his: limbs ~1.0..1.1).
    double gtaTrunk, leonTrunk;
    V3 hips, h;
    if (shoulderFit) {
      const V3 th = (at("l thigh") + at("r thigh")) * 0.5, sh = (at("l upperarm") + at("r upperarm")) * 0.5;
      gtaTrunk = dot(sh - th, up), leonTrunk = (skel.at(13).at.y + skel.at(7).at.y - skel.at(22).at.y - skel.at(18).at.y) * 0.5;
      hips = th, h = (skel.at(22).at + skel.at(18).at) * 0.5;
      if (o.trunkToHead) {  // the thighs to the head joint as his: a smaller trunk and head, as the GTA skins come out
        gtaTrunk = dot(at("head") - th, up), leonTrunk = skel.at(4).at.y - h.y;
      }
    } else {
      gtaTrunk = dot(at("head") - at("pelvis"), up), leonTrunk = skel.at(4).at.y - skel.at(17).at.y;
      hips = at("pelvis"), h = skel.at(17).at;
    }
    if (gtaTrunk <= 0) fail("the skin's head (or shoulders) is not above its hips");
    double scale = leonTrunk / gtaTrunk;
    // A GTA skin whose limbs come out much shorter than the character's at the trunk's size (DevJunior, 25.11.2026:
    // Sergio Van Dyk's Ashley on Ashley: every limb stretched by 1.22..1.53, thin and spiky): the whole skin a little
    // larger, halfway (the square root of the limbs' middle stretch), so trunk and limbs share the difference. Only
    // on Ashley and Ada: on Leon the GTA skins stay as DevJunior took them (20.11.2026: "theirs looked best").
    const bool onLeon = stem == "pl00" || stem == "pl08" || stem == "pl09" || stem == "pl10";
    if (!shoulderFit && !onLeon) {
      std::vector<double> ks;
      const std::pair<const char *, const char *> limbs[] = {{"l upperarm", "l forearm"}, {"l forearm", "l hand"},
          {"r upperarm", "r forearm"}, {"r forearm", "r hand"}, {"l thigh", "l calf"}, {"l calf", "l foot"},
          {"r thigh", "r calf"}, {"r calf", "r foot"}};
      for (const auto &lb : limbs) {
        int da = -1, db = -1;
        for (const auto &e : kLeon)
          if (std::string(e.gta) == lb.first) da = e.disc, db = e.discTo;
        if (da < 0 || db < 0 || !skel.count(da) || !skel.count(db) || !byName.count(lb.first) || !byName.count(lb.second)) continue;
        const double sk = len(at(lb.second) - at(lb.first)) * scale, dk = len(skel.at(db).at - skel.at(da).at);
        if (sk > 1e-6) ks.push_back(dk / sk);
      }
      if (ks.size() >= 4) {
        std::sort(ks.begin(), ks.end());
        const double mid = ks[ks.size() / 2];
        if (mid > 1.12 || mid < 0.88) {
          scale *= std::sqrt(mid);
          log += fmt("its limbs %.2f times the character's at the trunk's size: the whole skin %.2f times larger\n", mid,
                     std::sqrt(mid));
        }
      }
    }
    if (rigMove) {  // the skin where it stands, metres to mm (the Remake's floor and axes are Leon's)
      hips = V3{}, h = V3{};
      scale = dot(at("head") - feet, up) < 10.0 ? 1000.0 : 1.0;
      log += fmt("hybrid rig: the skin as it is (scale %.0f), Leon's skeleton onto its bones\n", scale);
    }
    auto G = [&](V3 v) {  // the skin's hips on Leon's
      const V3 d = v - hips;
      return V3{h.x + scale * dot(d, left), h.y + scale * dot(d, up), h.z + scale * dot(d, fwd)};
    };
    auto Gdir = [&](V3 n) { return unit(V3{dot(n, left), dot(n, up), dot(n, fwd)}); };
    log += fmt("into Leon's space: scale %.1f (his trunk)%s\n", scale, mirror ? ", mirrored (its left side was the other)" : "");

    struct Piece {
      bool set = false;
      int disc = 0;
      M3 r;
      V3 from, to, axis{0, 1, 0};
      double k = 1, c = 1;  // along the bone, across it (half the stretch: a longer limb also a little thicker)
      V3 apply(V3 p) const {
        const V3 q = p - from;
        const double a = dot(q, axis);
        return to + r * (axis * (a * k) + (q - axis * a) * c);
      }
    };
    std::vector<Piece> piece(nb);
    std::vector<V3> gj(nb);
    for (std::size_t b = 0; b < nb; ++b) gj[b] = G(m.boneAt[b]);
    auto isLimb = [](const std::string &k) {
      for (const char *x : {"upperarm", "forearm", "hand", "thigh", "calf", "foot"})
        if (k.find(x) != std::string::npos && k.find("finger") == std::string::npos) return true;
      return false;
    };
    std::vector<std::string> unknown;
    double kMin = 9, kMax = 0;
    std::function<const Piece &(std::size_t, int)> make = [&](std::size_t b, int depth) -> const Piece & {
      Piece &pc = piece[b];
      if (pc.set || depth > 64) return pc;
      const std::string key = gtaKey(m.boneName[b]);
      const BoneMap *bm = nullptr;
      for (const auto &e : kLeon)
        if (key == e.gta) bm = &e;
      if (!bm) unknown.push_back(m.boneName[b]);
      const int parent = m.boneParent[b];
      if (rigMove) {  // the skin stays: each bone on the disc's part of its name (rigDisc below), else its parent's
        pc.from = pc.to = V3{};
        pc.disc = bm ? bm->disc : parent >= 0 ? make(std::size_t(parent), depth + 1).disc : 0;
        pc.set = true;
        return pc;
      }
      const bool clavicle = key.find("clavicle") != std::string::npos;
      if (bm && bm->discTo >= 0 && skel.count(bm->discTo) && byName.count(bm->gtaTo) && (isLimb(key) || clavicle)) {
        const V3 g = gj[std::size_t(byName.at(bm->gtaTo))] - gj[b];
        // a limb from Leon's joint along his bone; a clavicle from where the trunk puts it to his shoulder joint
        V3 start = skel.at(bm->disc).at;
        if (clavicle && parent >= 0) start = make(std::size_t(parent), depth + 1).apply(gj[b]);
        const V3 l = skel.at(bm->discTo).at - start;
        pc.axis = unit(g);
        pc.r = turn(pc.axis, unit(l));
        pc.k = std::max(0.6, std::min(1.6, len(l) / std::max(1e-6, len(g))));
        pc.c = 1 + (pc.k - 1) * 0.5;
        kMin = std::min(kMin, pc.k), kMax = std::max(kMax, pc.k);
        pc.from = gj[b], pc.to = start;
        pc.disc = bm->disc;
      } else if (parent >= 0) {
        // the trunk follows its root; leaves (head, fingers, toes) and unknown bones move as their parent does
        pc = make(std::size_t(parent), depth + 1);
        pc.set = false;
        if (bm) pc.disc = bm->disc;
      } else {
        // the root of the skeleton: the trunk as it is, on Leon's hips
        pc.from = pc.to = V3{};
        pc.disc = bm ? bm->disc : 0;
      }
      pc.set = true;
      return pc;
    };
    for (std::size_t b = 0; b < nb; ++b) make(b, 0);
    // The hybrid rig (Remake movement framework E1, port/tools/remake_rig.py): a Remake mesh is bound in its own pose
    // (arms down and forward); it is turned bone by bone into the Remake's animation rest pose (the T pose of cha0's
    // motions, kReRest: the bones' directions, the mod's own lengths), and Leon's skeleton then goes onto those joints.
    struct ReRest {
      const char *name, *parent;
      double x, y, z;
    };
    static const ReRest kReRest[] = {
    {"root", "", 0.0, 0.0, -0.0},
    {"hip", "root", 0.0, 998.8, -0.0},
    {"r_thigh", "hip", -88.5, 923.6, 6.7},
    {"r_shin", "r_thigh", -88.5, 518.5, 6.8},
    {"r_foot", "r_shin", -88.3, 93.5, 6.8},
    {"r_toe", "r_foot", -88.3, 25.4, 118.5},
    {"l_thigh", "hip", 88.5, 923.6, 6.7},
    {"l_shin", "l_thigh", 88.5, 518.5, 6.8},
    {"l_foot", "l_shin", 88.3, 93.5, 6.8},
    {"l_toe", "l_foot", 88.3, 25.4, 118.5},
    {"spine_0", "hip", 0.0, 998.8, -0.0},
    {"spine_1", "spine_0", -0.0, 1160.3, -0.0},
    {"spine_2", "spine_1", -0.0, 1321.6, 0.0},
    {"neck_0", "spine_2", 0.0, 1483.2, 0.0},
    {"neck_1", "neck_0", -0.0, 1566.6, 0.0},
    {"head", "neck_1", -0.0, 1650.5, -0.0},
    {"r_shoulder", "spine_2", -36.5, 1460.0, 55.0},
    {"r_upperarm", "r_shoulder", -178.3, 1465.7, 6.3},
    {"r_forearm", "r_upperarm", -455.2, 1466.4, 3.0},
    {"r_hand", "r_forearm", -718.8, 1467.2, 9.8},
    {"r_thumb1", "r_hand", -736.6, 1455.0, 33.0},
    {"r_thumb2", "r_thumb1", -780.2, 1437.3, 57.7},
    {"r_thumb3", "r_thumb2", -807.6, 1428.5, 64.1},
    {"r_indexf1", "r_hand", -805.7, 1469.6, 43.6},
    {"r_indexf2", "r_indexf1", -850.5, 1465.8, 44.7},
    {"r_indexf3", "r_indexf2", -869.7, 1454.8, 45.2},
    {"r_middlef1", "r_hand", -804.3, 1472.0, 18.5},
    {"r_middlef2", "r_middlef1", -854.1, 1463.4, 19.8},
    {"r_middlef3", "r_middlef2", -868.3, 1439.0, 20.2},
    {"r_palm", "r_hand", -744.7, 1466.6, -0.5},
    {"r_ringf1", "r_palm", -801.2, 1466.8, 0.9},
    {"r_ringf2", "r_ringf1", -845.7, 1459.0, 2.1},
    {"r_ringf3", "r_ringf2", -857.6, 1433.7, 2.4},
    {"r_pinkyf1", "r_palm", -796.4, 1459.4, -19.2},
    {"r_pinkyf2", "r_pinkyf1", -834.3, 1452.8, -18.3},
    {"r_pinkyf3", "r_pinkyf2", -843.6, 1432.9, -18.0},
    {"r_wep", "r_hand", -718.8, 1467.2, 9.8},
    {"l_shoulder", "spine_2", 36.5, 1460.0, 55.0},
    {"l_upperarm", "l_shoulder", 178.2, 1465.6, 6.0},
    {"l_forearm", "l_upperarm", 455.2, 1465.9, 3.9},
    {"l_hand", "l_forearm", 718.8, 1466.1, 6.8},
    {"l_thumb1", "l_hand", 736.9, 1453.9, 29.8},
    {"l_thumb2", "l_thumb1", 780.8, 1436.1, 53.8},
    {"l_thumb3", "l_thumb2", 808.3, 1427.2, 59.8},
    {"l_indexf1", "l_hand", 806.1, 1468.3, 39.4},
    {"l_indexf2", "l_indexf1", 851.0, 1464.5, 39.9},
    {"l_indexf3", "l_indexf2", 870.2, 1453.4, 40.1},
    {"l_middlef1", "l_hand", 804.4, 1470.8, 14.3},
    {"l_middlef2", "l_middlef1", 854.2, 1462.0, 14.9},
    {"l_middlef3", "l_middlef2", 868.3, 1437.6, 15.0},
    {"l_palm", "l_hand", 744.6, 1465.5, -3.8},
    {"l_ringf1", "l_palm", 801.1, 1465.6, -3.2},
    {"l_ringf2", "l_ringf1", 845.6, 1457.7, -2.7},
    {"l_ringf3", "l_ringf2", 857.5, 1432.4, -2.5},
    {"l_pinkyf1", "l_palm", 795.9, 1458.2, -23.3},
    {"l_pinkyf2", "l_pinkyf1", 833.8, 1451.6, -22.9},
    {"l_pinkyf3", "l_pinkyf2", 843.2, 1431.6, -22.8},
    {"l_wep", "l_hand", 718.8, 1466.1, 6.8},
    {"null_offset", "root", 0.0, 0.0, -0.0}};
    std::vector<V3> tj(nb);
    std::map<int, V3> rigPlace;  // Leon's part -> its joint in the rig (mm)
    std::function<void()> placeRig = [] {};
    if (o.remakeRig) {
      std::map<std::string, std::string> reOfGta;  // reBoneAsGta backwards: the Remake's own names
      for (const char *n : {"Hip", "Spine_1", "Spine_2", "Neck_0", "Head", "L_Shoulder", "L_UpperArm", "L_Forearm", "L_Hand",
                            "R_Shoulder", "R_UpperArm", "R_Forearm", "R_Hand", "L_Thigh", "L_Shin", "L_Foot", "L_Toe",
                            "R_Thigh", "R_Shin", "R_Foot", "R_Toe", "root"})
        if (const char *g = reBoneAsGta(n)) reOfGta[g] = lower(n);
      std::vector<std::string> rn(nb);
      std::map<std::string, std::size_t> byRe;
      for (std::size_t b = 0; b < nb; ++b) {
        const std::string k = gtaKey(m.boneName[b]);
        rn[b] = reOfGta.count(k) ? reOfGta.at(k) : lower(m.boneName[b]);
        byRe[rn[b]] = b;
      }
      std::map<std::string, const ReRest *> rest;
      for (const auto &r : kReRest) rest[r.name] = &r;
      auto restAt = [&](const std::string &n) { const ReRest *r = rest.at(n); return V3{r->x, r->y, r->z}; };
      // the bone each turns towards (its direction in both poses)
      static const std::map<std::string, std::string> kToward = {
          {"hip", "spine_1"}, {"spine_0", "spine_1"}, {"spine_1", "spine_2"}, {"spine_2", "neck_0"}, {"neck_0", "neck_1"},
          {"neck_1", "head"}, {"r_shoulder", "r_upperarm"}, {"r_upperarm", "r_forearm"}, {"r_forearm", "r_hand"},
          {"r_hand", "r_middlef1"}, {"l_shoulder", "l_upperarm"}, {"l_upperarm", "l_forearm"}, {"l_forearm", "l_hand"},
          {"l_hand", "l_middlef1"}, {"r_thigh", "r_shin"}, {"r_shin", "r_foot"}, {"r_foot", "r_toe"},
          {"l_thigh", "l_shin"}, {"l_shin", "l_foot"}, {"l_foot", "l_toe"}};
      std::vector<char> done(nb, 0);
      std::vector<M3> rot(nb);
      std::function<void(std::size_t, int)> pose = [&](std::size_t b, int depth) {
        if (done[b] || depth > 64) return;
        const int parent = m.boneParent[b];
        if (parent >= 0) pose(std::size_t(parent), depth + 1);
        const M3 pr = parent >= 0 ? rot[std::size_t(parent)] : M3{};
        const V3 pj = parent >= 0 ? tj[std::size_t(parent)] : V3{}, pg = parent >= 0 ? gj[std::size_t(parent)] : V3{};
        const std::string pn = parent >= 0 ? rn[std::size_t(parent)] : "";
        if (parent < 0) {
          tj[b] = gj[b];
        } else if (rest.count(rn[b]) && rest.count(pn) && len(restAt(rn[b]) - restAt(pn)) > 1e-3) {
          tj[b] = pj + unit(restAt(rn[b]) - restAt(pn)) * len(gj[b] - pg);  // the rest pose's direction, its length
        } else {
          tj[b] = pj + pr * (gj[b] - pg);  // with its parent
        }
        rot[b] = pr;
        if (auto t = kToward.find(rn[b]); t != kToward.end() && byRe.count(t->second) && rest.count(t->second) &&
            rest.count(rn[b])) {
          const V3 from = gj[byRe.at(t->second)] - gj[b], to = restAt(t->second) - restAt(rn[b]);
          if (len(from) > 1e-6 && len(to) > 1e-6) rot[b] = turn(unit(from), unit(to));
        }
        done[b] = 1;
      };
      if (rigMove)
        for (std::size_t b = 0; b < nb; ++b) pose(b, 0);
      // each bone's piece: from the mesh's pose into the rest pose (no stretch); its part by the Remake's names
      std::map<std::string, int> rigDisc = {
          {"hip", 17}, {"spine_0", 1}, {"spine_1", 1}, {"spine_2", 2}, {"neck_0", 110}, {"neck_1", 3}, {"head", 4},
          {"r_shoulder", 5}, {"r_upperarm", 7}, {"r_forearm", 8}, {"r_hand", 10}, {"r_palm", 10}, {"r_wep", 10},
          {"l_shoulder", 11}, {"l_upperarm", 13}, {"l_forearm", 14}, {"l_hand", 16}, {"l_palm", 16}, {"l_wep", 16},
          {"r_thigh", 18}, {"r_shin", 19}, {"r_foot", 20}, {"r_toe", 21},
          {"l_thigh", 22}, {"l_shin", 23}, {"l_foot", 24}, {"l_toe", 25}};
      // (DevJunior, 20.12.2026, video 129652 / 129653: "el cuello se rompe al momento de apuntar", the neck torn in the
      // cutscenes) the neck from the chest up as the game turns it: its base on the blend 110 (half way from the chest 2
      // to the head 4), its upper part on the neck 3, then the head; until then the base was on 3 and the upper part on
      // 110, a neck turning more at its base than above it
      const char *fingers[] = {"thumb", "indexf", "middlef", "ringf", "pinkyf"};
      for (int side = 0; side < 2; ++side)
        for (int f = 0; f < 5; ++f)
          for (int k = 0; k < 3; ++k)
            rigDisc[fmt("%s_%s%d", side ? "l" : "r", fingers[f], k + 1)] = (side ? 49 : 34) + f * 3 + k;
      // (DevJunior's test 20.12.2026: the skin tore at the elbows when aiming) the Remake's upper arm twist hangs on the
      // upper arm itself, not on the shoulder blend 113 / 114 (that turns a quarter with the clavicle)
      const std::map<std::string, int> helper = {{"r_upperarm_twist_s1", 7}, {"l_upperarm_twist_s1", 13},
                                                 {"r_f_shoulder_s", 6}, {"l_f_shoulder_s", 12}};
      // the skin's fingers on the hand (DevJunior's test 20.12.2026: with them on Leon's finger parts 34..63 the hands
      // were gone in the game; the game poses those parts only for its own hand models), their joints still placed
      auto weightDisc = [&](int d) { return d >= 34 && d <= 48 ? 10 : d >= 49 && d <= 63 ? 16 : d; };
      std::function<int(std::size_t, int)> discOf = [&](std::size_t b, int depth) -> int {
        if (auto it = rigDisc.find(rn[b]); it != rigDisc.end()) return weightDisc(it->second);
        if (auto it = helper.find(rn[b]); it != helper.end()) return it->second;
        const int parent = m.boneParent[b];
        return parent >= 0 && depth < 64 ? discOf(std::size_t(parent), depth + 1) : 0;
      };
      for (std::size_t b = 0; b < nb; ++b) {
        if (!rigMove) {  // the skin fitted onto the disc's skeleton as ever, only its weights by the Remake's names
          piece[b].disc = discOf(b, 0);
          continue;
        }
        Piece pc;
        pc.from = gj[b], pc.to = tj[b], pc.r = rot[b], pc.disc = discOf(b, 0), pc.set = true;
        piece[b] = pc;
        if (auto it = rigDisc.find(rn[b]); it != rigDisc.end() && rn[b] != "spine_1" && rn[b] != "r_palm" &&
            rn[b] != "l_palm" && rn[b] != "r_wep" && rn[b] != "l_wep")
          rigPlace[it->second] = tj[b];
      }
      placeRig = [&] {
        for (int need : {17, 1, 2, 3, 4, 7, 8, 10, 13, 14, 16, 18, 19, 20, 22, 23, 24})
          if (!rigPlace.count(need)) fail(fmt("hybrid rig: the mod has no bone for Leon's part %d", need));
        std::map<int, V3> nw;
        for (const auto &[id, b] : skel) nw[id] = b.at;
        std::set<int> fixed{0};
        for (const auto &[id, at] : rigPlace)
          if (skel.count(id) && id != 0) nw[id] = at, fixed.insert(id);
        // the arms and legs dead straight at rest, as the disc's (DevJunior's test 20.12.2026: the elbows bent backwards
        // and the left arm wrapped behind him with the shotgun): the game's arm IK takes the bend from the rest pose,
        // and the Remake's elbow lies 3-4 mm behind the line from shoulder to wrist. Elbow and wrist on the upper arm's
        // height and depth, knee and ankle under the hip joint (a few mm; the skin follows its bones)
        for (const auto &chain : {std::array<int, 3>{7, 8, 10}, std::array<int, 3>{13, 14, 16}})
          for (int k = 1; k < 3; ++k)
            if (nw.count(chain[0]) && nw.count(chain[std::size_t(k)]))
              nw[chain[std::size_t(k)]].y = nw[chain[0]].y, nw[chain[std::size_t(k)]].z = nw[chain[0]].z;
        for (const auto &chain : {std::array<int, 3>{18, 19, 20}, std::array<int, 3>{22, 23, 24}})
          for (int k = 1; k < 3; ++k)
            if (nw.count(chain[0]) && nw.count(chain[std::size_t(k)]))
              nw[chain[std::size_t(k)]].x = nw[chain[0]].x, nw[chain[std::size_t(k)]].z = nw[chain[0]].z;
        // helpers between two joints: at their old share of the line (the elbow / shoulder blends at the joint)
        const std::pair<int, std::pair<int, int>> between[] = {{6, {5, 7}}, {113, {7, 7}}, {117, {8, 8}}, {9, {8, 10}},
            {12, {11, 13}}, {114, {13, 13}}, {118, {14, 14}}, {15, {14, 16}}};
        for (const auto &[p, ab] : between) {
          if (!skel.count(p) || !skel.count(ab.first) || !skel.count(ab.second)) continue;
          const V3 la = discSkel.at(ab.first).at, lb = discSkel.at(ab.second).at;
          const double l2 = dot(lb - la, lb - la);
          const double t = ab.first == ab.second || l2 < 1e-9 ? 0.0 : dot(discSkel.at(p).at - la, lb - la) / l2;
          nw[p] = nw[ab.first] + (nw[ab.second] - nw[ab.first]) * t;
          fixed.insert(p);
        }
        // the rest with their nearest placed ancestor (face, hair and coat strands, pads, holster)
        for (const auto &[id, b] : skel) {
          if (fixed.count(id)) continue;
          int a = b.parent;
          for (int guard = 0; a >= 0 && !fixed.count(a) && guard < 256; ++guard) a = skel.count(a) ? skel.at(a).parent : -1;
          if (a >= 0) nw[id] = discSkel.at(id).at + (nw[a] - discSkel.at(a).at);
        }
        double most = 0;
        int mostId = -1;
        for (auto &[id, b] : skel) {
          const double d = len(nw[id] - b.at);
          if (d > most) most = d, mostId = id;
          b.at = nw[id];
        }
        for (int id : {17, 2, 4, 7, 10, 18, 20})
          log += fmt("  part %3d at %.0f %.0f %.0f (disc %.0f %.0f %.0f)\n", id, nw[id].x, nw[id].y, nw[id].z,
                     discSkel.at(id).at.x, discSkel.at(id).at.y, discSkel.at(id).at.z);
        log += fmt("hybrid rig: the mesh turned into the Remake's rest pose; %zu of Leon's parts on its joints, the rest "
                   "moved with them (most: part %d, %.0f mm)\n", rigPlace.size(), mostId, most);
      };
    }
    // The fingers on Leon's (DevJunior, 10.12.2026: "las manos del modelo no se mueven como las originales"): a rigged
    // model's finger bones moved with its hand, so its fingers never closed round a weapon. Each finger chain (bones
    // named finger / thumb, joined parent to child) goes on one of Leon's: per hand (by the side its joints are on)
    // the thumb is the chain lowest and most forward, the rest from the front back index, middle, ring, little; a
    // chain of four starts at the palm (its first bone stays the hand's), else the three joints one to one.
    if (o.fingers) {
      auto isFinger = [&](std::size_t b) {
        const std::string n = lower(m.boneName[b]);
        return n.find("finger") != std::string::npos || n.find("thumb") != std::string::npos;
      };
      std::map<std::size_t, std::vector<std::size_t>> chains;  // top bone -> chain from the top
      for (std::size_t b = 0; b < nb; ++b) {
        if (!isFinger(b)) continue;
        const int parent = m.boneParent[b];
        if (parent >= 0 && isFinger(std::size_t(parent))) continue;
        std::vector<std::size_t> chain{b};
        for (bool more = true; more && chain.size() < 6;) {
          more = false;
          for (std::size_t c = 0; c < nb; ++c)
            if (m.boneParent[c] == int(chain.back()) && isFinger(c)) {
              chain.push_back(c), more = true;
              break;
            }
        }
        if (chain.size() >= 2) chains[b] = chain;
      }
      std::size_t placed = 0;
      for (int side = 0; side < 2; ++side) {  // 0 Leon's right hand (x < 0), 1 his left
        struct Ch {
          std::vector<std::size_t> bones;
          V3 at;
        };
        std::vector<Ch> hand;
        for (const auto &[top, chain] : chains) {
          const std::size_t first = chain.size() >= 4 ? chain[1] : chain[0];
          const V3 at = piece[first].apply(gj[first]);
          if ((at.x > 0) != (side == 1)) continue;
          hand.push_back({chain, at});
        }
        if (hand.size() < 2 || hand.size() > 5) continue;
        auto thumb = std::max_element(hand.begin(), hand.end(), [](const Ch &a, const Ch &b) {
          return a.at.z - a.at.y < b.at.z - b.at.y;
        });
        std::vector<Ch> order{*thumb};
        hand.erase(thumb);
        std::sort(hand.begin(), hand.end(), [](const Ch &a, const Ch &b) { return a.at.z > b.at.z; });
        order.insert(order.end(), hand.begin(), hand.end());
        const int base = side == 0 ? 34 : 49, palm = side == 0 ? 10 : 16;
        {
          std::string names;
          for (const auto &c : order) names += (names.empty() ? "" : ", ") + m.boneName[c.bones.front()];
          log += fmt("  Leon's %s hand, thumb to little finger: %s\n", side ? "left" : "right", names.c_str());
        }
        // with fewer than five chains the thumb and the first fingers (index, middle ...)
        for (std::size_t f = 0; f < order.size(); ++f) {
          const auto &bones = order[f].bones;
          const std::size_t skip = bones.size() >= 4 ? 1 : 0;
          for (std::size_t k = 0; k < bones.size(); ++k) {
            const int joint = k < skip ? palm : base + int(f) * 3 + int(std::min<std::size_t>(k - skip, 2));
            piece[bones[k]].disc = joint;
            ++placed;
          }
        }
      }
      if (placed) log += fmt("the fingers on Leon's finger joints: %zu bones\n", placed);
    }
    if (!unknown.empty()) {
      std::string list;
      for (const auto &u : unknown) list += (list.empty() ? "" : ", ") + u;
      log += "bones not known here, moved with their parent: " + list + "\n";
    }
    if (rigMove) placeRig();
    else log += fmt("limbs stretched to Leon's bones by %.2f..%.2f\n", kMin, kMax);
    if (o.remakeRig && !rigMove) log += "Remake weights by name on the disc's skeleton (fixed skeleton)\n";
    const Bytes &posed = body;

    // the vertices on Leon's skeleton, their weights by his bones
    std::vector<V3> P(nv), N(nv);
    std::vector<Weight> W(nv);
    for (std::size_t v = 0; v < nv; ++v) {
      const V3 g = G(m.pos[v]), gn = Gdir(m.nrm[v]);
      V3 p{}, n{};
      double total = 0;
      std::map<int, double> by;
      for (int j = 0; j < 4; ++j) {
        const double w = m.weight[v][std::size_t(j)];
        const unsigned b = m.bone[v][std::size_t(j)];
        if (w <= 0 || b >= nb) continue;
        p = p + piece[b].apply(g) * w;
        n = n + piece[b].r * gn * w;
        by[piece[b].disc] += w;
        total += w;
      }
      if (total <= 0) {
        P[v] = g, N[v] = gn, W[v] = {{17, 100}};
        continue;
      }
      P[v] = p * (1.0 / total), N[v] = unit(n);
      std::vector<std::pair<int, double>> list(by.begin(), by.end());
      std::stable_sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
      // more than 3: the 4th largest taken off the 3 kept (not simply cut), so the weights change smoothly from one
      // corner to the next where the 3rd and 4th swap (a hard cut tore the coat apart there, DevJunior 10.12.2026)
      if (list.size() > 3) {
        for (int k = 0; k < 3; ++k) list[k].second -= list[3].second;
        list.resize(3);
      }
      double sum = 0;
      for (const auto &x : list) sum += x.second;
      Weight e;
      int given = 0;
      for (std::size_t k = 0; k < list.size(); ++k) {
        const int r = k + 1 == list.size() ? 100 - given : int(std::lround(list[k].second * 100.0 / sum));
        if (r <= 0) continue;
        e.push_back({list[k].first, r});
        given += r;
      }
      W[v] = e;
    }
    // The hybrid rig's forearm twist (DevJunior's test 20.12.2026: the glove's cuff tore at the wrist in the cutscenes
    // and when aiming): the Remake turns the forearm's skin towards the wrist by itself (no bone in the mesh), the game
    // has a part for it (9 / 15, between elbow and hand, the hand's parent) that its motions roll. Each vertex on the
    // forearm (8 / 14) hands a share of that weight to the twist part, none at the elbow, all of it at the wrist.
    if (o.remakeRig && skel.count(8) && skel.count(9) && skel.count(10) && skel.count(14) && skel.count(15) &&
        skel.count(16)) {
      std::size_t twisted = 0;
      for (std::size_t v = 0; v < nv; ++v) {
        Weight &e = W[v];
        for (const auto &arm : {std::array<int, 3>{8, 9, 10}, std::array<int, 3>{14, 15, 16}}) {
          auto it = std::find_if(e.begin(), e.end(), [&](const auto &x) { return x.first == arm[0]; });
          if (it == e.end() || it->second <= 0) continue;
          const V3 a = skel.at(arm[0]).at, b = skel.at(arm[2]).at;
          const double l2 = dot(b - a, b - a);
          if (l2 < 1e-6) continue;
          const double t = std::max(0.0, std::min(1.0, dot(P[v] - a, b - a) / l2));
          const int give = int(std::lround(it->second * std::max(0.0, std::min(1.0, (t - 0.25) / 0.75))));
          if (give <= 0) continue;
          it->second -= give;
          auto tw = std::find_if(e.begin(), e.end(), [&](const auto &x) { return x.first == arm[1]; });
          if (tw != e.end()) tw->second += give;
          else e.push_back({arm[1], give});
          e.erase(std::remove_if(e.begin(), e.end(), [](const auto &x) { return x.second <= 0; }), e.end());
          ++twisted;
        }
        if (e.size() > 3) {  // at most three: the smallest goes to the largest
          std::sort(e.begin(), e.end(), [](const auto &x, const auto &y) { return x.second > y.second; });
          for (std::size_t k = 3; k < e.size(); ++k) e[0].second += e[k].second;
          e.resize(3);
        }
      }
      log += fmt("hybrid rig: %zu forearm vertices share their weight with the twist parts 9 / 15\n", twisted);
    }
    // the skin's own head: vertices its own skeleton puts on the head (before Leon's or the character's weights)
    std::size_t ownHead = 0;
    for (std::size_t v = 0; v < nv; ++v) {
      int best = -1, bone = -1;
      for (const auto &[b, r] : W[v])
        if (r > best) best = r, bone = b;
      if (bone == 4 || bone == 27 || bone == 28) ++ownHead;
    }

    // Leon's own weights for the skin (DevJunior, 19.11.2026: "the models stretch too much ... the tool has to fix
    // this"): the skin's few bones blend coarsely (a GTA ped has no twist bones, its hips and shoulders bend hard);
    // each vertex takes the weights of the nearest vertices of Leon's own body, head, face and hands (by the inverse
    // square of their distance, only those of the body parts its own bones belong to: an arm keeps arm weights), so
    // it bends as his skin does, with his twist bones. Far from him (a shoulder pad, the helmet) it keeps more of its
    // own.
    if (o.transfer > 0) {
      std::vector<SrcVert> src;
      for (std::size_t e : ownSkin(stem, true))
        if (e < gc.count() && gc.kind(e) == "BIN" && !gc.entry(e).empty()) collectSkin(gc.entry(e), skel, src);
      std::size_t moved = 0;
      double far = 0;
      for (std::size_t v = 0; v < nv; ++v) {
        // the head keeps its own weights (DevJunior, 19.11.2026: the helmet "deforms" in the cutscenes: near his face
        // it took Leon's jaw, which talks); a vertex mostly on the skin's head, jaw or brows
        {
          double head = 0, all = 0;
          for (int j = 0; j < 4; ++j) {
            const unsigned b = m.bone[v][std::size_t(j)];
            const double w = m.weight[v][std::size_t(j)];
            if (w <= 0 || b >= nb) continue;
            const std::string key = gtaKey(m.boneName[b]);
            all += w;
            if (key == "head" || key == "jaw" || key == "l brow" || key == "r brow") head += w;
          }
          if (all > 0 && head / all > 0.5) continue;
        }
        std::set<int> chains;
        for (const auto &[bone, r] : W[v]) chains.insert(chainOf(bone));
        // the 6 nearest of his vertices on those chains
        std::array<std::pair<double, const SrcVert *>, 6> near;
        near.fill({1e30, nullptr});
        for (const auto &sv : src) {
          if (!chains.count(sv.chain)) continue;
          const V3 d = sv.p - P[v];
          const double dd = dot(d, d);
          if (dd >= near.back().first) continue;
          std::size_t at2 = near.size() - 1;
          while (at2 > 0 && near[at2 - 1].first > dd) near[at2] = near[at2 - 1], --at2;
          near[at2] = {dd, &sv};
        }
        if (!near[0].second) continue;
        std::map<int, double> acc;
        double total = 0;
        for (const auto &[dd, sv] : near) {
          if (!sv) break;
          const double w = 1.0 / (dd + 25.0);
          for (const auto &[bone, r] : sv->w) acc[bone] += w * r;
          total += w * 100.0;
        }
        // near him all his; 250 mm away and more half his, half its own
        const double dist = std::sqrt(near[0].first);
        far = std::max(far, dist);
        const double mine = o.transfer * (dist < 80 ? 1.0 : std::max(0.5, 1.0 - (dist - 80) / 340.0));
        std::map<int, double> mix;
        for (const auto &[bone, a] : acc) mix[bone] += mine * a / total;
        for (const auto &[bone, r] : W[v]) mix[bone] += (1 - mine) * r / 100.0;
        std::vector<std::pair<int, double>> list(mix.begin(), mix.end());
        std::stable_sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        if (list.size() > 3) list.resize(3);
        double sum = 0;
        for (const auto &x : list) sum += x.second;
        Weight e;
        int given = 0;
        for (std::size_t k = 0; k < list.size(); ++k) {
          const int r = k + 1 == list.size() ? 100 - given : int(std::lround(list[k].second * 100.0 / sum));
          if (r <= 0) continue;
          e.push_back({list[k].first, r});
          given += r;
        }
        if (!e.empty()) W[v] = e, ++moved;
      }
      log += fmt("weights from Leon's own skin for %zu of %zu vertices (%zu of his; the farthest %.0f mm off)\n", moved,
                 nv, src.size(), far);
    }

    // A skirt on the character's own skirt bones (DevJunior, 25.11.2026: "it has a skirt, it should sway with the legs";
    // the .fbx's skirt bones had gone onto the hips, the legs went through it): Ashley's skirt is cloth the game moves
    // (pl_cloth.cpp girlSkirt, bones 93..140 in 16 strands of 3 around the hips, kept off the thighs). Each skirt vertex
    // of the skin takes the weights of the 4 nearest vertices of her own skirt (on those bones), as much as it hung on
    // skirt bones in the model.
    if (!m.cloth.empty() && (stem == "pl01" || stem == "pl05" || stem == "pl11")) {
      struct Cv {
        V3 p;
        std::vector<std::pair<int, double>> w;
      };
      std::vector<Cv> skirt;
      for (std::size_t e = 0; e < gc.count(); ++e) {
        if (gc.kind(e) != "BIN" || gc.entry(e).size() < 0x60) continue;
        const Bytes &md = gc.entry(e);
        const unsigned shift = md[0x28], nvv = be16(md, 0x38);
        const std::uint32_t vtx = be32(md, 0x30), wgt = be32(md, 0x14);
        const unsigned ext = be16(md, 0x2A), n = ext > 0xFF ? ext : md[0x18];
        const bool big = ext > 0xFF;
        std::vector<std::vector<std::pair<int, double>>> entries;
        for (unsigned k = 0; k < n; ++k) {
          const std::size_t q = wgt + std::size_t(k) * (big ? 12 : 8);
          if (q + (big ? 12 : 8) > md.size()) break;
          const unsigned cnt = std::min<unsigned>(big ? be16(md, q + 6) : md.at(q + 3), 3);
          std::vector<std::pair<int, double>> list;
          bool onSkirt = false;
          for (unsigned j = 0; j < cnt; ++j) {
            const int id = big ? int(be16(md, q + j * 2)) : int(md.at(q + j));
            const double r = md.at(q + (big ? 8 : 4) + j);
            if (r <= 0) continue;
            list.push_back({id, r});
            onSkirt |= id >= 93 && id <= 140;
          }
          entries.push_back(onSkirt ? list : std::vector<std::pair<int, double>>{});
        }
        const double sc = 1.0 / double(1 << shift);
        for (unsigned i = 0; i < nvv; ++i) {
          const std::size_t q = vtx + std::size_t(i) * 8;
          if (q + 8 > md.size()) break;
          const unsigned wi = be16(md, q + 6);
          if (wi >= entries.size() || entries[wi].empty()) continue;
          skirt.push_back({V3{double(std::int16_t(be16(md, q))) * sc, double(std::int16_t(be16(md, q + 2))) * sc,
                              double(std::int16_t(be16(md, q + 4))) * sc},
                           entries[wi]});
        }
      }
      std::size_t moved = 0;
      if (!skirt.empty())
        for (std::size_t v = 0; v < nv && v < m.cloth.size(); ++v) {
          const double share = m.cloth[v];
          if (share < 0.05) continue;
          std::array<std::pair<double, const Cv *>, 4> near;
          near.fill({1e30, nullptr});
          for (const auto &c : skirt) {
            const V3 d = c.p - P[v];
            const double dd = dot(d, d);
            if (dd >= near.back().first) continue;
            std::size_t k = near.size() - 1;
            while (k > 0 && near[k - 1].first > dd) near[k] = near[k - 1], --k;
            near[k] = {dd, &c};
          }
          if (!near[0].second || near[0].first > 200.0 * 200.0) continue;  // far below her hem: its own
          std::map<int, double> mix;
          double total = 0;
          for (const auto &[dd, c] : near) {
            if (!c) break;
            const double w = 1.0 / (dd + 25.0);
            double sum = 0;
            for (const auto &[b, r] : c->w) sum += r;
            for (const auto &[b, r] : c->w) mix[b] += w * r / sum;
            total += w;
          }
          for (auto &[b, x] : mix) x = share * x / total;
          for (const auto &[b, r] : W[v]) mix[b] += (1 - share) * r / 100.0;
          std::vector<std::pair<int, double>> list(mix.begin(), mix.end());
          std::stable_sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
          if (list.size() > 3) list.resize(3);
          double sum = 0;
          for (const auto &x : list) sum += x.second;
          Weight e;
          int given = 0;
          for (std::size_t k = 0; k < list.size(); ++k) {
            const int r = k + 1 == list.size() ? 100 - given : int(std::lround(list[k].second * 100.0 / sum));
            if (r <= 0) continue;
            e.push_back({list[k].first, r});
            given += r;
          }
          if (!e.empty()) W[v] = e, ++moved;
        }
      log += fmt("the skirt on the character's skirt bones (cloth): %zu vertices (%zu of hers)\n", moved, skirt.size());
    }
    // weights as a list of at most 3 bones in hundredths
    auto toWeight = [](const std::map<int, double> &mix) {
      std::vector<std::pair<int, double>> list;
      for (const auto &[b, x] : mix)
        if (x > 1e-9) list.push_back({b, x});
      std::stable_sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
      // more than 3: the 4th largest taken off the 3 kept (not simply cut), so the weights change smoothly from one
      // corner to the next where the 3rd and 4th swap (a hard cut tore the coat apart there, DevJunior 10.12.2026)
      if (list.size() > 3) {
        for (int k = 0; k < 3; ++k) list[k].second -= list[3].second;
        list.resize(3);
      }
      double sum = 0;
      for (const auto &x : list) sum += x.second;
      Weight e;
      int given = 0;
      for (std::size_t k = 0; k < list.size() && sum > 0; ++k) {
        const int r = k + 1 == list.size() ? 100 - given : int(std::lround(list[k].second * 100.0 / sum));
        if (r <= 0) continue;
        e.push_back({list[k].first, r});
        given += r;
      }
      return e;
    };
    const bool leonSkel = skel.count(17) && skel.count(18) && skel.count(19) && skel.count(22);
    // The legs apart (DevJunior, 10.12.2026, Leon Requiem's trousers: "2 picos en el pantalón por sus muslos que se
    // mueven en direcciones contrarias"): from the waist to the knees, a vertex on one leg's side gives what it had on
    // the other leg to the hips; in the middle (kMid mm either side, from kDeep under the hip joint up) a share of both
    // legs goes to the hips, so the crotch moves with the pelvis, not pulled two ways.
    if (o.crotch && leonSkel) {
      const V3 h = skel.at(17).at;
      const double side = skel.at(22).at.x > h.x ? 1.0 : -1.0;  // the left leg's side (chain 3: bones 22..25)
      const double kSide = 15, kMid = 60, kDeep = 330, kShare = 0.6;
      std::size_t fixed = 0;
      for (std::size_t v = 0; v < nv; ++v) {
        if (P[v].y > h.y + 60 || P[v].y < skel.at(19).at.y) continue;
        double legL = 0, legR = 0;
        for (const auto &[b, r] : W[v]) legL += chainOf(b) == 3 ? r : 0, legR += chainOf(b) == 4 ? r : 0;
        if (legL + legR <= 0) continue;
        const double d = (P[v].x - h.x) * side;  // > 0 on the left leg's side
        std::map<int, double> mix;
        for (const auto &[b, r] : W[v]) mix[b] += r;
        bool changed = false;
        for (auto &[b, x] : mix) {
          const int c = chainOf(b);
          if ((c == 4 && d > kSide) || (c == 3 && d < -kSide)) mix[17] += x, x = 0, changed = true;
        }
        if (std::fabs(d) < kMid && P[v].y > h.y - kDeep) {
          const double f = kShare * (1 - std::fabs(d) / kMid) * std::min(1.0, (P[v].y - (h.y - kDeep)) / 120.0);
          double moved = 0;
          for (auto &[b, x] : mix)
            if (chainOf(b) == 3 || chainOf(b) == 4) moved += x * f, x *= 1 - f;
          if (moved > 0) mix[17] += moved, changed = true;
        }
        if (changed) W[v] = toWeight(mix), ++fixed;
      }
      log += fmt("the legs apart: %zu vertices between the waist and the knees no longer pulled by the other leg\n", fixed);
    }
    // Gear (DevJunior, 10.12.2026: "tampoco su arnés de la parte de los hombros debe de deformarse"), by the names of
    // the model's parts: straps, harnesses, belts, chains take the weights of the body's nearest vertex (they move as
    // the shirt under them, not on their own); holsters, guns, swords, amulets, buckles, pouches: each piece one set of
    // weights (the average of its own), rigid.
    if (o.gear) {
      auto kindName = [&](std::string n) {
        n = lower(n);
        if (auto dot = n.find('.'); dot != std::string::npos && n.find('|') != std::string::npos) n = n.substr(dot + 1);
        for (const char *w : {"holster", "gun", "sword", "sheath", "scabbard", "knife", "amulet", "pendant", "buckle",
                              "pouch", "bag", "badge", "radio", "flashlight", "grenade", "magazine"})
          if (n.find(w) != std::string::npos) return 2;
        for (const char *w : {"strap", "harness", "belt", "chain", "suspender", "sling"})
          if (n.find(w) != std::string::npos) return 1;
        return 0;
      };
      // by the vertex's part (rigged models), else by its material's name
      std::vector<int> partKind(m.partName.size());
      for (std::size_t k = 0; k < m.partName.size(); ++k) partKind[k] = kindName(m.partName[k]);
      std::vector<int> kind(nv, -1);  // per vertex: 0 body, 1 following, 2 rigid (-1 on no triangle)
      for (const auto &t : m.tris) {
        const int k = kindName(t[3] < m.matName.size() ? m.matName[t[3]] : "");
        for (int c = 0; c < 3; ++c) {
          const unsigned v = t[std::size_t(c)];
          if (v >= nv) continue;
          kind[v] = std::max(kind[v], m.vertPart.size() == nv && m.vertPart[v] < partKind.size() ? partKind[m.vertPart[v]] : k);
        }
      }
      std::vector<std::size_t> body;
      for (std::size_t v = 0; v < nv; ++v)
        if (kind[v] == 0) body.push_back(v);
      auto nearestBody = [&](const V3 &p) -> std::size_t {
        std::size_t best = nv;
        double bd = 1e30;
        for (auto b : body) {
          const V3 d = P[b] - p;
          const double dd = dot(d, d);
          if (dd < bd) bd = dd, best = b;
        }
        return best;
      };
      std::size_t follow = 0, rigid = 0, pieces = 0;
      std::vector<Weight> under(nv);
      for (std::size_t v = 0; v < nv && !body.empty(); ++v)
        if (kind[v] > 0) {
          const std::size_t b = nearestBody(P[v]);
          if (b < nv) under[v] = W[b];
        }
      for (std::size_t v = 0; v < nv; ++v)
        if (kind[v] == 1 && !under[v].empty()) W[v] = under[v], ++follow;
      // rigid pieces: joined by shared triangles within the rigid parts
      std::vector<std::size_t> root(nv);
      for (std::size_t v = 0; v < nv; ++v) root[v] = v;
      std::function<std::size_t(std::size_t)> find = [&](std::size_t x) {
        while (root[x] != x) x = root[x] = root[root[x]];
        return x;
      };
      for (const auto &t : m.tris)
        if (t[0] < nv && t[1] < nv && t[2] < nv && kind[t[0]] == 2 && kind[t[1]] == 2 && kind[t[2]] == 2)
          root[find(t[1])] = find(t[0]), root[find(t[2])] = find(t[0]);
      std::map<std::size_t, std::vector<std::size_t>> groups;
      for (std::size_t v = 0; v < nv; ++v)
        if (kind[v] == 2) groups[find(v)].push_back(v);
      // the piece's own weights averaged (a sword on the back hangs past the hips: the body under it would give it
      // the legs' weights and it would bend with them)
      for (const auto &[r, vs] : groups) {
        std::map<int, double> avg;
        for (auto v : vs)
          for (const auto &[b, x] : W[v]) avg[b] += x;
        const Weight one = toWeight(avg);
        if (one.empty()) continue;
        for (auto v : vs) W[v] = one;
        rigid += vs.size(), ++pieces;
      }
      log += fmt("gear: %zu vertices of straps and chains move as the body under them, %zu pieces (%zu vertices) rigid\n",
                 follow, pieces, rigid);
    }
    // The face's motions (DevJunior, 10.12.2026: "y también las expresiones"): the game moves a face with the jaw (27),
    // the brows and eyelids (28) and the eyes (32, 33; Leon's eyeballs, entry 4). The model's head (its corners mostly on
    // the head, not its hair) is laid over the character's own head and face (entries 2 and 4) by their extents (the
    // middle of each, the size of each in x, y, z) and every corner takes the weights of the 4 nearest of his (inverse
    // square of the distance), with their own bone ids: it talks, blinks and looks as he does in the cutscenes.
    if (o.faceRig && leonSkel && skel.count(27) && (stem == "pl00" || stem == "pl08" || stem == "pl09" || stem == "pl10")) {
      struct Fv {
        V3 p;
        std::vector<std::pair<int, double>> w;
      };
      std::vector<Fv> face;
      for (std::size_t e : {std::size_t(2), std::size_t(4)}) {
        if (e >= gc.count() || gc.kind(e) != "BIN") continue;
        const Bytes &md = gc.entry(e);
        if (md.size() < 0x60) continue;
        const unsigned shift = md[0x28], nvv = be16(md, 0x38);
        const std::uint32_t vtx = be32(md, 0x30), wgt = be32(md, 0x14);
        const unsigned ext = be16(md, 0x2A), n = ext > 0xFF ? ext : md[0x18];
        const bool big = ext > 0xFF;
        std::vector<std::vector<std::pair<int, double>>> entries;
        for (unsigned k = 0; k < n; ++k) {
          const std::size_t q = wgt + std::size_t(k) * (big ? 12 : 8);
          if (q + (big ? 12 : 8) > md.size()) break;
          const unsigned cnt = std::min<unsigned>(big ? be16(md, q + 6) : md.at(q + 3), 3);
          std::vector<std::pair<int, double>> list;
          for (unsigned j = 0; j < cnt; ++j) {
            const int id = big ? int(be16(md, q + j * 2)) : int(md.at(q + j));
            const double r = md.at(q + (big ? 8 : 4) + j);
            if (r > 0) list.push_back({id, r});
          }
          entries.push_back(list);
        }
        const double sc = 1.0 / double(1 << shift);
        for (unsigned i = 0; i < nvv; ++i) {
          const std::size_t q = vtx + std::size_t(i) * 8;
          if (q + 8 > md.size()) break;
          const unsigned wi = be16(md, q + 6);
          if (wi >= entries.size() || entries[wi].empty()) continue;
          face.push_back({V3{double(std::int16_t(be16(md, q))) * sc, double(std::int16_t(be16(md, q + 2))) * sc,
                             double(std::int16_t(be16(md, q + 4))) * sc},
                          entries[wi]});
        }
      }
      // the model's head: corners mostly on the head (4), not its hair
      std::vector<char> onHead(nv, 0);
      for (std::size_t v = 0; v < nv; ++v) {
        int head = 0;
        for (const auto &[b, r] : W[v]) head += b == 4 || b == 27 || b == 28 ? r : 0;
        bool hair = false;
        if (m.vertPart.size() == nv && m.vertPart[v] < m.partName.size())
          hair = lower(m.partName[m.vertPart[v]]).find("hair") != std::string::npos;
        onHead[v] = head >= 60 && !hair;
      }
      auto box = [](auto begin, auto end, auto at, V3 &lo, V3 &hi) {
        lo = {1e30, 1e30, 1e30}, hi = {-1e30, -1e30, -1e30};
        for (auto it = begin; it != end; ++it) {
          const V3 p = at(*it);
          lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)},
          hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }
      };
      std::vector<std::size_t> mine;
      for (std::size_t v = 0; v < nv; ++v)
        if (onHead[v]) mine.push_back(v);
      // his head without the neck below the jaw's line (the model's head part may stop higher or lower)
      const double neckCut = skel.at(27).at.y - 120.0;
      std::vector<const Fv *> his;
      for (const auto &f : face)
        if (f.p.y > neckCut) his.push_back(&f);
      std::size_t moved = 0;
      if (mine.size() >= 30 && his.size() >= 30) {
        V3 mlo, mhi, hlo, hhi;
        box(mine.begin(), mine.end(), [&](std::size_t v) { return P[v]; }, mlo, mhi);
        box(his.begin(), his.end(), [&](const Fv *f) { return f->p; }, hlo, hhi);
        // only the model's head above the same cut (its height scaled as his)
        auto onto = [&](const V3 &p) {
          auto one = [](double x, double a0, double a1, double b0, double b1) {
            return a1 - a0 > 1e-6 ? b0 + (x - a0) / (a1 - a0) * (b1 - b0) : x;
          };
          return V3{one(p.x, mlo.x, mhi.x, hlo.x, hhi.x), one(p.y, mlo.y, mhi.y, hlo.y, hhi.y), one(p.z, mlo.z, mhi.z, hlo.z, hhi.z)};
        };
        for (auto v : mine) {
          const V3 q = onto(P[v]);
          std::array<std::pair<double, const Fv *>, 4> near;
          near.fill({1e30, nullptr});
          for (const Fv *f : his) {
            const V3 d = f->p - q;
            const double dd = dot(d, d);
            if (dd >= near.back().first) continue;
            std::size_t k = near.size() - 1;
            while (k > 0 && near[k - 1].first > dd) near[k] = near[k - 1], --k;
            near[k] = {dd, f};
          }
          if (!near[0].second) continue;
          std::map<int, double> mix;
          for (const auto &[dd, f] : near) {
            if (!f) break;
            const double w = 1.0 / (dd + 4.0);
            double sum = 0;
            for (const auto &[b, r] : f->w) sum += r;
            for (const auto &[b, r] : f->w) mix[b] += w * r / sum;
          }
          // the head's share stays the head's (a corner on the head and the neck keeps its neck share)
          int headShare = 0;
          for (const auto &[b, r] : W[v]) headShare += b == 4 || b == 27 || b == 28 ? r : 0;
          double total = 0;
          for (const auto &[b, x] : mix) total += x;
          std::map<int, double> out;
          for (const auto &[b, x] : mix) out[b] += headShare / 100.0 * x / total;
          for (const auto &[b, r] : W[v])
            if (!(b == 4 || b == 27 || b == 28)) out[b] += r / 100.0;
          W[v] = toWeight(out), ++moved;
        }
      }
      std::size_t jaw = 0, brow = 0, eyes = 0;
      for (auto v : mine)
        for (const auto &[b, r] : W[v]) jaw += b == 27 && r > 0, brow += b == 28 && r > 0, eyes += (b == 32 || b == 33) && r > 0;
      log += fmt("the face's motions: %zu corners of its head on the character's face (jaw %zu, brows %zu, eyes %zu)\n",
                 moved, jaw, brow, eyes);
    }
    // A long coat that swings (DevJunior, 10.12.2026: "la gabardina en las animaciones lo atraviesa, habrá que agregar
    // un sistema de físicas?" / "si puedes reutilizar el sistema del suéter bien"): the game swings Leon's jacket hem
    // with its cloth (pl_cloth.cpp: 11 strands of bones 86..109 from the spine, every Leon skeleton has them). The
    // strands are moved down the coat: each from the waist (the hips' joint + kTop) to the hem, at the coat's own
    // distance from the body in its direction; the coat's corners below the waist take the strands' weights (the two
    // strands round them, the links by height), fading in over kFade; the body is marked 0xC0 (byte 0x29) for the
    // runtime, which then swings them and keeps them off the legs.
    std::map<int, V3> coatBone;
    std::vector<char> coatSwung(nv, 0);  // the coat's corners on the strands (no armour plates made of them)
    if (o.coatCloth && leonSkel && skel.count(86) && skel.count(109) && skel.count(2) && m.vertPart.size() == nv &&
        (stem == "pl00" || stem == "pl08" || stem == "pl09" || stem == "pl10")) {
      const double kTop = 80, kFade = 150;
      std::vector<char> coat(nv, 0);
      for (std::size_t v = 0; v < nv; ++v) {
        std::string n = m.vertPart[v] < m.partName.size() ? lower(m.partName[m.vertPart[v]]) : "";
        // XNALara's "+Clothes|Coat.holster": the part's own name (the holster is not the coat)
        if (auto bar = n.find('|'); bar != std::string::npos)
          if (auto dot = n.find('.', bar); dot != std::string::npos) n = n.substr(dot + 1);
        for (const char *w : {"coat", "jacket", "cape", "trench", "robe", "cloak", "duster", "tail"})
          if (n.find(w) != std::string::npos) coat[v] = 1;
      }
      const double yTop = skel.at(17).at.y + kTop;
      double hem = 1e30;
      std::size_t below = 0;
      for (std::size_t v = 0; v < nv; ++v)
        if (coat[v] && P[v].y < yTop) hem = std::min(hem, P[v].y), ++below;
      const double span = yTop - hem;
      if (below >= 60 && span >= 250) {
        // the strands: first bone, number of links (pl_cloth.cpp leonJacketP / Dp)
        const std::vector<std::pair<int, int>> strands = {{86, 3}, {89, 2}, {91, 2}, {93, 2}, {95, 2}, {97, 2},
                                                          {99, 2}, {101, 2}, {103, 2}, {105, 2}, {107, 3}};
        double cx = 0, cz = 0;
        for (const auto &[b, n] : strands) cx += skel.at(b).at.x, cz += skel.at(b).at.z;
        cx /= double(strands.size()), cz /= double(strands.size());
        auto angleOf = [&](const V3 &p) { return std::atan2(p.x - cx, p.z - cz); };
        std::vector<double> ang;
        for (const auto &[b, n] : strands) ang.push_back(angleOf(skel.at(b).at));
        auto gapTo = [](double a, double b) {
          double d = std::fabs(a - b);
          return d > M_PI ? 2 * M_PI - d : d;
        };
        // the links' heights and places
        std::vector<std::vector<std::pair<int, double>>> links(strands.size());  // per strand: bone, height
        for (std::size_t s2 = 0; s2 < strands.size(); ++s2) {
          const auto [first, n] = strands[s2];
          for (int k = 0; k < n; ++k) {
            const double y = yTop - span * double(k) / double(n);
            std::vector<double> rs;
            for (std::size_t v = 0; v < nv; ++v)
              if (coat[v] && std::fabs(P[v].y - y) < 90 && gapTo(angleOf(P[v]), ang[s2]) < 0.35)
                rs.push_back(std::hypot(P[v].x - cx, P[v].z - cz));
            double r = std::hypot(skel.at(first).at.x - cx, skel.at(first).at.z - cz);
            if (rs.size() >= 3) {
              std::nth_element(rs.begin(), rs.begin() + long(rs.size() / 2), rs.end());
              r = rs[rs.size() / 2] * 0.95;
            }
            coatBone[first + k] = V3{cx + r * std::sin(ang[s2]), y, cz + r * std::cos(ang[s2])};
            links[s2].push_back({first + k, y});
          }
        }
        // the front's opening (the strands 86 and 107 face each other across it): no corner takes both sides
        const std::size_t frontL = 0, frontR = strands.size() - 1;
        std::size_t moved = 0;
        for (std::size_t v = 0; v < nv; ++v) {
          if (!coat[v] || P[v].y >= yTop) continue;
          const double a = angleOf(P[v]);
          // the two strands round it
          std::size_t s0 = 0, s1 = 0;
          double d0 = 1e9, d1 = 1e9;
          for (std::size_t k = 0; k < strands.size(); ++k) {
            const double d = gapTo(a, ang[k]);
            if (d < d0) d1 = d0, s1 = s0, d0 = d, s0 = k;
            else if (d < d1) d1 = d, s1 = k;
          }
          if ((s0 == frontL && s1 == frontR) || (s0 == frontR && s1 == frontL)) d1 = 1e9;
          std::map<int, double> cloth;
          // a corner moves with the link it hangs on; only within kBend of a joint it shares the two links (so at
          // most two bones per strand there and one elsewhere: a corner keeps 3 bones; blended over the whole link
          // the lower link turned the upper half and 4 or 5 bones were cut to 3, DevJunior 10.12.2026: holes)
          auto onStrand = [&](std::size_t k, double share) {
            const auto &L = links[k];
            std::size_t i = 0;
            while (i + 1 < L.size() && P[v].y <= L[i + 1].second) ++i;
            const auto addLink = [&](std::size_t j, double x) { cloth[L[j].first] += share * x; };
            const double bend = L.size() > 1 ? std::min(120.0, 0.25 * (L[0].second - L[1].second)) : 0.0;
            if (i + 1 < L.size() && P[v].y - L[i + 1].second < bend) {
              const double t = 0.5 * (1 - (P[v].y - L[i + 1].second) / bend);  // 0.5 at the joint below
              addLink(i, 1 - t), addLink(i + 1, t);
            } else if (i > 0 && L[i].second - P[v].y < bend) {
              const double t = 0.5 * (1 - (L[i].second - P[v].y) / bend);  // 0.5 at its own joint
              addLink(i, 1 - t), addLink(i - 1, t);
            } else {
              addLink(i, 1);
            }
          };
          if (d1 > 1e8) onStrand(s0, 1.0);
          else onStrand(s0, d1 / (d0 + d1)), onStrand(s1, d0 / (d0 + d1));
          const double c = std::min(1.0, (yTop - P[v].y) / kFade);
          std::map<int, double> mix;
          // its share of the body without the legs (the thighs pulled the coat's top into the trousers): on the hips
          for (const auto &[b, r] : W[v]) mix[b >= 18 && b <= 25 ? 17 : b] += (1 - c) * r / 100.0;
          for (const auto &[b, x] : cloth) mix[b] += c * x;
          W[v] = toWeight(mix), coatSwung[v] = 1, ++moved;
        }
        log += fmt("the coat swings (the game's jacket cloth): %zu corners below the waist on 11 strands, %.0f..%.0f mm\n",
                   moved, hem, yTop);
      } else {
        log += fmt("no long coat to swing (%zu corners of a coat below the waist, %.0f mm long)\n", below,
                   below ? span : 0.0);
      }
    }
    const std::vector<Weight> Wsoft = W;  // before the plates: the inner layer bends smoothly
    std::vector<char> plated(nv, 0);
    // The armour round the hips (DevJunior, 19.11.2026): a separate small piece of the mesh there (its triangles joined
    // by shared vertices, at most kPlate across) is armour, not cloth. First all its vertices took the piece's average
    // weights, so it moved as one ("the crotch plate looks very bad when running": it stretched between the thighs);
    // made rigid, the hip guards stood off the leg when it lifted, a dark gap under them (second report: "it still
    // breaks"). Now half way: each vertex kStiff of the piece's average and the rest its own smooth weights (half the
    // stretch, no gap; checked in the Studio's view with the knee raised, walking and crouching). A piece hanging
    // between both thighs (each leg at least kBothLegs of its weights) stays one rigid plate, mostly on the pelvis
    // (kPelvis).
    {
      const double kPlate = 540.0;  // the hip guards and thigh plates of a suit of armour are this large
      std::vector<std::size_t> root(nv);
      for (std::size_t v = 0; v < nv; ++v) root[v] = v;
      std::function<std::size_t(std::size_t)> find = [&](std::size_t x) {
        while (root[x] != x) x = root[x] = root[root[x]];
        return x;
      };
      for (const auto &t : m.tris) {
        if (t[0] >= nv || t[1] >= nv || t[2] >= nv) continue;
        root[find(t[1])] = find(t[0]), root[find(t[2])] = find(t[0]);
      }
      // (25.12.2026, the Commander of RE9 on HUNK: gaps in the trousers with every bent knee) sewn cloth is one piece: its
      // panels have their own vertices along each seam of the picture and share only the places
      std::map<std::array<long, 3>, std::size_t> atPlace;
      for (std::size_t v = 0; v < nv; ++v) {
        const auto [it, fresh] = atPlace.emplace(
            std::array<long, 3>{std::lround(P[v].x * 10.0), std::lround(P[v].y * 10.0), std::lround(P[v].z * 10.0)}, v);
        if (!fresh) root[find(v)] = find(it->second);
      }
      std::map<std::size_t, std::vector<std::size_t>> parts2;
      for (std::size_t v = 0; v < nv; ++v) parts2[find(v)].push_back(v);
      std::size_t plates = 0, stiffened = 0, plateVerts = 0;
      for (const auto &[r, vs] : parts2) {
        if (vs.size() < 3) continue;
        // a piece of a coat on the strands is cloth (Dante's coat is 838 pieces: half stiff, each moved as a block
        // and the coat's back opened between them, DevJunior 10.12.2026, "aún sigue teniendo huecos")
        if (std::any_of(vs.begin(), vs.end(), [&](std::size_t v) { return coatSwung[v] != 0; })) continue;
        V3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
        for (auto v : vs)
          lo = {std::min(lo.x, P[v].x), std::min(lo.y, P[v].y), std::min(lo.z, P[v].z)},
          hi = {std::max(hi.x, P[v].x), std::max(hi.y, P[v].y), std::max(hi.z, P[v].z)};
        if (len(hi - lo) > kPlate) continue;
        // only round the hips (the crotch plate, the hip guards): plates on the shoulders and limbs opened gaps at
        // the joints (DevJunior, 19.11.2026: "the model now shows breaks")
        const V3 mid = (lo + hi) * 0.5, h = skel.at(17).at;
        if (mid.y < h.y - 320 || mid.y > h.y + 120 || std::fabs(mid.x - h.x) > 230) continue;
        double legL = 0, legR = 0, all = 0;
        for (auto v : vs)
          for (const auto &[bone, rate] : W[v]) {
            all += rate;
            if (chainOf(bone) == 3) legL += rate;
            if (chainOf(bone) == 4) legR += rate;
          }
        if (all <= 0) continue;
        const double kBothLegs = 0.15, kPelvis = 0.65, kStiff = 0.5;
        const bool crotch = legL / all >= kBothLegs && legR / all >= kBothLegs;
        const double stiff = crotch ? 1.0 : kStiff;
        std::map<int, double> avg;
        for (auto v : vs)
          for (const auto &[bone, rate] : W[v]) avg[bone] += (crotch ? 1.0 - kPelvis : 1.0) * rate / all;
        if (crotch) avg[17] += kPelvis;
        for (auto v : vs) {
          std::map<int, double> acc;
          for (const auto &[bone, a] : avg) acc[bone] += stiff * a;
          for (const auto &[bone, rate] : W[v]) acc[bone] += (1.0 - stiff) * rate / 100.0;
          std::vector<std::pair<int, double>> list(acc.begin(), acc.end());
          std::stable_sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
          if (list.size() > 3) list.resize(3);
          double sum = 0;
          for (const auto &x : list) sum += x.second;
          Weight e;
          int given = 0;
          for (std::size_t k = 0; k < list.size(); ++k) {
            const int rr = k + 1 == list.size() ? 100 - given : int(std::lround(list[k].second * 100.0 / sum));
            if (rr <= 0) continue;
            e.push_back({list[k].first, rr});
            given += rr;
          }
          W[v] = e;
          plated[v] = crotch;
        }
        ++(crotch ? plates : stiffened), plateVerts += vs.size();
      }
      log += fmt("%zu pieces of the mesh; at the hips %zu crotch plates move rigidly, %zu pieces half stiff (%zu vertices)\n",
                 parts2.size(), plates, stiffened, plateVerts);
    }

    // Leon's build (DevJunior, 20.11.2026, the Remake's Master Chief: "make it Leon's size and proportions, it looks too
    // fat and big"): around each of Leon's bones the skin is made no thicker than his own body there (his body, head and
    // hands of the disc, with his jacket in pl00): for each bone the distance of its outer vertices from the bone (the
    // segment to its child; for an end bone the middle of his vertices on it) is measured on both; the skin's distances are
    // scaled down by one factor for all (0.7 at most), each vertex by its weights, so the joints stay smooth. Only
    // thinner, never thicker.
    // (24.12.2026, the "Hound Wolf Canine" mod: "se ve muy delgado no?": limbs stretched to Leon's bones by up to a fifth keep
    // their girth) below 0 the other way: that much thicker round the legs, half of it round the arms and the trunk
    if (o.fitBody != 0) {
      std::map<int, int> childOf;
      for (const auto &[id, b] : skel) {
        if (b.parent < 0 || !transferBone(id) || !transferBone(b.parent)) continue;
        const V3 d = b.at - skel.at(b.parent).at;
        auto it = childOf.find(b.parent);
        // several children (the spine: neck and clavicles; the hips: spine and thighs): the most upright one
        if (it == childOf.end() || std::fabs(unit(d).y) > std::fabs(unit(skel.at(it->second).at - skel.at(b.parent).at).y))
          childOf[b.parent] = id;
      }
      // an end bone (the head, a hand): round the middle of the skin's own vertices on it (round Leon's pulled the
      // helmet forward and down onto the chest: "it looks like a dinosaur", DevJunior, 20.11.2026)
      std::map<int, V3> hisMiddle, refMiddle;  // the skin's, the reference skin's
      auto radialAt = [&](int bone, const V3 &p, V3 &foot, const std::map<int, V3> &middle) {
        const V3 j = skel.at(bone).at;
        auto c = childOf.find(bone);
        if (c == childOf.end()) {
          auto m = middle.find(bone);
          foot = m != middle.end() ? m->second : j;
          return p - foot;
        }
        const V3 seg = skel.at(c->second).at - j;
        const double t = std::max(0.0, std::min(1.0, dot(p - j, seg) / std::max(1e-9, dot(seg, seg))));
        foot = j + seg * t;
        return p - foot;
      };
      auto radial = [&](int bone, const V3 &p, V3 &foot) { return radialAt(bone, p, foot, hisMiddle); };
      // measured only along the middle of a bone (a knee or a hip of the other bone's vertices would count as girth)
      auto inMiddle = [&](int bone, const V3 &p) {
        auto c = childOf.find(bone);
        if (c == childOf.end()) return true;
        const V3 j = skel.at(bone).at, seg = skel.at(c->second).at - j;
        const double t = dot(p - j, seg) / std::max(1e-9, dot(seg, seg));
        return t >= 0.15 && t <= 0.85;
      };
      auto heaviest = [](const std::vector<std::pair<int, double>> &w) {
        int b = -1;
        double best = -1;
        for (const auto &[bone, r] : w)
          if (r > best) best = r, b = bone;
        return b;
      };
      // his body without the jacket (pl00's entry 6) and without the outfits' extras: an armour is measured against
      // his build, not his coat
      std::vector<SrcVert> leon;
      const bool byRef = !o.fitRef.empty();
      if (byRef) {
        // another skin's proportions (DevJunior, 20.11.2026: "the Remake's with the same proportions as the GTA one"):
        // its converted archive's body (entry 0, on Leon's skeleton as this one), each bone measured on it
        const Archive ref(o.fitRef, true);
        if (ref.count() == 0 || ref.kind(0) != "BIN") fail("the reference skin is not a converted player archive");
        collectSkin(ref.entry(0), skel, leon);
        std::map<int, std::pair<V3, int>> acc;
        for (const auto &sv : leon) {
          const int b = heaviest(sv.w);
          if (b >= 0) acc[b].first = acc[b].first + sv.p, ++acc[b].second;
        }
        for (const auto &[b, a] : acc)
          if (!childOf.count(b) && a.second > 0) refMiddle[b] = a.first * (1.0 / a.second);
      } else {
        for (std::size_t e : ownSkin(stem, false))
          if (e < gc.count() && gc.kind(e) == "BIN" && !gc.entry(e).empty()) collectSkin(gc.entry(e), skel, leon);
      }
      std::map<int, std::vector<double>> his, its;  // bone -> the distances of its vertices
      {
        std::map<int, std::pair<V3, int>> acc;
        for (std::size_t v = 0; v < nv; ++v) {
          int b = -1, best = -1;
          for (const auto &[bone, r] : W[v])
            if (r > best) best = r, b = bone;
          if (b >= 0) acc[b].first = acc[b].first + P[v], ++acc[b].second;
        }
        for (const auto &[b, a] : acc)
          if (!childOf.count(b) && a.second > 0) hisMiddle[b] = a.first * (1.0 / a.second);
      }
      for (const auto &sv : leon) {
        const int b = heaviest(sv.w);
        if (b < 0 || !skel.count(b)) continue;
        V3 f;
        if (inMiddle(b, sv.p)) his[b].push_back(len(radialAt(b, sv.p, f, refMiddle)));
      }
      for (std::size_t v = 0; v < nv; ++v) {
        int b = -1, best = -1;
        for (const auto &[bone, r] : W[v])
          if (r > best) best = r, b = bone;
        if (b < 0 || !skel.count(b)) continue;
        V3 f;
        if (inMiddle(b, P[v])) its[b].push_back(len(radial(b, P[v], f)));
      }
      // the outer surface: the distance 85 % of the vertices stay within (armour plates and pouches count, the inside
      // of a sleeve less)
      auto outer = [](std::vector<double> d) {
        std::sort(d.begin(), d.end());
        return d[std::min(d.size() - 1, d.size() * 85 / 100)];
      };
      // one factor for the whole skin (DevJunior, 20.11.2026, with a factor per bone: "the torso and the body look
      // very out of proportion": a small head and thin limbs on the broad chest): the middle of the bones' own (each
      // by its vertices), so the skin keeps its proportions, only slimmer
      std::vector<std::pair<double, std::size_t>> wants;
      std::size_t all = 0;
      for (const auto &[b, sc] : its) {
        auto h = his.find(b);
        // measured on the bones with a segment (an end bone's middle is the skin's own, not his)
        if (h == his.end() || h->second.size() < 8 || sc.size() < 8 || !childOf.count(b)) continue;
        wants.push_back({outer(h->second) / std::max(1e-6, outer(sc)), sc.size()});
        all += sc.size();
      }
      std::sort(wants.begin(), wants.end());
      double want = 1.0;
      std::size_t seen = 0;
      for (const auto &[wq, n] : wants)
        if ((seen += n) * 2 >= all) {
          want = wq;
          break;
        }
      want = std::max(0.7, std::min(1.0, want));
      const double kAll = 1.0 - o.fitBody * (1.0 - want);
      std::map<int, double> k;
      std::string ks = fmt("%.2f", kAll);
      if (byRef) {
        // like the reference by body part (the trunk, the head, the arms, the legs: a bone alone depends on how each
        // skin's weights share the vertices), each part the middle of its bones' ratios by their vertices
        ks.clear();
        auto part = [](int b) { return b == 4 ? 5 : chainOf(b) == 0 ? 0 : chainOf(b) <= 2 ? 1 : 3; };
        static const char *kPart[] = {"trunk", "arms", "", "legs", "", "head"};
        std::map<int, std::vector<std::pair<double, std::size_t>>> byPart;
        for (const auto &[b, sc] : its) {
          auto h = his.find(b);
          if (h == his.end() || h->second.size() < 8 || sc.size() < 8) continue;
          byPart[part(b)].push_back({outer(h->second) / std::max(1e-6, outer(sc)), sc.size()});
        }
        std::map<int, double> partK;
        for (auto &[pt, list] : byPart) {
          std::sort(list.begin(), list.end());
          std::size_t total = 0, seen2 = 0;
          for (const auto &x : list) total += x.second;
          double w = 1.0;
          for (const auto &x : list)
            if ((seen2 += x.second) * 2 >= total) {
              w = x.first;
              break;
            }
          w = std::max(0.6, std::min(1.25, w));
          partK[pt] = 1.0 - o.fitBody * (1.0 - w);
          ks += fmt("%s%s %.2f", ks.empty() ? "" : ", ", kPart[pt], partK[pt]);
        }
        for (const auto &[b, sc] : its)
          if (partK.count(part(b))) k[b] = partK.at(part(b));
      } else {
        // the head half as much (a helmet is part of the look; the hands and feet as the rest)
        for (const auto &[b, sc] : its) k[b] = b == 4 ? (1.0 + kAll) * 0.5 : kAll;
        if (o.fitBody < 0) {
          const double wide = std::min(0.5, -o.fitBody);
          for (auto &[b, f] : k)  // the head as it is; the ends (feet, hands) a third
            f = b == 4 ? 1.0 : 1.0 + wide * (chainOf(b) > 2 ? 1.0 : 0.5) * (childOf.count(b) ? 1.0 : 0.33);
          ks = fmt("legs %.2f, arms and trunk %.2f", 1 + wide, 1 + wide / 2);
        }
      }
      double lo = 1e30, hi = -1e30, lo2 = 1e30, hi2 = -1e30;
      for (std::size_t v = 0; v < nv; ++v) {
        V3 moved{0, 0, 0};
        double total = 0;
        for (const auto &[bone, r] : W[v]) {
          if (!skel.count(bone)) continue;
          V3 foot;
          const V3 d = radial(bone, P[v], foot);
          const double kb = k.count(bone) ? k.at(bone) : 1.0;
          moved = moved + (foot + d * kb) * double(r);
          total += r;
        }
        lo = std::min(lo, P[v].y), hi = std::max(hi, P[v].y);
        if (total > 0) P[v] = moved * (1.0 / total);
        lo2 = std::min(lo2, P[v].y), hi2 = std::max(hi2, P[v].y);
      }
      log += fmt("Leon's build: round his bones (factor %s); %.0f..%.0f mm high, now %.0f..%.0f\n",
                 ks.empty() ? "none" : ks.c_str(), lo, hi, lo2, hi2);
    }

    // Skin through the clothes in Leon's pose (DevJunior, 10.12.2026: "falta el hueco del pecho"): turned from its
    // T-pose into Leon's (arms down), the skin of the chest beside the armpit came out in front of the coat. Every corner
    // of a skin part (named or textured as a body) whose inside, within kPoke, meets a cloth part (its ray along the
    // normal turned inward hits a triangle of another part, which then lies outside... behind the skin's front) is put
    // kBehind under that triangle and takes its weights, so it stays under the coat.
    if (o.hidden && m.vertPart.size() == nv && m.partName.size() > 1) {
      const double kPoke = 60.0, kBehind = 6.0;
      std::vector<char> skinPart(m.partName.size(), 0);
      for (std::size_t k = 0; k < m.partName.size(); ++k) {
        std::string n = lower(m.partName[k]);
        if (auto bar = n.find('|'); bar != std::string::npos)
          if (auto dot = n.find('.', bar); dot != std::string::npos) n = n.substr(dot + 1);
        for (const char *w : {"body", "skin", "torso", "chest", "naked", "nude", "arm", "leg", "base"})
          if (n.find(w) != std::string::npos) skinPart[k] = 1;
      }
      std::map<std::array<long, 3>, std::vector<std::size_t>> grid;
      auto cellOf = [&](const V3 &p) {
        return std::array<long, 3>{long(std::floor(p.x / kPoke)), long(std::floor(p.y / kPoke)), long(std::floor(p.z / kPoke))};
      };
      for (std::size_t i = 0; i < m.tris.size(); ++i) {
        const auto &t = m.tris[i];
        if (t[0] >= nv || t[1] >= nv || t[2] >= nv || skinPart[m.vertPart[t[0]]]) continue;
        std::set<std::array<long, 3>> cells;
        for (int c = 0; c < 3; ++c) cells.insert(cellOf(P[t[std::size_t(c)]]));
        for (const auto &c : cells) grid[c].push_back(i);
      }
      std::vector<char> isSkin(nv, 0);
      for (const auto &t : m.tris)
        for (int c = 0; c < 3; ++c)
          if (t[std::size_t(c)] < nv && skinPart[m.vertPart[t[std::size_t(c)]]]) isSkin[t[std::size_t(c)]] = 1;
      std::size_t pushed = 0;
      for (std::size_t v = 0; v < nv; ++v) {
        if (!isSkin[v] || len(N[v]) < 1e-9) continue;
        const V3 d = unit(N[v]) * -1.0;
        double best = kPoke;
        std::size_t hit = m.tris.size();
        double hu = 0, hw = 0;
        const auto c0 = cellOf(P[v]);
        for (long dx = -1; dx <= 1; ++dx)
          for (long dy = -1; dy <= 1; ++dy)
            for (long dz = -1; dz <= 1; ++dz) {
              auto it = grid.find({c0[0] + dx, c0[1] + dy, c0[2] + dz});
              if (it == grid.end()) continue;
              for (std::size_t i : it->second) {
                const auto &t = m.tris[i];
                const V3 a = P[t[0]], e1 = P[t[1]] - a, e2 = P[t[2]] - a, pv = cross(d, e2);
                const double det = dot(e1, pv);
                if (std::fabs(det) < 1e-9) continue;
                const V3 tv = P[v] - a;
                const double u = dot(tv, pv) / det;
                if (u < 0 || u > 1) continue;
                const V3 qv = cross(tv, e1);
                const double w = dot(d, qv) / det;
                if (w < 0 || u + w > 1) continue;
                const double dist = dot(e2, qv) / det;
                if (dist > 0.5 && dist < best) best = dist, hit = i, hu = u, hw = w;
              }
            }
        if (hit >= m.tris.size()) continue;
        // the cloth behind it faces the same way (it is the coat's front seen from inside: the skin stands out)
        const auto &t = m.tris[hit];
        const V3 cn = N[t[0]] + N[t[1]] + N[t[2]];
        if (dot(cn, N[v]) <= 0) continue;
        P[v] = P[v] + d * (best + kBehind);
        std::map<int, double> mix;
        const double bary[3] = {1 - hu - hw, hu, hw};
        for (int c = 0; c < 3; ++c)
          for (const auto &[b, r] : W[t[std::size_t(c)]]) mix[b] += bary[c] * r;
        W[v] = toWeight(mix);
        ++pushed;
      }
      if (pushed) log += fmt("skin through the clothes in Leon's pose: %zu corners put under the cloth\n", pushed);
    }
    // The shoulders higher (DevJunior, 10.12.2026: "los hombros un poco más arriba"): the clavicles and upper arms by
    // their weights (the elbows, forearms and hands stay at Leon's joints)
    if (o.shoulderLift != 0) {
      std::size_t lifted = 0;
      for (std::size_t v = 0; v < nv; ++v) {
        double s = 0;
        for (const auto &[b, r] : W[v])
          if (b == 5 || b == 11 || b == 7 || b == 13) s += r / 100.0;
        if (s <= 0) continue;
        P[v].y += o.shoulderLift * s, ++lifted;
      }
      log += fmt("the shoulders %+.0f mm (%zu vertices)\n", o.shoulderLift, lifted);
    }
    // Leon's hands instead of the model's (DevJunior, 10.12.2026: "las manos si se van a reemplazar quitar las manos y
    // poner unas por defecto"): the model's triangles on its hands (a corner mostly on a hand or finger bone) left out;
    // the hand models stay (below, not folded)
    std::vector<char> handVert(nv, 0);
    const bool leonHands = o.leonHands && (stem == "pl00" || stem == "pl08" || stem == "pl09" || stem == "pl10");
    if (leonHands) {
      for (std::size_t v = 0; v < nv; ++v) {
        int hand = 0;
        for (const auto &[b, r] : W[v])
          if (b == 10 || b == 16 || (b >= 34 && b <= 63)) hand += r;  // the hands and their fingers (34..63)
        handVert[v] = hand >= 50;
      }
      // only on pieces that are hands (24.12.2026, the "Hound Wolf Canine" mod: its sleeves ended in rags, the cuffs lie
      // round the wrists): a piece (triangles joined at a place) with under a third of its corners there keeps them all
      std::map<std::tuple<float, float, float>, unsigned> placeOf;
      std::vector<unsigned> place(nv), root;
      for (std::size_t v = 0; v < nv; ++v)
        place[v] = placeOf.emplace(std::make_tuple(float(P[v].x), float(P[v].y), float(P[v].z)), unsigned(placeOf.size())).first->second;
      for (unsigned k = 0; k < placeOf.size(); ++k) root.push_back(k);
      const auto top = [&](unsigned k) {
        while (root[k] != k) k = root[k] = root[root[k]];
        return k;
      };
      for (const auto &t : m.tris)
        if (t[0] < nv && t[1] < nv && t[2] < nv) root[top(place[t[0]])] = top(place[t[1]]), root[top(place[t[1]])] = top(place[t[2]]);
      std::vector<std::array<std::size_t, 2>> of(root.size());
      for (std::size_t v = 0; v < nv; ++v) of[top(place[v])][0] += handVert[v] ? 1 : 0, ++of[top(place[v])][1];
      for (std::size_t v = 0; v < nv; ++v)
        if (of[top(place[v])][0] * 3 < of[top(place[v])][1]) handVert[v] = 0;
    }
    // the triangles by material, facing as the disc's do (corners counter-clockwise round their normal)
    long facing = 0;
    for (const auto &t : m.tris) {
      if (t[0] >= nv || t[1] >= nv || t[2] >= nv) continue;
      const V3 c = cross(P[t[1]] - P[t[0]], P[t[2]] - P[t[0]]);
      facing += dot(c, N[t[0]] + N[t[1]] + N[t[2]]) >= 0 ? 1 : -1;
    }
    std::map<unsigned, std::vector<std::array<unsigned, 3>>> byMat;
    std::size_t handTris = 0;
    for (const auto &t : m.tris) {
      if (t[0] >= nv || t[1] >= nv || t[2] >= nv || t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) continue;
      if (leonHands && (handVert[t[0]] || handVert[t[1]] || handVert[t[2]])) {
        ++handTris;
        continue;
      }
      const unsigned mat = t[3] < m.matTex.size() ? t[3] : 0;
      if (picked && !(mat < m.matKeep.size() && m.matKeep[mat])) continue;
      byMat[mat].push_back(facing >= 0 ? std::array<unsigned, 3>{t[0], t[1], t[2]} : std::array<unsigned, 3>{t[0], t[2], t[1]});
    }
    if (leonHands) log += fmt("the model's hands left out (%zu triangles): Leon's hands on\n", handTris);
    // An inner layer (DevJunior, 19.11.2026: "where it breaks, fill those gaps with the same tone"): the skin round the
    // bending joints once more, kInset under its surface (deeper under the rigid plates) towards the bones, with the same
    // texture and the smooth weights: where plates or pieces part at a bending joint, the inside shows the same colours,
    // not the world. Only the surfaces that face away from the bones: a copy of the inside of the mouth, the eyelids or
    // a coat's lining (facing in) was pushed out through the face and the coat (DevJunior, 25.11.2026, Leon Requiem:
    // the lips hanging, dark patches on the coat).
    if (o.innerLayer) {
      const double kInset = 10.0, kInsetPlate = 22.0;
      std::map<int, int> childOf;
      for (const auto &[id, b] : skel) {
        if (b.parent < 0 || !transferBone(id) || !transferBone(b.parent) || !skel.count(b.parent)) continue;
        const V3 d = b.at - skel.at(b.parent).at;
        auto it = childOf.find(b.parent);
        if (it == childOf.end() || std::fabs(unit(d).y) > std::fabs(unit(skel.at(it->second).at - skel.at(b.parent).at).y))
          childOf[b.parent] = id;
      }
      P.resize(nv * 2), N.resize(nv * 2), W.resize(nv * 2), m.uv.resize(nv * 2);
      std::vector<char> outward(nv, 0), bend(nv, 0);
      for (std::size_t v = 0; v < nv; ++v) {
        V3 core{0, 0, 0};
        double sum = 0, top = 0;
        for (const auto &[bone, r] : Wsoft[v]) {
          if (!skel.count(bone) || r <= 0) continue;
          const V3 j = skel.at(bone).at;
          V3 foot = j;
          auto c = childOf.find(bone);
          if (c != childOf.end()) {
            const V3 seg = skel.at(c->second).at - j;
            const double t = std::max(0.0, std::min(1.0, dot(P[v] - j, seg) / std::max(1e-9, dot(seg, seg))));
            foot = j + seg * t;
          }
          core = core + foot * double(r), sum += r, top = std::max(top, double(r));
        }
        const V3 d = sum > 0 ? P[v] - core * (1.0 / sum) : V3{0, 0, 0};
        const double len = std::sqrt(dot(d, d));
        outward[v] = len > 1.0 && dot(N[v], d) > 0.25 * len;
        bend[v] = plated[v] || (sum > 0 && top < 0.9 * sum);
        const double in = std::min(plated[v] ? kInsetPlate : kInset, 0.5 * len);
        P[nv + v] = len > 1.0 ? P[v] - d * (in / len) : P[v] - N[v] * in;
        N[nv + v] = N[v], W[nv + v] = Wsoft[v], m.uv[nv + v] = m.uv[v];
      }
      std::size_t inner = 0, outer = 0;
      const std::size_t cap = 21845 * (1 + extra.size());  // what the models hold
      for (const auto &[mat, list] : byMat) outer += list.size();
      for (auto &[mat, list] : byMat) {
        const std::size_t n = list.size();
        for (std::size_t k = 0; k < n; ++k) {
          const auto t = list[k];
          if (!outward[t[0]] || !outward[t[1]] || !outward[t[2]] || !(bend[t[0]] || bend[t[1]] || bend[t[2]])) continue;
          if (outer + inner >= cap) break;
          list.push_back({unsigned(t[0] + nv), unsigned(t[1] + nv), unsigned(t[2] + nv)});
          ++inner;
        }
      }
      log += fmt("an inner layer of %zu triangles under the surface fills the gaps at the bending joints\n", inner);
    }
    // Open parts from behind (DevJunior, 10.12.2026, Dante: through the coat's lapels and collar his chest showed, the
    // game draws only the front of a triangle; XNALara draws both): a part with free edges (more than kOpen of its
    // edges on one triangle only: a coat, a sleeve, hair strands) gets its triangles once more, turned round, on copies
    // of its corners with the normals turned (lit from the inside as from the outside)
    if (o.twoSided && m.vertPart.size() == nv && !m.partName.empty()) {
      const double kOpen = 0.03;
      // corners joined by their place (a closed body is cut along its texture seams into separate corners)
      std::map<std::array<long, 3>, unsigned> spot;
      std::vector<unsigned> same(nv);
      for (std::size_t v = 0; v < nv; ++v) {
        const std::array<long, 3> q{std::lround(m.pos[v].x * 1e4), std::lround(m.pos[v].y * 1e4), std::lround(m.pos[v].z * 1e4)};
        same[v] = spot.emplace(q, unsigned(v)).first->second;
      }
      std::vector<std::map<std::pair<unsigned, unsigned>, int>> edges(m.partName.size());
      for (const auto &[mat, list] : byMat)
        for (const auto &t : list) {
          if (t[0] >= nv || t[1] >= nv || t[2] >= nv) continue;
          auto &e = edges[m.vertPart[t[0]]];
          for (int c = 0; c < 3; ++c) {
            const unsigned a = same[t[std::size_t(c)]], b = same[t[std::size_t((c + 1) % 3)]];
            ++e[{std::min(a, b), std::max(a, b)}];
          }
        }
      std::vector<char> open(m.partName.size(), 0);
      std::string names;
      for (std::size_t k = 0; k < edges.size(); ++k) {
        std::size_t free = 0;
        for (const auto &[ab, n] : edges[k]) free += n == 1;
        open[k] = !edges[k].empty() && double(free) > kOpen * double(edges[k].size());
        if (open[k]) {
          std::string n = m.partName[k];
          if (auto u = n.find('_'); u != std::string::npos) n = n.substr(u + 1);
          names += (names.empty() ? "" : ", ") + n.substr(0, n.find('_'));
        }
      }
      std::map<unsigned, unsigned> twin;
      std::size_t added = 0;
      for (auto &[mat, list] : byMat) {
        const std::size_t before = list.size();
        for (std::size_t i = 0; i < before; ++i) {
          const auto t = list[i];
          if (t[0] >= nv || t[1] >= nv || t[2] >= nv || !open[m.vertPart[t[0]]]) continue;
          std::array<unsigned, 3> back{};
          for (int c = 0; c < 3; ++c) {
            const unsigned v = t[std::size_t(c)];
            auto it = twin.find(v);
            if (it == twin.end()) {
              const unsigned at = unsigned(P.size());
              P.push_back(P[v] - N[v] * 0.3), N.push_back(N[v] * -1.0), W.push_back(W[v]), m.uv.push_back(m.uv[v]);
              it = twin.emplace(v, at).first;
            }
            back[std::size_t(c)] = it->second;
          }
          list.push_back({back[0], back[2], back[1]});
          ++added;
        }
      }
      if (added) log += fmt("drawn from behind too: %zu triangles of the open parts (%s)\n", added, names.c_str());
    }
    std::size_t corners = 0;
    for (const auto &[mat, list] : byMat) corners += list.size() * 3;
    // more than one model holds: the materials shared out over the body and the lent models in turn (a material that
    // does not fit cut where the model is full)
    std::vector<std::map<unsigned, std::vector<std::array<unsigned, 3>>>> lent(extra.size());
    if (corners > 0xFFFF && !extra.empty()) {
      const std::size_t kOne = 21845;
      std::vector<std::map<unsigned, std::vector<std::array<unsigned, 3>>>> all(1 + extra.size());
      std::vector<std::size_t> in(all.size(), 0);
      std::size_t at = 0;
      for (auto &[mat, list] : byMat) {
        std::size_t from = 0;
        while (from < list.size()) {
          if (in[at] >= kOne && at + 1 < all.size()) ++at;
          const std::size_t fit = at + 1 < all.size() ? std::min(list.size() - from, kOne - in[at]) : list.size() - from;
          auto &dst = all[at][mat];
          dst.insert(dst.end(), list.begin() + long(from), list.begin() + long(from + fit));
          from += fit, in[at] += fit;
        }
      }
      byMat.swap(all[0]);
      std::string where = fmt("%zu in the body", in[0]);
      for (std::size_t k = 0; k < extra.size(); ++k) {
        lent[k].swap(all[k + 1]);
        if (in[k + 1]) where += fmt(", %zu in entry %zu", in[k + 1], extra[k]);
        if (in[k + 1] > kOne) fail(fmt("%zu triangles: at most 21845 fit entry %zu", in[k + 1], extra[k]));
      }
      log += "the skin in more than one model (triangles): " + where + "\n";
      corners = in[0] * 3;
    }
    if (corners > 0xFFFF) fail(fmt("%zu triangles: at most 21845 fit one model", corners / 3));

    // textures behind Leon's own in the body's TPL; a material without one gets its colour
    const Bytes tpl = gc.entry(1);
    const std::uint32_t n0 = be32(tpl, 4);
    std::vector<std::tuple<unsigned, unsigned, unsigned, Bytes>> add;
    std::map<std::string, unsigned> slotOf;
    std::map<unsigned, unsigned> matSlot;
    std::set<unsigned> mats;
    for (const auto &[mat, list] : byMat) mats.insert(mat);
    for (const auto &l : lent)
      for (const auto &[mat, list] : l) mats.insert(mat);
    for (const unsigned mat : mats) {
      const std::string name = m.matTex[mat];
      const auto c = m.matColour[mat];
      const std::string key = images.count(name) ? name : fmt("#%02x%02x%02x", c[0], c[1], c[2]);
      auto it = slotOf.find(key);
      if (it == slotOf.end()) {
        Rgba img;
        if (images.count(name)) {
          img = images.at(name);
        } else {
          img.w = img.h = 8;
          img.px.assign(8 * 8 * 4, 255);
          for (std::size_t q = 0; q < img.px.size(); q += 4) img.px[q] = c[0], img.px[q + 1] = c[1], img.px[q + 2] = c[2];
          if (!name.empty()) notes.push_back("  " + name + ": not in the .txd, the material's colour");
        }
        const double sc = std::min(1.0, double(o.tex) / double(std::max(img.w, img.h)));
        const int tw = std::max(8, 1 << int(pyround(std::log2(std::max(1.0, img.w * sc)))));
        const int th = std::max(8, 1 << int(pyround(std::log2(std::max(1.0, img.h * sc)))));
        const Rgba scaled = resize(img, tw, th);
        add.push_back({unsigned(tw), unsigned(th), 0xEu, encCmpr(scaled)});
        it = slotOf.emplace(key, unsigned(n0 + add.size() - 1)).first;
        log += fmt("  texture %u: %s %dx%d -> %dx%d\n", it->second, key.c_str(), img.w, img.h, tw, th);
      }
      matSlot[mat] = it->second;
    }
    for (const auto &nt : notes) log += nt + "\n";
    if (n0 + add.size() > 0xF7) fail("too many textures for one model");

    // the model in the PC release's layout, then the disc's (convertModel, Leon's skeleton kept)
    // the coat's strands where the coat hangs (the skeleton the model is built on; the body marked below for the
    // runtime, patch 0980)
    auto placeCoat = [&](Bytes &blob) {
      if (coatBone.empty() || blob.size() < 0x60) return;
      const unsigned n = blob[0x19];
      std::map<int, V3> world;
      for (const auto &[id, b] : skel) world[id] = b.at;
      for (const auto &[id, p] : coatBone) world[id] = p;
      for (unsigned i = 0; i < n; ++i) {
        const std::size_t r = 0x60 + std::size_t(i) * 16;
        if (r + 16 > blob.size()) break;
        const int id = blob[r], parent = blob[r + 1];
        if (!coatBone.count(id) || !world.count(parent)) continue;
        const V3 local = world.at(id) - world.at(parent);
        for (int c = 0; c < 3; ++c) {
          const float f = float(c == 0 ? local.x : c == 1 ? local.y : local.z);
          std::uint32_t u;
          std::memcpy(&u, &f, 4);
          set32(blob, r + 4 + std::size_t(c) * 4, u);
        }
      }
    };
    Bytes bodyCoat = o.remakeRig ? rigModel(body, discSkel, skel, false) : body;
    placeCoat(bodyCoat);
    const Converted conv = buildModel(bodyCoat, byMat, P, N, m.uv, W, matSlot, n0 + add.size(), std::size_t(o.palette));
    log += "entry   0 BIN: " + conv.stats + "\n";
    Converted convCoat = conv;
    if (!coatBone.empty() && convCoat.blob.size() > 0x29) convCoat.blob[0x29] = 0xC0;
    std::map<std::size_t, Converted> lentModel;
    for (std::size_t k = 0; k < extra.size(); ++k) {
      if (lent[k].empty()) continue;
      lentModel[extra[k]] = buildModel(bodyCoat, lent[k], P, N, m.uv, W, matSlot, n0 + add.size(), std::size_t(o.palette));
      log += fmt("entry %3zu BIN: ", extra[k]) + lentModel[extra[k]].stats + "\n";
    }

    // a skin without a head of its own (a mod that leaves the head to the game) keeps the character's
    bool keepHead = o.keepHead;
    if (!keepHead && ownHead < 30) {
      keepHead = true;
      log += fmt("no head of its own (%zu vertices on the head): the character's head kept\n", ownHead);
    }
    // the archive: the new body and TPL, the character's own head, face, hair, outfit, wound and hands folded away
    // (entry = PL_ARC - 4 of each setModel: studio_model.cpp Characters; DevJunior, 20.11.2026: skins for Ashley and
    // Ada too)
    std::set<std::size_t> fold, hair;  // hair: the head's hair, kept with the head (in pl01/pl11 with her skirt)
    if (stem == "pl01" || stem == "pl05") {  // Ashley: hair 4 (pl01 with the skirt), outfit 6, hands, head 2, face 3
      fold = {6, 13, 14, 16, 17}, hair = {4};
      if (!keepHead) fold.insert({2, 3});
    } else if (stem == "pl11") {  // Ashley at Leon's side: hair and skirt 5, outfit 6, hands 8..12
      fold = {6, 8, 9, 10, 11, 12}, hair = {5};
      if (!keepHead) fold.insert({2, 3});
    } else if (stem == "pl0b" || stem == "pl0c") {  // Ada: hair 5, hands 13..17, head 2, face 4
      fold = {13, 14, 15, 16, 17}, hair = {5};
      if (!keepHead) fold.insert({2, 4});
    } else {  // Leon
      fold = {6, 10};
      if (!keepHead) fold.insert({2, 4, 5});
      if (stem != "pl00") fold.insert(12);
      if (!leonHands)
        for (std::size_t i = 14; i <= 21; ++i) fold.insert(i);
    }
    // Leon's hands of another outfit: its hands' TPL (13) and models (14..21), the skeleton the same
    std::map<std::size_t, Bytes> handsIn;
    if (leonHands && !o.handsFrom.empty()) {
      const Archive other(o.handsFrom, true);
      bool fits = other.count() > 21 && other.kind(13) == "TPL";
      for (std::size_t i = 14; fits && i <= 21; ++i) fits = other.kind(i) == "BIN" && !other.entry(i).empty();
      if (fits)
        for (std::size_t i = 13; i <= 21; ++i) handsIn[i] = other.entry(i);
      log += fits ? "Leon's hands of the outfit picked (its entries 13..21)\n"
                  : "the outfit picked for the hands has none where Leon's are: the outfit's own kept\n";
    }
    if (!keepHead) fold.insert(hair.begin(), hair.end()), hair.clear();
    // below the neck (her spine's top less 22 cm) a hair model's other part (the skirt) goes
    const double cut = skel.count(3) ? skel.at(3).at.y - 220.0 : 1e9;
    std::vector<Bytes> entries;
    std::string folded;
    for (std::size_t i = 0; i < gc.count(); ++i) {
      if (i == 0) entries.push_back(convCoat.blob);
      else if (i == 1) entries.push_back(appendTpl(tpl, add));
      else if (lentModel.count(i)) entries.push_back(lentModel.at(i).blob);
      else if (handsIn.count(i)) entries.push_back(o.remakeRig ? rigModel(handsIn.at(i), discSkel, skel, true) : handsIn.at(i));
      else if (fold.count(i) && gc.kind(i) == "BIN" && !gc.entry(i).empty()) {
        entries.push_back(foldModel(o.remakeRig ? rigModel(gc.entry(i), discSkel, skel, false) : gc.entry(i), skel));
        folded += (folded.empty() ? "" : ", ") + std::to_string(i);
      } else if (hair.count(i) && gc.kind(i) == "BIN" && !gc.entry(i).empty()) {
        entries.push_back(foldBelow(o.remakeRig ? rigModel(gc.entry(i), discSkel, skel, true) : gc.entry(i), skel, cut));
        folded += (folded.empty() ? "" : ", ") + std::to_string(i) + fmt(" (below %.0f mm)", cut);
      } else if (o.remakeRig && gc.kind(i) == "BIN" && !gc.entry(i).empty()) {
        entries.push_back(rigModel(gc.entry(i), discSkel, skel, true));  // a disc model beside the skin, on the rig
      } else {
        entries.push_back(gc.entry(i));
      }
    }
    // every other model of the character carries the skeleton too (the game takes it from whichever it sets first):
    // the coat's strands the same in all of them
    if (!coatBone.empty())
      for (std::size_t i = 1; i < entries.size() && i < gc.count(); ++i)
        if (gc.kind(i) == "BIN" && entries[i].size() >= 0x60 && entries[i][0x19] == bodyCoat[0x19]) placeCoat(entries[i]);
    log += "the character's own models folded away: " + folded + (keepHead ? " (the head kept)" : "") + "\n";
    Bytes newBody = buildBody(entries, gc.types);
    // over the mods' place: the pictures only folded models drew made 8x8 (per TPL, by the models that draw it)
    if (newBody.size() > 0x600000) {
      const auto ch = CharacterTplUsers().find(stem);
      const TplUsers &users = ch == CharacterTplUsers().end() ? PlayerTplUsers() : ch->second;
      std::size_t freedAll = 0;
      for (const auto &[t, who] : users) {
        if (std::size_t(t) >= entries.size() || gc.kind(std::size_t(t)) != "TPL" || entries[std::size_t(t)].size() < 12) continue;
        std::set<unsigned> used;
        for (int u : who)
          // (17.12.2026) a folded entry the skin was lent (Leon's outfit 6) draws the skin's pictures: used too
          // (the "Leon Classic Shirt" mod: its flashlight, lens and harness in entry 6 came out grey)
          if (std::size_t(u) < entries.size() && (!fold.count(std::size_t(u)) || lentModel.count(std::size_t(u))) &&
              gc.kind(std::size_t(u)) == "BIN") {
            const auto sl = modelTexSlots(entries[std::size_t(u)]);
            used.insert(sl.begin(), sl.end());
          }
        const std::uint32_t nImg = be32(entries[std::size_t(t)], 4);
        std::set<unsigned> drop;
        for (unsigned i = 0; i < nImg; ++i)
          if (!used.count(i)) drop.insert(i);
        if (drop.empty()) continue;
        std::size_t freed = 0;
        entries[std::size_t(t)] = thinTpl(entries[std::size_t(t)], drop, freed);
        freedAll += freed;
        log += fmt("TPL %d: %zu of %u pictures only folded models drew, made 8x8 (%zu bytes freed)\n", t, drop.size(),
                   nImg, freed);
      }
      if (freedAll) newBody = buildBody(entries, gc.types);
    }
    result = buildArchive(gc, newBody);
    // a larger player file goes to the mods' place (patch 0901: up to 6 MB)
    log += fmt("%s: %zu bytes, data part %zu bytes (disc %zu; the mods' place for the player holds %d)\n", gcName.c_str(),
               result.size(), newBody.size(), gc.body.size(), 0x600000);
    if (newBody.size() > 0x600000) fail(fmt("too large for the mods' place for the player (%zu bytes): pick smaller "
                                            "textures", newBody.size()));
}

}  // namespace

bool ConvertDff(const Bytes &gcData, const std::string &gcName, const Bytes &dffData, const Bytes &txdData,
                const Options &o, Bytes &result, std::string &log, std::string *why) {
  try {
    DffMesh m = readDff(dffData);
    std::vector<std::string> notes;
    std::map<std::string, Rgba> images;
    if (!txdData.empty()) images = readTxd(txdData, notes);
    skinOnLeon(gcData, gcName, std::move(m), images, std::move(notes), o, result, log, "GTA skin");
    return true;
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
}

std::vector<std::string> XpsOptions(const Bytes &mesh) {
  std::vector<std::string> out;
  try {
    std::map<std::string, Rgba> images;
    std::vector<std::string> notes;
    std::string log;
    readXps(mesh, {}, images, notes, log, nullptr, &out);
  } catch (const std::exception &) {
    out.clear();
  }
  return out;
}

bool ConvertXps(const Bytes &gcData, const std::string &gcName, const Bytes &mesh,
                const std::map<std::string, Bytes> &files, const Options &o, Bytes &result, std::string &log,
                std::string *why) {
  try {
    std::vector<std::string> notes;
    std::map<std::string, Rgba> images;
    DffMesh m = readXps(mesh, files, images, notes, log, &o);
    Options own = o;  // its own weights, as an .fbx
    own.transfer = 0;
    own.crotch = own.gear = own.twoSided = own.layers = own.hidden = own.faceRig = own.weld = own.coatCloth = own.fingers = true;
    skinOnLeon(gcData, gcName, std::move(m), images, std::move(notes), own, result, log, "XNALara model", true);
    return true;
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
}

bool ConvertFbx(const Bytes &gcData, const std::string &gcName, const Bytes &fbx,
                const std::map<std::string, Bytes> &files, const Options &o, Bytes &result, std::string &log,
                std::string *why) {
  try {
    std::vector<std::string> notes;
    std::map<std::string, Rgba> images;
    DffMesh m = readFbx(fbx, files, images, notes, log);
    // the model's own weights, not the character's: a rigged model brings good ones, and its arms were bound bent
    // (DevJunior's Ashley: her upper arms took the trunk's weights from the character's skin and stayed at her sides)
    Options own = o;
    own.transfer = 0;
    own.crotch = own.gear = own.twoSided = own.layers = own.hidden = own.faceRig = own.weld = own.coatCloth = own.fingers = true;
    skinOnLeon(gcData, gcName, std::move(m), images, std::move(notes), own, result, log, "FBX model", true);
    return true;
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
}

// the outfit of the character an archive is: Leon cha0.., Ashley cha1.., Ada cha2..
static const char *reWho(const std::string &gcName) {
  std::string stem = gcName;
  if (auto slash = stem.find_last_of("/\\"); slash != std::string::npos) stem = stem.substr(slash + 1);
  stem = lower(stem.substr(0, stem.find('.')));
  return (stem == "pl01" || stem == "pl05" || stem == "pl11") ? "cha1"
         : (stem == "pl0b" || stem == "pl0c")                ? "cha2"
         : (stem == "em20")                                  ? "chc0"  // Dr. Salvador (chc000 in the Remake)
                                                               : "cha0";
}

std::vector<std::string> ReModCostumes(const std::map<std::string, Bytes> &files) {
  std::map<std::string, std::pair<int, std::set<std::string>>> out;  // folder: meshes, variant letters (+ '=')
  for (const auto &[path, data] : files) {
    const auto at = path.find("character/ch/cha");
    if (at == std::string::npos || path.size() < at + 30 || path[at + 17] != '/') continue;
    const std::string chr = path.substr(at + 18, 6);
    if (path.find(".mesh.") != std::string::npos) {
      if (reMeshFile(path)) ++out[chr].first;
      continue;
    }
    // (16.12.2026, the Hybrid face mod) a head without materials: its face pictures' variants, <mesh>b_face_albd ...
    const auto fa = path.find("_face_albd.tex.");
    if (fa != std::string::npos && fa > 0) {
      const std::string name = path.substr(path.find_last_of('/') + 1, fa - path.find_last_of('/') - 1);
      const char last = name.empty() ? 0 : name.back();
      if (last >= 'b' && last <= 'z' && name.size() >= 2 && std::isdigit(static_cast<unsigned char>(name[name.size() - 2])))
        out[chr].second.insert(std::string(1, last));
      continue;
    }
    const auto m = path.find(".mdf2.");
    if (m == std::string::npos) continue;
    // <stem><letter>.mdf2: a letter after the mesh's own name (cha000_00b)
    const std::string name = path.substr(path.find_last_of('/') + 1, m - path.find_last_of('/') - 1);
    const char last = name.empty() ? 0 : name.back();
    if (last < 'b' || last > 'z' || name.size() < 2 || !std::isdigit(static_cast<unsigned char>(name[name.size() - 2])))
      continue;
    const std::string base = path.substr(0, path.find_last_of('/') + 1) + name.substr(0, name.size() - 1) + ".mdf2.";
    bool same = false;
    for (const auto &[fp, fd] : files)
      if (fp.compare(0, base.size(), base) == 0) same = fd == data;
    auto &letters = out[chr].second;
    const std::string l(1, last);
    // a letter whose every mesh has the base's materials is marked '='
    if (!letters.count(l) && !letters.count(l + "=")) letters.insert(same ? l + "=" : l);
    else if (!same && letters.count(l + "=")) letters.erase(l + "="), letters.insert(l);
  }
  std::vector<std::string> list;
  for (const auto &[chr, v] : out) {
    if (!v.first) continue;
    std::string l;
    for (const auto &x : v.second) l += x;
    list.push_back(chr + "|" + std::to_string(v.first) + "|" + l);
  }
  return list;
}

std::vector<std::string> ReModPieces(const std::string &gcName, const std::map<std::string, Bytes> &files,
                                     const std::string &costume) {
  std::vector<std::string> pieces, notes;
  std::map<std::string, Rgba> images;
  std::string log;
  try {
    readReMod(files, images, notes, log, false, costume.empty() ? reWho(gcName) : costume, nullptr, nullptr, &pieces);
  } catch (const std::exception &) {
    // the list is made before the model is put together: what follows may fail on an empty model
  }
  return pieces;
}

std::vector<PieceLook> ReModLooks(const std::string &gcName, const std::map<std::string, Bytes> &files,
                                  const std::string &costume, const std::string &variant, int side) {
  std::vector<PieceLook> out;
  std::map<std::string, Rgba> images;
  std::vector<std::string> notes;
  std::string log;
  const DffMesh m = readReMod(files, images, notes, log, false, costume.empty() ? reWho(gcName) : costume, nullptr, nullptr, nullptr, variant);
  std::map<unsigned, Rgba> small;  // pieces that share a picture
  for (const auto &l : m.looks) {
    if (!small.count(l.mat)) {
      Rgba img;
      if (const auto it = images.find(m.matTex[l.mat]); it != images.end() && it->second.w > 0) {
        const double k = std::min(1.0, double(side) / std::max(it->second.w, it->second.h));
        img = resize(it->second, std::max(1, int(it->second.w * k)), std::max(1, int(it->second.h * k)));
      } else {
        const auto c = m.matColour[l.mat];
        img.w = img.h = 1, img.px = {c[0], c[1], c[2], 255};
      }
      small[l.mat] = std::move(img);
    }
    const Rgba &i = small[l.mat];
    out.push_back({l.piece, l.tris, i.w, i.h, i.px});
  }
  return out;
}

// The remake branch (studio_remake_leon.inc): the mod's Leon on his own skeleton, only made lighter, as leon/remake.dat.
bool ConvertReModRemake(const std::map<std::string, Bytes> &files, const Options &o, Bytes &result, std::string &log,
                        std::string *why) {
  try {
    std::vector<std::string> notes;
    std::map<std::string, Rgba> images;
    DffMesh m = readReMod(files, images, notes, log, false, o.reCostume.empty() ? std::string("cha000") : o.reCostume,
                          nullptr, o.reHide.empty() ? nullptr : &o.reHide, nullptr, o.reVariant);
    for (const auto &n : notes) log += n + "\n";
    result = buildRemakeLeon(m, images, o.tex, log);
    return true;
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
}

bool ConvertReMod(const Bytes &gcData, const std::string &gcName, const std::map<std::string, Bytes> &files,
                  const Options &o, Bytes &result, std::string &log, std::string *why) {
  try {
    std::vector<std::string> notes;
    std::map<std::string, Rgba> images;
    DffMesh m = readReMod(files, images, notes, log, false, o.reCostume.empty() ? reWho(gcName) : o.reCostume, nullptr,
                          o.reHide.empty() ? nullptr : &o.reHide, nullptr, o.reVariant,
                          o.reOnly.empty() ? nullptr : &o.reOnly);
    if (!o.reOnly.empty() && std::none_of(m.matKeep.begin(), m.matKeep.end(), [](char k) { return k != 0; }))
      fail("the pieces picked are not in the mod (or it lacks their pictures)");
    // (17.12.2026, DevJunior: the "Sadist" mod for Dr. Salvador) an enemy: its body model and palette seen as a
    // character's archive (entry 0 the body, 1 its TPL), dressed as one, then put back in their places; the chainsaw
    // (256) and every other entry stay the disc's
    std::string stem = gcName;
    if (auto slash = stem.find_last_of("/\\"); slash != std::string::npos) stem = stem.substr(slash + 1);
    stem = lower(stem.substr(0, stem.find('.')));
    static const std::map<std::string, std::pair<std::size_t, std::size_t>> kEnemy = {{"em20", {476, 477}}};
    if (const auto en = kEnemy.find(stem); en != kEnemy.end()) {
      const Archive gc(gcData, true);
      const auto [eb, et] = en->second;
      if (gc.count() <= et || gc.kind(eb) != "BIN" || gc.kind(et) != "TPL") fail("not " + stem + "'s archive");
      std::vector<Bytes> pe(22);
      std::vector<std::array<std::uint8_t, 4>> pt(22, std::array<std::uint8_t, 4>{});
      pe[0] = gc.entry(eb), pe[1] = gc.entry(et);
      pt[0] = gc.types[eb], pt[1] = gc.types[et];
      Bytes as;
      skinOnLeon(buildArchive(gc, buildBody(pe, pt)), stem + ".drs", std::move(m), images, std::move(notes), o, as, log,
                 "RE4 Remake mod", true);
      const Archive got(as, true);
      std::vector<Bytes> all;
      for (std::size_t i = 0; i < gc.count(); ++i) all.push_back(gc.entry(i));
      all[eb] = got.entry(0), all[et] = got.entry(1);
      result = buildArchive(gc, buildBody(all, gc.types));
      log += fmt("%s: body (entry %zu) and its palette (%zu) replaced, %zu bytes\n", stem.c_str(), eb, et, result.size());
      return true;
    }
    skinOnLeon(gcData, gcName, std::move(m), images, std::move(notes), o, result, log, "RE4 Remake mod", true);
    return true;
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
}

// RE4 Remake weapon -> the disc's weapon archive it replaces (wish of DevJunior, 20.11.2026: "replace weapons or make
// weapon packs"; the pistols of the Remake, its ids as its folders name them). "" none known (the user picks).
const char *ReWeaponTarget(const std::string &wp) {
  static const std::map<std::string, const char *> kMap = {
      // (22.12.2026: these three stood crossed; the disc's ids from wep_info, item.cpp: 0x23 the handgun -> weapon 2,
      // 0x21 the Punisher -> 1, 0x25 the Red9 -> 3, 0x27 the Blacktail -> 4)
      {"wp4000", "wep02"},  // SG-09 R -> the handgun
      {"wp4001", "wep01"},  // Punisher
      {"wp4002", "wep03"},  // Red9
      {"wp4003", "wep04"},  // Blacktail
      {"wp4004", "wep17"},  // Matilda
      // the magnums (03.12.2026, the "Requiem (RE9)" mod for the Handcannon): the disc's ids from wep_info
      // (item.cpp: 0x29 the Broken Butterfly -> weapon 5, 0x2A Killer7 -> 6, 0x37 the Handcannon -> 0x0F)
      {"wp4500", "wep05"},  // Broken Butterfly
      {"wp4501", "wep06"},  // Killer7
      {"wp4502", "wep15"},  // Handcannon
      // the shotguns (DevJunior, 11.12.2026, the "Halo Campaign Evolved Shotgun" mod, wp4101): the Remake's W-870,
      // Riot Gun and Striker (its wp41 folder); on the disc the shotgun wep07, the Striker wep08, the Riot Gun wep33
      {"wp4100", "wep07"},  // W-870 -> the shotgun
      {"wp4101", "wep33"},  // Riot Gun
      {"wp4102", "wep08"},  // Striker
      // (12.12.2026, the "Halo 3 - SMG (TMP)" mod) the Remake's TMP (its wp42 folder): the disc's wep11
      {"wp4200", "wep11"},  // TMP
  };
  auto it = kMap.find(wp);
  return it == kMap.end() ? "" : it->second;
}

namespace {

// The disc weapon model's vertices (its space: -x the barrel's way, +z up) with each one's heaviest bone
struct WepVert {
  V3 p;
  int bone;
};
std::vector<WepVert> weaponVertices(const Bytes &model) {
  std::vector<WepVert> out;
  if (model.size() < 0x60) return out;
  const unsigned shift = model[0x28], nv = be16(model, 0x38);
  const std::uint32_t vtx = be32(model, 0x30), wgt = be32(model, 0x14);
  const unsigned ext = be16(model, 0x2A), n = ext > 0xFF ? ext : model[0x18];
  const bool big = ext > 0xFF;
  std::vector<int> heaviest(n, 0);
  for (unsigned k = 0; k < n; ++k) {
    const std::size_t e = wgt + std::size_t(k) * (big ? 12 : 8);
    if (e + (big ? 12 : 8) > model.size()) break;
    const unsigned cnt = std::min<unsigned>(big ? be16(model, e + 6) : model.at(e + 3), 3);
    int best = -1;
    for (unsigned j = 0; j < cnt; ++j) {
      const int r = model.at(e + (big ? 8 : 4) + j);
      if (r > best) best = r, heaviest[k] = big ? int(be16(model, e + j * 2)) : int(model.at(e + j));
    }
  }
  const double s = 1.0 / double(1 << shift);
  for (unsigned i = 0; i < nv; ++i) {
    const std::size_t q = vtx + std::size_t(i) * 8;
    if (q + 8 > model.size()) break;
    const unsigned wi = be16(model, q + 6);
    out.push_back({V3{double(std::int16_t(be16(model, q))) * s, double(std::int16_t(be16(model, q + 2))) * s,
                      double(std::int16_t(be16(model, q + 4))) * s},
                   wi < heaviest.size() ? heaviest[wi] : 0});
  }
  return out;
}

}  // namespace

// (DevJunior, 09.12.2026: "que permita visualizar el color y escoger cuál es el que quieres para los trajes") the
// main colours of an RE4 Remake outfit: the colour maps its character meshes' materials name (a variant's over the
// base's, as ConvertReMod takes them), sampled, the near-black of empty picture space left out; the colours by their
// share of the surface, the more coloured ones weighed up a little, `n` of them far enough apart; "#RRGGBB,..." ("" none)
std::string ReModColours(const std::map<std::string, Bytes> &files, int n) {
  std::set<std::string> maps;
  for (const auto &[path, data] : files) {
    if (path.find(".mdf2.") == std::string::npos || path.find("character/ch/") == std::string::npos) continue;
    for (const auto &[mat, tex] : readMdf2(data)) {
      std::string low = mat;
      for (auto &c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
      // the eyes, the teeth, the hair's cards and the skin say little about the outfit's colour
      if (low.find("eye") != std::string::npos || low.find("teeth") != std::string::npos ||
          low.find("tongue") != std::string::npos || low.find("hair") != std::string::npos ||
          low.find("skin") != std::string::npos || low.find("face") != std::string::npos ||
          low.find("lash") != std::string::npos || low.find("brow") != std::string::npos)
        continue;
      maps.insert(tex);
    }
  }
  // each picture's samples weighed by its size (a 4K body over a 1K pair of hands)
  std::vector<std::array<std::uint8_t, 3>> samples;
  std::vector<double> share;
  for (const auto &tex : maps)
    for (const auto &[path, data] : files)
      if (path.compare(0, tex.size() + 5, tex + ".tex.") == 0) {
        const std::size_t before = samples.size();
        sampleReTex(data, samples, 6000);
        const double area = data.size() >= 12 ? double(le16(data, 8)) * double(le16(data, 10)) : 0.0;
        const std::size_t got = samples.size() - before;
        share.resize(samples.size(), got ? area / double(got) / 1000.0 : 0.0);
        break;
      }
  // a histogram of 4 bits a channel, each bin's mean colour
  std::map<unsigned, std::array<double, 4>> bins;  // r, g, b, weight
  for (std::size_t i = 0; i < samples.size(); ++i) {
    const auto &c = samples[i];
    const int hi = std::max({c[0], c[1], c[2]}), lo = std::min({c[0], c[1], c[2]});
    if (hi < 40) continue;  // the dark undersuit and the empty picture space say little
    const double weight = (1.0 + 6.0 * double(hi - lo) / double(hi)) * share[i];  // the coloured parts weighed up
    auto &bin = bins[unsigned(c[0] >> 4) << 8 | unsigned(c[1] >> 4) << 4 | unsigned(c[2] >> 4)];
    bin[0] += c[0] * weight, bin[1] += c[1] * weight, bin[2] += c[2] * weight, bin[3] += weight;
  }
  std::vector<std::array<double, 4>> order;
  for (auto &[key, bin] : bins) order.push_back(bin);
  std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a[3] > b[3]; });
  std::vector<std::array<int, 3>> picked;
  for (const auto &bin : order) {
    if (int(picked.size()) >= n) break;
    const std::array<int, 3> c{int(bin[0] / bin[3]), int(bin[1] / bin[3]), int(bin[2] / bin[3])};
    bool far = true;
    for (const auto &p : picked) {
      const int d = std::abs(p[0] - c[0]) + std::abs(p[1] - c[1]) + std::abs(p[2] - c[2]);
      if (d < 90) far = false;
    }
    if (far) picked.push_back(c);
  }
  std::string out;
  for (const auto &c : picked) out += fmt("%s#%02X%02X%02X", out.empty() ? "" : ",", c[0], c[1], c[2]);
  return out;
}

bool ConvertReWeapon(const Bytes &gcData, const std::string &gcName, const std::map<std::string, Bytes> &files,
                     const std::string &wp, const Options &o, Bytes &result, std::string &log, std::string *why) {
  try {
    const Archive gc(gcData, true);
    std::vector<std::string> notes;
    std::map<std::string, Rgba> images;
    std::string picked;
    DffMesh m = readReMod(files, images, notes, log, true, wp, &picked);

    // the weapon's own pieces: not the loose round its reload shows (material "Bullet"), nor a decal layer (DevJunior,
    // 11.12.2026, the "Halo Campaign Evolved Shotgun" mod: its "Decal" material is the whole gun a second time, the
    // game draws only its painted marks over the gun; here, opaque, it would cover the gun and halve its triangles)
    {
      std::vector<std::array<unsigned, 4>> keep;
      std::size_t dropped = 0, decals = 0;
      for (const auto &t : m.tris) {
        const std::string name = t[3] < m.matName.size() ? lower(m.matName[t[3]]) : "";
        if (name.find("bullet") != std::string::npos) ++dropped;
        else if (name.find("decal") != std::string::npos) ++decals;
        else keep.push_back(t);
      }
      if (keep.empty()) fail("the weapon's meshes hold only rounds or decals");
      if (dropped) log += fmt("the loose round left out (%zu triangles)\n", dropped);
      if (decals) log += fmt("the decal layer left out (%zu triangles)\n", decals);
      m.tris = std::move(keep);
    }

    // the disc's models of this weapon: the first BIN entry on a skeleton of a few bones at the weapon's place (not the
    // shell, the magazine dropped in the case's space) is the plain weapon; the later ones on the same skeleton vary it
    // (a silencer, a stock); others (another weapon's copy in the Matilda's archive) stay
    struct Target {
      std::size_t entry;
      std::map<int, DiscBone> skel;
      double lo = 1e30, hi = -1e30;
    };
    std::vector<Target> targets;
    for (std::size_t e = 0; e < gc.count(); ++e) {
      if (gc.kind(e) != "BIN" || gc.entry(e).size() < 0x60) continue;
      const Bytes model = gc.entry(e);
      Target t{e, discSkeleton(model)};
      bool sane = t.skel.size() >= 2 && t.skel.size() <= 64;
      for (const auto &[id, b] : t.skel) sane = sane && id < 64 && std::fabs(b.at.x) < 2000 && std::fabs(b.at.z) < 2000;
      if (!sane) continue;
      for (const auto &v : weaponVertices(model)) t.lo = std::min(t.lo, v.p.x), t.hi = std::max(t.hi, v.p.x);
      if (t.hi - t.lo < 60) continue;
      if (!targets.empty()) {
        bool same = t.skel.size() == targets[0].skel.size();
        for (const auto &[id, b] : t.skel) {
          auto it = targets[0].skel.find(id);
          same = same && it != targets[0].skel.end() && len(it->second.at - b.at) < 0.5;
        }
        if (!same) continue;
      }
      targets.push_back(std::move(t));
    }
    if (targets.empty()) fail(gcName + " has no weapon model to replace");
    const Target &ref = targets[0];
    // its muzzle: the bone farthest along the barrel (the flash comes out there)
    V3 gcMuzzle{0, 0, 0};
    double front = 1e30;
    for (const auto &[id, b] : ref.skel)
      if (id != 0 && b.at.x < front) front = b.at.x, gcMuzzle = b.at;

    // the Remake's weapon: +z the barrel's way, +y up, metres; its muzzle bone vfx_muzzle1 (else the front)
    double reLo = 1e30, reHi = -1e30;
    std::vector<char> used(m.pos.size(), 0);
    for (const auto &t : m.tris)
      for (int c = 0; c < 3; ++c) used[t[std::size_t(c)]] = 1;
    for (std::size_t v = 0; v < m.pos.size(); ++v)
      if (used[v]) reLo = std::min(reLo, m.pos[v].z), reHi = std::max(reHi, m.pos[v].z);
    V3 reMuzzle{0, 0, reHi};
    bool muzzle = false;
    for (std::size_t b = 0; b < m.boneName.size(); ++b)
      if (lower(m.boneName[b]) == "vfx_muzzle1") reMuzzle = m.boneAt[b], muzzle = true;
    if (!muzzle) {  // the middle of the front
      double ylo = 1e30, yhi = -1e30;
      for (std::size_t v = 0; v < m.pos.size(); ++v)
        if (used[v] && m.pos[v].z > reHi - 0.01) ylo = std::min(ylo, m.pos[v].y), yhi = std::max(yhi, m.pos[v].y);
      reMuzzle = V3{0, (ylo + yhi) * 0.5, reHi};
    }
    // Placed on the disc's plain weapon (the hand's grip, the motions and the flash are the disc's): first as high as it
    // with the muzzles on each other, then moved and scaled (the axes kept) until the two shapes lie best on each other
    // (both ways nearest points, 30 rounds): the grip goes into the hand even where the barrel or the back differ
    // (DevJunior's Halo magnum: a long back; the muzzles alone left the grip 8 cm off the hand)
    auto R = [](V3 d) { return V3{-d.z, -d.x, d.y}; };  // the Remake's axes -> the disc's
    // the first size: as high as the disc's (the grip fits the hand; the barrels differ more: a Red9's is twice a
    // magnum's)
    double gzLo = 1e30, gzHi = -1e30, ryLo = 1e30, ryHi = -1e30;
    for (const auto &g : weaponVertices(gc.entry(ref.entry))) gzLo = std::min(gzLo, g.p.z), gzHi = std::max(gzHi, g.p.z);
    for (std::size_t v = 0; v < m.pos.size(); ++v)
      if (used[v]) ryLo = std::min(ryLo, m.pos[v].y), ryHi = std::max(ryHi, m.pos[v].y);
    double scale = (gzHi - gzLo) / std::max(1e-6, ryHi - ryLo);
    V3 shift = gcMuzzle - R(reMuzzle) * scale;
    // a long weapon (a shotgun, a rifle: the disc's over 500 mm) at its real size (the Remake's metres -> the disc's
    // mm) with the muzzles on each other (DevJunior, 11.12.2026, the Halo M90 into the shotgun: by the height (the M90
    // is twice as thick as the W-870) and the lowest part (the disc's butt, the M90's pistol grip) it went in at 0.87 and
    // 13 cm back, the right hand on the stock; so the right hand sits 4 cm from the disc's wrist, the left on the pump)
    const bool longGun = ref.hi - ref.lo > 500;
    if (longGun) {
      scale = 1000.0;
      shift = gcMuzzle - R(reMuzzle) * scale;
      log += fmt("a long weapon: at its real size, the muzzles on each other (the disc's at %.0f %.0f %.0f)\n", gcMuzzle.x,
                 gcMuzzle.y, gcMuzzle.z);
    }
    if (!longGun) {
      // (DevJunior, 12.12.2026, the Halo SMG into the TMP: "mal hecha": by the height 1.14 times its size, and the
      // lowest 40 % of the TMP is its grip and its front grip together: the hand 9 cm off the grip) at its real size
      // too; the fit moves it only, then its origin (the Remake's right hand: the trigger 5 cm before it on every
      // weapon of theirs) onto the middle of the disc's lowest 15 % along the barrel (the grip's foot)
      scale = 1000.0;
      shift = gcMuzzle - R(reMuzzle) * scale;
      std::vector<V3> a, b;
      for (std::size_t v = 0; v < m.pos.size(); v += 1 + m.pos.size() / 3000)
        if (used[v]) a.push_back(R(m.pos[v]));
      for (const auto &g : weaponVertices(gc.entry(ref.entry))) b.push_back(g.p);
      const double s0 = scale;
      for (int it = 0; it < 30 && !a.empty() && !b.empty(); ++it) {
        std::vector<std::pair<V3, V3>> pairs;  // (rotated Remake point, disc point)
        for (const auto &p : a) {
          const V3 q = p * scale + shift;
          double best = 1e30;
          V3 hit{};
          for (const auto &g : b) {
            const V3 d = g - q;
            const double dd = dot(d, d);
            if (dd < best) best = dd, hit = g;
          }
          pairs.push_back({p, hit});
        }
        for (const auto &g : b) {
          double best = 1e30;
          V3 hit{};
          for (const auto &p : a) {
            const V3 d = p * scale + shift - g;
            const double dd = dot(d, d);
            if (dd < best) best = dd, hit = p;
          }
          // as many as the Remake's side: both shapes count the same
          for (std::size_t k = 0; k < std::max<std::size_t>(1, a.size() / b.size()); ++k) pairs.push_back({hit, g});
        }
        V3 ma{}, mb{};
        for (const auto &[p, g] : pairs) ma = ma + p, mb = mb + g;
        ma = ma * (1.0 / double(pairs.size())), mb = mb * (1.0 / double(pairs.size()));
        (void) s0;
        shift = mb - ma * scale;
      }
      // then its origin (the hand) onto the disc's grip along the barrel: the middle of the disc's lowest 15 %
      auto gripX = [](const std::vector<V3> &pts) {
        double lo = 1e30, hi = -1e30, sum = 0;
        std::size_t n = 0;
        for (const auto &p : pts) lo = std::min(lo, p.z), hi = std::max(hi, p.z);
        for (const auto &p : pts)
          if (p.z < lo + 0.15 * (hi - lo)) sum += p.x, ++n;
        return n ? sum / double(n) : 0.0;
      };
      if (!b.empty()) {
        const double dx = gripX(b) - shift.x;
        shift.x += dx;
        log += fmt("its origin (the hand) moved %.0f mm along the barrel onto the disc's grip\n", dx);
      }
    }
    auto G = [&](V3 p) { return R(p) * scale + shift; };
    auto Gdir = [&](V3 n) { return unit(R(n)); };
    {
      const V3 mz = G(reMuzzle);
      log += fmt("into %s (entry %zu, %.0f mm long): scale %.1f, its muzzle %.0f mm from the disc's%s, its origin at "
                 "(%.0f %.0f %.0f)\n", gcName.c_str(), ref.entry, ref.hi - ref.lo, scale, len(mz - gcMuzzle),
                 muzzle ? "" : " (no muzzle bone: the front's middle)", shift.x, shift.y, shift.z);
    }

    // the texture palette the weapon's models draw with: the TPL entry nearest the plain model (the one before on a tie)
    std::size_t tplEntry = gc.count();
    for (std::size_t e = 0; e < gc.count(); ++e) {
      if (gc.kind(e) != "TPL" || gc.entry(e).empty()) continue;
      auto dist = [&](std::size_t a) { return a > ref.entry ? 2 * (a - ref.entry) : 2 * (ref.entry - a) - 1; };
      if (tplEntry == gc.count() || dist(e) < dist(tplEntry)) tplEntry = e;
    }
    if (tplEntry == gc.count()) fail(gcName + " has no texture palette");
    const Bytes tpl = gc.entry(tplEntry);
    const std::uint32_t n0 = be32(tpl, 4);

    // sizes down until the data part fits the weapon's place (ReadWepData, read.cpp: WEAPON_DATA_MAX 0x70000). The game
    // counts the weapon's program (the REL buildArchive puts behind the models) in it too (DevJunior, 12.12.2026: "se
    // cierra al usar la tmp": wep11 0x716e0, "WEAPON_DATA IS TOO LARGE", the heap overrun after it)
    const std::size_t relSize = gc.rel && gc.rel < gc.body.size() ? gc.body.size() - gc.rel : 0;
    // (16.12.2026, patch 0987, DevJunior: "quita el límite de las armas") the core reads a mod's weapon larger than
    // 0x70000 to a block of 2 MB (RE4_MOD_WEP_MAX, runtime/dvd.cpp re4_wep_data_place): that is the budget now
    const std::size_t kBudget = 0x200000 - 0x1000 - relSize - 0x20;
    // (11.12.2026: 6000 at first, the M90 at 4000 lost its shape; 16000 with the larger place; the rounds below make
    // it smaller if it does not fit)
    std::size_t tris = std::min<std::size_t>(m.tris.size(), 16000);
    int tex = std::max(32, o.tex);
    for (int round = 0;; ++round) {
      std::string rlog;
      DffMesh r = m;
      reduceSkin(r, tris, rlog);
      const std::size_t nv = r.pos.size();
      // rigid on the disc's bones: each of the Remake's bones (a slide, a trigger, a magazine) on the disc bone most of
      // its vertices lie nearest to (in the plain model), so a piece moves whole
      std::vector<V3> P(nv), N(nv);
      for (std::size_t v = 0; v < nv; ++v) P[v] = G(r.pos[v]), N[v] = Gdir(r.nrm[v]);
      const auto gv = weaponVertices(gc.entry(ref.entry));
      std::map<unsigned, std::map<int, int>> votes;
      std::vector<unsigned> own(nv, 0);
      for (std::size_t v = 0; v < nv; ++v) {
        unsigned b = r.bone[v][0];
        float w = r.weight[v][0];
        for (int j = 1; j < 4; ++j)
          if (r.weight[v][std::size_t(j)] > w) w = r.weight[v][std::size_t(j)], b = r.bone[v][std::size_t(j)];
        own[v] = b;
        double best = 1e30;
        int bone = 0;
        for (const auto &g : gv) {
          const V3 d = g.p - P[v];
          const double dd = dot(d, d);
          if (dd < best) best = dd, bone = g.bone;
        }
        ++votes[b][bone];
      }
      std::map<unsigned, int> boneOf;
      for (const auto &[b, tally] : votes)
        boneOf[b] = std::max_element(tally.begin(), tally.end(), [](const auto &a, const auto &c) { return a.second < c.second; })->first;
      std::vector<Weight> W(nv);
      for (std::size_t v = 0; v < nv; ++v) W[v] = Weight{{boneOf[own[v]], 100}};

      // the triangles by material, facing as the disc's do
      long facing = 0;
      for (const auto &t : r.tris) {
        const V3 c = cross(P[t[1]] - P[t[0]], P[t[2]] - P[t[0]]);
        facing += dot(c, N[t[0]] + N[t[1]] + N[t[2]]) >= 0 ? 1 : -1;
      }
      std::map<unsigned, std::vector<std::array<unsigned, 3>>> byMat;
      for (const auto &t : r.tris) {
        if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) continue;
        byMat[t[3]].push_back(facing >= 0 ? std::array<unsigned, 3>{t[0], t[1], t[2]} : std::array<unsigned, 3>{t[0], t[2], t[1]});
      }
      // the textures behind the palette's own
      std::vector<std::tuple<unsigned, unsigned, unsigned, Bytes>> add;
      std::map<std::string, unsigned> slotOf;
      std::map<unsigned, unsigned> matSlot;
      std::string texLog;
      for (const auto &[mat, list] : byMat) {
        const std::string name = r.matTex[mat];
        auto it = slotOf.find(name);
        if (it == slotOf.end()) {
          Rgba img;
          if (images.count(name)) {
            img = images.at(name);
          } else {
            img.w = img.h = 8;
            img.px.assign(8 * 8 * 4, 160);
            for (std::size_t q = 3; q < img.px.size(); q += 4) img.px[q] = 255;
          }
          // by its area, not its longer side (the M90's picture is 6144x1024, six squares in a row: by the side it
          // went to 128x16, a smear), at most 1024 a side (the GameCube's largest)
          const double sc = std::min({1.0, double(tex) / std::sqrt(double(img.w) * double(img.h)),
                                      1024.0 / double(std::max(img.w, img.h))});
          const int tw = std::max(8, 1 << int(pyround(std::log2(std::max(1.0, img.w * sc)))));
          const int th = std::max(8, 1 << int(pyround(std::log2(std::max(1.0, img.h * sc)))));
          add.push_back({unsigned(tw), unsigned(th), 0xEu, encCmpr(resize(img, tw, th))});
          it = slotOf.emplace(name, unsigned(n0 + add.size() - 1)).first;
          texLog += fmt("  texture %u: %s %dx%d -> %dx%d\n", it->second, name.c_str(), img.w, img.h, tw, th);
        }
        matSlot[mat] = it->second;
      }
      if (n0 + add.size() > 0xF7) fail("too many textures for one model");
      // every model of the weapon anew (the variants too: the Remake's weapon has no silencer or stock of the disc's)
      std::vector<Bytes> entries;
      std::string modelLog;
      std::set<std::size_t> replaced;
      for (const auto &t : targets) replaced.insert(t.entry);
      for (std::size_t e = 0; e < gc.count(); ++e) {
        if (e == tplEntry) {
          entries.push_back(appendTpl(tpl, add));
        } else if (replaced.count(e)) {
          const Converted conv = buildModel(gc.entry(e), byMat, P, N, r.uv, W, matSlot, n0 + add.size(),
                                            std::size_t(o.palette));
          modelLog += fmt("entry %3zu BIN: %s\n", e, conv.stats.c_str());
          entries.push_back(conv.blob);
        } else {
          entries.push_back(gc.entry(e));
        }
      }
      const Bytes body = buildBody(entries, gc.types);
      if (body.size() <= kBudget || (tris <= 300 && tex <= 32)) {
        log += rlog;
        std::string bones;
        for (const auto &[b, d] : boneOf)
          bones += fmt("%s%s -> %d", bones.empty() ? "" : ", ", b < r.boneName.size() ? r.boneName[b].c_str() : "?", d);
        log += "pieces on the disc's bones: " + bones + "\n" + texLog + modelLog;
        for (const auto &nt : notes) log += nt + "\n";
        if (body.size() > kBudget) fail(fmt("too large for the weapon's place even at its smallest (%zu bytes)", body.size()));
        result = buildArchive(gc, body);
        log += fmt("%s: %zu bytes, data part %zu bytes of %zu (round %d: %zu triangles, textures at most %d)\n",
                   gcName.c_str(), result.size(), body.size(), kBudget, round, r.tris.size(), tex);
        return true;
      }
      // smaller: the textures down to 256, the triangles down to 4000, the textures down to 128, the triangles down to
      // 1500, then the rest (DevJunior, 12.12.2026: "la escopeta de Halo sale muy fea": with the sharpest textures (512) the M90 went
      // down to 1500 triangles for its picture first)
      if (tex > 512) tex /= 2;
      else if (tris > 8000) tris = std::max<std::size_t>(8000, tris * 4 / 5);
      else if (tex > 256) tex /= 2;
      else if (tris > 4000) tris = std::max<std::size_t>(4000, tris * 4 / 5);
      else if (tex > 128) tex /= 2;
      else if (tris > 1500) tris = std::max<std::size_t>(1500, tris * 4 / 5);
      else if (tex > 32) tex /= 2;
      else tris = std::max<std::size_t>(300, tris * 4 / 5);
    }
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
}

// ---- a weapon's models moved, turned and sized in the hand (DevJunior, 03.12.2026: "mejoras a la herramienta para
// poder modificar armas y reemplazarlas a gusto")
namespace {

// the weapon's models in its archive: the first BIN on a skeleton of a few bones at the weapon's place, then the ones
// on the same skeleton (its variants: a silencer, a stock), as ConvertReWeapon finds them
std::vector<std::size_t> weaponModels(const Archive &gc) {
  std::vector<std::size_t> out;
  std::map<int, DiscBone> first;
  for (std::size_t e = 0; e < gc.count(); ++e) {
    if (gc.kind(e) != "BIN" || gc.entry(e).size() < 0x60) continue;
    const Bytes model = gc.entry(e);
    std::map<int, DiscBone> skel;
    try {
      skel = discSkeleton(model);
    } catch (const std::exception &) {
      continue;
    }
    bool sane = skel.size() >= 2 && skel.size() <= 64;
    for (const auto &[id, b] : skel) sane = sane && id < 64 && std::fabs(b.at.x) < 2000 && std::fabs(b.at.z) < 2000;
    if (!sane) continue;
    double lo = 1e30, hi = -1e30;
    for (const auto &v : weaponVertices(model)) lo = std::min(lo, v.p.x), hi = std::max(hi, v.p.x);
    if (hi - lo < 60) continue;
    if (!out.empty()) {
      bool same = skel.size() == first.size();
      for (const auto &[id, b] : skel) {
        auto it = first.find(id);
        same = same && it != first.end() && len(it->second.at - b.at) < 0.5;
      }
      if (!same) continue;
    } else {
      first = skel;
    }
    out.push_back(e);
  }
  return out;
}

// the turn of `f` (pitch about the side axis y, yaw about up z, roll about the barrel x; degrees): R = Rz Ry Rx
std::array<V3, 3> fitTurn(const WeaponFit &f) {
  const double k = 3.14159265358979 / 180.0;
  const double cx = std::cos(f.turn[2] * k), sx = std::sin(f.turn[2] * k);
  const double cy = std::cos(f.turn[0] * k), sy = std::sin(f.turn[0] * k);
  const double cz = std::cos(f.turn[1] * k), sz = std::sin(f.turn[1] * k);
  // rows
  return {V3{cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx},
          V3{sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx},
          V3{-sy, cy * sx, cy * cx}};
}

// one model's vertices and normals moved about `pivot`; its bones stay (the hand holds the weapon by them)
Bytes fitModel(const Bytes &model, const WeaponFit &f, V3 pivot, std::string &log) {
  Bytes m = model;
  const auto R = fitTurn(f);
  auto turn = [&](V3 v) { return V3{dot(R[0], v), dot(R[1], v), dot(R[2], v)}; };
  // the weapon's axes: -x the barrel's way, +z up, y the side
  const V3 move{-f.move[0], f.move[2], f.move[1]};
  unsigned shift = m.at(0x28);
  const std::uint32_t vtx = be32(m, 0x30), nrm = be32(m, 0x34), flags = be32(m, 0x20);
  const unsigned nv = be16(m, 0x38), nn = be16(m, 0x3A);
  if (vtx + std::size_t(nv) * 8 > m.size()) fail("its vertices run past the model");
  const bool turned = f.turn[0] != 0 || f.turn[1] != 0 || f.turn[2] != 0;
  if (be32(m, 0x2C) != 0 && (turned || f.scale != 1.0)) fail("a model with shapes cannot be turned or sized");
  std::vector<V3> pos(nv);
  double far = 0;
  for (unsigned i = 0; i < nv; ++i) {
    const std::size_t q = vtx + std::size_t(i) * 8;
    const double s = 1.0 / double(1u << shift);
    const V3 p{double(std::int16_t(be16(m, q))) * s, double(std::int16_t(be16(m, q + 2))) * s,
               double(std::int16_t(be16(m, q + 4))) * s};
    pos[i] = pivot + turn(p - pivot) * f.scale + move;
    far = std::max({far, std::fabs(pos[i].x), std::fabs(pos[i].y), std::fabs(pos[i].z)});
  }
  // fewer fraction bits when it grew past what the positions hold (s16 << shift)
  const unsigned was = shift;
  while (shift > 0 && far * double(1u << shift) > 32767.0) --shift;
  if (far * double(1u << shift) > 32767.0) fail("too large");
  if (shift != was) log += fmt("  positions now with %u fraction bits (were %u)\n", shift, was);
  m[0x28] = std::uint8_t(shift);
  for (unsigned i = 0; i < nv; ++i) {
    const std::size_t q = vtx + std::size_t(i) * 8;
    const double u = double(1u << shift);
    const int c[3] = {quant(pos[i].x, u), quant(pos[i].y, u), quant(pos[i].z, u)};
    for (int k = 0; k < 3; ++k) m[q + 2 * k] = std::uint8_t(unsigned(c[k]) >> 8), m[q + 2 * k + 1] = std::uint8_t(c[k]);
  }
  if (turned && nrm && nn) {
    const bool small = (flags & 0x20000000u) != 0;  // s8 1.6 else s16 1.14
    const std::size_t stride = small ? 4 : 8;
    const double one = small ? 64.0 : 16384.0;
    if (nrm + std::size_t(nn) * stride > m.size()) fail("its normals run past the model");
    for (unsigned i = 0; i < nn; ++i) {
      const std::size_t q = nrm + std::size_t(i) * stride;
      V3 n;
      if (small) n = V3{double(std::int8_t(m[q])), double(std::int8_t(m[q + 1])), double(std::int8_t(m[q + 2]))};
      else n = V3{double(std::int16_t(be16(m, q))), double(std::int16_t(be16(m, q + 2))), double(std::int16_t(be16(m, q + 4)))};
      if (len(n) < 1e-9) continue;
      n = unit(turn(n)) * one;
      if (small) {
        const int c[3] = {quant(n.x, 1.0, -128, 127), quant(n.y, 1.0, -128, 127), quant(n.z, 1.0, -128, 127)};
        for (int k = 0; k < 3; ++k) m[q + std::size_t(k)] = std::uint8_t(c[k]);
      } else {
        const int c[3] = {quant(n.x, 1.0), quant(n.y, 1.0), quant(n.z, 1.0)};
        for (int k = 0; k < 3; ++k) m[q + 2 * std::size_t(k)] = std::uint8_t(unsigned(c[k]) >> 8), m[q + 2 * std::size_t(k) + 1] = std::uint8_t(c[k]);
      }
    }
  }
  return m;
}

}  // namespace

bool AdjustWeapon(const Bytes &drs, const std::string &name, const WeaponFit &f, Bytes &result, std::string &log,
                  std::vector<std::size_t> *models, std::string *why) {
  try {
    if (!(f.scale > 0.2 && f.scale < 5.0)) fail("the size is out of range");
    const Archive gc(drs, true);
    const auto which = weaponModels(gc);
    if (which.empty()) fail(name + " has no weapon model");
    if (models) *models = which;
    // the turn's pivot: the weapon's first bone (where the hand holds it)
    const auto skel = discSkeleton(gc.entry(which[0]));
    V3 pivot{};
    for (const auto &[id, b] : skel)
      if (b.parent < 0) {
        pivot = b.at;
        break;
      }
    log += fmt("%s: moved %.0f / %.0f / %.0f mm (forward, up, side), turned %.0f / %.0f / %.0f deg (pitch, yaw, roll), "
               "size %.0f %%, about the grip (%.0f, %.0f, %.0f)\n",
               name.c_str(), f.move[0], f.move[1], f.move[2], f.turn[0], f.turn[1], f.turn[2], f.scale * 100.0, pivot.x,
               pivot.y, pivot.z);
    std::vector<Bytes> entries;
    for (std::size_t e = 0; e < gc.count(); ++e) {
      if (std::find(which.begin(), which.end(), e) != which.end()) {
        log += fmt("  entry %zu (BIN)\n", e);
        entries.push_back(fitModel(gc.entry(e), f, pivot, log));
      } else {
        entries.push_back(gc.entry(e));
      }
    }
    result = buildArchive(gc, buildBody(entries, gc.types));
    return true;
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
}

namespace {

// An image padded to whole tiles (its edge repeated): GX keeps the tiles whole, the header the image's own size
Rgba padTiles(const Rgba &in, int tw = 4, int th = 4) {
  Rgba o;
  o.w = (in.w + tw - 1) / tw * tw, o.h = (in.h + th - 1) / th * th;
  o.px.resize(std::size_t(o.w) * std::size_t(o.h) * 4);
  for (int y = 0; y < o.h; ++y)
    for (int x = 0; x < o.w; ++x) {
      const int sx = std::min(x, in.w - 1), sy = std::min(y, in.h - 1);
      std::memcpy(&o.px[(std::size_t(y) * std::size_t(o.w) + std::size_t(x)) * 4],
                  &in.px[(std::size_t(sy) * std::size_t(in.w) + std::size_t(sx)) * 4], 4);
    }
  return o;
}

// GX RGBA8 (6): per 4x4 tile 32 bytes of alpha and red, then 32 of green and blue
Bytes encRgba8(const Rgba &in) {
  const Rgba img = padTiles(in);
  Bytes out;
  for (int by = 0; by < img.h; by += 4)
    for (int bx = 0; bx < img.w; bx += 4) {
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
          const auto *c = &img.px[(std::size_t(by + y) * std::size_t(img.w) + std::size_t(bx + x)) * 4];
          out.push_back(c[3]), out.push_back(c[0]);
        }
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
          const auto *c = &img.px[(std::size_t(by + y) * std::size_t(img.w) + std::size_t(bx + x)) * 4];
          out.push_back(c[1]), out.push_back(c[2]);
        }
    }
  return out;
}

// GX IA8 (3) of any size: alpha, then the grey
Bytes encIa8Any(const Rgba &in) {
  const Rgba img = padTiles(in);
  Bytes out;
  for (int by = 0; by < img.h; by += 4)
    for (int bx = 0; bx < img.w; bx += 4)
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
          const auto *c = &img.px[(std::size_t(by + y) * std::size_t(img.w) + std::size_t(bx + x)) * 4];
          out.push_back(c[3]), out.push_back(std::uint8_t((c[0] * 3 + c[1] * 6 + c[2]) / 10));
        }
  return out;
}

// GX I8 (1): 8x4 tiles of grey
Bytes encI8Any(const Rgba &in) {
  const Rgba img = padTiles(in, 8, 4);
  Bytes out;
  for (int by = 0; by < img.h; by += 4)
    for (int bx = 0; bx < img.w; bx += 8)
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 8; ++x) {
          const auto *c = &img.px[(std::size_t(by + y) * std::size_t(img.w) + std::size_t(bx + x)) * 4];
          out.push_back(std::uint8_t((c[0] * 3 + c[1] * 6 + c[2]) / 10));
        }
  return out;
}

// GX RGB5A3 (5): opaque 1rrrrrgggggbbbbb, else 0aaarrrrggggbbbb
Bytes encRgb5a3(const Rgba &in) {
  const Rgba img = padTiles(in);
  Bytes out;
  for (int by = 0; by < img.h; by += 4)
    for (int bx = 0; bx < img.w; bx += 4)
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
          const auto *c = &img.px[(std::size_t(by + y) * std::size_t(img.w) + std::size_t(bx + x)) * 4];
          unsigned v;
          if (c[3] >= 0xF8) v = 0x8000u | unsigned(c[0] >> 3) << 10 | unsigned(c[1] >> 3) << 5 | unsigned(c[2] >> 3);
          else v = unsigned(c[3] >> 5) << 12 | unsigned(c[0] >> 4) << 8 | unsigned(c[1] >> 4) << 4 | unsigned(c[2] >> 4);
          out.push_back(std::uint8_t(v >> 8)), out.push_back(std::uint8_t(v));
        }
  return out;
}

// An effect texture bank (IdTexDataLoad, version 0xB): each TPL's id and its byte range
struct BankTpl {
  unsigned id;
  std::size_t at, end;
};
std::vector<BankTpl> bankTpls(const Bytes &d, bool be) {
  auto r32 = [&](std::size_t p) { return be ? be32(d, p) : le32(d, p); };
  auto r16 = [&](std::size_t p) { return be ? be16(d, p) : le16(d, p); };
  if (d.size() < 0x20 || r32(0) != 0xB) fail("not a texture bank (version 0xB)");
  const std::uint32_t ofsId = r32(4), ofsTpl = r32(0x18), ofsAnm = r32(0x1C), n = r32(ofsId);
  if (r32(ofsTpl) != n) fail("the texture bank's tables differ");
  // each TPL runs to the next one's start (in the bank's order, not the table's), the last to the animations
  std::vector<std::size_t> starts;
  for (std::uint32_t i = 0; i < n; ++i) starts.push_back(ofsTpl + r32(ofsTpl + 4 + i * 4));
  std::vector<std::size_t> sorted = starts;
  sorted.push_back(ofsAnm > starts.back() ? ofsAnm : d.size());
  std::sort(sorted.begin(), sorted.end());
  std::vector<BankTpl> out;
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::size_t at = starts[i];
    const std::size_t end = *std::upper_bound(sorted.begin(), sorted.end(), at);
    if (end > d.size()) fail("the texture bank's TPLs run past its end");
    out.push_back({r16(ofsId + 4 + i * 8), at, end});
  }
  return out;
}

}  // namespace

bool ConvertCoreHud(const Bytes &gcData, const Bytes &pcData, const Packs &packs, const Options &o, Bytes &result,
                    std::string &log, std::string *why) {
  try {
    const Archive gc(gcData, true);
    const Bytes pcBytes = IsLfs(pcData) ? UnpackLfs(pcData) : pcData;
    const Archive pc(pcBytes, false);
    // the cockpit's textures: core slot 0x1D (CORE_COCKPIT_TEXTURE), sub-file 0x19
    const std::size_t kBank = 0x19;
    if (gc.count() <= kBank || pc.count() <= kBank || gc.kind(kBank) != "EFF" || pc.kind(kBank) != "EFF")
      fail("not the core archives (etc/core.das, etc/core.udas): no cockpit textures at entry 25");
    const Bytes g = gc.entry(kBank), p = pc.entry(kBank);
    const auto gt = bankTpls(g, true), pt = bankTpls(p, false);
    std::map<unsigned, const BankTpl *> pcById;
    for (const auto &t : pt) pcById[t.id] = &t;
    // which PC texture takes a disc texture's place: the one the PC's HUD layouts (the id files, kind UWF) put on the
    // same unit (mostly the same id; the PC moved a few, and gave some unused ids other pictures: controller prompts).
    // A texture no layout uses (the game's code picks it: sparkles, the scope) stays the disc's.
    std::map<unsigned, std::map<unsigned, int>> votes;
    for (std::size_t e = 0; e < std::min(gc.count(), pc.count()); ++e) {
      if (gc.kind(e) != "UWF" || pc.kind(e) != "UWF") continue;
      const Bytes x = gc.entry(e), y = pc.entry(e);
      if (x.size() < 8 || y.size() < 8) continue;
      std::map<std::pair<int, int>, std::pair<int, int>> pcUnit;  // (id, no) -> (texture, mask)
      for (unsigned k = 0; k < y[5] && 8 + (k + 1) * 0x8C <= y.size(); ++k) {
        const std::size_t q = 8 + k * 0x8C;
        pcUnit[{y[q + 4], y[q + 5]}] = {y[q + 0xB], y[q + 0x6E]};
      }
      for (unsigned k = 0; k < x[5] && 8 + (k + 1) * 0x8C <= x.size(); ++k) {
        const std::size_t q = 8 + k * 0x8C;
        auto it = pcUnit.find({x[q + 4], x[q + 5]});
        if (it == pcUnit.end()) continue;
        ++votes[x[q + 0xB]][unsigned(it->second.first)];
        if (x[q + 0x6E] != 0xFF && it->second.second != 0xFF) ++votes[x[q + 0x6E]][unsigned(it->second.second)];
      }
    }
    std::map<unsigned, unsigned> pcFor;
    for (const auto &[gid, tally] : votes)
      pcFor[gid] = std::max_element(tally.begin(), tally.end(), [](const auto &a, const auto &b) { return a.second < b.second; })->first;

    // what each disc texture becomes: the PC one of the same id with as many pictures, its shape near the disc's
    struct Plan {
      std::vector<Rgba> images;  // the pack's, one per picture; empty: the disc's TPL as it is
    };
    std::vector<Plan> plans(gt.size());
    std::size_t taken = 0;
    for (std::size_t i = 0; i < gt.size(); ++i) {
      const BankTpl &t = gt[i];
      const std::uint32_t n = be32(g, t.at + 4);
      auto mapped = pcFor.find(t.id);
      if (mapped == pcFor.end()) continue;  // no layout uses it
      // the GameCube's own buttons stay (the PC shows its controller's: an "X" where the disc has the green A, the
      // B left out), as does the grenade of the weapon circle (an eye in the PC's picture of that place)
      if (t.id == 40 || t.id == 42 || t.id == 53) {
        log += fmt("  id %3u: the GameCube's own (a button or the grenade): the disc's\n", t.id);
        continue;
      }
      // the life ring's working parts stay (DevJunior, 19.12.2026: the ring showed more life than there was): 32 the
      // quarter of the fill, 37 the solid quarter that covers the ring's empty part (cockpit.cpp LifeMeter::move turns
      // them; the PC's pictures there are thin arcs that cover nothing), 23 the "EMPTY" sign (the PC's is clear)
      if (t.id == 23 || t.id == 32 || t.id == 37) {
        log += fmt("  id %3u: a working part of the life ring or the EMPTY sign: the disc's\n", t.id);
        continue;
      }
      auto it = pcById.find(mapped->second);
      if (it == pcById.end()) continue;
      const BankTpl &q = *it->second;
      const std::uint32_t pn = le32(p, q.at + 4);
      const std::size_t gh0 = t.at + be32(g, t.at + 12), ph0 = q.at + le32(p, q.at + 12);
      const double ga = double(be16(g, gh0 + 2)) / std::max(1, int(be16(g, gh0))),
                   pa = double(le16(p, ph0 + 2)) / std::max(1, int(le16(p, ph0)));
      if (pn != n || std::fabs(std::log(ga / pa)) > 0.35) {
        log += fmt("  id %3u: the PC's differs (%u pictures %ux%u, the disc's %u %ux%u): the disc's\n", t.id, pn,
                   le16(p, ph0 + 2), le16(p, ph0), n, be16(g, gh0 + 2), be16(g, gh0));
        continue;
      }
      bool ok = true;
      for (std::uint32_t k = 0; k < n && ok; ++k) {
        const std::size_t ho = q.at + le32(p, q.at + 12 + k * 8), data = q.at + le32(p, ho + 8);
        Packs::Image im;
        std::string w;
        if (data + 8 > p.size() || !packs.image(le32(p, data), le32(p, data + 4), im, &w)) {
          log += fmt("  id %3u: picture %u not in the pack (%s): the disc's\n", t.id, k, w.c_str());
          ok = false;
          break;
        }
        Rgba r;
        r.w = im.width, r.h = im.height, r.px = std::move(im.rgba);
        plans[i].images.push_back(std::move(r));
      }
      // only what the mod changed: a picture as the disc's (its art in the PC's size) stays the disc's, smaller in
      // its own format (the pack holds the PC's whole core: effects, fonts, film grain)
      if (ok) {
        const Bytes tplBytes(g.begin() + long(t.at), g.begin() + long(t.end));
        double worst = 0;
        for (std::uint32_t k = 0; k < n; ++k) {
          re4::Texture d;
          try {
            d = re4::DecodeTpl(std::vector<std::uint8_t>(tplBytes.begin(), tplBytes.end()), k);
          } catch (...) {
            worst = 1e9;
            break;
          }
          if (d.width == 0 || d.rgba.size() < std::size_t(d.width) * d.height * 4) {
            worst = 1e9;
            break;
          }
          const Rgba small = resize(plans[i].images[k], int(d.width), int(d.height));
          double sum = 0;
          for (std::size_t q = 0; q < d.rgba.size(); q += 4) {
            const double ad = d.rgba[q + 3] / 255.0, as = small.px[q + 3] / 255.0;
            double e = std::fabs(ad - as) * 255.0;
            for (int ch = 0; ch < 3; ++ch) e += std::fabs(d.rgba[q + ch] * ad - small.px[q + ch] * as) / 3.0;
            sum += e;
          }
          worst = std::max(worst, sum / double(d.width * d.height));
        }
        if (worst < o.hudSame) {
          log += fmt("  id %3u: as the disc's (difference %.1f): the disc's\n", t.id, worst);
          plans[i].images.clear();
          continue;
        }
        log += fmt("  id %3u: changed (difference %.1f)\n", t.id, worst);
      }
      if (!ok) plans[i].images.clear();
      else ++taken;
    }
    if (!taken) fail("none of the HUD's textures is in the picked pack (07000000.pack)");

    // the sizes: the disc's times `scale`, from 4 down until the core fits the place of a larger core (3 MB)
    const std::size_t kCoreMax = 0x300000;
    for (double scale : {4.0, 3.0, 2.0, 1.5, 1.0}) {
      for (int fallback = 0; fallback < 2; ++fallback) {  // 1: RGB5A3 (2 bytes) for the coloured ones
        Bytes bank(g.begin(), g.begin() + long(be32(g, 0x18)));  // header, id and other tables up to the TPL table
        const std::uint32_t ofsTpl = be32(g, 0x18);
        Bytes table(4 + gt.size() * 4, 0);
        set32(table, 0, std::uint32_t(gt.size()));
        bank.insert(bank.end(), table.begin(), table.end());
        std::size_t bytesNew = 0;
        std::string detail;
        for (std::size_t i = 0; i < gt.size(); ++i) {
          pad(bank);
          set32(bank, ofsTpl + 4 + i * 4, std::uint32_t(bank.size() - ofsTpl));
          const BankTpl &t = gt[i];
          if (plans[i].images.empty()) {
            bank.insert(bank.end(), g.begin() + long(t.at), g.begin() + long(t.end));
            continue;
          }
          // a new TPL: the disc's wrap and filter settings, each picture the disc's size times the scale
          const std::uint32_t n = be32(g, t.at + 4);
          const std::size_t base = bank.size();
          Bytes tpl(12 + n * 8, 0);
          set32(tpl, 0, 0x0020AF30), set32(tpl, 4, n), set32(tpl, 8, 12);
          for (std::uint32_t k = 0; k < n; ++k) {
            const std::size_t gho = t.at + be32(g, t.at + 12 + k * 8);
            const unsigned gw = be16(g, gho + 2), gh = be16(g, gho), gf = be32(g, gho + 4);
            const Rgba &src = plans[i].images[k];
            const int w = std::max(1, std::min(src.w, int(std::lround(gw * scale)))),
                      h = std::max(1, std::min(src.h, int(std::lround(gh * scale))));
            const Rgba img = resize(src, w, h);
            // the format by what the picture needs: grey without alpha I8 (1 byte), grey IA8 (2), colour with no or hard
            // alpha CMPR (half a byte), soft alpha RGBA8 (4; RGB5A3, 2, when the core would not fit)
            bool soft = false, clear = false;
            for (std::size_t q = 3; q < img.px.size(); q += 4) {
              soft = soft || (img.px[q] > 16 && img.px[q] < 240);
              clear = clear || img.px[q] < 128;
            }
            const bool grey = gf <= 3;  // I4, I8, IA4, IA8 on the disc
            unsigned fmtGx;
            Bytes data;
            if (grey && (gf <= 1) && !clear) fmtGx = 1, data = encI8Any(img);
            else if (grey) fmtGx = 3, data = encIa8Any(img);
            else if (!soft) fmtGx = 14, data = encCmpr(padTiles(img, 8, 8));
            else if (!fallback) fmtGx = 6, data = encRgba8(img);
            else fmtGx = 5, data = encRgb5a3(img);
            static const char *kName[] = {"I4", "I8", "IA4", "IA8", "?", "RGB5A3", "RGBA8", "?", "?", "?", "?", "?", "?",
                                          "?", "CMPR"};
            pad(tpl);
            const std::size_t hd = tpl.size();
            tpl.resize(hd + 0x24, 0);
            pad(tpl);
            const std::size_t at = tpl.size();
            tpl.insert(tpl.end(), data.begin(), data.end());
            set32(tpl, 12 + k * 8, std::uint32_t(hd)), set32(tpl, 16 + k * 8, 0);
            // header: height, width, format, data, then the disc's wrap S/T, filters, LOD bias and edge LOD; one level
            std::copy(g.begin() + long(gho), g.begin() + long(gho + 0x24), tpl.begin() + long(hd));
            tpl[hd] = std::uint8_t(h >> 8), tpl[hd + 1] = std::uint8_t(h), tpl[hd + 2] = std::uint8_t(w >> 8),
            tpl[hd + 3] = std::uint8_t(w);
            set32(tpl, hd + 4, fmtGx), set32(tpl, hd + 8, std::uint32_t(at));
            tpl[hd + 0x21] = 0, tpl[hd + 0x22] = 0;  // min and max LOD: the one level
            if (be32(tpl, hd + 0x10) > 1) set32(tpl, hd + 0x10, 1);  // a mipmap filter without mipmaps: linear
            if (k == 0) detail += fmt("  id %3u: %u x %ux%u -> %dx%d %s", t.id, n, gw, gh, w, h, kName[fmtGx]);
          }
          bytesNew += tpl.size();
          detail += fmt(", %zu bytes\n", tpl.size());
          (void) base;
          bank.insert(bank.end(), tpl.begin(), tpl.end());
        }
        pad(bank);
        const std::uint32_t ofsAnm = be32(g, 0x1C);
        set32(bank, 0x1C, std::uint32_t(bank.size()));
        bank.insert(bank.end(), g.begin() + long(ofsAnm), g.end());
        std::vector<Bytes> entries;
        for (std::size_t e = 0; e < gc.count(); ++e) entries.push_back(e == kBank ? bank : gc.entry(e));
        const Bytes body = buildBody(entries, gc.types);
        if (body.size() > kCoreMax && !(scale == 1.0 && fallback == 1)) continue;
        if (body.size() > kCoreMax) fail(fmt("the core is too large even at the disc's sizes (%zu bytes)", body.size()));
        result = buildArchive(gc, body);
        log += detail;
        log += fmt("cockpit textures: %zu of %zu from the pack, at %.1f times the disc's size%s (%zu bytes of pictures)\n",
                   taken, gt.size(), scale, fallback ? ", the coloured ones as RGB5A3" : "", bytesNew);
        log += fmt("etc/core.das: %zu bytes, data part %zu (the disc's %zu; a core over %u bytes is read to the larger "
                   "place, at most %zu)\n", result.size(), body.size(), gc.body.size(), 0x234000u, kCoreMax);
        return true;
      }
    }
    fail("the core does not fit");
  } catch (const std::exception &e) {
    if (why) *why = e.what();
    return false;
  }
  return false;
}

bool IsLfs(const Bytes &data) { return data.size() >= 4 && std::memcmp(data.data(), "RDLX", 4) == 0; }

Bytes UnpackLfs(const Bytes &data) {
  if (!IsLfs(data)) fail("not an .lfs file");
  const std::uint32_t total = le32(data, 8), count = le32(data, 16);
  Bytes out;
  out.reserve(total);
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::uint32_t sizes = le32(data, 20 + i * 8), off = le32(data, 24 + i * 8);
    const std::size_t csize = sizes & 0xFFFF, usize = (sizes >> 16) ? (sizes >> 16) : 0x10000;
    const std::size_t start = std::size_t(off) + 0xF + 4;
    if (csize == usize) {
      if (start + usize > data.size()) fail("lfs: truncated");
      out.insert(out.end(), data.begin() + long(start), data.begin() + long(start + usize));
      continue;
    }
    const Bytes c = xmemDecompress(data, start, start + csize, usize);
    out.insert(out.end(), c.begin(), c.end());
  }
  if (out.size() != total) fail("lfs: unpacked " + std::to_string(out.size()) + " bytes, the header says " +
                                std::to_string(total));
  return out;
}

// ---- the model editor's pictures (studio_convert.h PaintEdit)

std::vector<std::uint8_t> PaintPixels(const std::vector<std::uint8_t> &rgba, int width, int height, const PaintEdit &e) {
  Rgba base;
  if (!e.replace.empty() && e.replaceWidth > 0 && e.replaceHeight > 0 &&
      e.replace.size() >= std::size_t(e.replaceWidth) * std::size_t(e.replaceHeight) * 4) {
    Rgba pic;
    pic.w = e.replaceWidth, pic.h = e.replaceHeight, pic.px = e.replace;
    pic.px.resize(std::size_t(pic.w) * std::size_t(pic.h) * 4);
    base = resize(pic, width, height);
  } else {
    base.w = width, base.h = height, base.px = rgba;
  }
  std::vector<std::uint8_t> out = std::move(base.px);
  out.resize(std::size_t(width) * std::size_t(height) * 4, 0);
  // the colours: the hue turned and the saturation scaled in YIQ (I and Q round the grey axis), then the brightness
  // and the contrast round the middle grey
  const bool colour = e.hue != 0 || e.saturation != 1 || e.brightness != 1 || e.contrast != 1;
  if (colour) {
    const double a = e.hue * M_PI / 180.0, cs = std::cos(a) * e.saturation, sn = std::sin(a) * e.saturation;
    auto clip = [](double v) { return std::uint8_t(std::max(0.0, std::min(255.0, v + 0.5))); };
    for (std::size_t i = 0; i + 3 < out.size(); i += 4) {
      const double r = out[i], g = out[i + 1], b = out[i + 2];
      const double y = 0.299 * r + 0.587 * g + 0.114 * b;
      const double ci = 0.596 * r - 0.274 * g - 0.322 * b, cq = 0.211 * r - 0.523 * g + 0.312 * b;
      const double i2 = ci * cs - cq * sn, q2 = ci * sn + cq * cs;
      double rr = y + 0.956 * i2 + 0.621 * q2, gg = y - 0.272 * i2 - 0.647 * q2, bb = y - 1.106 * i2 + 1.703 * q2;
      rr = (rr * e.brightness - 128.0) * e.contrast + 128.0;
      gg = (gg * e.brightness - 128.0) * e.contrast + 128.0;
      bb = (bb * e.brightness - 128.0) * e.contrast + 128.0;
      out[i] = clip(rr), out[i + 1] = clip(gg), out[i + 2] = clip(bb);
    }
  }
  // the brush over it (its alpha how much of its colour; the picture's own alpha kept)
  if (e.brush.size() == out.size())
    for (std::size_t i = 0; i + 3 < out.size(); i += 4) {
      const unsigned k = e.brush[i + 3];
      if (!k) continue;
      for (int c = 0; c < 3; ++c)
        out[i + std::size_t(c)] = std::uint8_t((out[i + std::size_t(c)] * (255 - k) + e.brush[i + std::size_t(c)] * k + 127) / 255);
    }
  return out;
}

namespace {
// GX RGB565 (4): 4x4 tiles of 16 bits
Bytes encRgb565Any(const Rgba &in) {
  const Rgba img = padTiles(in);
  Bytes out;
  for (int by = 0; by < img.h; by += 4)
    for (int bx = 0; bx < img.w; bx += 4)
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
          const unsigned c = c565(&img.px[(std::size_t(by + y) * std::size_t(img.w) + std::size_t(bx + x)) * 4]);
          out.push_back(std::uint8_t(c >> 8)), out.push_back(std::uint8_t(c));
        }
  return out;
}
// one level of a picture in a GX format the Studio writes (empty: one it does not)
Bytes encodeLevel(unsigned format, const Rgba &img) {
  switch (format) {
    case 0x1: return encI8Any(img);
    case 0x3: return encIa8Any(img);
    case 0x4: return encRgb565Any(img);
    case 0x5: return encRgb5a3(img);
    case 0x6: return encRgba8(img);
    case 0xE: return encCmpr(padTiles(img, 8, 8));
    default: return {};
  }
}
const char *formatName(unsigned f) {
  switch (f) {
    case 0x0: return "I4"; case 0x1: return "I8"; case 0x2: return "IA4"; case 0x3: return "IA8"; case 0x4: return "RGB565";
    case 0x5: return "RGB5A3"; case 0x6: return "RGBA8"; case 0x8: return "C4"; case 0x9: return "C8"; case 0xE: return "CMPR";
    default: return "?";
  }
}
}  // namespace

namespace {
// The archive as it is, or, when a picture about to be repainted shares its data with another (buildTplFrom), with a
// copy of its own (defined with the pieces below)
Bytes withOwnPictures(const Bytes &archive, const std::vector<PaintEdit> &edits);
}  // namespace

bool PaintSave(const Bytes &archive, const std::vector<PaintEdit> &edits, Bytes &out, std::string &log, std::string *why) {
  try {
    const Bytes base = withOwnPictures(archive, edits);
    const Archive a(base, true);
    out = base;
    const std::size_t body = a.parts[0].off;
    auto entryAt = [&](unsigned i) -> std::size_t {
      if (i >= a.count()) fail("entry " + std::to_string(i) + " is not in the archive");
      return body + a.offsets[i];
    };
    std::size_t pictures = 0, matte = 0;
    for (const auto &e : edits) {
      if (!e.changes()) continue;
      const Bytes tpl = a.entry(e.tpl);
      if (tpl.size() < 12 || be32(tpl, 0) != 0x0020AF30) fail("entry " + std::to_string(e.tpl) + " is not a TPL");
      const std::uint32_t n = be32(tpl, 4), table = be32(tpl, 8);
      if (e.image >= n) fail("picture " + std::to_string(e.image) + " is not in entry " + std::to_string(e.tpl));
      const std::uint32_t ih = be32(tpl, table + e.image * 8), ph = be32(tpl, table + e.image * 8 + 4);
      if (!ih || ih + 0x24 > tpl.size()) fail("picture " + std::to_string(e.image) + " has no header");
      const unsigned h = be16(tpl, ih), w = be16(tpl, ih + 2), f = be32(tpl, ih + 4), at = be32(tpl, ih + 8);
      const bool pixels = e.hue != 0 || e.saturation != 1 || e.brightness != 1 || e.contrast != 1 || !e.replace.empty() ||
                          !e.brush.empty();
      if (pixels) {
        if (ph) fail("picture " + std::to_string(e.image) + " has a colour palette (" + formatName(f) + "): not editable here");
        const unsigned levels = tpl[ih + 0x22] > tpl[ih + 0x21] ? tpl[ih + 0x22] + 1u : 1u;
        const re4::Texture t = re4::DecodeTpl(tpl, e.image);
        if (t.width != w || t.height != h || t.rgba.size() != std::size_t(w) * h * 4)
          fail("picture " + std::to_string(e.image) + " cannot be read");
        Rgba img;
        img.w = int(w), img.h = int(h), img.px = PaintPixels(t.rgba, int(w), int(h), e);
        Bytes data;
        unsigned lw = w, lh = h;
        for (unsigned l = 0; l < levels; ++l) {
          const Bytes level = encodeLevel(f, l == 0 ? img : resize(img, int(lw), int(lh)));
          if (level.empty()) fail(std::string("picture ") + std::to_string(e.image) + " is " + formatName(f) +
                                  ", a format the Studio does not write");
          data.insert(data.end(), level.begin(), level.end());
          lw = std::max(1u, lw / 2), lh = std::max(1u, lh / 2);
        }
        if (data.size() != gxImageBytes(tpl, ih) || at + data.size() > tpl.size())
          fail("picture " + std::to_string(e.image) + ": " + std::to_string(data.size()) + " bytes, its place " +
               std::to_string(gxImageBytes(tpl, ih)));
        std::copy(data.begin(), data.end(), out.begin() + long(entryAt(e.tpl) + at));
        ++pictures;
        log += fmt("picture %u of entry %u (%ux%u %s, %u levels) written\n", e.image, e.tpl, w, h, formatName(f), levels);
      }
      if (e.matte) {
        std::size_t parts = 0;
        for (unsigned bin : e.bins) {
          const Bytes m = a.entry(bin);
          if (m.size() < 0x60) continue;
          std::size_t p = be32(m, 0x1C);
          const unsigned count = be16(m, 0x1A);
          for (unsigned i = 0; i < count && p + 0x20 <= m.size(); ++i) {
            // (skin_tailor.py bulk --matte) drawn without the second texture: flag bits 0..1 off, no second texture
            if (m[p + 0xC] == e.image && ((m[p + 0xB] & 3) || m[p + 0xD] != 0xFF)) {
              const std::size_t q = entryAt(bin) + p;
              out[q + 0xB] = std::uint8_t(out[q + 0xB] & ~3u), out[q + 0xD] = 0xFF;
              ++parts;
            }
            p += 0x20 + be32(m, p + 0x18);
          }
        }
        matte += parts;
        log += fmt("picture %u of entry %u: %zu parts without their shine\n", e.image, e.tpl, parts);
      }
    }
    log += fmt("%zu pictures written, %zu parts made matte\n", pictures, matte);
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

// ---- the model editor's pieces (studio_convert.h PieceHide / PieceTake)

namespace {
// a model's part headers (offset of each)
std::vector<std::size_t> modelParts(const Bytes &m) {
  std::vector<std::size_t> out;
  if (m.size() < 0x60) return out;
  std::size_t p = be32(m, 0x1C);
  const unsigned n = be16(m, 0x1A);
  for (unsigned i = 0; i < n && p + 0x20 <= m.size(); ++i) {
    out.push_back(p);
    p += 0x20 + be32(m, p + 0x18);
  }
  return out;
}
bool partEmpty(const Bytes &m, std::size_t p) {
  const std::size_t size = be32(m, p + 0x18);
  for (std::size_t i = p + 0x20; i < p + 0x20 + size && i < m.size(); ++i)
    if (m[i]) return false;
  return true;
}
// a TPL's images: (header 0x24 bytes, data with its levels)
std::vector<std::pair<Bytes, Bytes>> tplImages(const Bytes &tpl) {
  if (tpl.size() < 12 || be32(tpl, 0) != 0x0020AF30) fail("not a TPL");
  std::vector<std::pair<Bytes, Bytes>> out;
  const std::uint32_t n = be32(tpl, 4), table = be32(tpl, 8);
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::uint32_t ih = be32(tpl, table + i * 8), ph = be32(tpl, table + i * 8 + 4);
    if (!ih || ih + 0x24 > tpl.size()) fail("a TPL image without its header");
    if (ph) fail("a TPL image with a colour palette");
    const std::size_t at = be32(tpl, ih + 8), len = gxImageBytes(tpl, ih);
    if (at + len > tpl.size()) fail("a TPL image runs past its file");
    out.push_back({Bytes(tpl.begin() + long(ih), tpl.begin() + long(ih + 0x24)),
                   Bytes(tpl.begin() + long(at), tpl.begin() + long(at + len))});
  }
  return out;
}
// Pictures with the very same data are stored once, their headers pointing at it (the pieces PieceSplit makes of one
// picture would hold it several times otherwise); `own`: these get theirs alone (about to be painted).
Bytes buildTplFrom(const std::vector<std::pair<Bytes, Bytes>> &images, const std::set<unsigned> &own = {}) {
  const std::size_t n = images.size(), head = 12 + n * 8;
  std::map<Bytes, std::uint32_t> stored;  // data → where
  Bytes out(align(head + n * 0x24, 32), 0);
  set32(out, 0, 0x0020AF30), set32(out, 4, std::uint32_t(n)), set32(out, 8, 12);
  for (std::size_t i = 0; i < n; ++i) {
    pad(out);
    set32(out, 12 + i * 8, std::uint32_t(head + i * 0x24)), set32(out, 16 + i * 8, 0);
    std::copy(images[i].first.begin(), images[i].first.end(), out.begin() + long(head + i * 0x24));
    if (!own.count(unsigned(i))) {
      const auto [it, fresh] = stored.emplace(images[i].second, std::uint32_t(out.size()));
      if (!fresh) {
        set32(out, head + i * 0x24 + 8, it->second);
        continue;
      }
    }
    set32(out, head + i * 0x24 + 8, std::uint32_t(out.size()));
    out.insert(out.end(), images[i].second.begin(), images[i].second.end());
  }
  pad(out);
  return out;
}
Bytes rebuilt(const Archive &a, const std::vector<Bytes> &entries) { return buildArchive(a, buildBody(entries, a.types)); }

Bytes withOwnPictures(const Bytes &archive, const std::vector<PaintEdit> &edits) {
  const Archive a(archive, true);
  std::map<unsigned, std::set<unsigned>> alone;  // palette → its pictures that need a copy
  for (const auto &e : edits) {
    if (!e.changes() || e.tpl >= a.count()) continue;
    const Bytes tpl = a.entry(e.tpl);
    if (tpl.size() < 12 || be32(tpl, 0) != 0x0020AF30) continue;
    const std::uint32_t n = be32(tpl, 4), table = be32(tpl, 8);
    auto dataOf = [&](std::uint32_t i) { return be32(tpl, be32(tpl, table + i * 8) + 8); };
    if (e.image >= n) continue;
    for (std::uint32_t i = 0; i < n; ++i)
      if (i != e.image && dataOf(i) == dataOf(e.image)) alone[e.tpl].insert(e.image);
  }
  if (alone.empty()) return archive;
  std::vector<Bytes> entries;
  for (std::size_t i = 0; i < a.count(); ++i) entries.push_back(a.entry(i));
  for (const auto &[t, images] : alone) entries[t] = buildTplFrom(tplImages(entries[t]), images);
  return rebuilt(a, entries);
}
}  // namespace

std::vector<std::pair<unsigned, unsigned>> ModelColours(const Bytes &model) {
  std::map<unsigned, unsigned> by;
  for (auto p : modelParts(model))
    if (!partEmpty(model, p)) ++by[model[p + 0xC]];
  return {by.begin(), by.end()};
}

bool PieceHide(const Bytes &archive, unsigned entry, const std::set<unsigned> &colours, Bytes &out, std::string &log,
               std::string *why) {
  try {
    const Archive a(archive, true);
    if (entry >= a.count() || a.entry(entry).size() < 0x60) fail("entry " + std::to_string(entry) + " is not a model");
    out = archive;
    const std::size_t at = a.parts[0].off + a.offsets[entry];
    const Bytes m = a.entry(entry);
    std::size_t n = 0;
    for (auto p : modelParts(m)) {
      if (!colours.count(m[p + 0xC])) continue;
      std::fill(out.begin() + long(at + p + 0x20), out.begin() + long(at + p + 0x20 + be32(m, p + 0x18)), 0);
      ++n;
    }
    log += fmt("entry %u: %zu parts emptied\n", entry, n);
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

namespace {
constexpr unsigned kHandTpl = 13, kHandFirst = 14, kHandLast = 21;  // PL_ARC 0x11, 0x12..0x19
void leonHands(const Archive &a, const char *which) {
  auto isTpl = [](const Bytes &b) { return b.size() >= 12 && be32(b, 0) == 0x0020AF30; };
  if (a.count() <= kHandLast || !isTpl(a.entry(kHandTpl)))
    fail(fmt("%s is not one of Leon's outfits (no hand palette at entry %u)", which, kHandTpl));
  bool any = false;
  for (unsigned e = kHandFirst; e <= kHandLast; ++e) any = any || a.entry(e).size() >= 0x60;
  if (!any) fail(fmt("%s has no hands (entries %u..%u)", which, kHandFirst, kHandLast));
}
}  // namespace

bool HandsTake(const Bytes &target, const Bytes &source, Bytes &out, std::string &log, std::string *why) {
  try {
    const Archive tgt(target, true), src(source, true);
    leonHands(tgt, "the outfit");
    leonHands(src, "the source");
    std::vector<Bytes> entries;
    std::size_t n = 0;
    for (std::size_t e = 0; e < tgt.count(); ++e) {
      if (e == kHandTpl || (e >= kHandFirst && e <= kHandLast)) {
        entries.push_back(src.entry(e));
        if (e != kHandTpl && src.entry(e).size() >= 0x60) ++n;
      } else {
        entries.push_back(tgt.entry(e));
      }
    }
    out = rebuilt(tgt, entries);
    log += fmt("the hands: %zu models (entries %u..%u) and their palette (entry %u) from the source\n", n, kHandFirst,
               kHandLast, kHandTpl);
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool HandsHide(const Bytes &target, Bytes &out, std::string &log, std::string *why) {
  try {
    const Archive a(target, true);
    leonHands(a, "the outfit");
    out = target;
    std::size_t n = 0;
    for (unsigned e = kHandFirst; e <= kHandLast; ++e) {
      const Bytes m = a.entry(e);
      if (m.size() < 0x60) continue;
      const std::size_t at = a.parts[0].off + a.offsets[e];
      for (auto p : modelParts(m)) {
        std::fill(out.begin() + long(at + p + 0x20), out.begin() + long(at + p + 0x20 + be32(m, p + 0x18)), 0);
        ++n;
      }
    }
    log += fmt("the hands: %zu parts of entries %u..%u emptied (the body's own hands stay)\n", n, kHandFirst,
               kHandLast);
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool PieceTake(const Bytes &target, const Bytes &srcModel, const Bytes &srcPalette, const std::set<unsigned> &only,
               unsigned into, unsigned intoTpl, Bytes &out, std::string &log, std::string *why) {
  try {
    const Archive tgt(target, true);
    auto isTpl = [](const Bytes &b) { return b.size() >= 12 && be32(b, 0) == 0x0020AF30; };
    auto what = [](const Archive &a, unsigned i) {
      return i < a.count() ? fmt("entry %u (\"%s\", %zu bytes, of %zu)", i, a.kind(i).c_str(), a.entry(i).size(), a.count())
                           : fmt("entry %u (the archive has %zu)", i, a.count());
    };
    if (srcModel.size() < 0x60) fail(fmt("the piece taken is not a model (%zu bytes)", srcModel.size()));
    if (!isTpl(srcPalette)) fail(fmt("the piece's palette is not a TPL (%zu bytes)", srcPalette.size()));
    if (into >= tgt.count() || tgt.entry(into).size() < 0x60) fail("the place it goes to is not a model: " + what(tgt, into));
    if (intoTpl >= tgt.count() || !isTpl(tgt.entry(intoTpl))) fail("the place's palette is not a TPL: " + what(tgt, intoTpl));
    Bytes model = srcModel;
    const Bytes old = tgt.entry(into);
    if (old.size() >= 0x60) {  // Leon's models: 117 to 119 bones, alike as far as the shorter goes
      const auto a = gcBoneRecords(old), b = gcBoneRecords(model);
      for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        if (a[i][0] != b[i][0] || a[i][1] != b[i][1])
          fail(fmt("the piece's bone %zu is not the outfit's (another skeleton)", i));
    }
    // the parts kept (the others emptied, as skin_graft.py --only-mats)
    if (!only.empty())
      for (auto p : modelParts(model))
        if (!only.count(model[p + 0xC]))
          std::fill(model.begin() + long(p + 0x20), model.begin() + long(p + 0x20 + be32(model, p + 0x18)), 0);
    const auto srcImages = tplImages(srcPalette);
    auto images = tplImages(tgt.entry(intoTpl));
    const std::size_t first = images.size();
    std::map<unsigned, unsigned> used;
    std::size_t parts = 0;
    for (auto p : modelParts(model)) {
      if (partEmpty(model, p)) continue;
      ++parts;
      std::vector<std::size_t> fields{0xC, 0xD, 0xE};
      if (model[p + 0xB] & 0x10) fields.push_back(0x17);
      for (auto f : fields) {
        const unsigned t = model[p + f];
        if (t == 0xFF) continue;
        if (t >= srcImages.size()) fail(fmt("a part draws picture %u, its palette has %zu", t, srcImages.size()));
        auto it = used.find(t);
        if (it == used.end()) it = used.emplace(t, unsigned(first + used.size())).first;
        model[p + f] = std::uint8_t(it->second);
      }
    }
    if (first + used.size() > 0xFF) fail("the palette would hold more than 254 pictures");
    // the new pictures in the order of their numbers
    std::vector<std::pair<unsigned, unsigned>> bySlot;
    for (const auto &[t, slot] : used) bySlot.push_back({slot, t});
    std::sort(bySlot.begin(), bySlot.end());
    for (const auto &[slot, t] : bySlot) images.push_back(srcImages[t]);
    set32(model, 0x24, std::uint32_t(images.size()));  // nTex: the palette's count
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < tgt.count(); ++i) entries.push_back(tgt.entry(i));
    entries[into] = model;
    entries[intoTpl] = buildTplFrom(images);
    out = rebuilt(tgt, entries);
    log += fmt("the piece (%zu parts, %zu pictures) as entry %u, its pictures %zu..%zu of palette %u\n", parts,
               used.size(), into, first, images.size() - 1, intoTpl);
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

namespace {
// a disc model read back as triangles by colour picture (its own numbers, `remap` applied), with per corner the
// position, normal, uv and weights; the parts' header bytes per colour (flags and the other textures)
struct ReadBack {
  std::map<unsigned, std::vector<std::array<unsigned, 3>>> byMat;
  std::vector<V3> P, N;
  std::vector<std::array<double, 2>> uv;
  std::vector<Weight> W;
  std::map<unsigned, std::array<std::uint8_t, 32>> header;
  std::vector<V3> J;  // the joints in the bind pose
  std::vector<std::map<unsigned, V3>> shapes;  // the face's: how far each corner goes (mm)
};
// `rb` as a model on the skeleton and the settings of `body`, with the parts' flags and the face's shapes
Bytes modelOf(const Bytes &body, const ReadBack &rb, std::size_t pictures, std::string *stats = nullptr);

// how far along an arm a corner lies: -1 not on an arm (its arm bones less than half its weight); 0 the shoulder,
// 1 the elbow, 2 the wrist, above 2 the hand (Leon: upper arm 6/7 → 8, forearm 8/9 → 10, hand 10 and fingers 34..48;
// the left 12/13 → 14, 14/15 → 16, 16 and 49..63)
double armAt(const std::vector<V3> &J, const Weight &w, const V3 &p) {
  int right = 0, left = 0;
  for (const auto &[b, r] : w) {
    if ((b >= 6 && b <= 10) || (b >= 34 && b <= 48)) right += r;
    if ((b >= 12 && b <= 16) || (b >= 49 && b <= 63)) left += r;
  }
  if (std::max(right, left) < 50 || J.size() < 17) return -1;
  const bool r = right >= left;
  const V3 sh = J[r ? 7 : 13], el = J[r ? 8 : 14], wr = J[r ? 10 : 16];
  auto along = [&](V3 a, V3 b, double &d) {
    const V3 ab{b.x - a.x, b.y - a.y, b.z - a.z}, ap{p.x - a.x, p.y - a.y, p.z - a.z};
    const double l2 = ab.x * ab.x + ab.y * ab.y + ab.z * ab.z;
    const double t = l2 > 1e-9 ? (ap.x * ab.x + ap.y * ab.y + ap.z * ab.z) / l2 : 0.0;
    const double tc = std::max(0.0, std::min(1.0, t));
    const V3 c{a.x + ab.x * tc - p.x, a.y + ab.y * tc - p.y, a.z + ab.z * tc - p.z};
    d = c.x * c.x + c.y * c.y + c.z * c.z;
    return t;
  };
  double d1 = 0, d2 = 0;
  const double t1 = along(sh, el, d1), t2 = along(el, wr, d2);
  if (d1 <= d2) return std::max(0.0, std::min(1.0, t1));
  return 1.0 + std::max(0.0, t2);
}
void readBack(const Bytes &model, const std::map<unsigned, unsigned> *remap, bool keepEmpty, ReadBack &rb) {
  const re4::SkinnedModel sm(model);
  const auto &m = sm.mesh;
  if (rb.J.empty()) {
    rb.J.assign(m.joints.size(), V3{0, 0, 0});
    for (std::size_t b = 0; b < m.joints.size(); ++b) {
      V3 at{m.joints[b].center[0], m.joints[b].center[1], m.joints[b].center[2]};
      if (m.joints[b].parent < b) at = {at.x + rb.J[m.joints[b].parent].x, at.y + rb.J[m.joints[b].parent].y,
                                        at.z + rb.J[m.joints[b].parent].z};
      rb.J[b] = at;
    }
  }
  std::vector<Weight> wOf(sm.weights.size());
  for (std::size_t i = 0; i < sm.weights.size(); ++i) {
    const auto &w = sm.weights[i];
    int given = 0;
    for (unsigned j = 0; j < w.count; ++j) {
      const int r = j + 1 == w.count ? 100 - given : int(std::lround(w.rates[j] * 100.0));
      if (r <= 0) continue;
      wOf[i].push_back({int(w.joints[j]), r});
      given += r;
    }
  }
  // the face's shapes by position ("the count, then offset and count each, then position, x, y, z")
  std::vector<std::map<unsigned, V3>> moves;
  if (const std::uint32_t at = be32(model, 0x2C)) {
    const std::uint32_t n = be32(model, at);
    if (n > 256) fail("a face with more shapes than the game knows");
    const double step = 1.0 / double(1 << model.at(0x28));
    for (std::uint32_t k = 0; k < n; ++k) {
      const std::uint32_t ofs = be32(model, at + 4 + k * 8), cnt = be32(model, at + 8 + k * 8);
      if (at + 4 + std::size_t(ofs) + std::size_t(cnt) * 8 > model.size()) fail("a face shape runs past its model");
      moves.emplace_back();
      for (std::uint32_t j = 0; j < cnt; ++j) {
        const std::size_t q = at + 4 + ofs + std::size_t(j) * 8;
        auto c = [&](std::size_t i) { return double(std::int16_t(be16(model, q + i))) * step; };
        moves.back()[be16(model, q)] = V3{c(2), c(4), c(6)};
      }
    }
    if (rb.shapes.size() < moves.size()) rb.shapes.resize(moves.size());
  }
  for (const auto &pr : m.primitives) {
    if (pr.displayList >= m.materialHeaders.size()) continue;
    auto head = m.materialHeaders[pr.displayList];
    unsigned colour = head[12];
    if (remap) {
      auto it = remap->find(colour);
      if (it == remap->end()) continue;  // a part not taken
      colour = it->second;
      for (std::size_t f : {std::size_t(0xD), std::size_t(0xE), std::size_t(0x17)}) {
        if (f == 0x17 && !(head[0xB] & 0x10)) continue;
        if (head[f] == 0xFF) continue;
        auto jt = remap->find(head[f]);
        head[f] = jt == remap->end() ? 0xFF : std::uint8_t(jt->second);
      }
      head[12] = std::uint8_t(colour);
    }
    (void) keepEmpty;
    rb.header.emplace(colour, head);
    auto &list = rb.byMat[colour];
    for (const auto &t : pr.triangles) {
      std::array<unsigned, 3> tri{};
      for (int k = 0; k < 3; ++k) {
        const auto &ref = pr.vertices.at(t[std::size_t(k)]);
        const auto &p = m.positions.at(ref.position);
        V3 n{0, 1, 0};
        if (ref.normal < m.normals.size()) n = {m.normals[ref.normal][0], m.normals[ref.normal][1], m.normals[ref.normal][2]};
        std::array<double, 2> u{0, 0};
        if (ref.texcoord < m.texcoords.size()) u = {m.texcoords[ref.texcoord][0], m.texcoords[ref.texcoord][1]};
        tri[std::size_t(k)] = unsigned(rb.P.size());
        for (std::size_t sh = 0; sh < moves.size(); ++sh)
          if (const auto it = moves[sh].find(ref.position); it != moves[sh].end())
            rb.shapes[sh][unsigned(rb.P.size())] = it->second;
        rb.P.push_back({p[0], p[1], p[2]}), rb.N.push_back(n), rb.uv.push_back(u);
        rb.W.push_back(ref.position < sm.positionWeights.size() ? wOf[sm.positionWeights[ref.position]] : Weight{{0, 100}});
      }
      list.push_back(tri);
    }
  }
}
}  // namespace

bool PieceAdd(const Bytes &target, const Bytes &srcModel, const Bytes &srcPalette, const std::set<unsigned> &only,
              unsigned into, unsigned intoTpl, Bytes &out, std::string &log, std::string *why, bool armsOnly) {
  try {
    const Archive tgt(target, true);
    auto isTpl = [](const Bytes &b) { return b.size() >= 12 && be32(b, 0) == 0x0020AF30; };
    if (srcModel.size() < 0x60) fail(fmt("the piece taken is not a model (%zu bytes)", srcModel.size()));
    if (!isTpl(srcPalette)) fail(fmt("the piece's palette is not a TPL (%zu bytes)", srcPalette.size()));
    if (into >= tgt.count() || tgt.entry(into).size() < 0x60) fail("the place it goes to is not a model");
    if (intoTpl >= tgt.count() || !isTpl(tgt.entry(intoTpl))) fail("the place's palette is not a TPL");
    const Bytes old = tgt.entry(into), piece = srcModel;
    // Leon's models have 117 to 119 bones, the same ones as far as the shorter goes (his jacket 117, his body 119):
    // the model is built on the longer skeleton
    const bool pieceLonger = piece[0x19] > old[0x19];
    {
      const auto a = gcBoneRecords(old), b = gcBoneRecords(piece);
      for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        if (a[i][0] != b[i][0] || a[i][1] != b[i][1])
          fail(fmt("the piece's bone %zu is not the outfit's (another skeleton)", i));
    }
    // the source's pictures its parts use, appended to the place's palette
    const auto srcImages = tplImages(srcPalette);
    auto images = tplImages(tgt.entry(intoTpl));
    const std::size_t first = images.size();
    std::map<unsigned, unsigned> used;
    for (auto p : modelParts(piece)) {
      if (partEmpty(piece, p)) continue;
      if (!only.empty() && !only.count(piece[p + 0xC])) continue;
      std::vector<std::size_t> fields{0xC, 0xD, 0xE};
      if (piece[p + 0xB] & 0x10) fields.push_back(0x17);
      for (auto f : fields) {
        const unsigned t = piece[p + f];
        if (t == 0xFF || used.count(t)) continue;
        if (t >= srcImages.size()) fail(fmt("a part draws picture %u, its palette has %zu", t, srcImages.size()));
        used.emplace(t, unsigned(first + used.size()));
      }
    }
    if (used.empty()) fail("no part of the piece was picked");
    if (first + used.size() > 0xFF) fail("the palette would hold more than 254 pictures");
    std::vector<std::pair<unsigned, unsigned>> bySlot;
    for (const auto &[t, slot] : used) bySlot.push_back({slot, t});
    std::sort(bySlot.begin(), bySlot.end());
    for (const auto &[slot, t] : bySlot) images.push_back(srcImages[t]);
    // only the colour pictures picked are drawn: the map of the source's parts to keep
    std::map<unsigned, unsigned> remap;
    for (const auto &[t, slot] : used) remap[t] = slot;
    std::map<unsigned, unsigned> keepColours;
    for (auto p : modelParts(piece))
      if (!partEmpty(piece, p) && (only.empty() || only.count(piece[p + 0xC]))) keepColours[piece[p + 0xC]] = used.at(piece[p + 0xC]);
    // both read back: what the place draws (a folded model: nothing) and the piece's parts
    ReadBack rb;
    const bool folded = old.size() > 0x29 && old[0x29] == 0xF0;
    if (!folded) readBack(old, nullptr, false, rb);
    const std::size_t had = rb.P.size();
    {
      // the piece with the other textures of its parts renumbered too
      std::map<unsigned, unsigned> all = remap;
      ReadBack pr;
      readBack(piece, &all, false, pr);
      for (auto &[c, list] : pr.byMat) {
        if (!std::any_of(keepColours.begin(), keepColours.end(), [&](const auto &kv) { return kv.second == c; })) continue;
        auto &dst = rb.byMat[c];
        const unsigned base = unsigned(rb.P.size());
        for (auto t : list) {
          if (armsOnly && std::any_of(t.begin(), t.end(), [&](unsigned v) { return armAt(pr.J, pr.W[v], pr.P[v]) < 0; }))
            continue;
          dst.push_back({t[0] + base, t[1] + base, t[2] + base});
        }
        if (dst.empty()) rb.byMat.erase(c);
        // the corners of this colour only (the others' are left behind unused: the model is built from the lists)
        if (!rb.header.count(c)) rb.header[c] = pr.header[c];
        rb.P.insert(rb.P.end(), pr.P.begin(), pr.P.end());
        rb.N.insert(rb.N.end(), pr.N.begin(), pr.N.end());
        rb.uv.insert(rb.uv.end(), pr.uv.begin(), pr.uv.end());
        rb.W.insert(rb.W.end(), pr.W.begin(), pr.W.end());
        if (rb.shapes.size() < pr.shapes.size()) rb.shapes.resize(pr.shapes.size());
        for (std::size_t sh = 0; sh < pr.shapes.size(); ++sh)
          for (const auto &[v, d] : pr.shapes[sh]) rb.shapes[sh][v + base] = d;
      }
    }
    if (armsOnly && rb.P.size() == had) fail("the parts picked have no arms");
    std::size_t corners = 0;
    for (const auto &[c, list] : rb.byMat) corners += list.size() * 3;
    if (corners > kModelCorners)
      fail(fmt("together %zu corners, one model holds %zu: take parts off first (or put the piece in another place)",
               corners, kModelCorners));
    std::map<unsigned, unsigned> matSlot;
    for (const auto &[c, list] : rb.byMat) matSlot[c] = c;
    Bytes body = pieceLonger ? piece : old;
    if (pieceLonger) body[0x29] = old[0x29];
    if (body[0x29] == 0xF0) body[0x29] = 0;
    Converted conv = buildModel(body, rb.byMat, rb.P, rb.N, rb.uv, rb.W, matSlot, images.size(), 2048, &rb.shapes);
    Bytes &model = conv.blob;
    // the parts' own flags and other textures again (the build gives every part the plain header)
    for (auto p : modelParts(model)) {
      auto it = rb.header.find(model[p + 0xC]);
      if (it == rb.header.end()) continue;
      const auto &h = it->second;
      model[p + 0xB] = h[0xB], model[p + 0xD] = h[0xD], model[p + 0xE] = h[0xE], model[p + 0xF] = h[0xF];
      for (std::size_t k = 0x10; k <= 0x17; ++k) model[p + k] = h[k];
    }
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < tgt.count(); ++i) entries.push_back(tgt.entry(i));
    entries[into] = model;
    entries[intoTpl] = buildTplFrom(images);
    out = rebuilt(tgt, entries);
    log += fmt("the piece (%zu pictures) added to entry %u (it had %zu corners%s): %s\n", used.size(), into, had,
               folded ? ", folded: replaced" : "", conv.stats.c_str());
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool WeaponTake(const Bytes &disc, const std::string &name, const Bytes &source, Bytes &out, std::string &log,
                std::string *why) {
  try {
    const Archive tgt(disc, true), src(source, true);
    const auto into = weaponModels(tgt), from = weaponModels(src);
    if (into.empty()) fail(name + " has no weapon model to replace");
    if (from.empty()) fail("the mod's archive has no weapon model");
    // each archive's palette: the TPL nearest its plain model (the one before on a tie), as ConvertReWeapon
    auto palette = [](const Archive &a, std::size_t model) {
      std::size_t best = a.count();
      auto dist = [&](std::size_t e) { return e > model ? 2 * (e - model) : 2 * (model - e) - 1; };
      for (std::size_t e = 0; e < a.count(); ++e)
        if (a.kind(e) == "TPL" && !a.entry(e).empty() && (best == a.count() || dist(e) < dist(best))) best = e;
      if (best == a.count()) fail("an archive without a texture palette");
      return best;
    };
    const std::size_t intoTpl = palette(tgt, into[0]), fromTpl = palette(src, from[0]);
    const Bytes piece = src.entry(from[0]);
    const auto srcImages = tplImages(src.entry(fromTpl));
    auto images = tplImages(tgt.entry(intoTpl));
    const std::size_t first = images.size();
    std::map<unsigned, unsigned> remap;
    for (auto p : modelParts(piece)) {
      if (partEmpty(piece, p)) continue;
      std::vector<std::size_t> fields{0xC, 0xD, 0xE};
      if (piece[p + 0xB] & 0x10) fields.push_back(0x17);
      for (auto f : fields) {
        const unsigned t = piece[p + f];
        if (t == 0xFF || remap.count(t)) continue;
        if (t >= srcImages.size()) {
          if (f == 0xC) fail(fmt("a part draws picture %u, its palette has %zu", t, srcImages.size()));
          continue;
        }
        remap.emplace(t, unsigned(first + remap.size()));
      }
    }
    if (remap.empty()) fail("the mod's weapon model draws nothing");
    if (first + remap.size() > 0xF7) fail("too many pictures for one palette");
    std::vector<std::pair<unsigned, unsigned>> bySlot;
    for (const auto &[t, slot] : remap) bySlot.push_back({slot, t});
    std::sort(bySlot.begin(), bySlot.end());
    for (const auto &[slot, t] : bySlot) images.push_back(srcImages[t]);
    ReadBack rb;
    readBack(piece, &remap, false, rb);

    // Both weapons lie in the hand's space (the disc's: -x the barrel's way, +z up, the origin at the hand); a pistol
    // onto a pistol: the grip's foot on the grip's foot along the barrel, as ConvertReWeapon has it
    const auto theirs = weaponVertices(tgt.entry(into[0]));
    const auto own = weaponVertices(piece);
    if (theirs.empty() || own.empty()) fail("a weapon model without points");
    auto extent = [](const std::vector<WepVert> &v) {
      double lo = 1e30, hi = -1e30;
      for (const auto &p : v) lo = std::min(lo, p.p.x), hi = std::max(hi, p.p.x);
      return std::pair<double, double>{lo, hi};
    };
    const auto [tLo, tHi] = extent(theirs);
    const auto [sLo, sHi] = extent(own);

    // the pieces that move (a slide, a pump, a trigger): each of the mod's bones whole onto the bone of the disc's
    // weapon most of its points lie nearest to
    std::map<int, std::map<int, int>> votes;
    for (std::size_t i = 0; i < own.size(); i += 1 + own.size() / 4000) {
      double best = 1e30;
      int bone = 0;
      for (const auto &g : theirs) {
        const V3 d = g.p - own[i].p;
        const double dd = dot(d, d);
        if (dd < best) best = dd, bone = g.bone;
      }
      ++votes[own[i].bone][bone];
    }
    std::map<int, int> boneOf, size;
    std::string bones;
    int all = 0;
    for (const auto &[b, tally] : votes)
      for (const auto &[to, k] : tally) size[b] += k, all += k;
    for (const auto &[b, tally] : votes) {
      // the gun's body stays on the other's body: a rifle's lay nearest to the other rifle's bolt
      boneOf[b] = b == 0 || size[b] * 2 > all ? 0 :
          std::max_element(tally.begin(), tally.end(), [](const auto &a, const auto &c) { return a.second < c.second; })->first;
      bones += fmt("%s%d -> %d", bones.empty() ? "" : ", ", b, boneOf[b]);
    }
    for (auto &w : rb.W) {
      int heaviest = 0, rate = -1;
      for (const auto &[b, r] : w)
        if (r > rate) rate = r, heaviest = b;
      auto it = boneOf.find(heaviest);
      w = Weight{{it == boneOf.end() ? 0 : it->second, 100}};
    }

    std::size_t corners = 0;
    for (const auto &[c, list] : rb.byMat) corners += list.size() * 3;
    if (corners > kModelCorners) fail(fmt("%zu corners, one model holds %zu", corners, kModelCorners));
    std::map<unsigned, unsigned> matSlot;
    for (const auto &[c, list] : rb.byMat) matSlot[c] = c;
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < tgt.count(); ++i) entries.push_back(tgt.entry(i));
    for (auto e : into) {
      Converted conv = buildModel(tgt.entry(e), rb.byMat, rb.P, rb.N, rb.uv, rb.W, matSlot, images.size(), 2048);
      Bytes &model = conv.blob;
      for (auto p : modelParts(model)) {  // the parts' own flags and other textures again
        auto it = rb.header.find(model[p + 0xC]);
        if (it == rb.header.end()) continue;
        const auto &h = it->second;
        model[p + 0xB] = h[0xB], model[p + 0xD] = h[0xD], model[p + 0xE] = h[0xE], model[p + 0xF] = h[0xF];
        for (std::size_t k = 0x10; k <= 0x17; ++k) model[p + k] = h[k];
      }
    entries[e] = model;
      log += fmt("entry %3zu BIN: %s\n", e, conv.stats.c_str());
    }
    entries[intoTpl] = buildTplFrom(images);
    const Bytes body = buildBody(entries, tgt.types);
    const std::size_t relSize = tgt.rel && tgt.rel < tgt.body.size() ? tgt.body.size() - tgt.rel : 0;
    const std::size_t budget = 0x200000 - 0x1000 - relSize - 0x20;  // as ConvertReWeapon (patch 0987)
    if (body.size() > budget) fail(fmt("too large for the weapon's place (%zu bytes of %zu)", body.size(), budget));
    out = buildArchive(tgt, body);
    log += fmt("%s: the weapon of the other archive (%.0f..%.0f mm along the barrel, this one %.0f..%.0f), %zu pictures, "
               "%zu corners, its pieces on this one's bones: %s; %zu bytes\n", name.c_str(), sLo, sHi, tLo, tHi, remap.size(),
               corners, bones.c_str(), out.size());
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool PieceCut(const Bytes &archive, unsigned entry, const std::set<unsigned> &colours, double from, Bytes &out,
              std::string &log, std::string *why) {
  try {
    const Archive a(archive, true);
    if (entry >= a.count() || a.entry(entry).size() < 0x60) fail("entry " + std::to_string(entry) + " is not a model");
    const Bytes old = a.entry(entry);
    ReadBack rb;
    readBack(old, nullptr, false, rb);
    std::size_t cut = 0, kept = 0;
    for (auto it = rb.byMat.begin(); it != rb.byMat.end();) {
      if (!colours.empty() && !colours.count(it->first)) {
        kept += it->second.size(), ++it;
        continue;
      }
      std::vector<std::array<unsigned, 3>> left;
      for (const auto &t : it->second) {
        int beyond = 0;
        for (unsigned v : t) beyond += armAt(rb.J, rb.W[v], rb.P[v]) > from ? 1 : 0;
        if (beyond >= 2) ++cut;
        else left.push_back(t);
      }
      kept += left.size();
      if (left.empty()) it = rb.byMat.erase(it);
      else it->second = std::move(left), ++it;
    }
    if (!cut) fail("nothing on the arms beyond that point in those parts");
    if (rb.byMat.empty()) fail("that would take the whole model: use Take off");
    std::string stats;
    const Bytes model = modelOf(old, rb, be32(old, 0x24), &stats);
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < a.count(); ++i) entries.push_back(a.entry(i));
    entries[entry] = model;
    out = rebuilt(a, entries);
    log += fmt("model %u: %zu triangles on the arms beyond %.2f cut, %zu kept: %s\n", entry, cut, from, kept,
               stats.c_str());
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool PieceLegs(const Bytes &archive, unsigned entry, const std::set<unsigned> &colours, double from, double feet, Bytes &out,
               std::string &log, std::string *why) {
  try {
    const Archive a(archive, true);
    if (entry >= a.count() || a.entry(entry).size() < 0x60) fail("entry " + std::to_string(entry) + " is not a model");
    const Bytes old = a.entry(entry);
    ReadBack rb;
    readBack(old, nullptr, false, rb);
    if (rb.J.size() < 26) fail("the model has no legs in its skeleton");
    // (thigh, calf, foot, toe: 18..21 the right, 22..25 the left)
    auto side = [](const Weight &w, int first) {
      int all = 0, foot = 0;
      for (const auto &[b, r] : w) {
        if (b >= first && b <= first + 3) all += r;
        if (b == first + 2 || b == first + 3) foot += r;
      }
      return std::pair<int, int>{all, foot};
    };
    // -1 not on a leg; 0 the hip, 1 the knee, 2 the ankle, above it the foot
    auto legAt = [&](unsigned v) {
      const auto r = side(rb.W[v], 18), l = side(rb.W[v], 22);
      const int first = r.first >= l.first ? 18 : 22;
      const auto &s = r.first >= l.first ? r : l;
      if (s.first < 50) return -1.0;
      const V3 hip = rb.J[std::size_t(first)], knee = rb.J[std::size_t(first + 1)], ankle = rb.J[std::size_t(first + 2)];
      const double y = rb.P[v].y;
      const double t = y >= knee.y ? (hip.y - y) / std::max(1.0, hip.y - knee.y) : 1 + (knee.y - y) / std::max(1.0, knee.y - ankle.y);
      return s.second >= 50 ? std::max(2.001, t) : std::max(0.0, t);
    };
    std::size_t cut = 0, kept = 0, moved = 0;
    if (feet < 1) {
      std::set<unsigned> mine;
      for (const auto &[c, list] : rb.byMat)
        if (colours.empty() || colours.count(c))
          for (const auto &t : list) mine.insert(t.begin(), t.end());
      for (unsigned v : mine)
        for (int first : {18, 22}) {
          const int foot = side(rb.W[v], first).second;
          if (!foot) continue;
          const V3 ankle = rb.J[std::size_t(first + 2)], small = ankle + (rb.P[v] - ankle) * feet;
          rb.P[v] = rb.P[v] + (small - rb.P[v]) * (double(foot) / 100), ++moved;
        }
      if (!moved) fail("no feet in those parts");
    } else {
      for (auto it = rb.byMat.begin(); it != rb.byMat.end();) {
        if (!colours.empty() && !colours.count(it->first)) {
          kept += it->second.size(), ++it;
          continue;
        }
        std::vector<std::array<unsigned, 3>> left;
        for (const auto &t : it->second) {
          int beyond = 0;
          for (unsigned v : t) beyond += legAt(v) > from ? 1 : 0;
          if (beyond >= 2) ++cut;
          else left.push_back(t);
        }
        kept += left.size();
        if (left.empty()) it = rb.byMat.erase(it);
        else it->second = std::move(left), ++it;
      }
      if (!cut) fail("nothing on the legs beyond that point in those parts");
      if (rb.byMat.empty()) fail("that would take the whole model: use Take off");
    }
    std::string stats;
    const Bytes model = modelOf(old, rb, be32(old, 0x24), &stats);
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < a.count(); ++i) entries.push_back(a.entry(i));
    entries[entry] = model;
    out = rebuilt(a, entries);
    log += feet < 1 ? fmt("model %u: the feet at %.0f %%, %zu corners: %s\n", entry, feet * 100, moved, stats.c_str())
                    : fmt("model %u: %zu triangles on the legs beyond %.2f cut, %zu kept: %s\n", entry, cut, from, kept, stats.c_str());
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool PieceSplit(const Bytes &archive, unsigned entry, unsigned colour, unsigned tpl, Bytes &out, std::string &log,
                std::string *why) {
  try {
    const Archive a(archive, true);
    if (entry >= a.count() || a.entry(entry).size() < 0x60) fail("entry " + std::to_string(entry) + " is not a model");
    if (tpl >= a.count()) fail("the model's palette is not in the archive");
    const Bytes old = a.entry(entry);
    ReadBack rb;
    readBack(old, nullptr, false, rb);
    const auto mine = rb.byMat.find(colour);
    if (mine == rb.byMat.end()) fail("that piece is not in the model");
    const std::vector<std::array<unsigned, 3>> tris = mine->second;
    // the islands: triangles joined through points on one spot
    std::map<std::array<long, 3>, unsigned> spot;
    std::vector<unsigned> up;
    auto root = [&](unsigned i) {
      while (up[i] != i) i = up[i] = up[up[i]];
      return i;
    };
    std::vector<std::array<unsigned, 3>> node(tris.size());
    for (std::size_t t = 0; t < tris.size(); ++t) {
      for (std::size_t k = 0; k < 3; ++k) {
        const V3 p = rb.P[tris[t][k]];
        const auto [it, fresh] = spot.emplace(
            std::array<long, 3>{std::lround(p.x * 4), std::lround(p.y * 4), std::lround(p.z * 4)}, unsigned(up.size()));
        if (fresh) up.push_back(unsigned(up.size()));
        node[t][k] = it->second;
      }
      up[root(node[t][0])] = root(node[t][1]);
      up[root(node[t][1])] = root(node[t][2]);
    }
    struct Island {
      std::vector<unsigned> tris;
      V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9}, mid{0, 0, 0};
    };
    std::map<unsigned, Island> byRoot;
    for (std::size_t t = 0; t < tris.size(); ++t) byRoot[root(node[t][0])].tris.push_back(unsigned(t));
    std::vector<Island> islands;
    auto measure = [&](Island &i) {
      i.lo = {1e9, 1e9, 1e9}, i.hi = {-1e9, -1e9, -1e9}, i.mid = {0, 0, 0};
      for (unsigned t : i.tris)
        for (unsigned v : tris[t]) {
          const V3 p = rb.P[v];
          i.lo = {std::min(i.lo.x, p.x), std::min(i.lo.y, p.y), std::min(i.lo.z, p.z)};
          i.hi = {std::max(i.hi.x, p.x), std::max(i.hi.y, p.y), std::max(i.hi.z, p.z)};
          const double k = 1.0 / (3.0 * double(i.tris.size()));
          i.mid = {i.mid.x + p.x * k, i.mid.y + p.y * k, i.mid.z + p.z * k};
        }
    };
    for (auto &[r, i] : byRoot) measure(i), islands.push_back(std::move(i));
    std::sort(islands.begin(), islands.end(), [](const Island &x, const Island &y) { return x.tris.size() > y.tris.size(); });
    const std::size_t found = islands.size();
    auto join = [&](std::size_t to, std::size_t from) {
      islands[to].tris.insert(islands[to].tris.end(), islands[from].tris.begin(), islands[from].tris.end());
      islands.erase(islands.begin() + long(from));
      measure(islands[to]);
    };
    // a pair, one on each side of the body (two boots, two gloves, two legs), is one piece
    for (std::size_t i = 0; i < islands.size(); ++i)
      for (std::size_t j = i + 1; j < islands.size(); ++j) {
        const Island &x = islands[i], &y = islands[j];
        const double big = double(x.tris.size()), small = double(y.tris.size());
        if (small < 0.5 * big || std::fabs(x.mid.x) < 20 || x.mid.x * y.mid.x > 0) continue;
        if (std::fabs(x.mid.x + y.mid.x) > 30 || std::fabs(x.mid.y - y.mid.y) > 30 || std::fabs(x.mid.z - y.mid.z) > 40) continue;
        join(i, j);
        break;
      }
    // what one garment is made of (sole, upper and laces; a buckle and its belt): on the same place of the body, the
    // heights overlapping, and the lesser one well below the other (a shirt under a jacket stays apart); on the feet
    // all of it
    std::vector<int> bodyBone(old[0x19], 0);
    {
      const auto bones = gcBoneRecords(old);
      for (std::size_t b = 0; b < bones.size(); ++b) {
        std::size_t at = b;
        for (int guard = 0; guard < 64 && at > 25 && at < bones.size() && bones[at][1] < at; ++guard) at = bones[at][1];
        bodyBone[b] = at <= 25 ? int(at) : 0;
      }
    }
    auto placeOf = [&](const Island &i) {  // as studio_pieces PartPlaces: 3 torso, 4 arms, 5 hips, 6 legs, 7 feet
      double sh[8] = {}, all = 0;
      for (unsigned t : i.tris)
        for (unsigned v : tris[t])
          for (const auto &[b, w] : rb.W[v]) {
            const int at = std::size_t(b) < bodyBone.size() ? bodyBone[std::size_t(b)] : 0;
            const int k = at == 4 ? 1 : at <= 3 ? 3 : at <= 16 ? 4 : at == 17 ? 5 : at == 18 || at == 19 || at == 22 || at == 23 ? 6 : 7;
            sh[k] += w, all += w;
          }
      const double low = sh[5] + sh[6] + sh[7];
      return sh[1] >= 0.6 * all ? 1 : sh[4] >= 0.6 * all ? 4 : low < 0.5 * all ? 3 : sh[7] >= 0.15 * all ? 7 : sh[5] >= 0.3 * all ? 5 : 6;
    };
    std::vector<int> places;
    std::sort(islands.begin(), islands.end(), [](const Island &x, const Island &y) { return x.tris.size() > y.tris.size(); });
    for (const auto &i : islands) places.push_back(placeOf(i));
    for (std::size_t i = 0; i < islands.size(); ++i)
      for (std::size_t j = i + 1; j < islands.size();) {
        const Island &x = islands[i], &y = islands[j];
        const double over = std::min(x.hi.y, y.hi.y) - std::max(x.lo.y, y.lo.y), tall = std::max(1.0, std::min(x.hi.y - x.lo.y, y.hi.y - y.lo.y));
        const bool one = places[i] == places[j] && (places[i] == 7 || (over >= 0.5 * tall && y.tris.size() * 2 <= x.tris.size()));
        if (!one) {
          ++j;
          continue;
        }
        join(i, j), places.erase(places.begin() + long(j));
      }
    // the small ones left (buttons, a loose end) go with the large one they lie on
    const std::size_t least = std::max<std::size_t>(40, tris.size() / 25);
    std::vector<Island> big;
    std::vector<Island> small;
    for (auto &i : islands) (i.tris.size() >= least && big.size() < 8 ? big : small).push_back(std::move(i));
    if (big.size() < 2) fail("one-piece");
    for (const auto &s : small) {
      double best = 1e30;
      std::size_t to = 0;
      for (std::size_t b = 0; b < big.size(); ++b) {
        const std::size_t sb = std::max<std::size_t>(1, big[b].tris.size() / 1500), ss = std::max<std::size_t>(1, s.tris.size() / 60);
        for (std::size_t x = 0; x < s.tris.size(); x += ss)
          for (std::size_t y = 0; y < big[b].tris.size(); y += sb) {
            const V3 p = rb.P[tris[s.tris[x]][0]], q = rb.P[tris[big[b].tris[y]][0]];
            const double d = (p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z);
            if (d < best) best = d, to = b;
          }
      }
      big[to].tris.insert(big[to].tris.end(), s.tris.begin(), s.tris.end());
    }
    // the largest keeps the picture's number; each other one draws a picture of its own that is the same
    auto images = tplImages(a.entry(tpl));
    if (colour >= images.size()) fail("the piece's picture is not in its palette");
    if (images.size() + big.size() - 1 > 0xFE) fail("the palette would hold more than 254 pictures");
    for (std::size_t b = 0; b < big.size(); ++b) {
      std::vector<std::array<unsigned, 3>> list;
      for (unsigned t : big[b].tris) list.push_back(tris[t]);
      unsigned number = colour;
      if (b) {
        number = unsigned(images.size());
        images.push_back(images[colour]);
        rb.header[number] = rb.header.at(colour);
        rb.header[number][0xC] = std::uint8_t(number);
      }
      log += fmt("piece %zu: %zu triangles, picture %u\n", b + 1, list.size(), number);
      rb.byMat[number] = std::move(list);
    }
    std::string stats;
    const Bytes model = modelOf(old, rb, images.size(), &stats);
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < a.count(); ++i) entries.push_back(a.entry(i));
    entries[entry] = model;
    entries[tpl] = buildTplFrom(images);
    out = rebuilt(a, entries);
    log += fmt("model %u, picture %u: %zu islands made %zu pieces: %s\n", entry, colour, found, big.size(), stats.c_str());
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool HandsCut(const Bytes &target, Bytes &out, std::string &log, std::string *why) {
  try {
    const Archive a(target, true);
    leonHands(a, "the outfit");
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < a.count(); ++i) entries.push_back(a.entry(i));
    std::size_t cutAll = 0, models = 0;
    for (std::size_t e = 0; e < a.count(); ++e) {
      if (e == kHandTpl || (e >= kHandFirst && e <= kHandLast) || a.kind(e) != "BIN" || a.entry(e).size() < 0x60) continue;
      const Bytes old = a.entry(e);
      if (old.size() > 0x29 && old[0x29] == 0xF0) continue;  // folded away
      ReadBack rb;
      try {
        readBack(old, nullptr, false, rb);
      } catch (const std::exception &) {
        continue;
      }
      if (rb.J.size() < 17) continue;  // not on Leon's skeleton (a head, a weapon in a slot)
      std::size_t cut = 0;
      for (auto it = rb.byMat.begin(); it != rb.byMat.end();) {
        std::vector<std::array<unsigned, 3>> left;
        for (const auto &t : it->second) {
          int beyond = 0;
          for (unsigned v : t) beyond += armAt(rb.J, rb.W[v], rb.P[v]) > 2.0 ? 1 : 0;
          if (beyond >= 2) ++cut;
          else left.push_back(t);
        }
        if (left.empty()) it = rb.byMat.erase(it);
        else it->second = std::move(left), ++it;
      }
      if (!cut || rb.byMat.empty()) continue;
      std::string stats;
      const Bytes model = modelOf(old, rb, be32(old, 0x24), &stats);
      entries[e] = model;
      cutAll += cut, ++models;
      log += fmt("model %zu: %zu triangles of its own hands cut\n", e, cut);
    }
    if (!cutAll) fail("no hands of its own on the body (beyond the wrists): the game's hands are the only ones");
    out = rebuilt(a, entries);
    log += fmt("the body's own hands: %zu triangles off %zu models; the game's eight hands stay (Take the hands of "
               "... puts others in)\n", cutAll, models);
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

// (DevJunior, 11.12.2026: "conservar el cuello del cuerpo") of some parts only the neck kept: a corner is on the neck
// when the arms carry less than half of it, it lies above `from` (0 the chest's joint, 1 the neck's, 2 the head's)
// and within 95 mm of the line from the neck to the head; a triangle stays with two such corners
bool PieceNeck(const Bytes &archive, unsigned entry, const std::set<unsigned> &colours, double from, Bytes &out,
               std::string &log, std::string *why) {
  try {
    const Archive a(archive, true);
    if (entry >= a.count() || a.entry(entry).size() < 0x60) fail("entry " + std::to_string(entry) + " is not a model");
    const Bytes old = a.entry(entry);
    ReadBack rb;
    readBack(old, nullptr, false, rb);
    if (rb.J.size() < 5) fail("not on Leon's skeleton");
    const V3 chest = rb.J[2], neck = rb.J[3], head = rb.J[4];
    const double y = from <= 1 ? chest.y + (neck.y - chest.y) * from : neck.y + (head.y - neck.y) * (from - 1);
    auto onNeck = [&](unsigned v) {
      const V3 &p = rb.P[v];
      if (p.y < y || armAt(rb.J, rb.W[v], p) >= 0) return false;
      // the distance from the line neck → head (and up beyond it)
      const V3 ab{head.x - neck.x, head.y - neck.y, head.z - neck.z}, ap{p.x - neck.x, p.y - neck.y, p.z - neck.z};
      const double l2 = ab.x * ab.x + ab.y * ab.y + ab.z * ab.z;
      const double t = l2 > 1e-9 ? std::max(-1.0, (ap.x * ab.x + ap.y * ab.y + ap.z * ab.z) / l2) : 0.0;
      const V3 c{neck.x + ab.x * t - p.x, neck.y + ab.y * t - p.y, neck.z + ab.z * t - p.z};
      return c.x * c.x + c.y * c.y + c.z * c.z <= 95.0 * 95.0;
    };
    std::size_t cut = 0, kept = 0;
    for (auto it = rb.byMat.begin(); it != rb.byMat.end();) {
      if (!colours.empty() && !colours.count(it->first)) {
        kept += it->second.size(), ++it;
        continue;
      }
      std::vector<std::array<unsigned, 3>> left;
      for (const auto &t : it->second) {
        int on = 0;
        for (unsigned v : t) on += onNeck(v) ? 1 : 0;
        if (on >= 2) left.push_back(t);
        else ++cut;
      }
      kept += left.size();
      if (left.empty()) it = rb.byMat.erase(it);
      else it->second = std::move(left), ++it;
    }
    if (!cut) fail("nothing below the neck in those parts");
    if (rb.byMat.empty()) fail("no neck in those parts at that height: lower it");
    std::string stats;
    const Bytes model = modelOf(old, rb, be32(old, 0x24), &stats);
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < a.count(); ++i) entries.push_back(a.entry(i));
    entries[entry] = model;
    out = rebuilt(a, entries);
    log += fmt("model %u: the neck kept from %.2f up, %zu triangles below it taken off, %zu kept: %s\n", entry, from, cut,
               kept, stats.c_str());
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

namespace {
// generated geometry for a new part: corners in the bind pose on Leon's bones (one corner per triangle corner)
struct Gen {
  std::vector<V3> P, N;
  std::vector<std::array<double, 2>> uv;
  std::vector<Weight> W;
  std::vector<std::array<unsigned, 3>> tris;
  void tri(V3 a, V3 b, V3 c, V3 na, V3 nb, V3 nc, std::array<double, 2> ua, std::array<double, 2> ub,
           std::array<double, 2> uc, const Weight &w) {
    const unsigned base = unsigned(P.size());
    P.push_back(a), P.push_back(b), P.push_back(c);
    N.push_back(na), N.push_back(nb), N.push_back(nc);
    uv.push_back(ua), uv.push_back(ub), uv.push_back(uc);
    W.push_back(w), W.push_back(w), W.push_back(w);
    tris.push_back({base, base + 1, base + 2});
  }
};

// the header of an RGBA8 picture (its sampling as a picture of the palette has it)
Bytes rgbaHeader(const Bytes &like, int w, int h) {
  Bytes hd = like.size() >= 0x24 ? Bytes(like.begin(), like.begin() + 0x24) : Bytes(0x24, 0);
  hd[0] = std::uint8_t(h >> 8), hd[1] = std::uint8_t(h), hd[2] = std::uint8_t(w >> 8), hd[3] = std::uint8_t(w);
  set32(hd, 4, 6), set32(hd, 8, 0);
  hd[0x21] = 0, hd[0x22] = 0;
  if (be32(hd, 0x10) > 1) set32(hd, 0x10, 1);
  return hd;
}

// parts made here added to model `into` (each a picture of its own at the end of the palette `intoTpl`); `drop`: its
// colour pictures taken off first
// a part made here: its corners and its picture (made here, or one taken as it is: `ready`, header and data)
struct NewPart {
  Gen g;
  Rgba img;
  std::pair<Bytes, Bytes> ready;
};
bool addParts(const Bytes &archive, unsigned into, unsigned intoTpl, const std::vector<NewPart> &parts,
              const std::set<unsigned> &drop, Bytes &out, std::string &log, std::string *why, const std::string &what) {
  try {
    const Archive tgt(archive, true);
    auto isTpl = [](const Bytes &b) { return b.size() >= 12 && be32(b, 0) == 0x0020AF30; };
    if (into >= tgt.count() || tgt.entry(into).size() < 0x60) fail("the place it goes to is not a model");
    if (intoTpl >= tgt.count() || !isTpl(tgt.entry(intoTpl))) fail("the place's palette is not a TPL");
    const Bytes old = tgt.entry(into);
    ReadBack rb;
    const bool folded = old.size() > 0x29 && old[0x29] == 0xF0;
    if (!folded) readBack(old, nullptr, false, rb);
    for (unsigned c : drop) rb.byMat.erase(c), rb.header.erase(c);
    std::array<std::uint8_t, 32> base{};
    {
      const auto ps = modelParts(old);
      if (ps.empty()) fail("the place has no part to copy a header from");
      std::copy(old.begin() + long(ps[0]), old.begin() + long(ps[0] + 32), base.begin());
    }
    auto images = tplImages(tgt.entry(intoTpl));
    if (images.size() + parts.size() > 0xFF) fail("the palette would hold more than 254 pictures");
    for (const auto &np : parts) {
      const Gen &g = np.g;
      const unsigned c = unsigned(images.size());
      if (!np.ready.first.empty()) images.push_back(np.ready);
      else images.push_back({rgbaHeader(images.empty() ? Bytes() : images[0].first, np.img.w, np.img.h), encRgba8(np.img)});
      auto h = base;
      h[0xB] = std::uint8_t(h[0xB] & ~0x13), h[0xC] = std::uint8_t(c), h[0xD] = 0xFF, h[0xE] = 0xFF;
      rb.header[c] = h;
      const unsigned at = unsigned(rb.P.size());
      rb.P.insert(rb.P.end(), g.P.begin(), g.P.end());
      rb.N.insert(rb.N.end(), g.N.begin(), g.N.end());
      rb.uv.insert(rb.uv.end(), g.uv.begin(), g.uv.end());
      rb.W.insert(rb.W.end(), g.W.begin(), g.W.end());
      auto &list = rb.byMat[c];
      for (const auto &t : g.tris) list.push_back({t[0] + at, t[1] + at, t[2] + at});
    }
    std::size_t corners = 0;
    for (const auto &[c, list] : rb.byMat) corners += list.size() * 3;
    if (corners > kModelCorners) fail(fmt("together %zu corners, one model holds %zu: take parts off first", corners, kModelCorners));
    std::map<unsigned, unsigned> matSlot;
    for (const auto &[c, list] : rb.byMat) matSlot[c] = c;
    Bytes body = old;
    if (body[0x29] == 0xF0) body[0x29] = 0;
    Converted conv = buildModel(body, rb.byMat, rb.P, rb.N, rb.uv, rb.W, matSlot, images.size(), 2048);
    Bytes &model = conv.blob;
    for (auto p : modelParts(model)) {
      auto it = rb.header.find(model[p + 0xC]);
      if (it == rb.header.end()) continue;
      const auto &h = it->second;
      model[p + 0xB] = h[0xB], model[p + 0xD] = h[0xD], model[p + 0xE] = h[0xE], model[p + 0xF] = h[0xF];
      for (std::size_t k = 0x10; k <= 0x17; ++k) model[p + k] = h[k];
    }
    std::vector<Bytes> entries;
    for (std::size_t i = 0; i < tgt.count(); ++i) entries.push_back(tgt.entry(i));
    entries[into] = model;
    entries[intoTpl] = buildTplFrom(images);
    out = rebuilt(tgt, entries);
    log += fmt("%s added to entry %u as %zu new pictures: %s\n", what.c_str(), into, parts.size(), conv.stats.c_str());
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

// the outfit's surfaces in the bind pose (every model on Leon's skeleton) and its joints
void outfitSurface(const Archive &a, std::vector<std::array<V3, 3>> &tris, std::vector<V3> &joints) {
  for (std::size_t i = 0; i < a.count(); ++i) {
    const Bytes e = a.entry(i);
    if (e.size() < 0x60 || e[0x19] < 100) continue;
    ReadBack r;
    try {
      readBack(e, nullptr, false, r);
    } catch (const std::exception &) {
      continue;
    }
    if (r.J.size() < 25) continue;
    if (joints.empty()) joints = r.J;
    for (const auto &[c, list] : r.byMat)
      for (const auto &t : list) tris.push_back({r.P[t[0]], r.P[t[1]], r.P[t[2]]});
  }
}

// the front of the outfit at (x, y): the largest z of a surface facing forward there (none: `fallback`)
double frontAt(const std::vector<std::array<V3, 3>> &tris, double x, double y, double fallback) {
  double best = -1e30;
  for (const auto &t : tris) {
    const V3 n = cross(t[1] - t[0], t[2] - t[0]);
    const double d = (t[1].y - t[2].y) * (t[0].x - t[2].x) + (t[2].x - t[1].x) * (t[0].y - t[2].y);
    if (std::fabs(d) < 1e-9) continue;
    const double a = ((t[1].y - t[2].y) * (x - t[2].x) + (t[2].x - t[1].x) * (y - t[2].y)) / d;
    const double b = ((t[2].y - t[0].y) * (x - t[2].x) + (t[0].x - t[2].x) * (y - t[2].y)) / d;
    const double c = 1 - a - b;
    if (a < 0 || b < 0 || c < 0) continue;
    (void)n;
    best = std::max(best, a * t[0].z + b * t[1].z + c * t[2].z);
  }
  return best > -1e29 ? best : fallback;
}

void shade(Rgba &img, int x0, int x1, std::array<int, 3> rgb, double gloss) {
  for (int y = 0; y < img.h; ++y)
    for (int x = x0; x < x1; ++x) {
      const double t = double(x - x0) / std::max(1, x1 - x0 - 1);
      const double k = 0.62 + gloss * std::sin(3.14159265 * t) + 0.08 * std::sin(6.2831853 * y / img.h);
      auto *p = &img.px[(std::size_t(y) * std::size_t(img.w) + std::size_t(x)) * 4];
      for (int c = 0; c < 3; ++c) p[c] = std::uint8_t(std::max(0.0, std::min(255.0, rgb[std::size_t(c)] * k)));
      p[3] = 255;
    }
}
}  // namespace

bool AccessoryBullets(const Bytes &archive, unsigned into, unsigned intoTpl, int count, double spacing, double height,
                      double size, Bytes &out, std::string &log, std::string *why) {
  try {
    const Archive a(archive, true);
    std::vector<std::array<V3, 3>> surface;
    std::vector<V3> J;
    outfitSurface(a, surface, J);
    if (J.size() < 25) fail("no model on Leon's skeleton to put it on");
    count = std::max(1, std::min(40, count));
    size = std::max(0.3, std::min(3.0, size));
    const double r = 4.5 * size, caseLen = 22 * size, tipLen = 10 * size;
    const V3 chest = J[2];
    const double y0 = chest.y + height;
    const Weight w{{2, 100}};  // on the chest
    Gen g;
    const int seg = 10;
    for (int i = 0; i < count; ++i) {
      const double x = chest.x + (i - (count - 1) / 2.0) * spacing;
      // in front of whatever lies behind any of it (a strap across the chest)
      double z = -1e30;
      for (int sy = -2; sy <= 2; ++sy)
        for (int sx = -1; sx <= 1; ++sx)
          z = std::max(z, frontAt(surface, x + sx * r, y0 + sy * (caseLen + tipLen) / 4, -1e30));
      if (z < -1e29) z = chest.z + 110;
      z += r + 1.5;
      const double yb = y0 - (caseLen + tipLen) / 2, ym = yb + caseLen, yt = ym + tipLen;
      for (int k = 0; k < seg; ++k) {
        const double a0 = 6.2831853 * k / seg, a1 = 6.2831853 * (k + 1) / seg;
        const V3 d0{std::cos(a0), 0, std::sin(a0)}, d1{std::cos(a1), 0, std::sin(a1)};
        const V3 c0{x, yb, z}, c1{x, ym, z};
        const V3 p00 = c0 + d0 * r, p01 = c0 + d1 * r, p10 = c1 + d0 * r, p11 = c1 + d1 * r;
        const double u0 = 0.05 + 0.4 * k / seg, u1 = 0.05 + 0.4 * (k + 1) / seg;
        // the case
        g.tri(p00, p10, p11, d0, d0, d1, {u0, 0.95}, {u0, 0.1}, {u1, 0.1}, w);
        g.tri(p00, p11, p01, d0, d1, d1, {u0, 0.95}, {u1, 0.1}, {u1, 0.95}, w);
        // the bullet: a cone from a ring a little narrower than the case
        const V3 q0 = c1 + d0 * (r * 0.82), q1 = c1 + d1 * (r * 0.82), apex{x, yt, z};
        const V3 n0 = unit(d0 + V3{0, 0.45, 0}), n1 = unit(d1 + V3{0, 0.45, 0});
        const double v0 = 0.55 + 0.4 * k / seg, v1 = 0.55 + 0.4 * (k + 1) / seg;
        g.tri(q0, apex, q1, n0, unit(n0 + n1), n1, {v0, 0.9}, {(v0 + v1) / 2, 0.1}, {v1, 0.9}, w);
        // the shoulder between them and the bottom
        g.tri(p10, q0, q1, V3{0, 1, 0}, V3{0, 1, 0}, V3{0, 1, 0}, {u0, 0.1}, {u0, 0.05}, {u1, 0.05}, w);
        g.tri(p10, q1, p11, V3{0, 1, 0}, V3{0, 1, 0}, V3{0, 1, 0}, {u0, 0.1}, {u1, 0.05}, {u1, 0.1}, w);
        g.tri(c0, p01, p00, V3{0, -1, 0}, V3{0, -1, 0}, V3{0, -1, 0}, {0.25, 0.97}, {u1, 0.97}, {u0, 0.97}, w);
      }
    }
    Rgba img;
    img.w = img.h = 32;
    img.px.assign(32 * 32 * 4, 255);
    shade(img, 0, 16, {214, 168, 82}, 0.38);   // brass
    shade(img, 16, 32, {186, 104, 62}, 0.34);  // copper
    return addParts(archive, into, intoTpl, {NewPart{g, img, {}}}, {}, out, log, why,
                    fmt("a belt of %d bullets at %.0f mm on the chest", count, y0));
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool TShirtFrom(const Bytes &archive, unsigned srcModel, unsigned srcColour, int srcTpl, unsigned into,
                unsigned intoTpl, double vDepth, Bytes &out, std::string &log, std::string *why, const Bytes &skinModel,
                const Bytes &skinPalette, int skinColour) {
  try {
    const Archive a(archive, true);
    if (srcModel >= a.count() || a.entry(srcModel).size() < 0x60) fail("the piece is not a model");
    ReadBack rs;
    readBack(a.entry(srcModel), nullptr, false, rs);
    if (rs.J.size() < 25) fail("not on Leon's skeleton");
    auto it = rs.byMat.find(srcColour);
    if (it == rs.byMat.end() || it->second.empty()) fail("that piece has no triangles");
    // the skin's colour: the picture of the part that lies most on the arms (the arms left bare), else a tan
    std::array<int, 3> skin{206, 160, 128};
    if (srcTpl >= 0 && std::size_t(srcTpl) < a.count()) {
      unsigned best = 0xFFFF;
      double most = 0.3;
      for (const auto &[c, list] : rs.byMat) {
        if (c == srcColour || list.empty()) continue;
        std::size_t on = 0, all = 0;
        for (const auto &t : list)
          for (unsigned v : t) ++all, on += armAt(rs.J, rs.W[v], rs.P[v]) >= 0 ? 1 : 0;
        if (all && double(on) / all > most) most = double(on) / all, best = c;
      }
      if (best != 0xFFFF) {
        try {
          const Bytes tb = a.entry(unsigned(srcTpl));
          const re4::Texture tex = re4::DecodeTpl(std::vector<std::uint8_t>(tb.begin(), tb.end()), best);
          double s[3] = {0, 0, 0}, n = 0;
          for (std::size_t i = 0; i + 3 < tex.rgba.size(); i += 4)
            if (tex.rgba[i + 3] > 128) s[0] += tex.rgba[i], s[1] += tex.rgba[i + 1], s[2] += tex.rgba[i + 2], ++n;
          if (n > 0) skin = {int(s[0] / n), int(s[1] / n), int(s[2] / n)};
        } catch (const std::exception &) {
        }
      }
    }
    // the neck and a V in front: skin; the rest the shirt. f > 0 is skin; triangles across its edge are cut along it
    // (a low shirt's big triangles would make a ragged V)
    const V3 neck = rs.J[3], head = rs.J[4];
    const double base = neck.y - 10, vLow = base - std::max(0.0, vDepth);
    auto f = [&](const V3 &p) {
      const V3 ab = head - neck, ap = p - neck;
      const double tt = std::max(-0.5, std::min(1.5, dot(ap, ab) / std::max(1e-9, dot(ab, ab))));
      const V3 off = p - (neck + ab * tt);
      const double collar = std::min(p.y - base, 78.0 - std::sqrt(off.x * off.x + off.z * off.z));
      double v = -1e9;
      if (vDepth > 0) {
        const double half = 62.0 * (p.y - vLow) / std::max(1.0, vDepth);
        v = std::min({half - std::fabs(p.x - neck.x), p.y - vLow, base + 60 - p.y, p.z - (neck.z + 10)});
      }
      return std::max(collar, v);
    };
    struct Cn { V3 p, n; std::array<double, 2> uv; Weight w; double f; };
    auto put = [&](Gen &g, const Cn &a0, const Cn &b0, const Cn &c0) {
      g.tri(a0.p, b0.p, c0.p, a0.n, b0.n, c0.n, a0.uv, b0.uv, c0.uv, a0.w);
      g.W[g.W.size() - 2] = b0.w, g.W.back() = c0.w;
    };
    auto mix = [](const Cn &a0, const Cn &b0) {
      const double t = a0.f / (a0.f - b0.f);
      Cn m;
      m.p = a0.p + (b0.p - a0.p) * t;
      m.n = unit(a0.n + (b0.n - a0.n) * t);
      m.uv = {a0.uv[0] + (b0.uv[0] - a0.uv[0]) * t, a0.uv[1] + (b0.uv[1] - a0.uv[1]) * t};
      m.w = t < 0.5 ? a0.w : b0.w;
      m.f = 0;
      return m;
    };
    // a piece's triangles parted by `g(p) > 0` (`inside`) or not (`outside`, null: dropped), cut along the edge
    auto part = [&](const ReadBack &r, const std::vector<std::array<unsigned, 3>> &list, const std::function<double(const V3 &)> &g,
                    Gen *inside, Gen *outside) {
      for (const auto &t : list) {
        std::array<Cn, 3> c;
        for (int k = 0; k < 3; ++k) {
          const unsigned v = t[std::size_t(k)];
          c[std::size_t(k)] = {r.P[v], r.N[v], r.uv[v], r.W[v], g(r.P[v])};
        }
        const int in = (c[0].f > 0) + (c[1].f > 0) + (c[2].f > 0);
        if (in == 0) { if (outside) put(*outside, c[0], c[1], c[2]); continue; }
        if (in == 3) { if (inside) put(*inside, c[0], c[1], c[2]); continue; }
        int odd = 0;
        for (int k = 0; k < 3; ++k)
          if ((c[std::size_t(k)].f > 0) == (in == 1)) odd = k;
        const Cn &o = c[std::size_t(odd)], &p1 = c[std::size_t((odd + 1) % 3)], &p2 = c[std::size_t((odd + 2) % 3)];
        const Cn m1 = mix(o, p1), m2 = mix(o, p2);
        Gen *lone = in == 1 ? inside : outside, *pair = in == 1 ? outside : inside;
        if (lone) put(*lone, o, m1, m2);
        if (pair) put(*pair, m1, p1, p2), put(*pair, m1, p2, m2);
      }
    };
    Gen tee, bare;
    const bool ownSkin = skinModel.size() >= 0x60 && skinColour >= 0;
    // the shirt: the neck and the V its skin (or cut out, when the body's own skin goes under it)
    part(rs, it->second, f, ownSkin ? nullptr : &bare, &tee);
    std::pair<Bytes, Bytes> skinPicture;
    if (ownSkin) {
      // (DevJunior, 11.12.2026: "te paso el cuello original") the body's own skin there, a little wider than the opening
      // so nothing shows past the shirt's cut edge
      ReadBack rk;
      readBack(skinModel, nullptr, false, rk);
      auto kt = rk.byMat.find(unsigned(skinColour));
      if (kt == rk.byMat.end() || kt->second.empty()) fail("the skin piece has no triangles");
      part(rk, kt->second, [&](const V3 &p) { return f(p) + 12.0; }, &bare, nullptr);
      const auto pics = tplImages(skinPalette);
      if (std::size_t(skinColour) >= pics.size()) fail("the skin piece's picture is not in its palette");
      skinPicture = pics[std::size_t(skinColour)];
    }
    // the shirt's picture: charcoal cotton with a fine weave; the skin plain with a little grain
    Rgba cloth, skinImg;
    cloth.w = cloth.h = 64;
    cloth.px.resize(64 * 64 * 4);
    std::uint32_t seed = 12345;
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return double((seed >> 8) & 0xFFFF) / 65535.0; };
    for (int y = 0; y < 64; ++y)
      for (int x = 0; x < 64; ++x) {
        const double k = 30 + 7 * rnd() + ((x + y) % 2 ? 2.5 : 0) + ((y % 4) == 0 ? -2 : 0);
        auto *p = &cloth.px[(std::size_t(y) * 64 + std::size_t(x)) * 4];
        p[0] = std::uint8_t(k), p[1] = std::uint8_t(k), p[2] = std::uint8_t(k + 2), p[3] = 255;
      }
    skinImg.w = skinImg.h = 16;
    skinImg.px.resize(16 * 16 * 4);
    for (int i = 0; i < 16 * 16; ++i) {
      const double k = 0.94 + 0.1 * rnd();
      for (int c = 0; c < 3; ++c)
        skinImg.px[std::size_t(i) * 4 + std::size_t(c)] = std::uint8_t(std::min(255.0, skin[std::size_t(c)] * k));
      skinImg.px[std::size_t(i) * 4 + 3] = 255;
    }
    std::vector<NewPart> parts{NewPart{tee, cloth, {}}};
    if (!bare.tris.empty()) parts.push_back(NewPart{bare, skinImg, skinPicture});
    Bytes mid;
    if (!addParts(archive, into, intoTpl, parts, into == srcModel ? std::set<unsigned>{srcColour} : std::set<unsigned>{},
                  into == srcModel ? out : mid, log, why,
                  fmt("a T-shirt (%zu triangles, %zu of them skin, V %.0f mm)", tee.tris.size() + bare.tris.size(),
                      bare.tris.size(), vDepth)))
      return false;
    if (into != srcModel) return PieceHide(mid, srcModel, {srcColour}, out, log, why);
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

#include "studio_head.inc"

}  // namespace re4::studio::convert
