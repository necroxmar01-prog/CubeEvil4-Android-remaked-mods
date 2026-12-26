// GLSL ES 3.00 from the GX state (gx_gl_shader.h). The arithmetic follows the
// hardware as Dolphin's shader generators describe it: TEV in 8-bit integer
// math with the hardware's lerp rounding, signed 11-bit registers, indirect
// texturing in fixed-point texel coordinates (1/128 texel), lighting and
// texture coordinate generation as the XF unit does them.
#include "gx_gl_shader.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace re4gx {
namespace {

void Add(std::string &out, const char *format, ...) {
  char buffer[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  out += buffer;
}

// The XF block in three parts (kXfParts, gx_gl_shader.h): a draw uploads only the parts that
// changed (the matrices of each model; not the post matrices and lights every time).
#define RE4_XFL_BLOCK                                                                                   \
  "layout(std140) uniform XFL {\n"                                                                      \
  "  vec4 lights[40];\n"                                                                                \
  "  vec4 matAmb[4];\n"                                                                                 \
  "  vec4 vp[2];\n"                                                                                     \
  "  vec4 proj[2];\n"                                                                                   \
  "};\n"
const char kUniformBlocks[] =
    "layout(std140) uniform XFM {\n"
    "  vec4 posTex[64];\n"
    "  vec4 nrmMtx[32];\n"
    "};\n"
    "layout(std140) uniform XFP {\n"
    "  vec4 postMtx[64];\n"
    "};\n" RE4_XFL_BLOCK;

const char kPixelBlock[] =
    "layout(std140) uniform PX {\n"
    "  ivec4 colors[4];\n"
    "  ivec4 konst[4];\n"
    "  ivec4 alphaRef;\n"
    "  vec4 fogParam[2];\n"
    "  vec4 coordSize[8];\n"
    "  vec4 mapSize[8];\n"
    "  ivec4 indScale[4];\n"
    "  ivec4 indMtx[6];\n"
    "};\n";

bool Has(const ShaderKey &k, std::uint32_t bit) { return (k.layout & bit) != 0; }

// The soft character light (GxRenderer::SetFigureLight): up to `knee` of the texture's own brightness as the game lights
// it, from there bending towards `top`; `grey` of the lights' colour left out; `wrap` round the edge of the light
struct SoftLight {
  float knee, top, grey, wrap;
};
int SoftLevel(const ShaderKey &k) { return static_cast<int>((k.centroid >> 2) & 3); }
const SoftLight &SoftLightOf(const ShaderKey &k) {
  static const SoftLight kSoft[4] = {
      {0, 0, 0, 0}, {0.75f, 1.25f, 0.15f, 0.08f}, {0.55f, 1.05f, 0.30f, 0.15f}, {0.62f, 1.10f, 0.35f, 0.25f}};
  return kSoft[SoftLevel(k)];
}
// How often the last TEV stage takes what comes before it (GXSetTevColorOp's scale; trans.cpp shaderSetup doubles)
float LastScale(const ShaderKey &k) {
  if (!k.numStages)
    return 1.0f;
  const std::uint32_t c = k.colorEnv[k.numStages - 1];
  const unsigned scale = (c >> 20) & 3;
  return ((c >> 16) & 3) == 3 ? 1.0f : scale == 1 ? 2.0f : scale == 2 ? 4.0f : 1.0f;
}

// Level 3, "Studio" (DevJunior, 22.12.2026: the figures with the depth of a render, without real-time shadows): the first
// colour channel's light in the fragment shader instead of at the corners. Needs normals and a lit, not specular channel;
// other draws of a body are lit as with the levels before.
bool Studio(const ShaderKey &k) {
  return SoftLevel(k) == 3 && !k.orthographic && Has(k, 1u) && k.numChans > 0 && (k.chan[0] & 2) &&
         ((k.chan[0] >> 9) & 3) != 1;
}

// The vertex shader's part: the place, the normal and the channel's two colours
void StudioVertex(std::string &out, const ShaderKey &k) {
  const std::uint32_t c = k.chan[0];
  const bool hasColor = Has(k, 4u);
  const char *own = hasColor ? "aClr0.rgb" : "vec3(1.0)";
  out += "  vPos = pos;\n  vNrm = nrm;\n";
  Add(out, "  vMat = %s;\n", (c & 1) ? own : "matAmb[0].rgb");
  Add(out, "  vAmb = %s;\n", (c & 64) ? own : "matAmb[2].rgb");
}

// The fragment shader's: the game's own lights at the pixel, wrapped softly round the body; the flat ambient light gets a
// direction (from the view, a little above and to the left), which is what gives a face its planes; the sum bends off as with the other
// levels. Leaves `lit` (the light), `shape`, `facing`, `half0` for StudioFinish and the channel's colour in `studio`.
void StudioLight(std::string &out, const ShaderKey &k) {
  const std::uint32_t c = k.chan[0];
  const SoftLight &look = SoftLightOf(k);
  const float s = LastScale(k);
  const unsigned mask = ((c >> 2) & 15) | (((c >> 11) & 15) << 4);
  const unsigned diffuse = (c >> 7) & 3, attn = (c >> 9) & 3;
  out += "  const vec3 kLum = vec3(0.299, 0.587, 0.114);\n"
         "  const vec3 kKey = vec3(-0.345, 0.480, 0.807);\n"
         "  vec3 nrm = dot(vNrm, vNrm) > 0.0 ? normalize(vNrm) : vec3(0.0, 0.0, 1.0);\n"
         "  vec3 eye = normalize(-vPos);\n"
         "  vec3 amb = vAmb, dif = vec3(0.0), dom = vec3(0.0);\n";
  for (int i = 0; i < 8; i++) {
    if (!(mask & (1u << i)))
      continue;
    const int b = i * 5;
    Add(out, "  {\n    vec3 ldir = lights[%d].xyz - vPos;\n", b + 3);
    out += "    float dist2 = dot(ldir, ldir), dist = sqrt(dist2), at = 1.0;\n    ldir /= dist;\n";
    if (attn == 3)
      Add(out,
          "    at = max(0.0, dot(ldir, lights[%d].xyz));\n"
          "    at = max(0.0, dot(lights[%d].xyz, vec3(1.0, at, at * at))) / dot(lights[%d].xyz, vec3(1.0, dist, "
          "dist2));\n",
          b + 4, b + 1, b + 2);
    Add(out, "    vec3 lc = at * lights[%d].rgb;\n", b);
    if (diffuse == 0)
      out += "    amb += lc;\n";
    else if (diffuse == 1)
      out += "    dif += lc * dot(ldir, nrm);\n";
    else
      Add(out, "    dif += lc * max(0.0, (dot(ldir, nrm) + %.3f) / %.3f);\n", look.wrap, 1.0f + look.wrap);
    out += "    dom += ldir * max(0.0, dot(lc, kLum));\n  }\n";
  }
  out += "  float shape = clamp((dot(nrm, kKey) + 0.35) / 1.35, 0.0, 1.0);\n";
  Add(out, "  vec3 lit = max(amb * (0.70 + 0.45 * shape) + dif, vec3(0.0)) * %.1f;\n", s);
  Add(out, "  lit = mix(lit, vec3(dot(lit, kLum)), %.3f);\n", look.grey);
  out += "  float litMost = max(lit.r, max(lit.g, lit.b));\n";
  Add(out, "  if (litMost > %.3f) lit *= (%.3f - %.3f * exp((%.3f - litMost) / %.3f)) / litMost;\n", look.knee, look.top,
      look.top - look.knee, look.knee, look.top - look.knee);
  // the planes: after the bend, so that strong light does not flatten them again
  out += "  lit *= 0.58 + 0.50 * shape * (0.35 + 0.65 * shape);\n";
  out += "  float facing = abs(dot(nrm, eye));\n"
         "  vec3 half0 = normalize(normalize(dom + kKey * (dot(amb, kLum) + 0.02)) + eye);\n";
  Add(out, "  vec4 studio = vec4(vMat * clamp(lit / %.1f, 0.0, 1.0), vColor0.a);\n", s);
}

// After the TEV, before the fog: the fine shine of hair, leather and metal (the texture's grain carries it), less of it
// on skin, whose shadows stay warm; a thin rim from above; hair and clothes deeper than their textures, the skin bright, the
// colours a little fuller (measured against DevJunior's reference picture, 22.12.2026). All of it as strong as the light
// at the pixel: a figure in the dark stays in the dark.
void StudioFinish(std::string &out) {
  out += "  {\n"
         "    vec3 v = vec3(prev.rgb) / 255.0;\n"
         "    float level = dot(lit, kLum);\n"
         "    vec3 own = v / max(level, 0.05);\n"
         "    float ownMost = max(max(own.r, max(own.g, own.b)), 0.05), grain = clamp(dot(own, kLum), 0.0, 1.0);\n"
         "    float skin = smoothstep(0.40, 0.60, own.r) * smoothstep(0.15, 0.21, (own.r - own.g) / ownMost);\n"
         "    v *= pow(clamp(dot(own, kLum), 0.40, 1.0), mix(0.50, 0.15, skin)) * mix(1.20, 1.22, skin);\n"
         "    float nh = max(dot(nrm, half0), 0.0);\n"
         "    float shine = mix(0.30 * pow(nh, 26.0), 0.09 * pow(nh, 12.0), skin) * (0.15 + grain);\n"
         "    float rim = pow(1.0 - facing, 3.0) * (0.5 + 0.5 * nrm.y) * mix(0.20, 0.10, skin) * (0.3 + grain);\n"
         "    v *= mix(vec3(1.0), vec3(1.06, 0.97, 0.92), skin * (1.0 - shape));\n"
         "    v = mix(vec3(dot(v, kLum)), v, mix(1.14, 1.00, skin));\n"
         "    v += level * (shine * mix(own / ownMost, vec3(1.0), 0.35) + rim * vec3(0.94, 0.97, 1.0));\n"
         "    float top = max(v.r, max(v.g, v.b));\n"
         "    if (top > 0.78) v *= (0.94 - 0.16 * exp((0.78 - top) / 0.16)) / top;\n"
         "    prev.rgb = clamp(ivec3(v * 255.0 + 0.5), ivec3(0), ivec3(255));\n"
         "  }\n";
}

// One lighting channel: `dest` (vec3 or float) from control word `ctrl`.
void Light(std::string &out, const ShaderKey &k, int chan, bool alpha) {
  const std::uint32_t c = k.chan[chan + (alpha ? 2 : 0)];
  const char *sw = alpha ? "a" : "rgb";
  const char *type = alpha ? "float" : "vec3";
  const bool hasColor = Has(k, chan == 0 ? 4u /*COLOR0*/ : 8u /*COLOR1*/);
  const bool soft = SoftLevel(k) > 0 && chan == 0 && !alpha;
  const SoftLight &look = SoftLightOf(k);
  Add(out, "  {\n");
  if ((c & 1) && hasColor)
    Add(out, "    %s mat = aClr%d.%s;\n", type, chan, sw);
  else if (c & 1)
    Add(out, "    %s mat = %s(1.0);\n", type, type);
  else
    Add(out, "    %s mat = matAmb[%d].%s;\n", type, chan, sw);
  if (c & 2) {
    if ((c & 64) && hasColor)
      Add(out, "    %s lacc = aClr%d.%s;\n", type, chan, sw);
    else if (c & 64)
      Add(out, "    %s lacc = %s(1.0);\n", type, type);
    else
      Add(out, "    %s lacc = matAmb[%d].%s;\n", type, 2 + chan, sw);
    const unsigned mask = ((c >> 2) & 15) | (((c >> 11) & 15) << 4);
    const unsigned diffuse = (c >> 7) & 3, attn = (c >> 9) & 3;
    for (int i = 0; i < 8; i++) {
      if (!(mask & (1u << i)))
        continue;
      const int b = i * 5; // colour, cos att, dist att, position, direction
      Add(out, "    {\n");
      if (attn == 1) { // specular
        Add(out, "      vec3 ldir = normalize(lights[%d].xyz - pos);\n", b + 3);
        Add(out, "      float at = dot(nrm, ldir) >= 0.0 ? max(0.0, dot(nrm, lights[%d].xyz)) : 0.0;\n", b + 4);
        if (diffuse == 0)
          Add(out, "      vec3 dist = lights[%d].xyz;\n", b + 2);
        else
          Add(out, "      vec3 dist = normalize(lights[%d].xyz);\n", b + 2);
        Add(out,
            "      at = max(0.0, dot(lights[%d].xyz, vec3(1.0, at, at * at))) / dot(dist, vec3(1.0, at, at * "
            "at));\n",
            b + 1);
      } else if (attn == 3) { // spot
        Add(out, "      vec3 ldir = lights[%d].xyz - pos;\n", b + 3);
        Add(out, "      float dist2 = dot(ldir, ldir);\n      float dist = sqrt(dist2);\n");
        Add(out, "      ldir = ldir / dist;\n");
        Add(out, "      float at = max(0.0, dot(ldir, lights[%d].xyz));\n", b + 4);
        Add(out,
            "      at = max(0.0, lights[%d].x + lights[%d].y * at + lights[%d].z * at * at) / "
            "dot(lights[%d].xyz, vec3(1.0, dist, dist2));\n",
            b + 1, b + 1, b + 1, b + 2);
      } else { // none / directional
        Add(out, "      vec3 ldir = normalize(lights[%d].xyz - pos);\n", b + 3);
        Add(out, "      float at = 1.0;\n");
      }
      if (diffuse == 0)
        Add(out, "      lacc += at * lights[%d].%s;\n", b, sw);
      else if (diffuse == 1)
        Add(out, "      lacc += at * dot(ldir, nrm) * lights[%d].%s;\n", b, sw);
      else if (soft)
        Add(out, "      lacc += at * max(0.0, (dot(ldir, nrm) + %.3f) / %.3f) * lights[%d].%s;\n", look.wrap,
            1.0f + look.wrap, b, sw);
      else
        Add(out, "      lacc += at * max(0.0, dot(ldir, nrm)) * lights[%d].%s;\n", b, sw);
      Add(out, "    }\n");
    }
    if (soft) {
      const float s = LastScale(k);
      Add(out, "    vec3 lit = max(lacc, vec3(0.0)) * %.1f;\n", s);
      Add(out, "    lit = mix(lit, vec3(dot(lit, vec3(0.299, 0.587, 0.114))), %.3f);\n", look.grey);
      out += "    float most = max(lit.r, max(lit.g, lit.b));\n";
      Add(out, "    if (most > %.3f) lit *= (%.3f - %.3f * exp((%.3f - most) / %.3f)) / most;\n", look.knee, look.top,
          look.top - look.knee, look.knee, look.top - look.knee);
      Add(out, "    col%d.rgb = mat * clamp(lit / %.1f, 0.0, 1.0);\n", chan, s);
    } else {
      Add(out, "    col%d.%s = mat * clamp(lacc, 0.0, 1.0);\n", chan, sw);
    }
  } else {
    Add(out, "    col%d.%s = mat;\n", chan, sw);
  }
  Add(out, "  }\n");
}

} // namespace

std::string GxVertexShader(const ShaderKey &k) {
  std::string out = "#version 300 es\nprecision highp float;\nprecision highp int;\n";
  out += kUniformBlocks;
  out += "uniform uvec3 uMtx;\n";
  if (k.orthographic)
    out += "uniform float uWiden;\n";
  out += "layout(location = 0) in vec3 aPos;\n";
  if (Has(k, 1u))
    out += "layout(location = 1) in vec3 aNrm;\n";
  if (Has(k, 2u))
    out += "layout(location = 2) in vec3 aBin;\nlayout(location = 3) in vec3 aTan;\n";
  if (Has(k, 4u))
    out += "layout(location = 4) in vec4 aClr0;\n";
  if (Has(k, 8u))
    out += "layout(location = 5) in vec4 aClr1;\n";
  for (int i = 0; i < 8; i++)
    if (Has(k, 16u << i))
      Add(out, "layout(location = %d) in vec2 aTex%d;\n", 6 + i, i);
  if (Has(k, 1u << 12))
    out += "layout(location = 14) in uvec3 aMtx;\n";
  const char *outQ = (k.centroid & 1) ? "centroid out" : "out";
  // PSone demake (ShaderKey::centroid bit 1, 3D only): the corners snap to a coarse grid (below). The
  // texture coordinates stay perspective-correct: affine ones, as the PlayStation drew, slid along the
  // game's long polygons as the camera moved (beams, the project owner's report 03.11.2026)
  const bool psx = (k.centroid & 2) && !k.orthographic;
  Add(out, "%s vec4 vColor0;\n%s vec4 vColor1;\n", outQ, outQ);
  for (unsigned i = 0; i < k.numTexGens; i++)
    Add(out, "%s vec3 vTex%u;\n", outQ, i);
  if (psx)
    out += "out vec3 vPsxPos;\nout vec3 vPsxClip;\n";
  if (Studio(k))
    Add(out, "%s vec3 vPos;\n%s vec3 vNrm;\n%s vec3 vMat;\n%s vec3 vAmb;\n", outQ, outQ, outQ, outQ);
  out += "int mtxByte(uvec3 m, int n) {\n"
         "  uint w = n < 4 ? m.x : n < 8 ? m.y : m.z;\n"
         "  return int((w >> uint(8 * (n & 3))) & 63u);\n"
         "}\n";
  out += "void main() {\n";
  out += Has(k, 1u << 12) ? "  uvec3 m = aMtx;\n" : "  uvec3 m = uMtx;\n";
  out += "  int pi = mtxByte(m, 0);\n";
  out += "  vec4 p4 = vec4(aPos, 1.0);\n";
  out += "  vec3 pos = vec3(dot(posTex[pi], p4), dot(posTex[pi + 1], p4), dot(posTex[pi + 2], p4));\n";
  out += "  vec3 nrm = vec3(0.0, 0.0, 1.0);\n  vec3 vbin = vec3(0.0);\n  vec3 vtan = vec3(0.0);\n";
  if (Has(k, 1u)) {
    out += "  int ni = pi & 31;\n";
    out += "  nrm = vec3(dot(nrmMtx[ni].xyz, aNrm), dot(nrmMtx[ni + 1].xyz, aNrm), dot(nrmMtx[ni + 2].xyz, "
           "aNrm));\n";
    out += "  if (dot(nrm, nrm) > 0.0) nrm = normalize(nrm);\n";
    if (Has(k, 2u)) {
      out += "  vbin = vec3(dot(nrmMtx[ni].xyz, aBin), dot(nrmMtx[ni + 1].xyz, aBin), dot(nrmMtx[ni + 2].xyz, "
             "aBin));\n";
      out += "  vtan = vec3(dot(nrmMtx[ni].xyz, aTan), dot(nrmMtx[ni + 1].xyz, aTan), dot(nrmMtx[ni + 2].xyz, "
             "aTan));\n";
    }
  }
  if (k.orthographic)
    out += "  vec4 clip = vec4(proj[0].x * pos.x + proj[0].y, proj[0].z * pos.y + proj[0].w, proj[1].x * pos.z "
           "+ proj[1].y, 1.0);\n";
  else
    out += "  vec4 clip = vec4(proj[0].x * pos.x + proj[0].y * pos.z, proj[0].z * pos.y + proj[0].w * pos.z, "
           "proj[1].x * pos.z + proj[1].y, -pos.z);\n";
  // GX viewport (EFB pixels + 342) to the GL viewport over the whole EFB; no flip
  out += "  float W = vp[1].z, H = vp[1].w;\n";
  out += "  gl_Position = vec4(((vp[0].w - 342.0) * 2.0 / W - 1.0) * clip.w + vp[0].x * 2.0 / W * clip.x,\n"
         "                     ((vp[1].x - 342.0) * 2.0 / H - 1.0) * clip.w + vp[0].y * 2.0 / H * clip.y,\n"
         "                     2.0 * (vp[0].z * clip.z + vp[1].y * clip.w) / 16777215.0 - clip.w, clip.w);\n"
         "  gl_PointSize = max(1.0, proj[1].w);\n";
  // "4:3 (exact)" (GxRenderer::SetWiden): the flat draws (HUD, menus, text) wider around the
  // viewport's centre by the factor the 4:3 picture narrows them; 1 otherwise
  if (k.orthographic)
    out += "  float cx = ((vp[0].w - 342.0) * 2.0 / W - 1.0) * gl_Position.w;\n"
           "  gl_Position.x = cx + (gl_Position.x - cx) * uWiden;\n";
  // The console samples a pixel at 7/12 of its width and height, GLES at 1/2 (Dolphin's pixel centre
  // correction): everything moves 1/12 of a GameCube pixel up and left, so what is thinner than a
  // pixel and lies on a pixel's edge still hits it as there (the rifle scope's horizontal line at 1x
  // fell between two rows, user report 29.10.2026). EFB rows grow with GL's y here (no flip).
  out += "  gl_Position.xy -= gl_Position.w * vec2(1.0 / (6.0 * W), 1.0 / (6.0 * H));\n";
  // PSone demake: the corners snap to a grid of half the GameCube's pixels (320 wide), as the
  // PlayStation's whole-pixel corners made the polygons wobble. The depth stays that of the surface as
  // the game placed it: the fragment shader takes it from the plane through the unsnapped corners
  // (vPsxPos) where the ray through the pixel (vPsxClip, the snapped position) meets it. With the
  // corners' depths snapped along (until 0.98.0) or moved within the plane their normals give (the
  // first fix of 0.98.1), surfaces close together tilted by different amounts: a carpet sank below the
  // floor, walls flickered at the skirting, Ashley's belt and the fireplaces' bricks flickered, and
  // blinking items showed through the walls of huts (the owner's dumps of 04.11.2026).
  if (psx) {
    out += "  vPsxPos = pos;\n"
           "  if (gl_Position.w > 0.0) {\n"
           "    vec2 g = vec2(W, H) * 0.25;\n"
           "    gl_Position.xy = floor(gl_Position.xy / gl_Position.w * g + 0.5) / g * gl_Position.w;\n"
           "  }\n"
           "  vPsxClip = gl_Position.xyw;\n";
  }
  // lighting channels
  out += "  vec4 col0 = vec4(1.0);\n  vec4 col1 = vec4(1.0);\n";
  for (unsigned c = 0; c < 2 && c < k.numChans; c++) {
    Light(out, k, static_cast<int>(c), false);
    Light(out, k, static_cast<int>(c), true);
  }
  if (k.numChans == 0)
    out += Has(k, 4u) ? "  col0 = aClr0;\n" : "  col0 = vec4(1.0);\n";
  if (k.numChans < 2)
    out += Has(k, 8u) ? "  col1 = aClr1;\n" : "  col1 = col0;\n";
  out += "  vColor0 = col0;\n  vColor1 = col1;\n";
  if (Studio(k))
    StudioVertex(out, k);
  // texture coordinate generation
  for (unsigned i = 0; i < k.numTexGens; i++) {
    const std::uint32_t g = k.texGen[i];
    const unsigned proj = (g >> 1) & 1, form = (g >> 2) & 1, type = (g >> 4) & 7, row = (g >> 7) & 31;
    Add(out, "  {\n    vec4 src = vec4(0.0, 0.0, 1.0, 1.0);\n");
    if (row == 0)
      out += "    src = vec4(aPos, 1.0);\n";
    else if (row == 1 && Has(k, 1u))
      out += "    src = vec4(aNrm, 1.0);\n";
    else if (row == 2)
      out += "    src = col0;\n";
    else if (row == 3 && Has(k, 2u))
      out += "    src = vec4(aTan, 1.0);\n";
    else if (row == 4 && Has(k, 2u))
      out += "    src = vec4(aBin, 1.0);\n";
    else if (row >= 5 && row <= 12 && Has(k, 16u << (row - 5)))
      Add(out, "    src = vec4(aTex%u, 1.0, 1.0);\n", row - 5);
    if (form == 0)
      out += "    src.z = 1.0;\n";
    if (type == 1) { // emboss: the source coordinate moved along the light in tangent space
      const unsigned source = (g >> 12) & 7, light = (g >> 15) & 7;
      if (source < i && Has(k, 2u)) {
        Add(out, "    vec3 ldir = normalize(lights[%u].xyz - pos);\n", light * 5 + 3);
        Add(out, "    vTex%u = vTex%u + vec3(dot(ldir, vtan), dot(ldir, vbin), 0.0);\n", i, source);
      } else if (source < i) {
        Add(out, "    vTex%u = vTex%u;\n", i, source);
      } else {
        Add(out, "    vTex%u = vec3(0.0, 0.0, 1.0);\n", i);
      }
    } else if (type == 2 || type == 3) {
      Add(out, "    vTex%u = vec3(col%u.xy, 1.0);\n", i, type - 2);
    } else {
      Add(out, "    int ti = mtxByte(m, %u);\n", i + 1);
      if (proj)
        Add(out, "    vec3 t = vec3(dot(src, posTex[ti]), dot(src, posTex[ti + 1]), dot(src, posTex[ti + 2]));\n");
      else
        Add(out, "    vec3 t = vec3(dot(src, posTex[ti]), dot(src, posTex[ti + 1]), 1.0);\n");
      if (k.dualTex) {
        const std::uint32_t post = k.postGen[i];
        if (post & 0x100)
          out += "    if (dot(t, t) > 0.0) t = normalize(t);\n";
        const unsigned pr = post & 63;
        Add(out,
            "    t = vec3(dot(postMtx[%u].xyz, t) + postMtx[%u].w, dot(postMtx[%u].xyz, t) + postMtx[%u].w, "
            "dot(postMtx[%u].xyz, t) + postMtx[%u].w);\n",
            pr, pr, pr + 1, pr + 1, pr + 2, pr + 2);
      }
      out += "    if (t.z == 0.0) t.xy = clamp(t.xy / 2.0, vec2(-1.0), vec2(1.0));\n";
      Add(out, "    vTex%u = t;\n", i);
    }
    out += "  }\n";
  }
  out += "}\n";
  return out;
}

namespace {

void ReplaceAll(std::string &s, const std::string &from, const std::string &to) {
  for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size()))
    s.replace(at, from.size(), to);
}

} // namespace

