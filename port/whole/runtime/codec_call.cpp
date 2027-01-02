// The radio calls of the 2023 remake (wish of DevJunior, 19.11.2026: "the call system of the remake, a small box at
// the side while you move, talking with Hunnigan, with the hand-at-the-ear animation"; his choices: option A, the
// voice and the subtitles in a corner without pausing, and every call, the story's too, "but Leon only walks, with
// his hand at his ear, as in the remake"). Compiled with the game's flags into libre4_main (re4_gamehooks_obj); on
// with the app's "Remake movement" (re4_move_on, runtime/locomotion.cpp), like the quick pick-up.
//
//  - Patch 0939 (sscrn.cpp OpeSetOpenTerm, the scenario's call: once the player is free): re4_codec_call plays the
//    call itself in the scenario's task, the game going on. The game's own steps where they matter: the call marked
//    heard (OpeMdtSetInit: pG->ope_mdt_bits, ope_mdt_no), the radio's tone (SndStrPlayBlock, strTbl), then the
//    call's voice stream (SndStrReq 0x8C + call, as SsTermMain::OpeMesMove) and its subtitles on their frames
//    (the call's OpeMesSeq table and messages from op/op<stage>.das, the entries OpeMesTblInit takes, MesData
//    type 2 meanwhile; shown where the events show theirs). No sub screen, no event, Leon not moved (the calls
//    that place him somewhere first leave him where he is). When the scenario's task goes on, the call is over,
//    as after the codec screen. Not handled (the game's codec screen as before): another character than Leon or HUNK in his place,
//    a call number out of the table, the data not readable.
//  - Meanwhile Leon walks only: re4_run_held (aim_options.cpp, the run checks of patch 0156 and free_move) says
//    "not held"; the frame hook takes A, B, X, Y, Z, L, R, START and the D-pad from the pad (re4_pad_block) while he
//    is free in the field (not caught, no event: quick-time events get their keys). The stick and the C stick stay.
//  - His left hand at his ear (patch 0940, player.cpp cPlayer::move after moveMatCalcBefore, before the parts'
//    world matrices): the upper arm and the forearm (parts 13, 14; the hand 16) reach with two bones to a point
//    beside and under his left ear (the head part 4), the elbow out to the side, blended in over kArmIn frames and
//    out at the end; only while he is free in the field.
//  - START skips the call (the frame hook sees its press in the pad's raw buttons: re4_pad_raw; the game does not get
//    it meanwhile): the voice stops, the subtitles go, the scenario goes on as after the call.
//  - Nothing else starts meanwhile (DevJunior, 19.11.2026: "control how far the player gets ... and that in a room no
//    enemy appears until it is over"): patch 0941 holds the areas that start something (re4_codec_holds_area: they
//    fire after the call if Leon still stands in them), patch 0942 lets a room script's enemy wait for the call's end
//    (re4_codec_spawn_wait). Doors need A, which is taken anyway.
//  - Leon stays near (DevJunior, 19.11.2026: "that he cannot leave the section"): within kLeash of where the call
//    began (re4_codec_arm puts him back onto that circle); the Ganados leave him alone meanwhile ("that they do not
//    see Leon"): the game's debug switch DBG_EM_NO_ATK (em10: no approach, no attack), set by the call only if it was
//    off and cleared at its end (the room's start clears the debug words too).
//  - Free to move (DevJunior, 23.12.2026: "quitar la limitante al hablar por radio de movimiento, nada más que no pueda
//    avanzar de zona o bajar y subir escaleras ... solo deja esa restricción cuando estás en el pueblo cuando ves al
//    policía quemándose ... que puedas recoger objetos al mismo tiempo"): Leon runs, goes where he likes in the room and
//    takes items; no leash. Only the call at the village's edge (strictCall, r101, the burning officer in sight)
//    keeps the walk, the leash and the keys as described above. In a free call A and B stay the game's, but of the
//    action prompts only an item's comes (re4_codec_holds_button: no door, ladder, use, hiding, saving), and an item with
//    a question of its own (guns, keys) waits for the call's end: the question and the subtitles share one message. The
//    areas that start something (the room's exits too) do not let him in (re4_codec_wall): held only, he could run past a
//    scene's trigger and the story would miss it. The areas he already stood in when the call began do not count.
//  - The leash also in the call before the church's rope bridges (r108 call 6): DevJunior, 02.01.2027: "porque pasamos al lado de un
//    ganado y se ve mal" (the Ganados leave him alone meanwhile), then "la barrera de radio quítala pero solo deja la del inicio del
//    pueblo antes de la multitud que te ataca y también deja la de iglesia donde apenas vas a ir por los puentes colgantes". All
//    other calls leave him free (strictCall).
//  - The app's box (core_bridge.cpp: Re4CoreSnapshot::codec = the call + 1; core_mode.cpp draws it at the top left).
//  - The scenario's task ended by the game (room change, game over): the frame hook ends the call (stream, message,
//    MesData, the data freed if the room is the same: the room heap 4 it came from is replaced otherwise).
//  - Each step is logged ("codec: ...").
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "pl_body.h"
#include "model.h"
#include "motion.h"
#include "sscrn.h"
#include "mes.h"
#include "snd.h"
#include "event.h"
#include "dvd.h"
#include "main_mem.h"
#include "sce.h"
#include "sce_sys.h"

#include <atomic>
#include <math.h>
#include <stdio.h>
#include <string.h>

extern "C" void re4_carry_room(cPlayer* pl);  // carry_room.cpp
extern "C" int re4_plays_as_leon(void);  // cheats.cpp (Leon, and HUNK in his place)
extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_add_frame_hook(void (*hook)(unsigned));  // runtime/pad.cpp
extern "C" void re4_pad_block(u16 buttons);                  // runtime/pad.cpp
extern "C" u16 re4_pad_raw(void);                             // runtime/pad.cpp
extern "C" int re4_move_on(void);                            // runtime/locomotion.cpp
extern cPlayer* pPL;

void SetOriginalShape(cModelInfo* pModelInfo);               // game/shape.cpp

