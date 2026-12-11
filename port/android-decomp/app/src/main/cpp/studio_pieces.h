// CubeEvil4 Studio's model editor, the pieces' shapes (DevJunior, 10.12.2026: "que no se atraviesen" — a shirt put on
// over a body, a jacket over a shirt: what lies under it stays under it; as port/tools/skin_slim.py --inside). Works
// on the models of a disc archive in place: positions moved, nothing else changes size.
#pragma once
#include <cstdint>
#include <set>
#include <string>
#include <array>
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
// chest and the waist (factors round the spine), the legs (factor round thighs and shins).
struct Shape {
  double arms = 1, forearms = 1, shoulders = 0, width = 0, chest = 1, waist = 1, legs = 1;
  double thick = 0;  // mm out along the surface (a jacket made to fit over what is under it), every position
  bool none() const {
    return arms == 1 && forearms == 1 && shoulders == 0 && width == 0 && chest == 1 && waist == 1 && legs == 1 &&
           thick == 0;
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

// Layers (DevJunior, 10.12.2026: "un sistema de capas para saber qué va abajo de qué"): the parts given bottom first
// (model, colour picture); each kept under all the layers above it (PushUnder with every one of them as cover).
struct Layer {
  unsigned model = 0, colour = 0;
};
bool ApplyLayers(const Bytes &archive, const std::vector<Layer> &bottomFirst, double depth, double reach, Bytes &out,
                 std::string &log, std::string *why);

}  // namespace re4::studio::pieces
