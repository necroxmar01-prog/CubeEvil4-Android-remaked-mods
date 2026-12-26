// Ashley's fight (DevJunior, 23.12.2026: "que Ashley pueda tener animaciones de Ada Wong correctamente para usar sus armas y con la
// inteligencia de Luis para combate claro"; "Luis solo le dará su comportamiento de combate, las animaciones de Ada son las que
// faltan"). Part of runtime/ashley_gun.cpp (included inside its unnamed namespace): with her pistol, near Leon and an enemy in
// sight she leaves her standing and walking routines (patch 1015, cSubChar::moveCore) and fights by a routine of her own, built
// like Luis's (src/pl14/pl14.cpp cAction::moveAttack and cRoutine):
//   the gun up (his routine 9) - aim at the nearest, a pause (0xA) - a burst (0xB) - after each burst the target anew, one
//   close to her first - the magazine empty: reload - nobody left: the gun down (0xC); Leon far off: after him.
// Beyond Luis: she steps back from one at arm's length, and to the side out of Leon's line of fire or when he is in hers.
// The motions are Ada's of RE6 on Ashley's skeleton (port/tools/ada_partner_pack.py, a pack's melee/partner.dat), the whole
// body, three heights blended by the target's (cMot3, as Luis's). What is left between the barrel and the target the chest
// turns, so both hands keep their hold. Without that file: her code-made hold as before.

enum FightClip { C_IN, C_OUT, C_RL, C_MID, C_HI, C_LO, C_FMID, C_FHI, C_FLO, C_WF, C_WB, C_WL, C_WR, C_TL, C_TR, C_ID, C_DN, C_NUM };
const char* const kClipName[C_NUM] = {"pt_in", "pt_out", "pt_rl", "pt_mid", "pt_hi", "pt_lo", "pf_mid", "pf_hi", "pf_lo",
                                      "pw_f", "pw_b", "pw_l", "pw_r", "pt_tl", "pt_tr", "pt_id", "pt_dn"};
enum FightState { F_OFF, F_IN, F_AIM, F_SHOT, F_STEP, F_TURN, F_RELOAD, F_DUCK, F_OUT };

const u32 kFightMax = 0x40000;
const int kBurst = 3;                       // (a magnum: 1) rounds a burst (Luis: up to 10 of his fast pistol)
const int kRestLeast = 22, kRestMost = 52;  // frames between bursts (Luis: 0..29, and the way his gun comes up again)
const int kGiveUp = 45;                     // frames without a target before the gun goes down
const f32 kLeonIn = 4500.0f;                // mm from Leon: she stops to fight, ...
const f32 kLeonOut = 6500.0f;               // ... and runs after him again
const f32 kTooClose = 1600.0f;              // mm: she steps back from an enemy
const f32 kStepWay = 900.0f;                // mm of a step's clip
const int kStepRest = 50;                   // frames between two steps
const f32 kPitchHi = 0.97f, kPitchLo = 1.10f;  // radians the clips pt_hi and pt_lo aim up and down
const f32 kFixMost = 0.8f;                  // radians the chest may turn

struct Fight {
    int state, t, clip;     // t: frames in the state
    int burst, rest;        // rounds left of the burst, frames until the next shot
    int none;               // frames without a target
    int stepRest;
    int scan;
    cEm* em;                // her target
    f32 pitch, w;           // the aim's height as posed; the chest's share
    Quaternion fix;         // the chest's turn, in the frame of where she faces
    bool shoot;             // the round leaves this frame (after the pose)
};
Fight gF;
cMot3 gPitch;
char gFightLoaded[1600];
u8* gFightAt = 0;
void* gClip[C_NUM];
int gClipLast[C_NUM];
bool gFightHas = false;

// what she knows this frame
struct Senses {
    bool target;       // an enemy in sight and range
    Vec at;            // ... where she aims
    f32 dist;          // ... mm to him
    int step;          // 0, or C_WB / C_WL / C_WR: where she had better go (free of walls)
};

void fightOff(cEm* a)
{
    if (gF.state) {
        a->Motion.Seq_speed = 1.0f;
    }
    gF.state = F_OFF;
    gF.w = 0.0f;
}