// GxVertexShader with the XFM part and uMtx of the vertex's slot: the same arithmetic on the same
// values, so the merged draw gives the pixels of the single draws.
std::string GxMergedVertexShader(const ShaderKey &k) {
  std::string out = GxVertexShader(k);
  char block[256];
  std::snprintf(block, sizeof(block),
                "layout(std140) uniform XFMM {\n"
                "  uvec4 mSlot[%d];\n"
                "  vec4 mXf[%d];\n"
                "};\n",
                kMergeSlots, kMergeSlots * kMergeRows);
  ReplaceAll(out, "layout(std140) uniform XFM {\n  vec4 posTex[64];\n  vec4 nrmMtx[32];\n};\n", block);
  ReplaceAll(out, "uniform uvec3 uMtx;\n", "");
  char slot[256];
  std::snprintf(slot, sizeof(slot),
                "void main() {\n"
                "  int slot = 0;\n"
                "  for (int s = 1; s < %d; s++) {\n"
                "    if (uint(gl_VertexID) < mSlot[s].w) break;\n"
                "    slot = s;\n"
                "  }\n"
                "  int xb = slot * %d;\n",
                kMergeSlots, kMergeRows);
  // the uses in main (XFL still declares matAmb)
  const std::size_t main = out.find("void main() {\n");
  std::string body = out.substr(main);
  out.resize(main);
  ReplaceAll(body, "void main() {\n", slot);
  ReplaceAll(body, "uvec3 m = uMtx;", "uvec3 m = mSlot[slot].xyz;");
  ReplaceAll(body, "posTex[", "mXf[xb + ");
  ReplaceAll(body, "nrmMtx[", "mXf[xb + 64 + ");
  ReplaceAll(body, "matAmb[", "mXf[xb + 96 + ");
  return out + body;
}

