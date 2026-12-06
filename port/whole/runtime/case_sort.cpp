// The attache case's automatic sorting, as the remake's "auto sort" (DevJunior, 05.12.2026: "falta … el de acomodado
// automático en el inventario"; again 20:11 "la reorganización en el inventario").
//
// Patch 0973 (Sscrn/ss_pzzl.cpp PieceSelect::move, no piece in hand): Z (R1 on a controller: the menus keep the
// GameCube's layout) calls re4_case_sort, which takes every piece off the case's board and puts them back largest
// first, each at the first free place in columns from the left (top to bottom), upright or turned a quarter (a
// mirrored piece stays mirrored). When one does not fit any more the case is put back as it was (0). The screen then
// sets the pieces' models anew (pieceModelSet, pieceModelOrientation); the items take the places when the case closes
// (pzlPlayer::save), as after moving by hand. The spare board and the piece in hand are left alone.

#include "types.h"
#include "puzzle.h"

extern "C" void re4_log(const char* fmt, ...);

namespace {

const int kMaxPieces = 128;

struct Was {
    pzlPiece* p;
    f32 x, y;
    s8 o;
    int area;
};

int area(pzlPiece* p)
{
    int n = 0;
    const int sx = p->size_x(), sy = p->size_y();
    for (int i = 0; i != sx; sx > 0 ? i++ : i--) {
        for (int j = 0; j != sy; sy > 0 ? j++ : j--) {
            n += p->shape(i, j) ? 1 : 0;
        }
    }
    return n;
}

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

// every cell of the piece on the board (no outside, no wall) and free
bool fits(pzlBoard* b, pzlPiece* p)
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

bool place(pzlBoard* b, pzlPiece* p, int mirrored)
{
    const int w = b->size_x(), h = b->size_y();
    for (int x = 0; x < w; x++) {
        for (int y = 0; y < h; y++) {
            for (int t = 0; t < 2; t++) {
                p->orientation(mirrored + t);
                int mx, my;
                minCell(p, &mx, &my);
                if (mx == 1000) {
                    return false;
                }
                p->set_ver0_x((f32) (x - mx));
                p->set_ver0_y((f32) (y - my));
                p->snap();
                if (fits(b, p) && b->putPiece(p)) {
                    return true;
                }
            }
        }
    }
    return false;
}

int sortBoard(pzlBoard* b, pzlPiece** pieces, int count)
{
    Was was[kMaxPieces];
    int n = 0;
    for (int i = 0; i < count && n < kMaxPieces; i++) {
        pzlPiece* p = pieces[i];
        if (p->isAlive() && p->isOnBoard() && b->search(p)) {
            was[n].p = p;
            was[n].x = p->m_pos_x;
            was[n].y = p->m_pos_y;
            was[n].o = p->m_orientation;
            was[n].area = area(p);
            n++;
        }
    }
    if (n == 0) {
        return 0;
    }
    // largest first (a stable insertion sort; ties keep the case's order)
    for (int i = 1; i < n; i++) {
        const Was v = was[i];
        int j = i - 1;
        while (j >= 0 && was[j].area < v.area) {
            was[j + 1] = was[j];
            j--;
        }
        was[j + 1] = v;
    }
    for (int i = 0; i < n; i++) {
        b->rmPiece(was[i].p);
    }
    int placed = 0;
    while (placed < n && place(b, was[placed].p, was[placed].o >= 4 ? 4 : 0)) {
        placed++;
    }
    if (placed < n) {
        for (int i = 0; i < placed; i++) {
            b->rmPiece(was[i].p);
        }
        for (int i = 0; i < n; i++) {
            pzlPiece* p = was[i].p;
            p->orientation(was[i].o);
            p->m_pos_x = was[i].x;
            p->m_pos_y = was[i].y;
            b->putPiece(p);
        }
        re4_log("case: auto sort: %d of %d pieces fit, the case left as it was", placed, n);
        return 0;
    }
    re4_log("case: auto sort: %d pieces put in order", n);
    return 1;
}

}  // namespace

extern "C" int re4_case_sort(void* player)
{
    pzlPlayer* pl = (pzlPlayer*) player;
    if (!pl || pl->pieceInHand()) {
        return 0;
    }
    pzlPiece* all[kMaxPieces];
    int n = 0;
    for (int i = 0; i < pl->pieceMax() && n < kMaxPieces; i++) {
        all[n++] = pl->pieceAt(i);
    }
    return sortBoard(pl->boardPtr(), all, n);
}

// runtime-test casesort: the sorting on a board and pieces of the test's own
extern "C" int re4_case_sort_board(void* board, void** pieces, int n)
{
    return sortBoard((pzlBoard*) board, (pzlPiece**) pieces, n);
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
                if (!board.lapPiece(&more[i]) && fits(&board, &more[i])) {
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
    return bad;
}
