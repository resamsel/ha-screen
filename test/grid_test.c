#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "grid.h"

static void max_rows(void){ assert(grid_max_rows(480)==7 && grid_max_rows(320)==5 && grid_max_rows(56)==1 && grid_max_rows(40)==0);
    assert(grid_rows(320,480)==6 && grid_rows(480,320)==4 && grid_rows(480,100)==1); }
static void geometry(void){          /* {6,1}x3 */
    grid_rect_t r[3]; grid_size_t c[3]={{6,1},{6,1},{6,1}};
    assert(grid_place(c,3,320,480,r)==3);
    assert(r[0].x1==0 && r[0].x2==155 && r[0].y1==0 && r[0].y2==72);   /* 6 rows over 480 px */
    assert(r[1].x1==164 && r[1].x2==319 && r[1].y1==0);          /* 8 px gap, right edge = screen edge */
    assert(r[2].x1==0 && r[2].y1==81 && r[2].y2==153);           /* wrapped */
}
static void full_width(void){ grid_size_t c[1]={{12,1}}; grid_rect_t r[1]; grid_place(c,1,480,320,r); assert(r[0].x1==0 && r[0].x2==479); }
static void tall_fills_beside(void){ /* {6,2},{6,1},{6,1}: the two tiles stack next to the tall card */
    grid_size_t c[3]={{6,2},{6,1},{6,1}}; grid_rect_t r[3]; assert(grid_place(c,3,320,480,r)==3);
    assert(r[0].y2==153 && r[1].x1==164 && r[1].y1==0 && r[2].x1==164 && r[2].y1==81);
}
static void cursor_never_goes_back(void){  /* {6,1},{12,1},{6,1}: third starts row 2, not in row 0's free half */
    grid_size_t c[3]={{6,1},{12,1},{6,1}}; grid_rect_t r[3]; grid_place(c,3,320,480,r);
    assert(r[1].y1==81 && r[2].x1==0 && r[2].y1==162);
}
static void cutoff(void){ grid_size_t c[8]; grid_rect_t r[8];
    for(int i=0;i<8;i++) c[i]=(grid_size_t){12,1};
    assert(grid_place(c,8,320,480,r)==6 && r[5].y2==479);          /* portrait: 6 rows, to the bottom */
    assert(grid_place(c,8,480,320,r)==4 && r[3].y2==319);          /* landscape: 4 rows, to the bottom */
}
static void cutoff_drops_everything_after(void){   /* {12,1}x4, {12,4} (rows 4..7 > 6), then a {6,1} that would fit */
    grid_size_t c[6]={{12,1},{12,1},{12,1},{12,1},{12,4},{6,1}}; grid_rect_t r[6];
    assert(grid_place(c,6,320,480,r)==4);
}
static void tall_first_card_clamped(void){  /* calendar 12x6 in landscape (5 rows) must not vanish */
    grid_size_t c[1]={{12,9}}; grid_rect_t r[1];
    assert(grid_place(c,1,480,320,r)==1 && r[0].y2==319);
    assert(grid_place(c,1,320,480,r)==1 && r[0].y2==479);
}
static void garbage_sizes(void){ grid_size_t c[2]={{0,0},{200,1}}; grid_rect_t r[2];
    assert(grid_place(c,2,320,480,r)==2 && r[0].x2==18 && r[1].x2==319);   /* 0 -> 1 column; 200 -> 12 */
    assert(grid_place(c,0,320,480,r)==0);
}

int main(void)
{
    max_rows(); geometry(); full_width(); tall_fills_beside(); cursor_never_goes_back();
    cutoff(); cutoff_drops_everything_after(); tall_first_card_clamped(); garbage_sizes();
    printf("grid: ok\n");
    return 0;
}