int fightRandom(int n)
{
    static u32 x = 0x6A09E667u;
    x = x * 1664525u + 1013904223u;
    return (int) ((x >> 16) % (u32) n);
}

void loadFight()
{
    const char* path = re4_mod_partner_path();
    if (strcmp(path, gFightLoaded) == 0) {
        return;
    }
    snprintf(gFightLoaded, sizeof(gFightLoaded), "%s", path);
    gFightHas = false;
    memset(&gF, 0, sizeof gF);
    if (gFightAt) {
        re4_mod_em_release(gFightAt);
        gFightAt = 0;
    }
    if (!*path) {
        return;
    }
    FILE* f = re4_mod_fopen(path);
    long size = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
    }
    if (f && size >= 0x40 && size <= (long) kFightMax) {
        gFightAt = (u8*) re4_mod_place_alloc((unsigned long) size, "Ashley's fight (melee/partner.dat)");
    }
    u8* const base = gFightAt;
    const bool whole = base && fread(base, 1, (size_t) size, f) == (size_t) size;
    if (f) {
        fclose(f);
    }
    const u32 count = whole ? be32At(base) : 0;
    bool ok = count >= 2 && count <= 64 && 0x10 + count * 8 <= (u32) size;
    u32 at[65];
    for (u32 i = 0; ok && i < count; i++) {
        at[i] = be32At(base + 0x10 + i * 4);
        ok = at[i] >= 0x10 + count * 8 && at[i] + 8 <= (u32) size && !(at[i] & 3) && (i == 0 || at[i] >= at[i - 1]);
    }
    const u8* tab = ok ? base + at[0] : 0;
    const u32 n = ok && memcmp(tab, "PRT1", 4) == 0 ? be32At(tab + 4) : 0;
    ok = ok && n >= 1 && n <= 64 && at[0] + 8 + n * 16 <= at[1];
    memset(gClip, 0, sizeof gClip);
    for (u32 i = 0; ok && i < n; i++) {
        const u8* r = tab + 8 + i * 16;
        const u32 entry = (u32) (r[12] << 8 | r[13]);
        const int last = r[14] << 8 | r[15];
        ok = entry >= 1 && entry < count && last >= 4 && last < 400;
        for (int k = 0; ok && k < C_NUM; k++) {
            if (strncmp((const char*) r, kClipName[k], 12) == 0) {
                gClip[k] = base + at[entry];
                gClipLast[k] = last;
            }
        }
    }
    for (int k = 0; ok && k < C_NUM; k++) {
        ok = gClip[k] != 0;
    }
    if (!ok) {
        re4_log("ashley: %s is no archive of her fight (%ld bytes): her hold by code", path, size);
        return;
    }
    DvdHeader h;
    memset(&h, 0, sizeof(h));
    h.type = TRANS_MRAM;
    h.size = (u32) size;
    h.dest = (u32) (unsigned long) base;
    re4_formats_part_loaded("mods/partner.drs", 0, 0, &h, (unsigned) (unsigned long) base);
    gFightHas = true;
    re4_log("ashley: %s: her fight, %u of Ada's motions", path, (unsigned) n);
}

// ---- her motions --------------------------------------------------------------------------------------------------

void fightClip(cEm* a, int clip, int blend, int attr)
{
    MotionSetCore(a, &a->Motion, gClip[clip], 0, blend, attr, 0);
    gF.clip = clip;
}

void fightState(cEm* a, int state, int clip, int blend = 4)
{
    gF.state = state;
    gF.t = 0;
    a->Motion.Seq_speed = state == F_RELOAD ? (f32) gClipLast[C_RL] / (f32) reloadFrames() : 1.0f;  // her pistol's own time
    switch (state) {
    case F_AIM:
        gPitch.set(a, gClip[C_MID], gClip[C_HI], gClip[C_LO], 0, (u8) blend, 0, 4, 0);
        gF.clip = C_MID;
        break;
    case F_SHOT:
        gPitch.set(a, gClip[C_FMID], gClip[C_FHI], gClip[C_FLO], 0, 2, 0, 0, 0);
        gF.clip = C_FMID;
        gF.shoot = true;
        break;
    case F_OFF:
        break;
    default:
        fightClip(a, clip, blend, 1);
    }
}