namespace {

// SsTermMain::OpeMesSeq (ss_main.h), converted by formats_arc.cpp convertOpeMesSeq
struct Seq {
    u16 be_flag;
    s16 no;
    int frame;  // the frame the entry fires at
    int mes;    // message (-1: wait for the current one)
    int timer;  // frames it stays; -1 ends the call
};

const int kArmIn = 10;           // frames the hand takes to the ear and back
const int kRingFrames = 20;      // the radio's tone before the voice (OpeSetOpenTerm: 21 frames to the radio)
const int kStreamWait = 240;     // frames the voice may take to be ready
const int kMaxFrames = 60 * 60 * 6;  // a call's longest (6 minutes)
const u16 kBlocked = 0x1F7F;     // START, Y, X, B, A, L, R, Z, the D-pad

std::atomic<int> gCall{-1};  // the call playing, -1 none
std::atomic<bool> gHooked{false};
u32 gTick;        // pG->Frame_cnt at the call's last step
u16 gRoom;
void* gOp;        // op/op<stage>.das (room heap)
void* gOc;        // SS/cmn/ss_oc<call>.dat, the codec screen's motions of the call (room heap; the face, below)
ShapeData* gFace; // its sub-file 13: Leon's face animation of the call (ss_term.cpp termMotionSet), 0 none
ShapeData* gPartnerFace;  // its sub-file 15: the partner's (Hunnigan's, Salazar's ...), 0 none
int gFaceFrame;   // its frame (-1: before the voice)
cModelInfo* gFaceHead;  // the head it is set on
bool gFaceFlag;          // be_flag 2 (shapes worked out each frame) set by us on it, taken off after
u8* gMesBak;      // MesData type 2 before the call
u32 gStr;         // the voice stream (SndStrReq)
int gRing = -1;   // the radio's tone (SndStrPlayBlock)
bool gArmWanted;  // the hand to the ear
f32 gArmW;        // its blend
std::atomic<bool> gSkip{false};  // START during the call (the frame hook)
bool gNoAtkSet;   // DBG_EM_NO_ATK set by the call (not by the debug menu)
Vec gStart;       // where Leon was when the call began (the leash)
const f32 kLeash = 3000.0f;  // how far he may walk from there (mm)
// the calls that hold him: the village's edge (r101_execOperator2), the church's rope bridges (r108_operator)
bool strictCall(int no, int room)
{
    return (no == 12 && room == 0x101) || (no == 6 && room == 0x108);
}
bool gFree;                  // this call leaves Leon free
const u16 kBlockedFree = 0x1F7F & ~0x0300;  // all of kBlocked but A and B
u8 gStood[32];               // the areas (by number) he stood in when the call began
int gStoodFrames;            // frames they are still taken down
bool gWall;                  // he ran into one that starts something, this frame
Vec gOpen;                   // where he last was outside of them
u16 gRawPrev;     // the pad's raw buttons at the last frame (START's press)

bool inField(cPlayer* pl)
{
    return pl && pl == pPL && pl->r_no_0 == 0 && (pl->r_no_1 <= 4 || pl->r_no_1 == 6 || pl->r_no_1 == 0xB) &&
           !StaFlagChk(pG, STA_SUB_SCRN) && !StaFlagChk(pG, STA_EVENT);
}

// ---- Leon's face talks and blinks (DevJunior, 29.11.2026: "when he uses the radio, that he talks and blinks too, as
// in the cutscenes"; 04.12.2026: "ya han sido varios intentos y aún no se logra"). The skin's face shapes
// (port/tools/skin_shapes.py, carried from the event head ev0001: 29 slots, 1..8 the mouth, 1 the jaw, 9 the blink) sit
// on the head of Leon's archive, part 6: in the field Body->m_pHead (the event draws the same part for ev0001, patch
// 0906/0907, and there it talks). Body->m_pFace (part 8, the eyes) has none: the attempt of 1.12.2026 took that one
// ("Leon's face has no face shapes (no shapes in the model)" in every report since). The one of 29.11.2026 took the
// head but played the codec's animation whole and gave up when it named a slot past the skin's (the codec's head is
// another model). Now:
//   - the head with face shapes (m_pHead first, else m_pFace);
//   - the jaw (slot 1) flaps while the call's codec animation (SS/cmn/ss_oc<call>.dat sub-file 13, the player's,
//     ss_term.cpp termMotionSet, from the voice's start) moves: his lines; without the file, while the voice plays
//     (kUseCodecMouth: that animation's own mouth channels instead, off);
//   - a blink (slot 9) every few seconds.
// Set on the head's first shape key every frame (shape[0]: rate = the frame, data = our animation; game/trans.cpp works
// the shapes out every frame for a model info with be_flag 2, game/shape.cpp CalculateShape_new), not through ShapeSet:
// the game's ShapeMove steps only m_pFace's list. Our animation lies in the mods' place (bit 31 set: shape.cpp takes a
// table entry >= 0 for an offset still to relocate). ----

const char* const kOcNames[24] = {"101", "102", "103a", "103b", "104", "105", "106", "107", "108", "109", "110", "111",
                                  "112", "201", "202", "203", "204", "205", "206", "301", "302", "303", "304", "305"};

extern "C" void* re4_mod_place_alloc(unsigned long size, const char* what);  // runtime/mod_place.cpp

const unsigned kJaw = 1;          // the skin's jaw slot (ev0001)
const unsigned kMouthTop = 8;     // the mouth: slots 1..8
const unsigned kBlink = 9;        // the blink slot
const unsigned kBufBytes = 2048;  // our animation (header, channels, the synthetic curves)
const unsigned kMaxChannels = 48;
// The codec's own mouth and blink channels on the skin's slots: off. The codec's Leon head is another model than the
// event's ev0001 the skin's shapes come from; whether its slots mean the same is not known (no disc data in the cloud),
// and a wrong slot pulls the face out of shape (the transplant of 27.11.2026). The jaw's flap on the codec's timing
// is sure to look like talking; the log lists the codec's slots for a later look.
const bool kUseCodecMouth = false;

u8* gFaceBuf;            // kBufBytes in the mods' place (taken once)
ShapeData* gUse;         // our animation in gFaceBuf, 0 none
u8* gJawKey;             // the synthetic jaw's value (f32, percent), 0 none
u8* gBlinkKey;           // the synthetic blink's
unsigned gUseFrames;     // frames of the codec's animation (0: none, the flap follows the voice)
bool gLipSync;           // the codec's mouth channels themselves
unsigned gSaidFace;

// a shape slot count of a model (0: no shapes)
unsigned shapesOf(const cModelInfo* h)
{
    if (!h || !h->model_addr || h->model_addr->shapeOfs == 0) {
        return 0;
    }
    return *(const u32*) ((const u8*) h->model_addr + h->model_addr->shapeOfs);
}

cModelInfo* fieldHead()
{
    if (!pPL || pG->pl_type != 0 || !pPL->Body) {
        return 0;
    }
    cModelInfo* h = pPL->Body->m_pHead;
    if (shapesOf(h) > kBlink) {
        return h;
    }
    h = pPL->Body->m_pFace;
    return shapesOf(h) > kJaw ? h : 0;
}

// The channels of a ShapeData (include/model.h; game/shape.cpp CalculateShape_new): flags at 3, slots after them, the
// curves' table 4-aligned + 4 (an entry >= 0 is an offset from the data)
struct Channel {
    u16 flags;
    u8 slot;
    u32 curve;  // its address
};

unsigned channelsOf(const ShapeData* d, Channel* out, unsigned most)
{
    const u8* b = (const u8*) d;
    const unsigned num = d->num;
    const u8* idx = b + 3 + num * 2;
    const s32* tab = (const s32*) ((((unsigned long) (idx + num)) + 3) & ~3ul) + 1;
    unsigned n = 0;
    for (unsigned i = 0; i < num && n < most; i++) {
        u16 f;
        memcpy(&f, b + 3 + i * 2, 2);
        const s32 e = tab[i];
        out[n].flags = f;
        out[n].slot = idx[i];
        out[n].curve = e >= 0 ? (u32) (unsigned long) d + (u32) e : (u32) e;
        n++;
    }
    return n;
}

// a channel's weight (percent) at `frame` (as CalculateShape_new: game/motion.cpp HermiteInterpolation, the y axis)
f32 weightAt(const Channel& c, f32 frame, f32 frames)
{
    HERMITE_SET pp;
    memset(&pp, 0, sizeof(pp));
    pp.Frame = frame;
    pp.Frame_max = frames + 1.0f;
    pp.Attr = 2;
    pp.Data_fmt = (u8) (c.flags >> 12);
    pp.pData = (u8*) (unsigned long) c.curve;
    f32 r[4] = {0, 0, 0, 0};
    u8 hist[8];
    memset(hist, 0, sizeof(hist));
    HermiteInterpolation(&pp, (Vec*) r, (u16*) hist);
    return r[1];
}

// the channels of a face animation that move at `frame` (more than 1.5 % within two frames)
unsigned movingChannels(const ShapeData* d, f32 frame, unsigned frames)
{
    if (!d || frames < 2) {
        return 0;
    }
    if (frame > (f32) (frames - 1)) {
        frame = (f32) (frames - 1);
    }
    Channel all[kMaxChannels];
    const unsigned n = channelsOf(d, all, kMaxChannels);
    unsigned moving = 0;
    const f32 b = frame >= 2.0f ? frame - 2.0f : 0.0f;
    for (unsigned i = 0; i < n; i++) {
        if ((all[i].flags & 4) && fabsf(weightAt(all[i], frame, (f32) frames) - weightAt(all[i], b, (f32) frames)) > 1.5f) {
            moving++;
        }
    }
    return moving;
}

// a synthetic curve (Fcc type 0, game/motion.cpp HermiteInterpolation: per axis u16 keys, u16 frames, 12 bytes a key:
// value, two tangents, big-endian): two keys, frames 0 and 0xFFFF, the same value, flat (one key gives no value between keys);
// returns the y axis' first key (setKey writes both)
const unsigned kSynthAxis = 2 + 2 * 2 + 2 * 12;

u8* synthCurve(u8*& at)
{
    u8* yKey = 0;
    for (int axis = 0; axis < 3; axis++) {
        const u16 two = 2, first = 0, last = 0xFFFF;
        memcpy(at, &two, 2);
        memcpy(at + 2, &first, 2);
        memcpy(at + 4, &last, 2);
        memset(at + 6, 0, 24);
        if (axis == 1) {
            yKey = at + 6;
        }
        at += kSynthAxis;
    }
    return yKey;
}

// a synthetic curve's value (percent; the key values stay big-endian, motion.cpp FCC_F32 reads them bytewise)
void putBe(u8* q, f32 v)
{
    u32 bits;
    memcpy(&bits, &v, 4);
    q[0] = (u8) (bits >> 24);
    q[1] = (u8) (bits >> 16);
    q[2] = (u8) (bits >> 8);
    q[3] = (u8) bits;
}

void setKey(u8* key, f32 v)
{
    putBe(key, v);
    putBe(key + 12, v);
}

f32 keyOf(const u8* key)
{
    const u32 bits = (u32) key[0] << 24 | (u32) key[1] << 16 | (u32) key[2] << 8 | key[3];
    f32 v;
    memcpy(&v, &bits, 4);
    return v;
}

// our animation: `keep` of the codec's channels, then the synthetic jaw / blink when wanted
ShapeData* build(const Channel* keep, unsigned nKeep, u16 frames, bool jaw, bool blink)
{
    const unsigned num = nKeep + (jaw ? 1 : 0) + (blink ? 1 : 0);
    u8* b = gFaceBuf;
    memset(b, 0, kBufBytes);
    const u16 nf = frames < 2 ? 2 : frames;
    memcpy(b, &nf, 2);
    b[2] = (u8) num;
    u8* idx = b + 3 + num * 2;
    s32* tab = (s32*) ((((unsigned long) (idx + num)) + 3) & ~3ul) + 1;
    u8* curves = (u8*) (tab + num);
    curves = (u8*) ((((unsigned long) curves) + 3) & ~3ul);
    unsigned i = 0;
    for (; i < nKeep; i++) {
        memcpy(b + 3 + i * 2, &keep[i].flags, 2);
        idx[i] = keep[i].slot;
        tab[i] = (s32) keep[i].curve;
    }
    gJawKey = gBlinkKey = 0;
    const u16 synthFlags = 4;  // active, Fcc type 0
    if (jaw) {
        memcpy(b + 3 + i * 2, &synthFlags, 2);
        idx[i] = kJaw;
        tab[i] = (s32) (u32) (unsigned long) curves;
        gJawKey = synthCurve(curves);
        i++;
    }
    if (blink) {
        memcpy(b + 3 + i * 2, &synthFlags, 2);
        idx[i] = kBlink;
        tab[i] = (s32) (u32) (unsigned long) curves;
        gBlinkKey = synthCurve(curves);
        i++;
    }
    return (ShapeData*) b;
}

void faceLoad(int no)
{
    gOc = 0;
    gFace = 0;
    gPartnerFace = 0;
    gUse = 0;
    gFaceFrame = -1;
    gFaceHead = 0;
    gUseFrames = 0;
    gLipSync = false;
    gSaidFace = 0;
    cModelInfo* head = fieldHead();
    const unsigned hs = pPL && pPL->Body ? shapesOf(pPL->Body->m_pHead) : 0;
    const unsigned fs = pPL && pPL->Body ? shapesOf(pPL->Body->m_pFace) : 0;
    if (!head) {
        re4_log("codec: call %d: no face shapes on Leon's head (part 6: %u, part 8: %u; the disc's head has none, a "
                "skin made with skin_shapes.py has 29): his face stays still", no, hs, fs);
        return;
    }
    if (!gFaceBuf) {
        gFaceBuf = (u8*) re4_mod_place_alloc(kBufBytes, "the radio call's face");
        if (!gFaceBuf) {
            re4_log("codec: call %d: no room for the face's animation: his face stays still", no);
            return;
        }
    }
    const unsigned have = shapesOf(head);
    // the codec's animation of the call (its timing, and its mouth if it names the skin's slots)
    char name[32];
    sprintf(name, "SS/cmn/ss_oc%s.dat", kOcNames[no]);
    const int req = DvdReadN(name, 0, 0, 0, 0, 4, __FILE__, __LINE__);
    DVD_READINFO info;
    int ret, t = 0;
    void* oc = 0;
    u32 size = 0;
    while ((ret = Dvd.ReadCheck(req, &info)) != 1) {
        if (ret < 0 || ++t > 600) {
            break;
        }
        SceSleep(1);
    }
    if (ret == 1) {
        oc = (void*) (unsigned long) info.start_addr[0][0];
        size = info.read_size[0][0];
    }
    u32* arc = (u32*) oc;
    // the archive's head (formats_arc.cpp, already in host order): its entry count, then (from word 4) the offsets;
    // ss_term.cpp's sub-file 13 is word 13, entry 9 (device report 04.12.2026: the check asked 14 entries of a file
    // with 12, so the face was never read and the jaw flapped through the whole call, Hunnigan's lines too)
    if (oc && size >= 0x40 && arc[0] + 4 > 13 && arc[13] != 0 && arc[13] < size) {
        gFace = (ShapeData*) SS_ARC_PTR(arc, 13);
        if (arc[0] + 4 > 15 && arc[15] != 0 && arc[15] < size) {
            gPartnerFace = (ShapeData*) SS_ARC_PTR(arc, 15);
        }
        gOc = oc;
    } else if (oc) {
        Mem_free(oc);
    }
    Channel all[kMaxChannels], keep[kMaxChannels];
    unsigned nAll = 0, nKeep = 0, mouth = 0;
    bool blinks = false;
    char list[200];
    int at = 0;
    list[0] = 0;
    if (gFace && (gFace->nFrame & 0x3FFF) >= 2) {
        gUseFrames = gFace->nFrame & 0x3FFF;
        nAll = channelsOf(gFace, all, kMaxChannels);
        for (unsigned i = 0; i < nAll; i++) {
            if (!(all[i].flags & 4)) {
                continue;
            }
            if (at < (int) sizeof(list) - 6) {
                at += snprintf(list + at, sizeof(list) - at, " %u", (unsigned) all[i].slot);
            }
            if (kUseCodecMouth && all[i].slot >= 1 && all[i].slot <= kMouthTop && all[i].slot < have) {
                keep[nKeep++] = all[i];
                mouth++;
            } else if (kUseCodecMouth && all[i].slot == kBlink && kBlink < have) {
                keep[nKeep++] = all[i];
                blinks = true;
            }
        }
    } else {
        gFace = 0;
    }
    gLipSync = mouth > 0;
    gUse = build(keep, nKeep, (u16) (gUseFrames ? gUseFrames : 2), !gLipSync, !blinks);
    gFaceHead = head;
    re4_log("codec: call %d: Leon's face on his %s (%u shapes; part 6 %u, part 8 %u): %s%s; the call's codec face %s%s",
            no, head == pPL->Body->m_pHead ? "head (part 6)" : "face (part 8)", have, hs, fs,
            gLipSync ? "its mouth channels" : "the jaw flaps", blinks ? ", its blinks" : ", a blink every few seconds",
            gFace ? "has slots" : "was not read", gFace ? list : "");
    if (!gFace) {
        re4_log("codec: call %d: %s: %s (%u bytes, %u entries): the jaw flaps while the voice plays", no, name,
                oc ? "no face of Leon's in it" : "not readable", (unsigned) size, oc && size >= 4 ? (unsigned) arc[0] : 0u);
    } else {
        re4_log("codec: call %d: the partner's face %s: Leon talks when his face moves more than the partner's", no,
                gPartnerFace ? "read" : "not there (his face alone decides)");
    }
}

// a frame of the face (from the voice's start; the call's step)
void faceStep()
{
    if (!gUse || !gFaceHead || gFaceFrame < 0) {
        return;
    }
    cModelInfo* head = fieldHead();
    if (head != gFaceHead || (head->pShape && head->pShape != gUse)) {
        re4_log("codec: Leon's face taken by the game (%s): ours ends", head != gFaceHead ? "another head" : "an animation");
        gFaceHead = 0;
        gUse = 0;
        return;
    }
    const int f = gFaceFrame;
    const f32 frame = gUseFrames ? (f32) (f < (int) gUseFrames - 1 ? f : (int) gUseFrames - 1) : 0.0f;
    if (gJawKey) {
        // the flap: open and close about four times a second, now wider, now narrower, while he speaks
        f32 talk = 1.0f;
        if (gFace && gUseFrames) {
            // his lines: several channels of the codec's face move at once (a blink or a brow moves one); his turn
            // (DevJunior, 04.12.2026: "habla siempre, no espera su turno"): his face moves more than the partner's
            const unsigned moving = movingChannels(gFace, frame, gUseFrames);
            const unsigned other = gPartnerFace ? movingChannels(gPartnerFace, frame, gPartnerFace->nFrame & 0x3FFF) : 0;
            static f32 heard = 0.0f;
            if (f == 0) {
                heard = 0.0f;
            }
            const f32 now = moving >= 2 && moving > other ? 1.0f : 0.0f;
            heard += (now - heard) * (now > heard ? 0.5f : 0.08f);  // opens at once, closes slowly
            talk = f < (int) gUseFrames ? heard : 0.0f;
        } else if (!gStr) {
            talk = 0.0f;
        }
        const f32 tt = (f32) f;
        const f32 open = 0.5f + 0.5f * sinf(tt * 0.85f);
        const f32 wide = 0.55f + 0.45f * fabsf(sinf(tt * 0.23f + 1.3f));
        setKey(gJawKey, talk * open * wide * 55.0f);  // percent of the skin's jaw
    }
    if (gBlinkKey) {
        const int period = 110 + (f / 110 % 3) * 25;  // every 3.7..5.3 s
        const int k = f % period;
        setKey(gBlinkKey, k < 3 ? (f32) k * 33.0f : k < 6 ? (f32) (6 - k) * 33.0f : 0.0f);
    }
    if (!(head->be_flag & 2)) {
        head->be_flag |= 2;  // trans.cpp works the shapes out only for a model info with be_flag 2
        gFaceFlag = true;
    }
    SetOriginalShape(head);
    head->shape[0].rate = frame;
    head->shape[0].data = gUse;
    if (gSaidFace < 2 && (f == 0 || f == 60)) {
        gSaidFace++;
        const f32 jaw = gJawKey ? keyOf(gJawKey) : 0.0f;
        re4_log("codec: Leon's face, frame %d: %s, the jaw %.0f %%, be_flag 0x%x", f,
                f == 0 ? "started" : "on", (double) jaw, (unsigned) head->be_flag);
    }
    gFaceFrame = f + 1;
}

void faceEnd(bool sameRoom)
{
    if (gFaceHead && fieldHead() == gFaceHead && (!gFaceHead->pShape || gFaceHead->pShape == gUse)) {
        SetOriginalShape(gFaceHead);
    }
    if (gFaceHead && gFaceFlag && fieldHead() == gFaceHead) {
        gFaceHead->be_flag &= ~2;
    }
    gFaceFlag = false;
    gFaceHead = 0;
    gFace = 0;
    gPartnerFace = 0;
    gUse = 0;
    gJawKey = gBlinkKey = 0;
    gFaceFrame = -1;
    if (gOc && sameRoom) {
        Mem_free(gOc);
    }
    gOc = 0;
}

void finish(bool sameRoom, const char* why)
{
    faceEnd(sameRoom);
    if (gStr) {
        SndStrReq(gStr, 8, 0, 0);
        gStr = 0;
    }
    if (gRing >= 0) {
        SndStrStopBlock(gRing);
        gRing = -1;
    }
    cMes.Delete(0);
    if (gNoAtkSet) {
        DbgFlagOff(pG, DBG_EM_NO_ATK);
        gNoAtkSet = false;
    }
    if (gMesBak) {
        MesData.registData(2, gMesBak);
        gMesBak = 0;
    }
    if (gOp && sameRoom) {
        Mem_free(gOp);
    }
    gOp = 0;
    gArmWanted = false;
    if (sameRoom) {
        SysFlagOff(pG, SYS_SCREEN_STOP);  // as the end of OpeSetOpenTerm
    }
    re4_log("codec: call %d %s", gCall.load(), why);
    gCall = -1;
}

void codecFrame(unsigned)
{
    if (gCall.load() < 0 || !pG) {
        return;
    }
    // the scenario's task gone (room change, game over, continue)
    if (G_ROOM_ID != gRoom || pG->Rno0 != 3) {
        finish(false, "ended by the game (room change or game over)");
        return;
    }
    if (!StaFlagChk(pG, STA_SUB_SCRN) && pG->Frame_cnt - gTick > 600) {
        finish(true, "ended: its task stopped");
        return;
    }
    // START skips the call (DevJunior, 19.11.2026: "the ability to skip that talk with a button"): its press while the
    // game does not get it
    const u16 raw = re4_pad_raw();
    const bool startPressed = (raw & 0x1000) && !(gRawPrev & 0x1000);
    gRawPrev = raw;
    // the Ganados leave him alone meanwhile (DevJunior, 19.11.2026: "that they do not see Leon"): the game's own
    // debug switch "enemies do not attack" (em10: no approach, no attack), set only while the call plays
    if (!DbgFlagChk(pG, DBG_EM_NO_ATK)) {
        DbgFlagOn(pG, DBG_EM_NO_ATK);
        gNoAtkSet = true;
    }
    if (inField(pPL)) {
        if (startPressed && !gSkip.exchange(true)) {
            re4_log("codec: call %d skipped (START)", gCall.load());
        }
        re4_pad_block(gFree ? kBlockedFree : kBlocked);
    }
}

// a frame of the call: the task sleeps, the frame counted
void step()
{
    faceStep();
    gTick = pG->Frame_cnt;
    SceSleep(1);
    gTick = pG->Frame_cnt;
}

void show(int mes)
{
    if (StaFlagChk(pG, STA_EVENT) || StaFlagChk(pG, STA_SUB_SCRN)) {
        return;  // an event's or a screen's own messages
    }
    cMes.Delete(0);
    // where the events show their subtitles (event.cpp: x 0x64, over line 0x150)
    const int y = 0x150 - cMes.getLineGap(0) - cMes.getFontHeight(0) - 1;
    cMes.MesSet(mes, 0x64, y, 0x03000054, 0, 0, 4);  // SsTermMain::OpeMesSet's attributes: no stop, kept shown
}

// ---- the hand at the ear: a two-bone reach (as runtime/ashley_gun.cpp's, for Leon's left arm) ----

Vec v3(f32 x, f32 y, f32 z)
{
    Vec v = {x, y, z};
    return v;
}
Vec sub3(const Vec& a, const Vec& b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
Vec add3(const Vec& a, const Vec& b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
Vec mul3(const Vec& a, f32 k) { return v3(a.x * k, a.y * k, a.z * k); }
f32 dot3(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
f32 len3(const Vec& a) { return sqrtf(dot3(a, a)); }
Vec unit3(const Vec& a)
{
    const f32 l = len3(a);
    return l > 1e-6f ? mul3(a, 1.0f / l) : v3(0.0f, 0.0f, 1.0f);
}
struct M3 {
    f32 m[3][3];
};
M3 worldRot(const cCoord* c)
{
    M3 r;
    for (int k = 0; k < 3; k++) {
        const Vec col = unit3(v3(c->mat[0][k], c->mat[1][k], c->mat[2][k]));
        r.m[0][k] = col.x;
        r.m[1][k] = col.y;
        r.m[2][k] = col.z;
    }
    return r;
}
M3 ofQuat(const Quaternion& q)
{
    Mtx t;
    PSMTXQuat(t, &q);
    M3 r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            r.m[i][j] = t[i][j];
        }
    }
    return r;
}
Vec bindPos(const cParts* p)
{
    return v3(-p->lt_inv_mat[0][3], -p->lt_inv_mat[1][3], -p->lt_inv_mat[2][3]);
}
void turnLocal(cParts* p, const Quaternion& q, f32 w)
{
    Quaternion qa, r;
    C_QUATMtx(&qa, p->l_mat);
    C_QUATSlerp(&qa, (Quaternion*) &q, &r, w);
    Vec t = {p->l_mat[0][3], p->l_mat[1][3], p->l_mat[2][3]};
    PSMTXQuat(p->l_mat, &r);
    TransMatrix(p->l_mat, &t);
    ScaleMatrix(p->l_mat, &p->scale);
}

M3 axes(const Vec& x, const Vec& y, const Vec& z)
{
    M3 r;
    const f32 c[3][3] = {{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}};
    memcpy(r.m, c, sizeof(c));
    return r;
}
// a^T b: b's turn seen from a
M3 fromTo(const M3& a, const M3& b)
{
    M3 r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            r.m[i][j] = a.m[0][i] * b.m[0][j] + a.m[1][i] * b.m[1][j] + a.m[2][i] * b.m[2][j];
        }
    }
    return r;
}
Quaternion quatOf(const M3& a)
{
    Mtx t;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            t[i][j] = a.m[i][j];
        }
        t[i][3] = 0.0f;
    }
    Quaternion q;
    C_QUATMtx(&q, t);
    return q;
}
Vec cross3(const Vec& a, const Vec& b)
{
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

// The left arm (13 upper arm, 14 forearm, 15 its turning half, 16 hand) to his left ear (4 the head). Until 22.12.2026 only
// the two bones were bent and the wrist put beside the ear: the hand went on past it over the collar, its palm away from
// him (DevJunior, pictures 130087 / 130089). Now the finger tips lie at the ear, the palm to the head, the wrist under
// it; the elbow turns about its hinge (y) and the forearm takes its share of the hand's turn, as the skeleton is meant.
void armToEar(cPlayer* pl, f32 w)
{
    cParts* u = pl->getPartsPtr(13);
    cParts* f = pl->getPartsPtr(14);
    cParts* t = pl->getPartsPtr(15);
    cParts* h = pl->getPartsPtr(16);
    cParts* head = pl->getPartsPtr(4);
    cParts* ru = pl->getPartsPtr(7);
    if (!u || !f || !t || !h || !head || !ru || !u->pParent) {
        return;
    }
    const f32 l1 = len3(sub3(bindPos(f), bindPos(u))), l2 = len3(sub3(bindPos(h), bindPos(f)));
    if (l1 < 1.0f || l2 < 1.0f) {
        return;
    }
    pl->partsWorldCalc();  // this frame's pose (the game computes it again after us)
    const Vec s = u->world;
    Vec left = sub3(s, ru->world);  // from the right shoulder to the left one
    left.y = 0.0f;
    left = unit3(left);
    const Vec fwd = v3(sinf(pl->ang.y), 0.0f, cosf(pl->ang.y));
    const Vec up = v3(0.0f, 1.0f, 0.0f);
    const M3 hd = worldRot(head);
    const Vec hl = v3(hd.m[0][0], hd.m[1][0], hd.m[2][0]);  // the head's left, up and ahead
    const Vec hu = v3(hd.m[0][1], hd.m[1][1], hd.m[2][1]);
    const Vec hf = v3(hd.m[0][2], hd.m[1][2], hd.m[2][2]);
    const Vec ear = add3(head->world, add3(mul3(hl, 78.0f), mul3(hu, 122.0f)));
    // the fingers up along the jaw to it, a little inwards and back; the palm (-y of the hand) to the head
    const Vec d = unit3(add3(mul3(hu, 0.86f), add3(mul3(hl, -0.12f), mul3(hf, -0.42f))));
    const Vec back = unit3(sub3(hl, mul3(d, dot3(hl, d))));
    const M3 hand = axes(d, back, cross3(d, back));
    const Vec g = add3(ear, add3(mul3(d, -140.0f), mul3(hl, 22.0f)));
    // the elbow out to the side, down and forward
    const Vec pole = add3(add3(left, mul3(up, -0.75f)), mul3(fwd, 0.45f));
    const Vec dv = sub3(g, s);
    f32 dist = len3(dv);
    const Vec dir = unit3(dv);
    if (dist > l1 + l2 - 1.0f) {
        dist = l1 + l2 - 1.0f;
    }
    if (dist < 1.0f) {
        dist = 1.0f;
    }
    const f32 along = (l1 * l1 - l2 * l2 + dist * dist) / (2.0f * dist);
    const f32 hh = l1 * l1 - along * along;
    const Vec p = unit3(sub3(pole, mul3(dir, dot3(pole, dir))));
    const Vec e = add3(add3(s, mul3(dir, along)), mul3(p, hh > 0.0f ? sqrtf(hh) : 0.0f));
    const Vec du = unit3(sub3(e, s)), df = unit3(sub3(g, e));
    const Vec bend = sub3(df, mul3(du, dot3(df, du)));
    if (len3(bend) < 0.02f) {
        return;  // the arm straight: no hinge to tell
    }
    const Vec z = unit3(bend), hinge = cross3(z, du);
    const M3 wu = axes(du, hinge, z), wf = axes(df, hinge, cross3(df, hinge));
    const M3 rel = fromTo(wf, hand);
    const Quaternion qr = quatOf(rel);
    const f32 tw = 2.0f * atan2f(qr.w < 0.0f ? -qr.x : qr.x, fabsf(qr.w)) * 0.45f;
    const Quaternion half = {sinf(tw * 0.5f), 0.0f, 0.0f, cosf(tw * 0.5f)};
    turnLocal(u, quatOf(fromTo(worldRot(u->pParent), wu)), w);
    turnLocal(f, quatOf(fromTo(wu, wf)), w);
    turnLocal(t, half, w);
    turnLocal(h, quatOf(fromTo(ofQuat(half), rel)), w);
}

}  // namespace