namespace {

const char *kColorIn[16] = {"prev.rgb",     "prev.aaa",     "c0.rgb",       "c0.aaa",
                            "c1.rgb",       "c1.aaa",       "c2.rgb",       "c2.aaa",
                            "textemp.rgb",  "textemp.aaa",  "rastemp.rgb",  "rastemp.aaa",
                            "ivec3(255)",   "ivec3(128)",   "konsttemp.rgb", "ivec3(0)"};
const char *kAlphaIn[8] = {"prev.a", "c0.a", "c1.a", "c2.a", "textemp.a", "rastemp.a", "konsttemp.a", "0"};
const char *kDest[4] = {"prev", "c0", "c1", "c2"};
const char *kKonstConst[8] = {"255", "223", "191", "159", "128", "96", "64", "32"};
const char kChannel[4] = {'r', 'g', 'b', 'a'};

std::string KonstColor(unsigned sel) {
  if (sel < 8)
    return std::string("ivec3(") + kKonstConst[sel] + ")";
  if (sel >= 0x0C && sel <= 0x0F)
    return "konst[" + std::to_string(sel - 0x0C) + "].rgb";
  if (sel >= 0x10)
    return "konst[" + std::to_string(sel & 3) + "]." + std::string(3, kChannel[(sel - 0x10) >> 2]);
  return "ivec3(0)";
}

std::string KonstAlpha(unsigned sel) {
  if (sel < 8)
    return kKonstConst[sel];
  if (sel >= 0x10)
    return "konst[" + std::to_string(sel & 3) + "]." + std::string(1, kChannel[(sel - 0x10) >> 2]);
  return "0";
}

std::string Swizzle(std::uint32_t table) {
  std::string s;
  for (int i = 0; i < 4; i++)
    s += kChannel[(table >> (2 * i)) & 3];
  return s;
}

std::atomic<int> gTevMath{kTevMathShift};

// (d + bias) op lerp(a, b, c), scaled, with the hardware's rounding: c is
// widened to 0..256, a scale above one moves inside the lerp, and a rounding
// bias is added before the division by 256 (not with the halving scale).
// Written as SetTevMath says; all of them give the same numbers.
// (measurement only, 09.11.2026, port/docs/whole-program-status.md 0.99.6 B: "Farbmodus") RE4_GX_TEV_TEST=1: the TEV
// simplified as the OUYA branch's fast TEV (no 8-bit steps: no rounding, no wrap to 8 bits, no clamp of an unclamped
// stage, the lerp's factor without c + (c >> 7)); =2: no TEV at all, the first map times the vertex colour (the most
// any simplification could save). Read once; the pictures are not the game's then.
int TevTest() {
  static const int mode = [] {
    const char *v = std::getenv("RE4_GX_TEV_TEST");
    return v && (*v == '1' || *v == '2') ? *v - '0' : 0;
  }();
  return mode;
}

std::string Regular(const char *comp, unsigned bias, unsigned op, unsigned scale) {
  static const char *biasStr[4] = {"", " + 128", " - 128", ""};
  static const char *left[4] = {"", " << 1", " << 2", ""};
  static const char *times[4] = {"", " * 2", " * 4", ""};
  static const char *timesF[4] = {"", " * 2.0", " * 4.0", ""};
  static const char *right[4] = {"", "", "", " >> 1"};
  const std::string c = comp;
  const bool vec = c.size() > 1;
  const std::string d = "((tevin_d." + c + biasStr[bias] + ")" + left[scale] + ")";
  const std::string a = "tevin_a." + c, diff = "(tevin_b." + c + " - tevin_a." + c + ")",
                    factor = "(tevin_c." + c + " + (tevin_c." + c + " >> 7))";
  const char *round = scale != 3 ? (op ? " + 127" : " + 128") : "";
  std::string rounded;
  if (TevTest() == 1)
    return "((" + d + (op ? " - " : " + ") + "((" + a + times[scale] + ") + ((" + diff + " * tevin_c." + c + times[scale] +
           ") >> 8)))" + right[scale] + ")";
  switch (gTevMath.load()) {
  case kTevMathNoShift:
    rounded = "((" + a + times[scale] + ") + (((" + diff + " * " + factor + ")" + times[scale] + round + ") >> 8))";
    break;
  case kTevMathFloat: {
    const std::string f = vec ? "vec3" : "float", i = vec ? "ivec3" : "int";
    rounded = i + "(floor(((" + f + "(" + a + ") * 256.0 + " + f + "(" + diff + ") * " + f + "(" + factor + "))" +
              timesF[scale] + (scale != 3 ? (op ? " + 127.0" : " + 128.0") : "") + ") / 256.0))";
    break;
  }
  case kTevMathBroken16: {
    const std::string shifted = "(((" + a + " << 8) << 16) >> 16)";
    const std::string lerp = "((" + shifted + " + " + diff + " * " + factor + ")" + left[scale] + ")";
    rounded = "((" + lerp + round + ") >> 8)";
    break;
  }
  default: {
    const std::string lerp = "(((" + a + " << 8) + " + diff + " * " + factor + ")" + left[scale] + ")";
    rounded = "((" + lerp + round + ") >> 8)";
    break;
  }
  }
  return "((" + d + (op ? " - " : " + ") + rounded + ")" + right[scale] + ")";
}

const char *kColorCompare[8] = {
    "((tevin_a.r > tevin_b.r) ? tevin_c.rgb : ivec3(0))",
    "((tevin_a.r == tevin_b.r) ? tevin_c.rgb : ivec3(0))",
    "((idot(tevin_a.rgb, comp16) > idot(tevin_b.rgb, comp16)) ? tevin_c.rgb : ivec3(0))",
    "((idot(tevin_a.rgb, comp16) == idot(tevin_b.rgb, comp16)) ? tevin_c.rgb : ivec3(0))",
    "((idot(tevin_a.rgb, comp24) > idot(tevin_b.rgb, comp24)) ? tevin_c.rgb : ivec3(0))",
    "((idot(tevin_a.rgb, comp24) == idot(tevin_b.rgb, comp24)) ? tevin_c.rgb : ivec3(0))",
    "(ivec3(greaterThan(tevin_a.rgb, tevin_b.rgb)) * tevin_c.rgb)",
    "(ivec3(equal(tevin_a.rgb, tevin_b.rgb)) * tevin_c.rgb)"};
const char *kAlphaCompare[8] = {
    "((tevin_a.r > tevin_b.r) ? tevin_c.a : 0)",
    "((tevin_a.r == tevin_b.r) ? tevin_c.a : 0)",
    "((idot(tevin_a.rgb, comp16) > idot(tevin_b.rgb, comp16)) ? tevin_c.a : 0)",
    "((idot(tevin_a.rgb, comp16) == idot(tevin_b.rgb, comp16)) ? tevin_c.a : 0)",
    "((idot(tevin_a.rgb, comp24) > idot(tevin_b.rgb, comp24)) ? tevin_c.a : 0)",
    "((idot(tevin_a.rgb, comp24) == idot(tevin_b.rgb, comp24)) ? tevin_c.a : 0)",
    "((tevin_a.a > tevin_b.a) ? tevin_c.a : 0)",
    "((tevin_a.a == tevin_b.a) ? tevin_c.a : 0)"};

const char *AlphaFunc(unsigned f, const char *ref) {
  // per thread (0.99.5): the shaders are generated on the render thread and on threads of their own at the same time
  // (GL's WarmProgramCache, Vulkan's AheadThread); one buffer pair for all could hand a thread the other's text
  static thread_local char buffer[2][64];
  static thread_local int n;
  static const char *op[8] = {"false", "<", "==", "<=", ">", "!=", ">=", "true"};
  char *b = buffer[n++ & 1];
  if (f == 0 || f == 7)
    snprintf(b, 64, "%s", op[f]);
  else
    snprintf(b, 64, "(prev.a %s %s)", op[f], ref);
  return b;
}

} // namespace