// One frame of the fight: 1 while she is in it, 0 her own routines (the caller hands her back)
int fightStep(cEm* a, const Senses& s)
{
    gF.t++;
    gF.shoot = false;
    if (gF.rest > 0) {
        gF.rest--;
    }
    if (gF.stepRest > 0) {
        gF.stepRest--;
    }
    gF.none = s.target ? 0 : gF.none + 1;
    f32 diff = 0.0f, pitch = 0.0f;
    if (s.target) {
        diff = wrap(atan2f(s.at.x - a->pos.x, s.at.z - a->pos.z) - a->ang.y);
        pitch = atan2f(s.at.y - (a->pos.y + 1330.0f), s.dist > 300.0f ? s.dist : 300.0f);
        if (gF.state != F_TURN && gF.state != F_DUCK) {
            const f32 most = gF.state == F_STEP || gF.state == F_RELOAD ? kTurn * 0.5f : kTurn;
            a->ang.y = wrap(a->ang.y + (diff > most ? most : diff < -most ? -most : diff));
        }
    }
    const f32 dp = pitch - gF.pitch;
    gF.pitch += dp > 0.08f ? 0.08f : dp < -0.08f ? -0.08f : dp;
    if (gF.state == F_AIM || gF.state == F_SHOT) {
        gPitch.move(gF.pitch > 0.0f ? gF.pitch / kPitchHi : gF.pitch / kPitchLo);
    }
    const bool over = MotionMove(a, 0) != 0;
    switch (gF.state) {
    case F_IN:
        if (over) {
            gF.burst = magnum() ? 1 : kBurst;
            gF.rest = 4 + fightRandom(10);
            fightState(a, F_AIM, C_MID, 2);
        }
        break;
    case F_AIM:
        if (!s.target) {
            if (gF.none > kGiveUp) {
                fightState(a, gAmmo < magSize() ? F_RELOAD : F_OUT, gAmmo < magSize() ? C_RL : C_OUT);
            }
        } else if (s.step && gF.stepRest == 0) {
            gF.stepRest = kStepRest + gClipLast[s.step];
            fightState(a, F_STEP, s.step);
        } else if (gAmmo <= 0) {
            fightState(a, F_RELOAD, C_RL);
        } else if (fabsf(diff) > 0.9f) {
            fightState(a, F_TURN, diff > 0.0f ? C_TL : C_TR);
        } else if (gF.rest == 0 && gF.t > 3 && fabsf(diff) < 0.2f && fabsf(dp) < 0.3f) {
            fightState(a, F_SHOT, C_FMID);
        }
        break;
    case F_SHOT:
        if (over || gF.t > gClipLast[C_FMID]) {
            const int gap = fireGap() - gClipLast[C_FMID];
            if (--gF.burst <= 0) {
                gF.burst = magnum() ? 1 : kBurst;
                gF.rest = kRestLeast + fightRandom(kRestMost - kRestLeast + 1);
                gF.scan = 0;  // the target anew
            } else {
                gF.rest = gap > 0 ? gap : 0;
            }
            if (gF.rest == 0 && s.target && !s.step && gAmmo > 0 && fabsf(diff) < 0.2f) {
                fightState(a, F_SHOT, C_FMID);
            } else {
                fightState(a, F_AIM, C_MID, 3);
            }
        }
        break;
    case F_TURN:
        if (over || !s.target || fabsf(diff) < 0.25f) {
            fightState(a, F_AIM, C_MID);
        }
        break;
    case F_RELOAD:
        if (gF.t == reloadFrames() * 3 / 4) {
            gAmmo = magSize();
        }
        if (over) {
            fightState(a, F_AIM, C_MID);
        }
        break;
    case F_STEP:
    case F_DUCK:
        if (over) {
            fightState(a, F_AIM, C_MID, gF.state == F_DUCK ? 6 : 4);
        }
        break;
    case F_OUT:
        if (s.target) {
            fightState(a, F_IN, C_IN, 5);
        } else if (over) {
            fightOff(a);
        }
        break;
    }
    const bool aims = gF.state == F_AIM || gF.state == F_SHOT || gF.state == F_STEP || gF.state == F_TURN;
    gF.w += aims && s.target ? 1.0f / 6.0f : -1.0f / 6.0f;
    gF.w = gF.w > 1.0f ? 1.0f : gF.w < 0.0f ? 0.0f : gF.w;
    return gF.state != F_OFF;
}