extern "C" {

// Patch 0939 (sscrn.cpp OpeSetOpenTerm, the scenario's task, the player free): 1 = the call was played here
int re4_codec_call(int no)
{
    static const int kRingTbl[24] = {3, 3, 0x33, 3, 0x33, 3, 3, 0x33, 3, 0x33, 0x33, 3,
                                     3, 3, 0x33, 3, 3, 3, 3, 0x33, 3, 3, 3, 3};  // OpeSetOpenTerm's strTbl
    if (!re4_move_on() || !pG || !pPL || !re4_plays_as_leon() || no < 0 || no > 23 || gCall.load() >= 0) {
        return 0;
    }
    if (!gHooked.exchange(true)) {
        re4_add_frame_hook(codecFrame);
    }
    char name[32];
    sprintf(name, "op/op%02d.das", pG->stage_no);
    const int req = DvdReadN(name, 0, 0, 0, 0, 4, __FILE__, __LINE__);  // async, on the current (room) heap
    DVD_READINFO info;
    int ret, t = 0;
    while ((ret = Dvd.ReadCheck(req, &info)) != 1) {
        if (ret < 0 || ++t > 600) {
            re4_log("codec: call %d: %s not readable: the game's codec screen", no, name);
            return 0;
        }
        SceSleep(1);
    }
    void* op = (void*) (unsigned long) info.start_addr[0][0];  // below 4 GB on 64 bit too (the game's heap)
    if (!op || info.read_size[0][0] < 0x420) {
        re4_log("codec: call %d: %s is empty: the game's codec screen", no, name);
        return 0;
    }
    u32* arc = (u32*) ((u8*) op + 0x400);
    const int n = no <= 12 ? no : no <= 18 ? no - 13 : no - 19;
    const int mesSub = 4 + n, seqSub = no <= 12 ? 17 + n : no <= 18 ? 10 + n : 9 + n;
    if (arc[0] < (u32) (seqSub - 3)) {
        re4_log("codec: call %d: %s has %u entries: the game's codec screen", no, name, (unsigned) arc[0]);
        Mem_free(op);
        return 0;
    }
    u8* mes = (u8*) arc + arc[mesSub];
    const Seq* seq = (const Seq*) ((u8*) arc + arc[seqSub]);
    gOp = op;
    gRoom = G_ROOM_ID;
    gTick = pG->Frame_cnt;
    gCall = no;
    gSkip = false;
    gStart = pPL->pos;
    gFree = !strictCall(no, gRoom);
    memset(gStood, 0, sizeof(gStood));
    gStoodFrames = 10;
    gWall = false;
    gOpen = pPL->pos;
    gRawPrev = re4_pad_raw();
    faceLoad(no);
    SubScreenWork* wk = &SubScreenWk;
    wk->cancel = 0;
    wk->opeMdtNo = no;
    OpeMdtSetInit();  // heard
    gMesBak = MesData.m_Data[2];
    MesData.registData(2, mes);
    gArmWanted = true;
    // the picture goes on: the game's codec screen clears SYS_SCREEN_STOP once it has begun (sscrn.cpp
    // OpeSetOpenTerm, after its first sleep, and at its end). An event before the call may leave it set (r117
    // r117_EventAshleyFind: SysFlagOn after the s00 event, then the call 10): kept, the picture stood still for the
    // whole call and after it (DevJunior's report 22.11.2026, "no me permite avanzar")
    if (SysFlagChk(pG, SYS_SCREEN_STOP)) {
        SysFlagOff(pG, SYS_SCREEN_STOP);
        re4_log("codec: call %d: the picture was held (SYS_SCREEN_STOP): released, as the codec screen does", no);
    }
    re4_log("codec: call %d (stage %d, voice 0x%x), Leon %s", no, (int) pG->stage_no, 0x8C + no,
            gFree ? "free to move" : "walks within 3 m");
    gRing = SndStrPlayBlock(1, kRingTbl[no], 0.0f);
    for (int i = 0; i < kRingFrames && gCall.load() == no && !gSkip.load(); i++) {
        step();
    }
    if (gCall.load() != no) {
        return 1;  // ended by the game meanwhile
    }
    if (gSkip.load()) {
        finish(true, "skipped before the voice");
        return 1;
    }
    SndStrStopBlock(gRing);
    gRing = -1;
    gStr = SndStrReq(1, 0x8C + no, 1, 0, 0, 0.0f);
    int wait = 0;
    while (gStr && SndStrStatusCk(gStr, 2) == 0 && wait < kStreamWait && gCall.load() == no && !gSkip.load()) {
        step();
        wait++;
    }
    if (gCall.load() != no) {
        return 1;
    }
    if (gSkip.load()) {
        finish(true, "skipped before the voice");
        return 1;
    }
    if (gStr && wait < kStreamWait) {
        SndStrReq(gStr, 2, 0, 0);
        gFaceFrame = 0;  // the face from the voice's start (OpeMesMove: termMotionSet once the stream plays)
    } else {
        re4_log("codec: call %d: the voice was not ready after %d frames: subtitles only", no, wait);
    }
    int idx = 0, count = 0, left = 0, shown = 0;
    for (int frames = 0; frames < kMaxFrames && gCall.load() == no && !gSkip.load(); frames++) {
        if (left > 0 && --left == 0) {
            cMes.Delete(0);
        }
        bool end = false;
        while (idx < 512 && seq[idx].frame <= count) {
            if (seq[idx].timer == -1) {
                end = true;
                break;
            }
            if (seq[idx].mes >= 0) {
                show(seq[idx].mes);
                shown++;
            }
            left = seq[idx].timer;
            idx++;
        }
        if (end || idx >= 512) {
            break;
        }
        count++;
        step();
    }
    if (gCall.load() == no) {
        re4_log("codec: call %d: %d subtitles in %d frames", no, shown, count);
        finish(true, gSkip.load() ? "skipped" : "ended");
    }
    return 1;
}

// Patch 0941 (sce_at.cpp, the area check): the areas that start something wait while a call plays (DevJunior,
// 19.11.2026: "control how far the player gets, so that it does not clash with certain scenes"): doors (1), the
// scenario's functions (2), flags (4), messages (5), the plain ones (0, 6, 7, 0x14), use (0x11), position jumps
// (0x13). Items, saving, camera, damage, collision, field info, stooping, ladders and hiding go on.
int re4_codec_holds_area(u32 kind)
{
    if (gCall.load() < 0) {
        return 0;
    }
    switch (kind) {
    case 0:
    case 1:
    case 2:
    case 4:
    case 5:
    case 6:
    case 7:
    case 0x11:
    case 0x13:
    case 0x14:
        return 1;
    }
    return 0;
}

// Patch 0942 (em_set.cpp EmSetFromList2, a room script's enemy): no enemy appears while a call plays (DevJunior,
// 19.11.2026: "that in a room no enemy appears until it is over"); the scenario task that asks sleeps meanwhile
void re4_codec_spawn_wait(void)
{
    if (gCall.load() < 0 || !SceSys.checkCTaskRange()) {
        return;
    }
    re4_log("codec: an enemy of the room's script waits for the call's end");
    while (gCall.load() >= 0) {
        SceSleep(1);
    }
}

// Patch 0941: the player stands in (or runs into) the area `no`, which starts something by itself: in a free call he
// does not get in (re4_codec_arm), unless he stood in it when the call began
void re4_codec_wall(u32 kind, int no, int view)
{
    if (gCall.load() < 0 || !gFree || view || (kind != 1 && kind != 2 && kind != 4 && kind != 0x13)) {
        return;
    }
    no &= 0xFF;
    if (gStoodFrames > 0) {
        gStood[no >> 3] |= (u8) (1 << (no & 7));
    } else if (!(gStood[no >> 3] & (1 << (no & 7)))) {
        static int told = -1;
        if (told != no) {
            told = no;
            re4_log("codec: area %d (kind %d) lets Leon in after the call", no, (int) kind);
        }
        gWall = true;
    }
}

// Patch 0941: an area's action prompt (door, ladder, use ...): none during a call but the items'
int re4_codec_holds_button(u32 kind)
{
    return gCall.load() >= 0 && kind != 3;
}

// Patch 1033 (pl_class.cpp): the first house's windows during its call (DevJunior, 24.12.2026: "no debería de poder saltar de ventanas y
// salir de la primera casa a los enemigos"). After it the window is the original's way out: the front door locks once a Ganado has
// found him (r100.cpp r100_DoorCk)
int re4_codec_holds_window(void)
{
    return gCall.load() >= 0 && pG && pG->stage_no == 1 && pG->room_no == 0;
}

int re4_codec_active(void)  // core_bridge.cpp: Re4CoreSnapshot::codec
{
    return gCall.load() + 1;
}

int re4_codec_walk_only(void)  // aim_options.cpp re4_run_held
{
    return gCall.load() >= 0 && !gFree && inField(pPL);
}

// Patch 0940 (player.cpp cPlayer::move, after moveMatCalcBefore, before partsWorldCalc; the game thread)
void re4_codec_arm(cPlayer* pl)
{
    re4_carry_room(pl);
    if (!pl || pl != pPL || !pG || !re4_plays_as_leon()) {
        return;
    }
    const bool on = gArmWanted && gCall.load() >= 0 && inField(pl);
    // the leash (DevJunior, 19.11.2026: "that he cannot leave the section"): back onto the circle of kLeash round
    // where the call began, toward that place (which was free)
    if (on && gFree) {
        if (gStoodFrames > 0) {
            gStoodFrames--;
        }
        if (gWall) {  // back to where he last was outside
            pl->pos.x = gOpen.x;
            pl->pos.z = gOpen.z;
        } else {
            gOpen = pl->pos;
        }
        gWall = false;
    } else if (on) {
        const f32 dx = pl->pos.x - gStart.x, dz = pl->pos.z - gStart.z;
        const f32 d = sqrtf(dx * dx + dz * dz);
        if (d > kLeash * 2.0f) {
            gStart = pl->pos;  // (the room's script put him somewhere else: from there)
        } else if (d > kLeash) {
            pl->pos.x = gStart.x + dx * (kLeash / d);
            pl->pos.z = gStart.z + dz * (kLeash / d);
        }
    }
    gArmW += on ? 1.0f / kArmIn : -1.0f / kArmIn;
    gArmW = gArmW < 0.0f ? 0.0f : gArmW > 1.0f ? 1.0f : gArmW;
    if (gArmW > 0.0f) {
        const f32 w = gArmW * gArmW * (3.0f - 2.0f * gArmW);
        armToEar(pl, w);
    }
}

}  // extern "C"