ShaderKey CanonicalShaderKey(const ShaderKey &key) {
  ShaderKey k = key;
  unsigned swaps = 0;
  for (unsigned s = 0; s < 16; s++) {
    if (s >= k.numStages) {
      k.konst[s] = 0;  // (MakeKey leaves them 0; a list's key may not)
      continue;
    }
    const std::uint32_t cc = k.colorEnv[s], ac = k.alphaEnv[s];
    // the stage's inputs a, b, c, d (GxFragmentShader: kColorIn 14 and kAlphaIn 6 are KONST)
    bool colour = false, alpha = false;
    for (int b : {12, 8, 4, 0})
      colour = colour || ((cc >> b) & 15) == 14;
    for (int b : {13, 10, 7, 4})
      alpha = alpha || ((ac >> b) & 7) == 6;
    k.konst[s] = (colour ? k.konst[s] & 0xFFu : 0u) | (alpha ? k.konst[s] & 0xFF00u : 0u);
    swaps |= 1u << (ac & 3) | 1u << ((ac >> 2) & 3);  // its raster and texture swap tables
  }
  for (unsigned t = 0; t < 4; t++)
    if (!(swaps & (1u << t)))
      k.swap[t] = 0;
  if (((k.fog >> 1) & 7) == 0)
    k.fog = 0;  // no fog: its projection bit unused
  return k;
}