Quaternion qback(const Quaternion& a)
{
    const Quaternion r = {-a.x, -a.y, -a.z, a.w};
    return r;
}

// Where the pistol in her hand points: along the hand's own bone (reachArm)
Vec barrelOf(cEm* a)
{
    return unit3(apply(worldRot(a->getPartsPtr(gHand)), v3(-1.0f, 0.0f, 0.0f)));
}

// After her motion, her parts' world matrices made: the chest turned by what the barrel is off the target. The turn follows
// from frame to frame (half of what is left), and rests while the shot kicks.
void fightAim(cEm* a, const Vec& tp, bool target)
{
    cParts* chest = a->getPartsPtr(2);
    if (!chest || !chest->pParent) {
        return;
    }
    if (gF.w <= 0.0f) {
        const Quaternion none = {0.0f, 0.0f, 0.0f, 1.0f};
        gF.fix = none;
        gGrip = a->getPartsPtr(gHand)->world;
        return;
    }
    if (gF.fix.x == 0.0f && gF.fix.y == 0.0f && gF.fix.z == 0.0f && gF.fix.w == 0.0f) {
        gF.fix.w = 1.0f;  // cleared work
    }
    const Quaternion face = axisAngle(v3(0.0f, 1.0f, 0.0f), a->ang.y);
    Quaternion par, own;
    {
        const M3 p = worldRot(chest->pParent);
        Mtx m;
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                m[i][j] = p.m[i][j];
            }
            m[i][3] = 0.0f;
        }
        C_QUATMtx(&par, m);
        const Vec c0 = unit3(v3(chest->l_mat[0][0], chest->l_mat[1][0], chest->l_mat[2][0]));
        const Vec c1 = unit3(v3(chest->l_mat[0][1], chest->l_mat[1][1], chest->l_mat[2][1]));
        const Vec c2 = unit3(v3(chest->l_mat[0][2], chest->l_mat[1][2], chest->l_mat[2][2]));
        m[0][0] = c0.x, m[1][0] = c0.y, m[2][0] = c0.z;
        m[0][1] = c1.x, m[1][1] = c1.y, m[2][1] = c1.z;
        m[0][2] = c2.x, m[1][2] = c2.y, m[2][2] = c2.z;
        C_QUATMtx(&own, m);
    }
    const Quaternion world = qmul(qmul(face, gF.fix), qback(face));
    turnLocal(chest, qmul(qmul(qback(par), qmul(world, par)), own), gF.w);
    a->partsWorldCalc();
    gGrip = a->getPartsPtr(gHand)->world;
    const bool kick = gF.state == F_SHOT && gF.t > 0 && gF.t < 14;
    if (!target || kick || gF.w < 0.5f) {
        return;
    }
    const Vec d = unit3(sub3(tp, gGrip));
    gAim = d;
    Quaternion err;
    quatFromTo(barrelOf(a), d, &err);
    const f32 ang = 2.0f * acosf(err.w > 1.0f ? 1.0f : err.w);
    const f32 part = ang * 0.5f > 0.12f ? 0.12f : ang * 0.5f;
    if (ang > 0.002f) {
        err = axisAngle(v3(err.x, err.y, err.z), part);
        Quaternion next = qmul(qmul(qback(face), qmul(err, face)), gF.fix);
        const f32 l = sqrtf(next.x * next.x + next.y * next.y + next.z * next.z + next.w * next.w);
        next.x /= l, next.y /= l, next.z /= l, next.w /= l;
        const f32 c = fabsf(next.w);
        if (2.0f * acosf(c > 1.0f ? 1.0f : c) < kFixMost) {
            gF.fix = next;
        }
    }
}