// runtime-test (tests/runtime_tests.cpp, after the mods' place is taken): the radio face's animation as
// CalculateShape_new reads it. 0 ok, else the failed checks' bits.
extern "C" int re4_codec_face_selftest(void)
{
    int bad = strictCall(12, 0x101) && strictCall(6, 0x108) && !strictCall(2, 0x101) && !strictCall(7, 0x108) && !strictCall(8, 0x11B) ? 0 : 0x40;
    if (!gFaceBuf) {
        gFaceBuf = (u8*) re4_mod_place_alloc(kBufBytes, "the radio call's face");
    }
    if (!gFaceBuf) {
        return 1;
    }
    // a codec animation of two channels, slots 3 and 20, its table still offsets (as read from the disc)
    u8* raw = (u8*) re4_mod_place_alloc(512, "the radio face's test");
    if (!raw) {
        return 1;
    }
    memset(raw, 0, 512);
    const u16 nf = 30, act = 4;
    memcpy(raw, &nf, 2);
    raw[2] = 2;
    memcpy(raw + 3, &act, 2);
    memcpy(raw + 5, &act, 2);
    raw[7] = 3;
    raw[8] = 20;
    // idx ends at 9 -> 4-aligned 12, +4: the table at 16 (two entries), the curves at 24 and 24 + 3 axes
    s32 o1 = 24, o2 = 24 + 3 * (s32) kSynthAxis;
    memcpy(raw + 16, &o1, 4);
    memcpy(raw + 20, &o2, 4);
    u8* c = raw + 24;
    u8* y1 = synthCurve(c);
    u8* y2 = synthCurve(c);
    setKey(y1, 62.0f);
    setKey(y2, 17.0f);
    Channel ch[4];
    const unsigned n = channelsOf((ShapeData*) raw, ch, 4);
    if (n != 2 || ch[0].slot != 3 || ch[1].slot != 20) {
        bad |= 2;
    }
    if (n == 2 && (fabsf(weightAt(ch[0], 5.0f, 30.0f) - 62.0f) > 0.01f || fabsf(weightAt(ch[1], 0.0f, 30.0f) - 17.0f) > 0.01f)) {
        bad |= 4;
    }
    // ours: the codec's slot 3 kept, the jaw and the blink synthetic
    ShapeData* use = build(ch, 1, 30, true, true);
    Channel got[4];
    const unsigned m = channelsOf(use, got, 4);
    if (m != 3 || got[0].slot != 3 || got[1].slot != kJaw || got[2].slot != kBlink || !gJawKey || !gBlinkKey) {
        bad |= 8;
    }
    setKey(gJawKey, 40.0f);
    if (m == 3 && (fabsf(weightAt(got[1], 12.0f, 30.0f) - 40.0f) > 0.01f || fabsf(weightAt(got[0], 12.0f, 30.0f) - 62.0f) > 0.01f)) {
        bad |= 0x10;
    }
    // shape.cpp relocates a table whose first entry is >= 0: ours must read as addresses already
    const u8* idx = (const u8*) use + 3 + use->num * 2;
    const s32* tab = (const s32*) ((((unsigned long) (idx + use->num)) + 3) & ~3ul) + 1;
    if (tab[0] >= 0) {
        bad |= 0x20;
    }
    re4_log("  codecface: channels %u -> %u (slots %u %u %u), jaw %.1f, codec slot 3 %.1f", n, m, m > 0 ? got[0].slot : 0,
            m > 1 ? got[1].slot : 0, m > 2 ? got[2].slot : 0, m > 1 ? (double) weightAt(got[1], 12.0f, 30.0f) : 0.0,
            m > 0 ? (double) weightAt(got[0], 12.0f, 30.0f) : 0.0);
    gUse = 0;
    gJawKey = gBlinkKey = 0;
    return bad;
}