namespace {
std::atomic<bool> gSoftAlpha{true};  // GxSetSoftAlpha
}  // namespace

void GxSetSoftAlpha(bool on) { gSoftAlpha.store(on); }

std::string GxFragmentShader(const ShaderKey &k) {
  std::string out = "#version 300 es\nprecision highp float;\nprecision highp int;\n";
  out += kPixelBlock;
  const bool psx = (k.centroid & 2) && !k.orthographic;  // as in GxVertexShader
  if (psx)
    out += RE4_XFL_BLOCK "in vec3 vPsxPos;\nin vec3 vPsxClip;\n";
  const bool studio = Studio(k);  // (never with the PSone demake: MakeKey)
  if (studio && !psx)
    out += RE4_XFL_BLOCK;
  for (int m = 0; m < 8; m++)
    if (k.texMaps & (1u << m))
      Add(out, "uniform sampler2D s%d;\n", m);
  const char *inQ = (k.centroid & 1) ? "centroid in" : "in";
  Add(out, "%s vec4 vColor0;\n%s vec4 vColor1;\n", inQ, inQ);
  for (unsigned i = 0; i < k.numTexGens; i++)
    Add(out, "%s vec3 vTex%u;\n", inQ, i);
  if (studio)
    Add(out, "%s vec3 vPos;\n%s vec3 vNrm;\n%s vec3 vMat;\n%s vec3 vAmb;\n", inQ, inQ, inQ, inQ);
  out += "out vec4 oColor;\n";
  out += "int idot(ivec3 a, ivec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }\n";
  for (int m = 0; m < 8; m++)
    if (k.texMaps & (1u << m))
      Add(out,
          "ivec4 texmap%d(ivec2 c) {\n"
          "  return ivec4(%s(texture(s%d, vec2(c) / (128.0 * mapSize[%d].xy), mapSize[%d].z) * 255.0));\n"
          "}\n",
          m, TevTest() == 1 ? "" : "round", m, m, m);
  out += "void main() {\n";
  // PSone demake: the depth of the unsnapped surface at this pixel (GxVertexShader). Its plane is the one
  // vPsxPos lies on (every value of it is a mix of the three unsnapped corners); the ray through the pixel
  // is the viewport and projection backwards from the snapped position. Seen edge-on or where the plane
  // would put the pixel far off, the depth the snapped triangle gives.
  if (psx)
    out += "  float fragZ = gl_FragCoord.z;\n"
           "  {\n"
           "    float W = vp[1].z, H = vp[1].w;\n"
           "    vec2 ndc = vPsxClip.xy / vPsxClip.z;\n"
           "    vec2 k = vec2(vp[0].x * 2.0 / W * proj[0].x, vp[0].y * 2.0 / H * proj[0].z);\n"
           "    vec2 c = vec2((vp[0].w - 342.0) * 2.0 / W - 1.0 - 1.0 / (6.0 * W) - vp[0].x * 2.0 / W * proj[0].y,\n"
           "                  (vp[1].x - 342.0) * 2.0 / H - 1.0 - 1.0 / (6.0 * H) - vp[0].y * 2.0 / H * proj[0].w);\n"
           "    vec3 ray = vec3((c - ndc) / k, 1.0);\n"
           "    vec3 n = cross(dFdx(vPsxPos), dFdy(vPsxPos));\n"
           "    float den = dot(n, ray);\n"
           "    float z = dot(n, vPsxPos) / den;\n"
           "    if (abs(den) > 1e-4 * length(n) * length(ray) && z < 0.0 && abs(z - vPsxPos.z) <= 0.5 * abs(vPsxPos.z))\n"
           "      fragZ = clamp((vp[0].z * (proj[1].x * z + proj[1].y) / -z + vp[1].y) / 16777215.0, 0.0, 1.0);\n"
           "  }\n"
           "  gl_FragDepth = fragZ;\n";
  if (TevTest() == 2) {
    // (measurement only) the first map times the vertex colour, the fog and alpha test left out
    int first = -1;
    for (int m = 0; m < 8 && first < 0; m++)
      if (k.texMaps & (1u << m))
        first = m;
    if (first >= 0 && k.numTexGens)
      Add(out, "  oColor = clamp(vColor0, 0.0, 1.0) * texture(s%d, vTex0.xy);\n}\n", first);
    else
      out += "  oColor = clamp(vColor0, 0.0, 1.0);\n}\n";
    return out;
  }
  const bool fast = TevTest() == 1;
  out += "  ivec4 prev = colors[0];\n  ivec4 c0 = colors[1];\n  ivec4 c1 = colors[2];\n  ivec4 c2 = colors[3];\n";
  out += "  ivec4 rastemp = ivec4(0);\n  ivec4 textemp = ivec4(0);\n  ivec4 konsttemp = ivec4(0);\n";
  out += "  ivec4 tevin_a, tevin_b, tevin_c, tevin_d;\n";
  out += "  ivec2 tevcoord = ivec2(0);\n  int alphabump = 0;\n";
  out += "  ivec3 comp16 = ivec3(1, 256, 0);\n  ivec3 comp24 = ivec3(1, 256, 65536);\n";
  if (studio) {
    StudioLight(out, k);
    out += "  ivec4 ras0 = ivec4(round(clamp(studio, 0.0, 1.0) * 255.0));\n";
  } else
    out += fast ? "  ivec4 ras0 = ivec4(clamp(vColor0, 0.0, 1.0) * 255.0);\n"
              : "  ivec4 ras0 = ivec4(round(clamp(vColor0, 0.0, 1.0) * 255.0));\n";
  out += fast ? "  ivec4 ras1 = ivec4(clamp(vColor1, 0.0, 1.0) * 255.0);\n"
              : "  ivec4 ras1 = ivec4(round(clamp(vColor1, 0.0, 1.0) * 255.0));\n";
  for (unsigned i = 0; i < k.numTexGens; i++)
    Add(out,
        "  ivec2 fixuv%u = ivec2((vTex%u.z == 0.0 ? vTex%u.xy : vTex%u.xy / vTex%u.z) * coordSize[%u].xy * "
        "128.0);\n",
        i, i, i, i, i, i);
  // indirect texture lookups
  for (unsigned s = 0; s < k.numIndStages && s < 4; s++) {
    const unsigned map = (k.indRef >> (6 * s)) & 7, coord = (k.indRef >> (6 * s + 3)) & 7;
    if (coord < k.numTexGens && (k.texMaps & (1u << map)))
      Add(out, "  ivec3 iindtex%u = texmap%u(fixuv%u >> indScale[%u].xy).abg;\n", s, map, coord, s);
    else
      Add(out, "  ivec3 iindtex%u = ivec3(0);\n", s);
  }
  for (unsigned n = 0; n < k.numStages; n++) {
    const std::uint32_t cc = k.colorEnv[n], ac = k.alphaEnv[n], order = k.order[n], ind = k.indCmd[n];
    const unsigned map = order & 7, coord = (order >> 3) & 7, enable = (order >> 6) & 1, chan = (order >> 7) & 7;
    const bool hasCoord = coord < k.numTexGens;
    Add(out, "  // stage %u\n  {\n", n);
    const unsigned bt = ind & 3, fmt = (ind >> 2) & 3, bias = (ind >> 4) & 7, bs = (ind >> 7) & 3,
                   mid = (ind >> 9) & 15, sw = (ind >> 13) & 7, tw = (ind >> 16) & 7, addprev = (ind >> 20) & 1;
    const bool indirect = ind != 0 && bt < k.numIndStages;
    if (indirect) {
      static const char *fmtMask[4] = {"255", "31", "15", "7"};
      static const char *alphaMask[4] = {"248", "224", "240", "248"};
      static const char *biasField[8] = {"", "x", "y", "xy", "z", "xz", "yz", "xyz"};
      static const char *biasAdd[4] = {"-128", "1", "1", "1"};
      if (bs)
        Add(out, "    alphabump = iindtex%u.%c & %s;\n", bt, "xxyz"[bs], alphaMask[fmt]);
      Add(out, "    ivec3 crd = iindtex%u & %s;\n", bt, fmtMask[fmt]);
      if (bias)
        Add(out, "    crd.%s += %s;\n", biasField[bias], biasAdd[fmt]);
      out += "    ivec2 trans = ivec2(0);\n";
      if (mid >= 1 && mid <= 3) {
        const unsigned r = 2 * (mid - 1);
        Add(out, "    trans = ivec2(idot(indMtx[%u].xyz, crd), idot(indMtx[%u].xyz, crd)) >> 3;\n", r, r + 1);
        Add(out, "    if (indMtx[%u].w >= 0) trans = trans >> indMtx[%u].w; else trans = trans << -indMtx[%u].w;\n", r,
            r, r);
      } else if (mid >= 5 && mid <= 7 && hasCoord) {
        const unsigned r = 2 * (mid - 5);
        Add(out, "    trans = (fixuv%u * crd.xx) >> 8;\n", coord);
        Add(out, "    if (indMtx[%u].w >= 0) trans = trans >> indMtx[%u].w; else trans = trans << -indMtx[%u].w;\n", r,
            r, r);
      } else if (mid >= 9 && mid <= 11 && hasCoord) {
        const unsigned r = 2 * (mid - 9);
        Add(out, "    trans = (fixuv%u * crd.yy) >> 8;\n", coord);
        Add(out, "    if (indMtx[%u].w >= 0) trans = trans >> indMtx[%u].w; else trans = trans << -indMtx[%u].w;\n", r,
            r, r);
      }
      static const char *wrap[8] = {"", "(256 << 7)", "(128 << 7)", "(64 << 7)", "(32 << 7)", "(16 << 7)", "0", "0"};
      if (hasCoord) {
        Add(out, "    ivec2 wrapped = fixuv%u;\n", coord);
        if (sw == 6)
          out += "    wrapped.x = 0;\n";
        else if (sw)
          Add(out, "    wrapped.x = wrapped.x & (%s - 1);\n", wrap[sw]);
        if (tw == 6)
          out += "    wrapped.y = 0;\n";
        else if (tw)
          Add(out, "    wrapped.y = wrapped.y & (%s - 1);\n", wrap[tw]);
      } else {
        out += "    ivec2 wrapped = ivec2(0);\n";
      }
      out += addprev ? "    tevcoord += wrapped + trans;\n" : "    tevcoord = wrapped + trans;\n";
    } else if (hasCoord) {
      Add(out, "    tevcoord = fixuv%u;\n", coord);
    } else {
      out += "    tevcoord = ivec2(0);\n";
    }
    const std::string rswap = Swizzle(k.swap[ac & 3]);
    const std::string tswap = Swizzle(k.swap[(ac >> 2) & 3]);
    if (enable && (k.texMaps & (1u << map)))
      Add(out, "    textemp = texmap%u(tevcoord).%s;\n", map, tswap.c_str());
    else
      out += "    textemp = ivec4(255);\n";
    switch (chan) {
    case 0:
      Add(out, "    rastemp = ras0.%s;\n", rswap.c_str());
      break;
    case 1:
      Add(out, "    rastemp = ras1.%s;\n", rswap.c_str());
      break;
    case 5:
      out += "    rastemp = ivec4(alphabump);\n";
      break;
    case 6:
      out += "    rastemp = ivec4(alphabump | (alphabump >> 5));\n";
      break;
    default:
      out += "    rastemp = ivec4(0);\n";
      break;
    }
    const unsigned kc = k.konst[n] & 0xFF, ka = (k.konst[n] >> 8) & 0xFF;
    Add(out, "    konsttemp = ivec4(%s, %s);\n", KonstColor(kc).c_str(), KonstAlpha(ka).c_str());
    const char *mask = fast ? "" : " & 255";
    Add(out, "    tevin_a = ivec4(%s, %s)%s;\n", kColorIn[(cc >> 12) & 15], kAlphaIn[(ac >> 13) & 7], mask);
    Add(out, "    tevin_b = ivec4(%s, %s)%s;\n", kColorIn[(cc >> 8) & 15], kAlphaIn[(ac >> 10) & 7], mask);
    Add(out, "    tevin_c = ivec4(%s, %s)%s;\n", kColorIn[(cc >> 4) & 15], kAlphaIn[(ac >> 7) & 7], mask);
    Add(out, "    tevin_d = ivec4(%s, %s);\n", kColorIn[cc & 15], kAlphaIn[(ac >> 4) & 7]);
    // colour
    {
      const unsigned b = (cc >> 16) & 3, op = (cc >> 18) & 1, clampOut = (cc >> 19) & 1, scale = (cc >> 20) & 3,
                     dest = (cc >> 22) & 3;
      std::string v;
      if (b == 3)
        v = std::string("(tevin_d.rgb + ") + kColorCompare[op | scale << 1] + ")";
      else
        v = Regular("rgb", b, op, scale);
      if (SoftLevel(k) > 0 && clampOut && b != 3 && n + 1 == k.numStages) {
        // the soft character light: what the shine adds bends off too instead of being cut off white
        Add(out, "    vec3 v = vec3(max(%s, ivec3(0)));\n", v.c_str());
        out += "    float most = max(v.r, max(v.g, v.b));\n"
               "    if (most > 190.0) v *= (255.0 - 65.0 * exp((190.0 - most) / 65.0)) / most;\n";
        Add(out, "    %s.rgb = ivec3(v + 0.5);\n", kDest[dest]);
      } else if (fast && !clampOut)
        Add(out, "    %s.rgb = %s;\n", kDest[dest], v.c_str());
      else
        Add(out, "    %s.rgb = clamp(%s, %s);\n", kDest[dest], v.c_str(),
            clampOut ? "ivec3(0), ivec3(255)" : "ivec3(-1024), ivec3(1023)");
    }
    // alpha
    {
      const unsigned b = (ac >> 16) & 3, op = (ac >> 18) & 1, clampOut = (ac >> 19) & 1, scale = (ac >> 20) & 3,
                     dest = (ac >> 22) & 3;
      std::string v;
      if (b == 3)
        v = std::string("(tevin_d.a + ") + kAlphaCompare[op | scale << 1] + ")";
      else
        v = Regular("a", b, op, scale);
      if (fast && !clampOut)
        Add(out, "    %s.a = %s;\n", kDest[dest], v.c_str());
      else
        Add(out, "    %s.a = clamp(%s, %s);\n", kDest[dest], v.c_str(), clampOut ? "0, 255" : "-1024, 1023");
    }
    out += "  }\n";
  }
  if (k.numStages) {
    const unsigned cd = (k.colorEnv[k.numStages - 1] >> 22) & 3, ad = (k.alphaEnv[k.numStages - 1] >> 22) & 3;
    if (cd)
      Add(out, "  prev.rgb = %s.rgb;\n", kDest[cd]);
    if (ad)
      Add(out, "  prev.a = %s.a;\n", kDest[ad]);
  }
  out += fast ? "  prev = clamp(prev, 0, 255);\n" : "  prev = prev & 255;\n";
  if (studio)
    StudioFinish(out);
  // alpha test
  {
    const unsigned f0 = k.alphaTest & 7, f1 = (k.alphaTest >> 3) & 7, logic = (k.alphaTest >> 6) & 3;
    static const char *logicOp[4] = {"&&", "||", "!=", "=="};
    const bool always = (f0 == 7 && f1 == 7) || (logic == 1 && (f0 == 7 || f1 == 7));
    // With MSAA (bit 0 of centroid: samples > 1) the test covers the pixel's samples by how far its alpha lies past
    // the edge, measured against the alpha's change to the next pixel (1.1.0, the project owner, 21.11.2026: smoother
    // edges on foliage, fences and hair; the alpha-to-coverage idea, but through the sample mask, so the alpha the game
    // writes stays as it is). Each comparison "<", "<=", ">", ">=" gets its share (never 0, always 1), AND the smaller,
    // OR the larger (the game's own: "> ref OR > ref", "> ref OR > 255"); "==", "!=" and XOR / XNOR keep the hard test.
    // The written colour is the same; only where the test's edge crosses a pixel some samples stay uncovered. OpenGL ES
    // needs GL_OES_sample_variables (or 3.2) for it, Vulkan has it; without it, and without MSAA, the test as before
    // (the programs of 1 sample unchanged).
    static const bool softOff = [] {  // RE4_GX_SOFT_ALPHA=0: the hard test with MSAA too (a test's comparison)
      const char *v = std::getenv("RE4_GX_SOFT_ALPHA");
      return v && *v == '0';
    }();
    const auto softOk = [](unsigned f) { return f == 0 || f == 1 || f == 3 || f == 4 || f == 6 || f == 7; };
    // the share of a comparison: 0 / 1 for never / always, else the distance past its edge (half a step past the
    // reference, where the hard test flips) in the alpha's change a pixel
    const auto share = [](unsigned f, const char *ref) {
      static thread_local char text[2][160];
      static thread_local int n;
      char *b = text[n++ & 1];
      if (f == 0 || f == 7) {
        std::snprintf(b, 160, "%s", f ? "1.0" : "0.0");
      } else {
        const bool greater = f == 4 || f == 6;
        const char *edge = f == 4 || f == 3 ? "+ 0.5" : "- 0.5";
        if (greater)
          std::snprintf(b, 160, "clamp((float(prev.a) - (float(%s) %s)) / aStep + 0.5, 0.0, 1.0)", ref, edge);
        else
          std::snprintf(b, 160, "clamp(((float(%s) %s) - float(prev.a)) / aStep + 0.5, 0.0, 1.0)", ref, edge);
      }
      return b;
    };
    if (!always && (k.centroid & 1) && !softOff && gSoftAlpha.load() && logic <= 1 && softOk(f0) && softOk(f1)) {
      out.insert(out.find('\n') + 1, "#extension GL_OES_sample_variables : enable\n");
      out += "#if defined(GL_OES_sample_variables) || __VERSION__ >= 320\n";
      out += "  if (alphaRef.w > 1) {\n"
             "    float aStep = max(fwidth(float(prev.a)), 1.0);\n";
      const std::string c0 = share(f0, "alphaRef.x"), c1 = share(f1, "alphaRef.y");
      Add(out, "    float aCov = %s(%s, %s);\n", logic == 0 ? "min" : "max", c0.c_str(), c1.c_str());
      out += "    int aSamples = int(aCov * float(alphaRef.w) + 0.5);\n"
             "    if (aSamples <= 0) discard;\n"
             "    gl_SampleMask[0] = aSamples >= 31 ? -1 : (1 << aSamples) - 1;\n"
             "  } else\n";
      out += "#endif\n";
    }
    if (!always)
      Add(out, "  if (!(%s %s %s)) discard;\n", AlphaFunc(f0, "alphaRef.x"), logicOp[logic],
          AlphaFunc(f1, "alphaRef.y"));
    // the room's leaves and reeds from 0.9 m to 0.45 m before the camera: a pattern of ever fewer pixels, nearer none
    // (gl_FragCoord.w: 1 / distance in mm; only draws with the scene's fog: no display, no menu)
    if (!always && ((k.fog >> 1) & 7) && !k.orthographic)
      out += "  if (fogParam[1].w > 0.5 && gl_FragCoord.w * 900.0 > 1.0) {\n"
             "    float nearPart = clamp((900.0 - 1.0 / gl_FragCoord.w) / 450.0, 0.0, 1.0);\n"
             "    if (fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715)))) < nearPart) discard;\n"
             "  }\n";
  }
  // fog
  {
    const unsigned proj = k.fog & 1, fsel = (k.fog >> 1) & 7;
    if (fsel) {
      Add(out, "  int zc = int(%s * 16777215.0);\n", psx ? "fragZ" : "gl_FragCoord.z");
      if (proj == 0)
        out += "  float ze = (fogParam[0].x * 16777216.0) / (fogParam[0].z - float(zc >> int(fogParam[0].w)));\n";
      else
        out += "  float ze = fogParam[0].x * float(zc) / 16777216.0;\n";
      out += "  float fog = clamp(ze - fogParam[0].y, 0.0, 1.0);\n";
      if (fsel == 4)
        out += "  fog = 1.0 - exp2(-8.0 * fog);\n";
      else if (fsel == 5)
        out += "  fog = 1.0 - exp2(-8.0 * fog * fog);\n";
      else if (fsel == 6)
        out += "  fog = exp2(-8.0 * (1.0 - fog));\n";
      else if (fsel == 7)
        out += "  fog = 1.0 - fog;\n  fog = exp2(-8.0 * fog * fog);\n";
      out += "  int ifog = int(round(fog * 256.0));\n";
      if (gTevMath.load() == kTevMathShift || gTevMath.load() == kTevMathBroken16)
        out += "  prev.rgb = (prev.rgb * (256 - ifog) + ivec3(fogParam[1].xyz) * ifog) >> 8;\n";
      else // the same numbers without prev * 256 (SetTevMath)
        out += "  prev.rgb += ((ivec3(fogParam[1].xyz) - prev.rgb) * ifog) >> 8;\n";
    }
  }
  out += "  oColor = vec4(prev) / 255.0;\n";
  // destination alpha (GXSetDstAlpha) when the renderer lets the shader write it
  out += "  if (alphaRef.z >= 0) oColor.a = float(alphaRef.z) / 255.0;\n}\n";
  return out;
}

void SetTevMath(int mode) { gTevMath = mode >= kTevMathShift && mode <= kTevMathBroken16 ? mode : kTevMathShift; }

int GetTevMath() { return gTevMath.load(); }

const char *TevMathName(int mode) {
  switch (mode) {
  case kTevMathShift:
    return "the lerp as the hardware computes it";
  case kTevMathNoShift:
    return "the lerp without the shift by 8";
  case kTevMathFloat:
    return "the lerp in floats";
  case kTevMathBroken16:
    return "the lerp broken to 16 bits (test)";
  default:
    return "?";
  }
}

} // namespace re4gx