// ---- what she sees ------------------------------------------------------------------------------------------------

// mm of `p` beside the line from a to b (seen from above), and how far along it (mm)
f32 beside(const Vec& a, const Vec& b, const Vec& p, f32* along)
{
    const f32 dx = b.x - a.x, dz = b.z - a.z, l = sqrtf(dx * dx + dz * dz);
    if (l < 1.0f) {
        *along = 0.0f;
        return 1e9f;
    }
    *along = ((p.x - a.x) * dx + (p.z - a.z) * dz) / l;
    return ((p.x - a.x) * dz - (p.z - a.z) * dx) / l;  // positive: to the left of the way a -> b (+x of +z)
}

// Room for a step of clip `c`: nothing in the way, and the floor goes on
bool stepFree(cEm* a, int c)
{
    const f32 s = sinf(a->ang.y), k = cosf(a->ang.y);
    const Vec dir = c == C_WB ? v3(-s, 0.0f, -k) : c == C_WL ? v3(k, 0.0f, -s) : v3(-k, 0.0f, s);
    Vec from = a->pos;
    from.y += 700.0f;
    Vec to = add3(from, mul3(dir, kStepWay + 350.0f));
    if (!sees(from, to)) {
        return false;
    }
    Vec at = add3(a->pos, mul3(dir, kStepWay));
    at.y += 300.0f;
    const f32 fl = SatMgr.getFloor(&at, 0, 1000.0f, 1000.0f, 0);
    return fl != -100000.0f && fabsf(fl - a->pos.y) < 350.0f;
}

// Luis's analysis, his nearest valid target; one within two metres of her goes first, then one upon Leon
cEm* fightTarget(cEm* a, const Vec& eye)
{
    cEm* best = 0;
    f32 bestScore = 1e9f;
    const u32 n = EmMgr.getArrayNum();
    for (u32 i = 0; i < n && i < 256; i++) {
        cEm* em = EmMgr.fastAt(i);
        f32 d;
        if (!em || !valid(a, em, eye, 2 * kPi, &d)) {
            continue;
        }
        f32 score = d;
        if (d < 2000.0f) {
            score -= 4000.0f;
        } else if (GetDistance(em->pos, pPL->pos) < 2500.0f * 2500.0f) {
            score -= 1500.0f;
        }
        if (em == gF.em) {
            score -= 400.0f;  // no wavering between two as near
        }
        if (score < bestScore) {
            bestScore = score;
            best = em;
        }
    }
    return best;
}

void sense(cSubChar* a, Senses* s)
{
    memset(s, 0, sizeof *s);
    Vec eye = a->pList->world;
    eye.y += 400.0f;
    f32 d = 0.0f;
    const bool still = gF.em && valid(a, gF.em, eye, 2 * kPi, &d);
    if (--gF.scan <= 0 || !still) {
        cEm* const was = gF.em;
        const bool busy = gF.state == F_SHOT && still;
        if (gF.scan <= 0 || gF.scan % 8 == 0) {
            gF.em = busy ? gF.em : fightTarget(a, eye);
        } else if (!still) {
            gF.em = 0;
        }
        if (gF.scan <= 0) {
            gF.scan = 30;
        }
        if (gF.em && gF.em != was) {
            re4_log("ashley: fights s%d (id 0x%x, hp %d)", slotOf(gF.em), (unsigned) gF.em->id, (int) gF.em->hp);
        }
    }
    if (!gF.em || !valid(a, gF.em, eye, 2 * kPi, &d)) {
        return;
    }
    s->target = true;
    s->dist = d;
    aimPoint(gF.em, &s->at);
    if (gF.state != F_AIM || gF.stepRest) {
        return;
    }
    // where she had better stand
    f32 along;
    if (d < kTooClose && stepFree(a, C_WB)) {
        s->step = C_WB;
        return;
    }
    int side = 0;
    const f32 inHers = beside(a->pos, gF.em->pos, pPL->pos, &along);
    if (fabsf(inHers) < 450.0f && along > 0.0f && along < d) {
        side = inHers > 0.0f ? C_WR : C_WL;  // Leon before her muzzle: away from the side he is on
    } else if (a->plStat & 0x10) {
        const Vec ahead = add3(pPL->pos, v3(sinf(pPL->ang.y) * 6000.0f, 0.0f, cosf(pPL->ang.y) * 6000.0f));
        const f32 inHis = beside(pPL->pos, ahead, a->pos, &along);
        if (fabsf(inHis) < 550.0f && along > 200.0f && along < 6000.0f) {
            // to the side of his line she is on already, as she sees it (she may face any way)
            const f32 turn = pPL->ang.y + (inHis > 0.0f ? kPi * 0.5f : -kPi * 0.5f) - a->ang.y;
            side = sinf(turn) > 0.0f ? C_WL : C_WR;
        }
    }
    if (side && !stepFree(a, side)) {
        side = side == C_WL ? C_WR : C_WL;
        side = stepFree(a, side) ? side : 0;
    }
    s->step = side;
}

