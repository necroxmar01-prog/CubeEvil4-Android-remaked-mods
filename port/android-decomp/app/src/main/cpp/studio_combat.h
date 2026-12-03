#pragma once
// CubeEvil4 Studio's Combat tab (DevJunior, 01.12.2026: "this should be editable in the Studio app, and the cameras too,
// to see how it looks, and saved"): a mod pack's melee/finish.dat played as the game plays its pairs (Leon on the
// viewer, the Ganado on a second one placed where the pack puts him and moved by the tuning), its melee/fincam.dat's
// camera tracks and the action shot of kicks / parry / escapes, with the game's own arithmetic on melee/combat.cfg
// (port/whole/runtime/combat_cfg.h).
#include "studio_gl.h"
#include "studio_model.h"
#include "../../../../../whole/runtime/combat_cfg.h"

#include <memory>
#include <string>
#include <vector>

namespace re4::studio {

class CombatPreview {
public:
  // finish.dat (fincam.dat: "" none) with the Ganado (a model `bin`, palette `tpl` of an em10.drs, a head `head` on
  // it, -1 none) beside `leon`, whose animations become the file's: per pair "i\tname\tkind\tlast\tcamera 0/1"; ""
  // or why not
  std::string open(Viewer &leon, const std::string &finish, const std::string &fincam, const std::string &ganado,
                   unsigned bin, int tpl, int head, std::vector<std::string> *rows);
  // pair `i` on both models: "" or why not
  std::string select(Viewer &leon, int i);
  // melee/combat.cfg's text
  void tune(const std::string &cfg);
  // 0 the free view (the cameras' paths drawn), 1 through the finisher's camera, 2 through the action shot `shot`
  // (0 kick, 1 parry, 2 escape) from Leon's left (side 1) or right (-1)
  void view(int view, int shot, int side);
  void close(Viewer &leon);
  bool active() const { return on_ && pair_ >= 0 && partner_; }
  // before a draw at `frame`: the Ganado posed (its new textures to `gl` once), the camera (`camera` taken over in
  // the finisher's or the action shot's view) and the lines of the free view; the Ganado to draw (null none)
  const Viewer *prepare(Viewer &leon, float frame, GlView &gl, Camera &camera, ViewOptions &options);
  // the Ganado's start in Leon's frame after the tuning (x, z mm, heading radians), the camera at `frame`
  // (eye, target, up, vertical field of view degrees; false: no such camera for the pair): for the checks
  bool pairStart(float &x, float &z, float &heading) const;
  bool cameraAt(int view, float frame, float last, std::array<float, 3> &eye, std::array<float, 3> &target,
                std::array<float, 3> &up, float &fov) const;

  struct Pair {
    std::string name;
    int kind = 0;
    unsigned leon = 0, enemy = 0, leonEnd = 0;
    float x = 0, z = 0, ang = 0, heading = 0;
  };
  struct Track {
    std::string name;
    int n = 0, last = 0;
    std::vector<float> v;  // n times place, look, up (Leon's frame of that frame), field of view (degrees)
  };

private:
  const Track *trackOf(const std::string &name) const;
  void tunedPair(const Pair &p, float &x, float &z, float &heading) const;
  bool trackCamera(const Track &t, float frame, std::array<float, 3> &eye, std::array<float, 3> &look,
                   std::array<float, 3> &up, float &fov) const;
  void shotCamera(float frame, float last, std::array<float, 3> &eye, std::array<float, 3> &target, float &fov) const;
  void leonPath(Viewer &leon);

  std::vector<Pair> pairs_;
  std::vector<Track> tracks_;
  re4combat::Tuning tune_{};
  std::unique_ptr<Viewer> partner_;
  bool on_ = false, upload_ = false;
  int pair_ = -1, view_ = 0, shot_ = 0, side_ = 1;
  // Leon's root over the pair (the camera tracks are in his frame of each frame): per frame x, z, heading
  std::vector<std::array<float, 3>> path_;
};

}  // namespace re4::studio
