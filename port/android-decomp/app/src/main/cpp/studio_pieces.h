// CubeEvil4 Studio's model editor, the pieces' shapes (DevJunior, 10.12.2026: "que no se atraviesen" — a shirt put on
// over a body, a jacket over a shirt: what lies under it stays under it; as port/tools/skin_slim.py --inside). Works
// on the models of a disc archive in place: positions moved, nothing else changes size.
#pragma once
#include <cstdint>
#include <set>
#include <string>
#include <array>
#include <map>
#include <vector>

namespace re4::studio::pieces {
using Bytes = std::vector<std::uint8_t>;

// Model `inner` of `archive` (its parts with these colour pictures; all when empty) kept under model `cover` (its
// parts with `coverColours`; all when empty): every position of the inner parts within `reach` mm of the cover's
// surface and not `depth` mm under it is moved there (along the cover's normal). Both in the bind pose, on the same
// skeleton.
bool PushUnder(const Bytes &archive, unsigned inner, const std::set<unsigned> &innerColours, unsigned cover,
               const std::set<unsigned> &coverColours, double depth, double reach, Bytes &out, std::string &log,
               std::string *why);

// The shape (DevJunior, 10.12.2026: "editar los brazos" — their shape; "Ajustar la forma: brazos, hombros, pecho y
// cintura con deslizadores"): the models `models` (the outfit's body, outfit, costume) changed round Leon's bones in
// the bind pose, each position by the bones it hangs on (so the joints between stay smooth): the upper arms and the
// forearms thicker or thinner (factors round their bones), the shoulders higher (mm) and wider (mm each side), the
// chest and the waist (factors round the spine), the thighs (factor). Every character on the same numbering of bones
// (Leon, Ashley, Ada, HUNK, Krauser, Wesker); a bone of cloth or hair goes with the body's bone it hangs from.
struct Shape {
  double arms = 1, forearms = 1, shoulders = 0, width = 0, chest = 1, waist = 1, legs = 1;
  double thick = 0;  // mm out along the surface (a jacket made to fit over what is under it), every position
  // the gizmo on the view (DevJunior, 11.12.2026: "tamaño, rotación y posición"): after the shape, about the parts'
  // centre: p' = centre + move + turn · (size × (p - centre)) (size along the model's axes, turn a 3×3 row-major)
  std::array<double, 3> move{0, 0, 0}, size{1, 1, 1};
  std::array<double, 9> turn{1, 0, 0, 0, 1, 0, 0, 0, 1};
  bool placed() const {
    return move != std::array<double, 3>{0, 0, 0} || size != std::array<double, 3>{1, 1, 1} ||
           turn != std::array<double, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1};
  }
  // (DevJunior, 11.12.2026: "una puntita en el pecho … puntiaguda", "el pantalón se hacía arriba") the parts' surface
  // smoothed (`smooth` rounds, its open edges kept) and their lower half drawn down (`length` mm at the bottom edge)
  int smooth = 0;
  double length = 0;
  // (DevJunior, 01.01.2027: "yo mismo editar proporciones del cuerpo tanto de Ashley como Leon y otros personajes") the
  // hips (factor round their joint, the thighs' tops and a skirt with them) and the calves (round the shins); `legs`
  // are the thighs
  double hips = 1, calves = 1;
  // (DevJunior, 02.01.2027: the chest's front alone, every character) a rounded swell of the two sides of the chest
  // forwards, the back left alone; by place, so that what is worn over it goes along
  double pecs = 1;
  // (the same day: "también las caderas, el trasero") the same for the back of the hips, the front left alone
  double glutes = 1;
  bool none() const {
    return arms == 1 && forearms == 1 && shoulders == 0 && width == 0 && chest == 1 && waist == 1 && legs == 1 &&
           thick == 0 && smooth == 0 && length == 0 && hips == 1 && calves == 1 && pecs == 1 && glutes == 1 && !placed();
  }
};
bool ShapeAdjust(const Bytes &archive, const std::vector<unsigned> &models, const Shape &shape, Bytes &out,
                 std::string &log, std::string *why, const std::set<unsigned> &only = {});
// What a model gives ShapePositions (from re4::SkinnedModel: joints, weights, triangles)
struct SkinnedModelView {
  std::vector<std::array<float, 3>> positions, jointCenter;
  std::vector<unsigned> jointParent;
  std::vector<std::array<int, 3>> weightJoint;
  std::vector<std::array<float, 3>> weightRate;
  std::vector<unsigned> weightCount, positionWeight;
  std::vector<std::array<unsigned, 3>> triangles;  // by position
  std::vector<unsigned> triangleColour;             // each triangle's colour picture
};
SkinnedModelView ViewOf(const Bytes &model);  // throws when it is not a model
// The positions of a model with the shape applied: the live view of the sliders (the viewer draws them at once) and
// what ShapeAdjust writes. Empty: not on Leon's skeleton.
// `only`: just the positions of these colour pictures' parts (empty: all)
std::vector<std::array<float, 3>> ShapePositions(const SkinnedModelView &m, const Shape &shape,
                                                 const std::set<unsigned> &only = {});
// where each part of a model (by colour picture) lies on Leon's skeleton: 1 the head (the head bone and those below it
// carry most of it: face, hair), 2 the hands, 0 elsewhere (the layers leave the head and the hands out at first)
std::map<unsigned, int> PartRegions(const Bytes &model);
// what each part of a model (by colour picture) covers, for its name in the list: 0 not known, 1 the head, 2 the hands,
// 3 the torso, 4 the arms, 5 the hips, 6 the legs, 7 the feet (boots too)
std::map<unsigned, int> PartPlaces(const Bytes &model);
// the centre the gizmo works about: the middle of the box round those parts' positions (all when empty) as loaded
std::array<float, 3> PartsCentre(const SkinnedModelView &m, const std::set<unsigned> &only);

// Layers (DevJunior, 10.12.2026: "un sistema de capas para saber qué va abajo de qué"): the parts given bottom first
// (model, colour picture, level: 1 the lowest; parts of one level are one garment and are not fitted among them).
// grow (DevJunior, 11.12.2026: "que las partes se pudieran autoajustar a los tamaños de las partes que están por
// debajo"): from the lowest level up, each level grows over all below it (PushOver); otherwise from the top down,
// each level is kept under all above it (PushUnder).
struct Layer {
  unsigned model = 0, colour = 0;
  int level = 1;
};
bool ApplyLayers(const Bytes &archive, const std::vector<Layer> &layers, bool grow, double gap, double reach,
                 Bytes &out, std::string &log, std::string *why);

// Some parts of a model (`cover`, colour pictures; empty all) moved out over the surface of other parts (`under`, of
// any models), `gap` mm outside it where they lie within `reach` of it and not that far out; the change fades out
// over the neighbouring points so the piece stays smooth.
struct Parts {
  unsigned model = 0;
  std::set<unsigned> colours;
};
bool PushOver(const Bytes &archive, const Parts &cover, const std::vector<Parts> &under, double gap, double reach,
              Bytes &out, std::string &log, std::string *why);

}  // namespace re4::studio::pieces