bool fightMay(cSubChar* a)
{
    if (!gFightHas || !armed() || ((cModel*) a)->id != 3 || !canShoot(a) || a->r_no_1 == 6 || (s16) pG->pl_life <= 0 ||
        a->flg.check(cSubChar::F_MOVE_TO) || a->m_PlActTime || a->pAnotherRoute) {
        return false;
    }
    const f32 d2 = GetDistance(a->pos, pPL->pos), most = gF.state ? kLeonOut : kLeonIn;
    return a->flg.check(cSubChar::F_STAY) || (d2 < most * most && fabsf(a->pos.y - pPL->pos.y) < 1500.0f);
}

// ---- played by the player (her own chapter): Ada's poses over the routines' --------------------------------------
// (DevJunior, 23.12.2026) while she aims her whole body, while she reloads walking the upper body only; her routines go on
// underneath, so the free camera, the doors and the grabs stay the game's.

const int kPosed = 26;       // the parts the clips turn: 0 hips, 1..16 the upper body, 17..25 the legs
const int kPlayParts = 200;
alignas(16) u8 gKeep[kPlayParts * sizeof(cParts)];
struct Poser {               // a clip on a copy of her parts: its own work and key histories
    MOTION_INFO work;
    HERMITE_KEY hist[kPlayParts][6];
    void* mot;
    cEm* of;
};
Poser gPoser[2];
struct Play {
    f32 w, legs, cross, pitch;
    int clip, t, hold;
    u32 seen;
    Quaternion q[kPosed], from[kPosed];
    Vec hip, fromHip;
};
Play gP;

Quaternion quatOf(const Mtx m)
{
    Mtx r;
    for (int c = 0; c < 3; c++) {
        const Vec v = unit3(v3(m[0][c], m[1][c], m[2][c]));
        r[0][c] = v.x, r[1][c] = v.y, r[2][c] = v.z;
        r[c][3] = 0.0f;
    }
    Quaternion q;
    C_QUATMtx(&q, r);
    return q;
}

