// The attache case's automatic sorting, as the remake's "auto sort" (DevJunior, 05.12.2026: "falta … el de acomodado
// automático en el inventario"; again 20:11 "la reorganización en el inventario").
//
// Patch 0973 (Sscrn/ss_pzzl.cpp PieceSelect::move, no piece in hand): Z (R1 on a controller: the menus keep the
// GameCube's layout) calls re4_case_sort, which takes every piece off the case's board and puts them back largest
// first, upright or turned a quarter (a mirrored piece stays mirrored). When one does not fit any more the case is put back as it was (0). The screen then
// sets the pieces' models anew (pieceModelSet, pieceModelOrientation); the items take the places when the case closes
// (pzlPlayer::save), as after moving by hand. The spare board and the piece in hand are left alone.

#include "types.h"
#include "puzzle.h"

extern "C" void re4_log(const char* fmt, ...);

namespace {

const int kMaxPieces = 128;

// the piece's cells against its top-left vertex: the smallest offsets (a turned piece's sizes are negative)
void minCell(pzlPiece* p, int* mx, int* my)
{
    *mx = 1000;
    *my = 1000;
    const int sx = p->size_x(), sy = p->size_y();
    for (int i = 0; i != sx; sx > 0 ? i++ : i--) {
        for (int j = 0; j != sy; sy > 0 ? j++ : j--) {
            if (p->shape(i, j)) {
                *mx = i < *mx ? i : *mx;
                *my = j < *my ? j : *my;
            }
        }
    }
}

// --- the packing (DevJunior, 22.12.2026: "el inventario a veces no se acomoda a pesar de tener espacio para otra
// arma"): one order from the largest down, in columns, left a case half empty without a free strip for a shotgun lying
// (8 x 2). Now several orders are tried, the ones that keep whole rows as well as whole columns free, and when none of
// them fits all, a search with steps back (kNodes at most); of those that fit the most, the one with the largest free
// rectangle is taken.
const int kGrid = 16;
const int kNodes = 60000;

struct Shape {
    int n, w, h, mx, my;  // cells, its box, the first cell against the top-left vertex
    s8 x[32], y[32];
};
struct Item {
    pzlPiece* p;
    Shape s[2];
    int area, longest, turn, x, y;
    bool need;
};

bool shapeOf(pzlPiece* p, int orientation, Shape* s)
{
    p->orientation(orientation);
    minCell(p, &s->mx, &s->my);
    s->n = s->w = s->h = 0;
    if (s->mx == 1000) {
        return false;
    }
    const int sx = p->size_x(), sy = p->size_y();
    for (int i = 0; i != sx; sx > 0 ? i++ : i--) {
        for (int j = 0; j != sy; sy > 0 ? j++ : j--) {
            if (p->shape(i, j)) {
                if (s->n == 32) {
                    return false;
                }
                s->x[s->n] = (s8) (i - s->mx);
                s->y[s->n] = (s8) (j - s->my);
                s->w = s->x[s->n] >= s->w ? s->x[s->n] + 1 : s->w;
                s->h = s->y[s->n] >= s->h ? s->y[s->n] + 1 : s->h;
                s->n++;
            }
        }
    }
    return true;
}

struct Grid {
    int w, h;
    bool used[kGrid][kGrid];
    bool fits(const Shape& s, int x, int y) const
    {
        if (x + s.w > w || y + s.h > h) {
            return false;
        }
        for (int k = 0; k < s.n; k++) {
            if (used[x + s.x[k]][y + s.y[k]]) {
                return false;
            }
        }
        return true;
    }
    void set(const Shape& s, int x, int y, bool on)
    {
        for (int k = 0; k < s.n; k++) {
            used[x + s.x[k]][y + s.y[k]] = on;
        }
    }
    int largestFree() const
    {
        int best = 0;
        for (int x0 = 0; x0 < w; x0++) {
            int deep[kGrid];
            for (int y = 0; y < h; y++) {
                deep[y] = 0;
            }
            for (int x = x0; x < w; x++) {
                int run = 0;
                for (int y = 0; y < h; y++) {
                    deep[y] += used[x][y] ? 1 : 0;
                    run = deep[y] == 0 ? run + 1 : 0;
                    best = run * (x - x0 + 1) > best ? run * (x - x0 + 1) : best;
                }
            }
        }
        return best;
    }
};

// the first place for the item (columns or rows first; `first`: the way it is turned that is tried first)
bool put(Grid& g, Item& it, bool rows, int first)
{
    for (int k = 0; k < 2; k++) {
        const int t = k ^ first;
        const int outer = rows ? g.h : g.w, inner = rows ? g.w : g.h;
        for (int a = 0; a < outer; a++) {
            for (int b = 0; b < inner; b++) {
                const int x = rows ? b : a, y = rows ? a : b;
                if (g.fits(it.s[t], x, y)) {
                    g.set(it.s[t], x, y, true);
                    it.turn = t;
                    it.x = x;
                    it.y = y;
                    return true;
                }
            }
        }
    }
    return false;
}

// every item from the k-th on, with steps back
bool search(Grid& g, Item** it, int n, int k, int* nodes)
{
    if (k == n) {
        return true;
    }
    for (int t = 0; t < 2; t++) {
        const Shape& s = it[k]->s[t];
        for (int x = 0; x + s.w <= g.w; x++) {
            for (int y = 0; y + s.h <= g.h; y++) {
                if (--*nodes < 0) {
                    return false;
                }
                if (!g.fits(s, x, y)) {
                    continue;
                }
                g.set(s, x, y, true);
                it[k]->turn = t;
                it[k]->x = x;
                it[k]->y = y;
                if (search(g, it, n, k + 1, nodes)) {
                    return true;
                }
                g.set(s, x, y, false);
            }
        }
    }
    return false;
}

struct Plan {
    int in, room;
    s8 x[kMaxPieces], y[kMaxPieces], turn[kMaxPieces];
};

void order(Item** o, int n, bool byLongest)
{
    for (int i = 1; i < n; i++) {
        Item* v = o[i];
        int j = i - 1;
        while (j >= 0 && (byLongest ? o[j]->longest * 100 + o[j]->area < v->longest * 100 + v->area
                                    : o[j]->area * 100 + o[j]->longest < v->area * 100 + v->longest)) {
            o[j + 1] = o[j];
            j--;
        }
        o[j + 1] = v;
    }
}

// The pieces (none of them on `b` now) put onto it: the first `need` all, of the others as many as fit; `in` says which.
// 0: not even the first ones fit, nothing put (their places and turns are changed: the caller has the old ones)
int pack(pzlBoard* b, pzlPiece** pieces, int n, int need, bool* in)
{
    static Item item[kMaxPieces];
    static Plan best;
    Grid empty;
    empty.w = b->size_x();
    empty.h = b->size_y();
    if (empty.w > kGrid || empty.h > kGrid || n > kMaxPieces) {
        return 0;
    }
    int room = 0;
    for (int x = 0; x < empty.w; x++) {
        for (int y = 0; y < empty.h; y++) {
            empty.used[x][y] = (b->cellState(x, y) & 0x41) != 0;
            room += empty.used[x][y] ? 0 : 1;
        }
    }
    int cells = 0;
    for (int i = 0; i < n; i++) {
        Item& it = item[i];
        const int mirrored = pieces[i]->m_orientation >= 4 ? 4 : 0;
        it.p = pieces[i];
        it.need = i < need;
        if (!shapeOf(it.p, mirrored, &it.s[0]) || !shapeOf(it.p, mirrored + 1, &it.s[1])) {
            return 0;
        }
        it.area = it.s[0].n;
        it.longest = it.s[0].w > it.s[0].h ? it.s[0].w : it.s[0].h;
        cells += it.area;
    }
    best.in = 0;
    best.room = -1;
    Item* o[kMaxPieces];
    // the needed ones and the rest in one order, else the needed ones first
    for (int way = 0; way < 16; way++) {
        const bool apart = (way & 8) != 0;
        if (apart && need == n) {
            break;
        }
        for (int i = 0; i < n; i++) {
            o[i] = &item[i];
        }
        if (apart) {
            order(o, need, (way & 1) != 0);
            order(o + need, n - need, (way & 1) != 0);
        } else {
            order(o, n, (way & 1) != 0);
        }
        Grid g = empty;
        int put_ = 0;
        bool all = true;
        for (int i = 0; i < n; i++) {
            const bool ok = put(g, *o[i], (way & 2) != 0, (way & 4) ? 1 : 0);
            all = all && (ok || !o[i]->need);
            put_ += ok ? 1 : 0;
            if (!ok) {
                o[i]->turn = -1;
            }
        }
        if (!all || put_ < best.in || (put_ == best.in && g.largestFree() <= best.room)) {
            continue;
        }
        best.in = put_;
        best.room = g.largestFree();
        for (int i = 0; i < n; i++) {
            best.x[i] = (s8) item[i].x;
            best.y[i] = (s8) item[i].y;
            best.turn[i] = (s8) item[i].turn;
        }
    }
    if (best.in < n && cells <= room) {
        for (int i = 0; i < n; i++) {
            o[i] = &item[i];
        }
        order(o, n, false);
        Grid g = empty;
        int nodes = kNodes;
        if (search(g, o, n, 0, &nodes)) {
            best.in = n;
            for (int i = 0; i < n; i++) {
                best.x[i] = (s8) item[i].x;
                best.y[i] = (s8) item[i].y;
                best.turn[i] = (s8) item[i].turn;
            }
        }
    }
    for (int i = 0; i < n; i++) {
        in[i] = false;
    }
    if (best.in == 0) {
        return 0;
    }
    int done = 0;
    for (int i = 0; i < n; i++) {
        if (best.turn[i] < 0) {
            continue;
        }
        pzlPiece* p = item[i].p;
        const Shape& s = item[i].s[best.turn[i]];
        p->orientation((p->m_orientation >= 4 ? 4 : 0) + best.turn[i]);
        p->set_ver0_x((f32) (best.x[i] - s.mx));
        p->set_ver0_y((f32) (best.y[i] - s.my));
        in[i] = b->putPiece(p) != 0;
        done += in[i] ? 1 : 0;
    }
    return done;
}

bool sameFit(pzlBoard* b, pzlPiece* p)
{
    const int vx = (int) p->ver0_x(), vy = (int) p->ver0_y();
    const int sx = p->size_x(), sy = p->size_y();
    for (int i = 0; i != sx; sx > 0 ? i++ : i--) {
        for (int j = 0; j != sy; sy > 0 ? j++ : j--) {
            if (p->shape(i, j) && (b->cellState(vx + i, vy + j) & 0x43)) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace

// runtime/case_arrange.cpp: `n` pieces, none of them on `board`, put onto it: the first `need` all, of the others as many
// as fit (`in`); the number put on, 0 when the first ones do not fit (then none is on it, their old places are the
// caller's to restore)
int re4_case_pack(pzlBoard* board, pzlPiece** pieces, int n, int need, bool* in)
{
    const int done = pack(board, pieces, n, need, in);
    for (int i = 0; i < need && done > 0; i++) {
        if (!in[i]) {  // cannot happen: the plan was made on this board
            for (int k = 0; k < n; k++) {
                if (in[k]) {
                    board->rmPiece(pieces[k]);
                    in[k] = false;
                }
            }
            return 0;
        }
    }
    return done;
}

int re4_case_arrange(pzlPlayer* pl);  // runtime/case_arrange.cpp

// Patch 0973 runs before patch 0953's own Z in the same routine, so until 22.12.2026 only the plain sorting here ran:
// no stacks put together, nothing taken in from the side. One arranging now, in runtime/case_arrange.cpp.
extern "C" int re4_case_sort(void* player)
{
    return re4_case_arrange((pzlPlayer*) player);
}

// runtime-test casesort: the packing on a board and pieces of the test's own (all needed); left as it was when not all fit
extern "C" int re4_case_sort_board(void* board, void** pieces, int n)
{
    pzlBoard* b = (pzlBoard*) board;
    pzlPiece** p = (pzlPiece**) pieces;
    f32 x[kMaxPieces], y[kMaxPieces];
    s8 o[kMaxPieces];
    bool in[kMaxPieces];
    for (int i = 0; i < n; i++) {
        x[i] = p[i]->m_pos_x;
        y[i] = p[i]->m_pos_y;
        o[i] = p[i]->m_orientation;
        b->rmPiece(p[i]);
    }
    if (re4_case_pack(b, p, n, n, in)) {
        return 1;
    }
    for (int i = 0; i < n; i++) {
        p[i]->orientation(o[i]);
        p[i]->m_pos_x = x[i];
        p[i]->m_pos_y = y[i];
        b->putPiece(p[i]);
    }
    return 0;
}

// runtime-test casesort: a 10 x 6 case with ten pieces strewn about (2 x 4, 2 x 2, 1 x 3, an L), sorted: all on the
// case, none over another, the largest at the left; a case they cannot fill stays as it was
#include <string.h>
extern "C" int re4_case_sort_selftest(void)
{
    static pieceData big = {2, 4, {0, 0}, 1.0f, 2.0f, "11111111"};
    static pieceData sq = {2, 2, {0, 0}, 1.0f, 1.0f, "1111"};
    static pieceData bar = {1, 3, {0, 0}, 0.5f, 1.5f, "111"};
    static pieceData ell = {2, 3, {0, 0}, 1.0f, 1.5f, "101011"};
    static pzlBoard board;
    static pzlPiece pieces[10];
    int bad = 0;
    if (!board.init(10, 6, 32)) {
        return 0x1;
    }
    pieceData* kinds[10] = {&sq, &ell, &sq, &bar, &big, &big, &bar, &bar, &sq, &sq};
    const int at[10][2] = {{0, 0}, {2, 0}, {3, 0}, {7, 0}, {8, 0}, {5, 2}, {4, 3}, {2, 3}, {0, 4}, {8, 4}};
    void* list[10];
    int placed = 0;
    for (int i = 0; i < 10; i++) {
        memset(&pieces[i], 0, sizeof(pieces[i]));
        pieces[i].init(kinds[i]);
        pieces[i].set_ver0_x((f32) at[i][0]);
        pieces[i].set_ver0_y((f32) at[i][1]);
        pieces[i].snap();
        placed += board.putPiece(&pieces[i]);
        list[i] = &pieces[i];
    }
    if (placed != 10) {
        re4_log("casesort: %d of 10 strewn pieces placed (the test's own layout)", placed);
        bad |= 0x2;
    }
    if (!re4_case_sort_board(&board, list, 10)) {
        bad |= 0x4;
    }
    int cells = 0, rightmost = 0;
    for (int x = 0; x < 10; x++) {
        for (int y = 0; y < 6; y++) {
            if (board.cellState(x, y) & 1) {
                cells++;
                rightmost = x > rightmost ? x : rightmost;
            }
        }
    }
    const int want = 3 * 3 + 4 * 4 + 2 * 8 + 4;  // bars, squares, bigs, the L
    if (cells != want || board.getPieceNum() != 10) {
        bad |= 0x8;
    }
    if (rightmost > 8) {
        bad |= 0x10;  // 45 cells: packed to the left (column 9 free)
    }
    if (pieces[4].ver0_x() > 0.5f && pieces[5].ver0_x() > 0.5f) {
        bad |= 0x20;  // a big one first, at the left
    }
    // too many for the case: left as it was
    static pzlPiece more[8];
    void* list2[18];
    for (int i = 0; i < 10; i++) {
        list2[i] = &pieces[i];
    }
    int extra = 0;
    for (int i = 0; i < 8; i++) {
        memset(&more[i], 0, sizeof(more[i]));
        more[i].init(&sq);
        for (int x = 0; x < 10 && !more[i].isOnBoard(); x++) {
            for (int y = 0; y < 6 && !more[i].isOnBoard(); y++) {
                more[i].set_ver0_x((f32) x);
                more[i].set_ver0_y((f32) y);
                more[i].snap();
                if (!board.lapPiece(&more[i]) && sameFit(&board, &more[i])) {
                    extra += board.putPiece(&more[i]);
                }
            }
        }
        list2[10 + i] = &more[i];
    }
    f32 before[18][2];
    for (int i = 0; i < 18; i++) {
        before[i][0] = ((pzlPiece*) list2[i])->m_pos_x;
        before[i][1] = ((pzlPiece*) list2[i])->m_pos_y;
    }
    const int r = re4_case_sort_board(&board, list2, 18);
    for (int i = 0; i < 18 && r == 0; i++) {
        if (((pzlPiece*) list2[i])->m_pos_x != before[i][0] || ((pzlPiece*) list2[i])->m_pos_y != before[i][1]) {
            bad |= 0x40;
        }
    }
    re4_log("casesort: sorted %d cells, rightmost column %d; a full case (%d more squares): %s", cells, rightmost,
            extra, r ? "sorted" : "left as it was");
    board.quit();
    // DevJunior's case of 22.12.2026 (pictures 130083 / 130084): 11 x 6, a pistol, seven small ones, and a shotgun
    // (8 x 2) at the side: in columns from the left the free part is 7 wide and 6 high, no place for it
    static pieceData gun = {8, 2, {0, 0}, 4.0f, 1.0f, "1111111111111111"};
    static pieceData pistol = {3, 2, {0, 0}, 1.5f, 1.0f, "111111"};
    static pieceData box = {2, 1, {0, 0}, 1.0f, 0.5f, "11"};
    static pieceData can = {1, 2, {0, 0}, 0.5f, 1.0f, "11"};
    static pzlBoard case2;
    static pzlPiece his[9];
    if (!case2.init(11, 6, 32)) {
        return bad | 0x80;
    }
    pieceData* kind2[9] = {&pistol, &box, &can, &can, &can, &can, &can, &box, &gun};
    pzlPiece* list3[9];
    for (int i = 0; i < 9; i++) {
        memset(&his[i], 0, sizeof(his[i]));
        his[i].init(kind2[i]);
        list3[i] = &his[i];
    }
    bool in[9];
    const int got = re4_case_pack(&case2, list3, 9, 8, in);
    if (got != 9 || !in[8] || case2.getPieceNum() != 9) {
        bad |= 0x100;
    }
    re4_log("casesort: his case with the shotgun from the side: %d of 9 in", got);
    case2.quit();
    return bad;
}
