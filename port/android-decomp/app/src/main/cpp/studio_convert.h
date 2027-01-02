#pragma once
// CubeEvil4 Studio's converter (Mods, 19.11.2026; DevJunior's choice: the UHD skins first, a mod picked with the file
// picker, the result a .zip to import in CubeEvil4): character skins of the PC release (RE4 UHD, Steam 2014:
// em/plXX.udas, little-endian, float vertices, textures in BIO4/imagePackHD) become archives the game reads from the
// GameCube discs (em/plXX.drs, big-endian, GX display lists, textures in the archive). A port of
// port/tools/uhd_skin_convert.py and port/tools/re4lfs.py; the same output for the same input, except the textures'
// scaling (Pillow's bicubic filter, here a close one) and the painting of a missing face from the disc's (the PC
// tool's bake_texture with scipy): here, as there without scipy, the disc's colour image.
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace re4::studio::convert {

using Bytes = std::vector<std::uint8_t>;

// An .lfs file of the PC release (RDLX, XMemCompress LZX chunks) unpacked; throws on a broken one.
Bytes UnpackLfs(const Bytes &data);
bool IsLfs(const Bytes &data);

// The mod's BIO4/imagePackHD/*.pack files (unpacked): textures by the palette's reference (pack id, index).
class Packs {
public:
  // a .pack file's path (its header is read now, its textures when asked)
  bool add(const std::string &path);
  std::size_t size() const { return packs_.size(); }
  struct Image {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;  // width * height * 4
  };
  bool has(std::uint32_t ref) const { return find(ref) != nullptr; }
  // the DDS image `index` of the pack `ref` as RGBA; false when missing or of a kind this does not read
  bool image(std::uint32_t ref, std::uint32_t index, Image &out, std::string *why) const;

private:
  struct Pack {
    std::uint32_t id;
    std::string path;
    std::vector<std::uint32_t> offsets;
    std::uint64_t fileSize;
  };
  const Pack *find(std::uint32_t ref) const;
  std::vector<Pack> packs_;
};

struct Options {
  int tex = 128;        // largest texture side
  int texColour = 0;    // of the colour (CMPR) textures, 0: tex
  int texOther = 0;     // of the bump, specular and alpha ones, 0: tex
  int palette = 2048;   // most skinning matrices per model
  // parts that may lie elsewhere in the PC skeleton than on the disc (same id and parent); allFree: any such
  bool allFree = true;
  std::set<int> bonesFree;
  // the skeletons differ (more or other parts): draw the main model with the disc's skeleton (Separate Ways' Ada)
  bool rebind = true;
  // GTA skins (ConvertDff): Leon's own head, face and hair stay (a skin without a head of its own); off: folded away
  bool keepHead = false;
  // GTA skins: the weights from Leon's own skin, the nearest of his vertices (0: the skin's own, mapped by bone)
  double transfer = 1.0;
  // GTA skins: the skin once more just under its surface, so that gaps at the joints show its own colours
  bool innerLayer = true;
  // GTA skins and RE4 Remake mods: at most this many triangles of the skin (0: as many as one model holds, 21845,
  // half with the inner layer); a denser skin is reduced
  std::size_t maxSkinTris = 0;
  // GTA skins and RE4 Remake mods: how much the skin is made as thin as Leon round each bone (1 all, 0 its own build; below 0:
  // thicker, by that share round the legs, half of it round the arms and the trunk)
  double fitBody = 0.0;
  // with fitBody: another converted skin (its archive) whose build round each bone this one takes instead of Leon's
  std::vector<std::uint8_t> fitRef;
  // RE4 Remake mods: the trunk sized by the thighs to the head joint (as the GTA skins by the hips to the head) instead
  // of the thighs to the shoulders
  bool trunkToHead = false;
  // XNALara models: the optional items of its parts ("+Group|Option.part" shown, "-Group|Option.part" hidden by
  // XNALara; key "group|option" in small letters) to show or hide instead (DevJunior, 10.12.2026: Dante with or
  // without his coat, each to its own outfit)
  std::set<std::string> xpsShow, xpsHide;
  // RE4 Remake mods: its pieces left out before converting (DevJunior, 16.12.2026: "trae partes que no puedo
  // desactivar desde ese momento"): "<mesh file>" or "<mesh file>|<material>" in small letters (ReModPieces)
  std::set<std::string> reHide;
  // RE4 Remake mods: only these pieces written ("<mesh file>|<material>"), at the size and place they have on the whole
  // outfit (DevJunior, 01.01.2027: "cuando están sin convertir no me deja tomar una en específico"); empty: all
  std::set<std::string> reOnly;
  // RE4 Remake mods: the costume's folder (cha001: its body, the main costume's other parts; "" the character's
  // main one) and the colour variant ("b": <mesh>b.mdf2 ...; "" the base materials)
  std::string reCostume, reVariant;
  // (DevJunior, 10.12.2026, the model editor: "no deberían pasar cosas como en el réquiem que tiene 2 picos en el
  // pantalón ... tampoco su arnés ... debe de deformarse y los hombros un poco más arriba y las manos si se van a
  // reemplazar quitar las manos y poner unas por defecto") rigged models (.fbx, XNALara):
  // between the legs no vertex follows the other leg, the middle partly the hips
  bool crotch = false;
  // gear (straps, belts, chains: as the body under them; holsters, guns, swords, amulets: rigid, one set of weights)
  bool gear = false;
  // the shoulders (clavicles and upper arms) this many mm higher
  double shoulderLift = 0;
  // the hands: false the model's own; true its hands taken off and Leon's put on: those of the archive `handsFrom`
  // (another of Leon's outfits, entries 13..21: the hands' TPL and models) or, empty, the outfit's own
  bool leonHands = false;
  // the open parts (a coat, hair strands: their edges free) drawn from behind too, as XNALara does (the game culls
  // the back of every triangle: through a coat's lapel the chest showed)
  bool twoSided = false;
  // layers: where two parts lie on each other (a coat's lapel on the chest) both take the same weights, so the one
  // under does not come out through the other when the model is turned into Leon's pose or moves
  bool layers = false;
  // hidden skin: triangles under another solid part (the chest under a coat) left out, so they cannot come through
  bool hidden = false;
  // a dense skin is reduced where it is seen (24.12.2026, the "Hound Wolf Canine" mod, 185 000 triangles: a shirt, a vest, a
  // coat over each other, holes in its helmet): what no view from outside reaches is left out first, and the head counts
  // twice its size
  bool seenFirst = false;
  // the face's motions (DevJunior, 10.12.2026: "y también las expresiones"): the model's own head takes the jaw (27),
  // brow (28) and eye (32, 33) weights of the character's own face, matched over the face's size
  bool faceRig = false;
  // seams: corners in the same place (a part cut along its texture seams, two parts meeting) share one set of weights,
  // so no crack opens between them when the model bends
  bool weld = false;
  // a long coat on Leon's jacket bones (86..109, moved down the coat), swung by the game's cloth (runtime/coat_cloth.cpp,
  // patch 0980; the body marked 0xC0)
  bool coatCloth = false;
  // the model's finger bones on Leon's finger joints (34..63), so its fingers close round a weapon
  bool fingers = false;
  // the hybrid rig of the Remake movement framework (E1, DevJunior 19.12.2026: "quiero el sistema de movimiento del
  // remake"): RE4 Remake mods keep their own shape and weights; Leon's skeleton is moved onto the mod's bones instead
  // (port/tools/remake_rig.py: same parts and parents, the Remake's rest pose; part 0 stays). Turns off the fitting
  // (fitBody, trunkToHead, transfer, shoulderLift, crotch)
  bool remakeRig = false;
  // with remakeRig: Leon's skeleton moved onto the mod's joints (the Remake's proportions). Off (DevJunior's choice
  // 20.12.2026: one fixed skeleton for every skin and mod, the game's aiming, IK and cutscenes stay calibrated): the
  // skeleton stays the disc's, the skin is fitted onto it and keeps the Remake's own weights by name
  bool rigMove = false;
  Bytes handsFrom;
  // the PC HUD (ConvertCoreHud): a picture this close to the disc's (mean difference per pixel, 0..255) is not the
  // mod's and stays the disc's
  double hudSame = 14.0;
};

// The disc's archive (`gcName` its file name: pl00.drs ...) with the PC mod's (unpacked .udas) converted into it.
// `log` gets the PC tool's report, a line per entry; false and `why` when it cannot be done.
bool ConvertSkin(const Bytes &gc, const std::string &gcName, const Bytes &pc, const Packs &packs, const Options &o,
                 Bytes &out, std::string &log, std::string *why);

// A GTA San Andreas ped skin (.dff, its textures in the .txd: may be empty) put on Leon's archive of the disc (`gc`,
// pl00 / pl08 / pl09 / pl10): the mesh moved onto his skeleton, his own head, face, hair, outfit and hands folded
// away (studio_dff.inc). `log` gets the report; false and `why` when it cannot be done.
bool ConvertDff(const Bytes &gc, const std::string &gcName, const Bytes &dff, const Bytes &txd, const Options &o,
                Bytes &out, std::string &log, std::string *why);

// An XNALara model (the classic binary generic_item.mesh; studio_fbx.inc) put on the character's archive the same way,
// `files` its pictures by their lower-case file name.
bool ConvertXps(const Bytes &gc, const std::string &gcName, const Bytes &mesh, const std::map<std::string, Bytes> &files,
                const Options &o, Bytes &out, std::string &log, std::string *why);

// An XNALara model's optional items, one per line: "+group|option" (shown by default) or "-group|option" (hidden),
// in the model's order; empty when it has none or cannot be read
std::vector<std::string> XpsOptions(const Bytes &mesh);

// A rigged model as a binary .fbx (7.x; studio_fbx.inc) put on the character's archive as a GTA skin: its bones by
// their names (Blender, Mixamo, Biped, Unreal), `files` its pictures (.png, .tga) by their lower-case file name.
bool ConvertFbx(const Bytes &gc, const std::string &gcName, const Bytes &fbx, const std::map<std::string, Bytes> &files,
                const Options &o, Bytes &out, std::string &log, std::string *why);

// An RE4 Remake (PC, RE Engine) character mod put on Leon's archive the same way (studio_remesh.inc): `files` are its
// files by their path below natives/STM (lower case, '/'), a colour variant's laid over the base folder's.
// An RE4 Remake outfit's pieces for the character of `gcName`: "<mesh file>|<material>|<triangles>" each
std::vector<std::string> ReModPieces(const std::string &gcName, const std::map<std::string, Bytes> &files,
                                     const std::string &costume = "");
// The same pieces with a small picture of each (at most `side` wide and high, RGBA), for a list of layers; those the
// converter leaves out by itself (the eyes' wet shells ...) are not among them. Throws when the mod cannot be read
struct PieceLook {
  std::string piece;  // "<mesh file>|<material>"
  std::size_t triangles;
  int width, height;
  std::vector<std::uint8_t> rgba;
};
std::vector<PieceLook> ReModLooks(const std::string &gcName, const std::map<std::string, Bytes> &files,
                                  const std::string &costume, const std::string &variant, int side);
// An RE4 Remake mod's costumes and colour variants: "<chaNNN>|<meshes>|<letters>" each (the letters of its mdf2
// variants, b..z, each followed by '=' when its materials are the base ones byte for byte)
std::vector<std::string> ReModCostumes(const std::map<std::string, Bytes> &files);
// The remake branch of the mods (DevJunior, 20.12.2026): the RE4 Remake mod's Leon kept on his own skeleton, only made
// lighter, as the bytes of leon/remake.dat (runtime/remake_leon.cpp). o: tex (largest side), reCostume, reHide, reVariant.
bool ConvertReModRemake(const std::map<std::string, Bytes> &files, const Options &o, Bytes &result, std::string &log,
                        std::string *why = nullptr);
bool ConvertReMod(const Bytes &gc, const std::string &gcName, const std::map<std::string, Bytes> &files,
                  const Options &o, Bytes &out, std::string &log, std::string *why);

// The main colours of an RE4 Remake outfit (`files` as for ConvertReMod): up to `n` as "#RRGGBB,..." ("" none)
std::string ReModColours(const std::map<std::string, Bytes> &files, int n);

// An RE4 Remake weapon mod (its meshes under natives/STM/_Chainsaw/Character/wp/wpNN/`wp`, "" the first) put into the
// disc's weapon archive (`gc`, em/wepNN.drs): every model of the weapon anew, as long as the disc's plain one with the
// muzzles on each other, each piece rigid on the disc bone nearest to it, the textures behind the weapon's palette;
// reduced until it fits the weapon's place (0x70000 bytes).
bool ConvertReWeapon(const Bytes &gc, const std::string &gcName, const std::map<std::string, Bytes> &files,
                     const std::string &wp, const Options &o, Bytes &out, std::string &log, std::string *why);

// The PC release's HUD (a texture pack 07000000.pack, the Remake HUD mods) into the disc's core (`gc`, etc/core.das):
// the cockpit's textures (entry 25) of the same id as the PC core's (`pc`, etc/core.udas) from the pack, at a few
// times the disc's size while the core fits the place of a larger core (3 MB)
bool ConvertCoreHud(const Bytes &gc, const Bytes &pc, const Packs &packs, const Options &o, Bytes &out,
                    std::string &log, std::string *why);

// A weapon's place in Leon's hand changed (DevJunior, 03.12.2026: "modificar armas y reemplazarlas a gusto"): every
// model of the weapon in its archive (a disc's em/wepNN.drs or a mod pack's) moved (mm: forward along the barrel, up,
// side), turned (degrees: pitch, yaw, roll) and sized about the grip; its bones, textures and the rest stay.
struct WeaponFit {
  double move[3] = {0, 0, 0};
  double turn[3] = {0, 0, 0};
  double scale = 1.0;
};
bool AdjustWeapon(const Bytes &drs, const std::string &name, const WeaponFit &f, Bytes &out, std::string &log,
                  std::vector<std::size_t> *models, std::string *why);

// The weapon of one archive (`source`: a mod's or the disc's em/wepNN.drs) into another weapon's (`disc`, the disc's
// em/wepMM.drs): its model with its pictures in place of every model of that weapon; the motions, the sounds and the
// program stay the other weapon's (DevJunior, 23.12.2026: "escoger qué arma va a reemplazar el modelo").
bool WeaponTake(const Bytes &disc, const std::string &name, const Bytes &source, Bytes &out, std::string &log,
                std::string *why);

// The disc's weapon archive an RE4 Remake weapon (its folder name, wp4000 ...) replaces; "" none known
const char *ReWeaponTarget(const std::string &wp);

// ---- The model editor's pictures (DevJunior, 10.12.2026: "editar texturas … en tiempo real de forma optimizada";
// his choice: colour per piece, a picture in place, a brush, shine off). An edit of one image of a TPL entry of an
// archive: its colours turned, a picture put in its place (any size, scaled to the image's), its parts drawn without
// the second texture (the shine). Saved in place: the image keeps its size, format and mipmaps, so nothing else in
// the archive moves.
struct PaintEdit {
  unsigned tpl = 0, image = 0;
  float hue = 0;          // degrees
  float saturation = 1;   // factors (1 as it was)
  float brightness = 1;
  float contrast = 1;
  bool matte = false;
  std::vector<unsigned> bins;  // the models drawn with this TPL (their parts with this image as colour lose the shine)
  int replaceWidth = 0, replaceHeight = 0;
  std::vector<std::uint8_t> replace;  // RGBA, replaceWidth * replaceHeight * 4 (empty: the image's own)
  std::vector<std::uint8_t> brush;    // RGBA at the image's size painted over it (alpha: how much; empty: none)
  bool changes() const {
    return hue != 0 || saturation != 1 || brightness != 1 || contrast != 1 || matte || !replace.empty() || !brush.empty();
  }
};
// The image's pixels with the edit's colours, picture and brush (`rgba` the image as it is: width * height * 4)
std::vector<std::uint8_t> PaintPixels(const std::vector<std::uint8_t> &rgba, int width, int height, const PaintEdit &e);
// The archive (a disc archive with its part table) with the edits written in; false and `why` when one cannot be
// (an image with a colour palette, a format the Studio does not write)
bool PaintSave(const Bytes &archive, const std::vector<PaintEdit> &edits, Bytes &out, std::string &log, std::string *why);

// ---- The model editor's pieces (DevJunior, 10.12.2026: "cambiar y editar partes … ponerle la camisa de Leon, editar
// los brazos, y aparte ponerle la chaqueta, tiene que ser muy completo"; as port/tools/skin_graft.py --drop / graft).
// A model's parts by colour texture: (texture, parts) of its non-empty parts (empty: its draws are all GX NOPs)
std::vector<std::pair<unsigned, unsigned>> ModelColours(const Bytes &model);
// The archive with model `entry`'s parts of these colour textures emptied (their draws GX NOPs: they draw nothing,
// no offset moves)
bool PieceHide(const Bytes &archive, unsigned entry, const std::set<unsigned> &colours, Bytes &out, std::string &log,
               std::string *why);
// (DevJunior, 01.01.2027: "liberar espacio al quitar piezas") as PieceHide, and the room it took given back: the corners
// of the emptied parts (not of a face with shapes, nor of a model with baked colours) and the pictures of palette `tpl`
// that only they drew (8x8 then, the numbers of the others kept). `name` the archive's (pl00.drs): which models share it
bool PieceRemove(const Bytes &archive, const std::string &name, unsigned entry, unsigned tpl, const std::set<unsigned> &colours,
                 Bytes &out, std::string &log, std::string *why);
// The same for everything nothing draws in the whole archive
bool Tidy(const Bytes &archive, const std::string &name, Bytes &out, std::string &log, std::string *why);
// One picture of a palette half as wide and as high (its next mipmap level where it has one)
bool PictureHalf(const Bytes &archive, unsigned tpl, unsigned image, Bytes &out, std::string &log, std::string *why);
// The bytes the game loads into the character's place (the data part), and the most that place holds
// (RE4_MOD_PLAYER_MAX, port/whole/runtime/re4_runtime.h)
std::size_t DataBytes(const Bytes &archive);
constexpr std::size_t kPlayerMax = 0x00800000;
// A model of one character's outfit (`model`, `body` that outfit's entry 0) made to hang on another's (`onto` its entry 0):
// each corner goes with its bones to where the other has them, the limbs as long as the other's; bones the other lacks
// give their corners to the one they hang on. As it is when both skeletons are alike
Bytes OntoSkeleton(const Bytes &model, const Bytes &body, const Bytes &onto, bool *changed = nullptr);
// (DevJunior, 02.01.2027: "el studio debería dar la oportunidad de que trajes del personaje puede reemplazar cada modelo o todos")
// Everything the character draws in `source` (an outfit, its name pl01.drs ...) in another archive of the same character
// (`base`, pl11.drs ..., best the disc's): Ashley's pl01, pl05, pl11, pl15, Leon's pl00, pl08, pl09, pl10, Ada's pl0b, pl0c. The
// base keeps its motions, effects and code. Ashley's two kinds number the models apart; where the skeletons differ the
// models are built anew on the base's
bool OutfitOnto(const Bytes &source, const std::string &sourceName, const Bytes &base, const std::string &baseName, Bytes &out,
                std::string &log, std::string *why);
// (DevJunior, 02.01.2027: "el estudio no mueve bien los pesos ... debería moverse bien con el cuerpo", "se rompe el cuerpo") Hips, thighs and
// knees of everything the character draws (not the hands) hung on the hip, thigh and shin bones by where each corner lies, skin and clothes
// alike: they bend together and nothing tears or comes through. What hangs mostly on cloth bones (a coat's tails) and what
// is not on the legs stays. Nothing to change: `out` is the archive
bool LegWeights(const Bytes &archive, const std::string &name, Bytes &out, std::string &log, std::string *why);
// What takes the room, the largest first: models (image -1) and pictures
struct SizeItem {
  std::size_t bytes;
  unsigned entry;
  int image;
  unsigned width, height;
};
std::vector<SizeItem> SizeList(const Bytes &archive);
// (DevJunior, 01.01.2027: "que pueda tomar cabeza de otros modelos instalados que yo quiera") the head of another
// character's archive (`source`, its name pl01.drs ...) on the outfit in place of its own: head, face and hair. Between
// outfits of one kind (Leon's four, Ashley's two ...) the models go over as they are, with the face's movements; else, or
// when the source is a converted skin with its head on its body, the head's triangles are cut out and put on this
// skeleton's head bone (the log starts with "still": the mouth does not move then).
bool HeadTake(const Bytes &target, const std::string &targetName, const Bytes &source, const std::string &sourceName, Bytes &out,
              std::string &log, std::string *why);
// Leon's hands (DevJunior, 11.12.2026: "no me deja quitar las manos que traen y modificarlas por otras"): the game
// draws eight hand models apart from the body (pl_leon.cpp setRightHand/setLeftHand: PL_ARC 0x12..0x19 = entries
// 14..21: open, fist, on the weapon ...) with their palette PL_ARC 0x11 (entry 13), in every Leon archive (pl00, pl08,
// pl09, pl10). HandsTake: all of them and their palette from `source` into `target`; HandsHide: all of them emptied
// (for a skin whose body has its own hands).
bool HandsTake(const Bytes &target, const Bytes &source, Bytes &out, std::string &log, std::string *why);
bool HandsHide(const Bytes &target, Bytes &out, std::string &log, std::string *why);
// (DevJunior, 01.01.2027: "tratar cada cosa del cuerpo como partes independientes … quitar zapatos, bufandas, playeras,
// pantalones") the piece of model `entry` with colour picture `colour` (palette `tpl`) taken apart where its surface
// is not joined: shorts, legs and boots that only share a picture become a piece each, with a picture of its own (the
// same pixels stored once until one is painted). Pairs left and right stay together; buttons and buckles stay on the
// piece they lie on. `why` "one-piece" when there is nothing to take apart.
bool PieceSplit(const Bytes &archive, unsigned entry, unsigned colour, unsigned tpl, Bytes &out, std::string &log,
                std::string *why);
// (DevJunior, 12.12.2026: "editar las skins que ya tengan manos para quitárselas y ponerle las de Leon para que puedan
// moverlas") a skin's own hands on its body (its models with Leon's skeleton, not the eight hands): their triangles
// beyond the wrists cut off (PieceCut's measure along the arm, beyond 2), so the game's eight hands (which close on
// the weapon) are the only ones drawn
bool HandsCut(const Bytes &target, Bytes &out, std::string &log, std::string *why);
// Model `srcEntry` of `source` (its parts with colour textures `only`, all when empty) put in `target` as its entry
// `into`, drawn with palette `intoTpl`: the textures its parts use appended to that palette, the parts renumbered.
// Both on the same skeleton (as many bones).
// (The source's model and palette as the viewer's archive reader gives them: the device's discs read so where a second
// reading of the whole source said "not a model", 10.12.2026.)
bool PieceTake(const Bytes &target, const Bytes &srcModel, const Bytes &srcPalette, const std::set<unsigned> &only,
               unsigned into, unsigned intoTpl, Bytes &out, std::string &log, std::string *why);
// As PieceTake, but the source's parts added to what entry `into` already draws (both in one model, rebuilt: the
// game draws only so many models of an outfit; DevJunior, 10.12.2026, "no puedo añadir más de dos cosas"). A folded
// model in that place is replaced. The parts keep their flags (shine, alpha); the vertices' colours are not kept.
// With `armsOnly` only the piece's arms (its triangles on the arm bones: "ponerle otros brazos").
bool PieceAdd(const Bytes &target, const Bytes &srcModel, const Bytes &srcPalette, const std::set<unsigned> &only,
              unsigned into, unsigned intoTpl, Bytes &out, std::string &log, std::string *why, bool armsOnly = false);
// Sleeves cut (DevJunior, 10.12.2026: "Recortar mangas"): model `entry`'s parts with these colour pictures (all when
// empty) without their triangles on the arms beyond `from` (0 the shoulder, 1 the elbow, 2 the wrist); the model
// rebuilt.
bool PieceCut(const Bytes &archive, unsigned entry, const std::set<unsigned> &colours, double from, Bytes &out,
              std::string &log, std::string *why);
// (DevJunior, 02.01.2027: "reducir o borrar los pies", feet coming out of the boots) the same for the legs: with
// `feet` 1 cut beyond `from` (0 the hip, 1 the knee, 2 the ankle: above 2 only the foot); with `feet` below 1 nothing
// is cut, the feet are made that much smaller around the ankle
bool PieceLegs(const Bytes &archive, unsigned entry, const std::set<unsigned> &colours, double from, double feet, Bytes &out,
               std::string &log, std::string *why);
// of those parts (empty: all) only the neck kept (`from`: 0 the chest's joint, 1 the neck's, 2 the head's height)
bool PieceNeck(const Bytes &archive, unsigned entry, const std::set<unsigned> &colours, double from, Bytes &out,
               std::string &log, std::string *why);
// (DevJunior, 11.12.2026: "me falta el accesorio de las balas") a row of `count` bullets standing on the chest (bone 2),
// `spacing` mm apart, `height` mm from the chest's joint, on the outfit's front; added to model `into` (palette
// `intoTpl`) with a picture of its own (brass and copper)
bool AccessoryBullets(const Bytes &archive, unsigned into, unsigned intoTpl, int count, double spacing, double height,
                      double size, Bytes &out, std::string &log, std::string *why);
// (DevJunior: "voy a ocupar la playera", a new piece) a T-shirt made from a torso piece (model `srcModel`, colour
// picture `srcColour`, its palette `srcTpl`): its shape, a plain dark cotton picture, the neck and a V of `vDepth` mm in
// front in the skin's colour (the arms' picture); added to model `into`, the piece it was made from taken off
// With a skin piece (a model and its palette of another outfit, e.g. Dante as converted with his chest bare, and its
// colour picture) the neck and the V are cut out of the shirt and that skin goes there with its own picture.
bool TShirtFrom(const Bytes &archive, unsigned srcModel, unsigned srcColour, int srcTpl, unsigned into,
                unsigned intoTpl, double vDepth, Bytes &out, std::string &log, std::string *why,
                const Bytes &skinModel = {}, const Bytes &skinPalette = {}, int skinColour = -1);

}  // namespace re4::studio::convert