// Clip `clip` at `frame` as MotionMove would pose her (keys, the legs on the floor): the parts' turns, the hips' place
bool poseAt(cEm* a, Poser& p, int clip, f32 frame, Quaternion* q, Vec* hip)
{
    int n = 0;
    for (cParts* c = a->pList; c; c = c->pList) {
        if (++n > kPlayParts) {
            return false;
        }
    }
    if (n < kPosed) {
        return false;
    }
    int i = 0;
    for (cParts* c = a->pList; c; c = c->pList, i++) {
        memcpy(gKeep + i * sizeof(cParts), (void*) c, sizeof(cParts));
    }
    Mtx model;
    PSMTXCopy(a->mat, model);
    if (p.mot != gClip[clip] || p.of != a) {
        memset(&p, 0, sizeof p);
        p.work.Mot_flag = 0x20000000 | 0x10000000;  // her own blend motion and leg IK stay hers
        MotionSetCore(a, &p.work, gClip[clip], 0, 0, 4, 0);
        p.work.Mot_flag |= 0x40000000;  // her matrix too
        p.mot = gClip[clip];
        p.of = a;
    }
    i = 0;
    for (cParts* c = a->pList; c; c = c->pList, i++) {
        memcpy(c->motParts.hist, p.hist[i], sizeof p.hist[i]);
    }
    p.work.Hokan_cnt = 0;
    p.work.Seq_frame = frame;
    p.work.Seq_speed = 0.0f;
    MotionSequenceCtrl(&p.work);
    MotionMoveCore(a, &p.work, 0);
    a->partsMatCalc();
    IKInit(a, &p.work);
    a->partsWorldCalc();
    InverseKinematics(a, 1);
    a->partsWorldCalc();
    i = 0;
    for (cParts* c = a->pList; c; c = c->pList, i++) {
        memcpy(p.hist[i], c->motParts.hist, sizeof p.hist[i]);
        if (i < kPosed) {
            q[i] = quatOf(c->l_mat);
        }
    }
    *hip = v3(a->pList->l_mat[0][3], a->pList->l_mat[1][3], a->pList->l_mat[2][3]);
    i = 0;
    for (cParts* c = a->pList; c; c = c->pList, i++) {
        memcpy((void*) c, gKeep + i * sizeof(cParts), sizeof(cParts));
    }
    PSMTXCopy(model, a->mat);
    return true;
}

Vec mixV(const Vec& a, const Vec& b, f32 t) { return add3(a, mul3(sub3(b, a), t)); }

// The pose of this frame: `clip` (a middle height with its high and low ones, or one alone) at `frame`, blended in
bool playPose(cEm* a, int clip, f32 frame, bool aims, bool shows)
{
    if (pG->Frame_cnt - gP.seen > 3) {
        memset(&gP, 0, sizeof gP);
        gP.clip = -1;
    }
    gP.seen = pG->Frame_cnt;
    gP.w += shows ? 1.0f / 6.0f : -1.0f / 6.0f;
    gP.w = gP.w > 1.0f ? 1.0f : gP.w < 0.0f ? 0.0f : gP.w;
    gP.legs += aims ? 1.0f / 6.0f : -1.0f / 6.0f;
    gP.legs = gP.legs > 1.0f ? 1.0f : gP.legs < 0.0f ? 0.0f : gP.legs;
    if (gP.w <= 0.0f) {
        gP.clip = -1;
        return false;
    }
    if (clip != gP.clip) {
        if (gP.clip >= 0) {
            memcpy(gP.from, gP.q, sizeof gP.from);
            gP.fromHip = gP.hip;
            gP.cross = 1.0f;
        }
        gP.clip = clip;
    }
    Quaternion q[kPosed], o[kPosed];
    Vec hip, oHip;
    if (!poseAt(a, gPoser[0], clip, frame, q, &hip)) {
        return false;
    }
    const f32 rate = gP.pitch > 0.0f ? gP.pitch / kPitchHi : -gP.pitch / kPitchLo;
    if ((clip == C_MID || clip == C_FMID) && rate > 0.01f) {
        if (poseAt(a, gPoser[1], clip + (gP.pitch > 0.0f ? 1 : 2), frame, o, &oHip)) {
            const f32 r = rate > 1.0f ? 1.0f : rate;
            for (int i = 0; i < kPosed; i++) {
                const Quaternion m = q[i];
                C_QUATSlerp(&m, &o[i], &q[i], r);
            }
            hip = mixV(hip, oHip, r);
        }
    }
    if (gP.cross > 0.0f) {
        const f32 c = gP.cross * gP.cross * (3.0f - 2.0f * gP.cross);
        for (int i = 0; i < kPosed; i++) {
            const Quaternion m = q[i];
            C_QUATSlerp(&m, &gP.from[i], &q[i], c);
        }
        hip = mixV(hip, gP.fromHip, c);
        gP.cross -= 1.0f / 5.0f;
    }
    memcpy(gP.q, q, sizeof q);
    gP.hip = hip;
    int i = 0;
    for (cParts* c = a->pList; c && i < kPosed; c = c->pList, i++) {
        const bool lower = i == 0 || i >= 17;
        const f32 w = lower ? gP.w * gP.legs : gP.w;
        if (w <= 0.0f) {
            continue;
        }
        if (i == 0) {
            const Vec t = mixV(v3(c->l_mat[0][3], c->l_mat[1][3], c->l_mat[2][3]), hip, w);
            c->l_mat[0][3] = t.x, c->l_mat[1][3] = t.y, c->l_mat[2][3] = t.z;
        }
        turnLocal(c, q[i], w);
    }
    a->partsWorldCalc();
    return true;
}

// Whom she aims at within her cone (gTarget), else straight ahead
Vec playTarget(cEm* a)
{
    Vec eye = a->pList->world;
    eye.y += 400.0f;
    f32 d;
    if (!gTarget || !valid(a, gTarget, eye, kLockCone, &d)) {
        cEm* t = pickTarget(a, eye, kLockCone);
        if (t != gTarget && t) {
            re4_log("ashley: she aims at s%d (id 0x%x, hp %d)", slotOf(t), (unsigned) t->id, (int) t->hp);
        }
        gTarget = t;
    }
    Vec tp;
    if (gTarget) {
        aimPoint(gTarget, &tp);
    } else {
        tp = a->pos;
        tp.x += sinf(a->ang.y) * kRange;
        tp.z += cosf(a->ang.y) * kRange;
        tp.y = a->pos.y + 1330.0f;
    }
    return tp;
}

// One frame of her poses at the aim `tp`: the clip by what she does (gReloading, gP.t the shot's frame), the chest after it.
bool playFrame(cEm* a, const Vec& tp)
{
    const bool reload = gReloading > 0;
    const f32 dx = tp.x - a->pos.x, dz = tp.z - a->pos.z;
    const f32 want = gAiming ? atan2f(tp.y - (a->pos.y + 1330.0f), sqrtf(dx * dx + dz * dz) + 1.0f) : 0.0f;
    const f32 dp = want - gP.pitch;
    gP.pitch += dp > 0.08f ? 0.08f : dp < -0.08f ? -0.08f : dp;
    int clip = C_MID;
    f32 frame;
    if (reload) {
        clip = C_RL;
        frame = (f32) gReloading * (f32) gClipLast[C_RL] / (f32) (reloadFrames() + 1);
        gP.t = 0;
    } else if (gP.t > 0) {
        clip = C_FMID;
        frame = (f32) (gP.t - 1);
        if (++gP.t > gClipLast[C_FMID] + 1) {
            gP.t = 0;
        }
    } else {
        gP.hold = (gP.hold + 1) % gClipLast[C_MID];
        frame = (f32) gP.hold;
    }
    if (!playPose(a, clip, frame, gAiming, gAiming || reload)) {
        gF.w = 0.0f;
        return false;
    }
    gF.state = clip == C_FMID ? F_SHOT : F_AIM;
    gF.t = gP.t;
    gF.w += gAiming && !reload ? 1.0f / 6.0f : -1.0f / 6.0f;
    gF.w = gF.w > 1.0f ? 1.0f : gF.w < 0.0f ? 0.0f : gF.w;
    fightAim(a, tp, gAiming);
    gF.state = F_OFF;
    return true;
}

// Her frame as the player: 0 when nothing of it shows
bool playFight(cEm* a)
{
    gW = 0.0f;
    if (!gAiming) {
        gTarget = 0;
        gFireAsked = false;
    }
    if (!gAiming && gReloading == 0 && gP.w <= 0.0f) {
        return true;
    }
    a->partsWorldCalc();
    const Vec tp = gAiming ? playTarget(a) : add3(a->pos, v3(sinf(a->ang.y) * kRange, 1330.0f, cosf(a->ang.y) * kRange));
    playFrame(a, tp);
    if (gReloading > 0) {
        gFireAsked = false;
    } else if (gFireAsked && gP.w >= 0.99f && gF.w >= 0.99f && gGap == 0) {
        gFireAsked = false;
        if (gAmmo > 0) {
            fire(a, tp, gTarget);
            gGap = fireGap();
            gP.t = 1;
        } else {
            SndCall(0, 7, 0, 0, 0, 0);  // empty: the reload button
        }
    }
    return true;
}
