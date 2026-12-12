#include "../controls.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void controller(void) {
    Hunter h={0};
    Options opt=DEFAULT_OPTIONS;
    PadState pad={0};
    assert(remap(EW_A, h, opt, &pad) == EW_A);
    assert(remap(EW_R, h, opt, &pad) == EW_R);
    assert(remap(EW_ZR, h, opt, &pad) == EW_X);
    h.drawn=true;
    assert(remap(EW_ZR, h, opt, &pad) == 0);
    assert(remap(0, h, opt, &pad) == 0);
    assert(remap(EW_ZR, h, opt, &pad) == EW_A);
    assert(remap(EW_ZL|EW_ZR,h,opt,&pad) == (EW_R|EW_A));
    assert(pad.aim);
    h.empty=true;
    assert(remap(EW_ZL|EW_ZR,h,opt,&pad) == EW_X && !pad.aim);
    h.empty=false;
    assert(remap(EW_ZR,h,opt,&pad)==0);
    assert(remap(EW_ZL,h,opt,&pad)==EW_R);
    h.dash_zr=true;
    assert(remap(EW_ZL,h,opt,&pad)==EW_ZR);
    assert(remap(EW_R,h,opt,&pad)==EW_Y);
    assert(remap(EW_R,h,opt,&pad)==0);
    assert(remap(EW_A,h,opt,&pad)==(EW_X|EW_A));
    assert(remap(EW_A,h,opt,&pad)==0);
    assert(remap(0,h,opt,&pad)==0);
    h.siege=true;
    assert(remap(EW_A,h,opt,&pad)==EW_B);
    h.selecting=true;
    assert(remap(EW_A,h,opt,&pad)==EW_A);
    h.selecting=h.siege=false;
    opt.swap_face=true;
    assert(remap(EW_Y,h,opt,&pad)==EW_X);
    assert(remap(EW_X,h,opt,&pad)==EW_Y);
    opt.swap_triggers=true;
    assert(remap(EW_ZL,h,opt,&pad)==EW_A);
    assert(remap(EW_ZR,h,opt,&pad)==EW_ZR && pad.aim);
    opt.reload=false; h.empty=true;
    assert(remap(EW_ZL,h,opt,&pad)==EW_A);
    opt.reload=true;
    assert(remap(EW_ZL|EW_L,h,opt,&pad)==(EW_ZL|EW_L));
    assert(remap(EW_ZL,h,opt,&pad)==0);
    assert(remap(0,h,opt,&pad)==0);
    assert(remap(EW_ZL,h,opt,&pad)==EW_X);
    assert(remap(EW_X|EW_R,h,opt,&pad)==EW_Y);
    assert(selecting_action(0x10,0x59) && !selecting_action(0x10,0x63));
    assert(!selecting_action(1,0x1a) && !aimed_shot(1,6));
    assert(aimed_shot(1,0x2f) && aimed_shot(0x10,5));
    opt.swap_face=false;
    assert(remap(EW_X|EW_R,h,opt,&pad)==EW_X);
    for (unsigned w=0;w<65536;w++) {
        opt.enabled=false;
        assert(remap(w,h,opt,&pad)==w);
        opt.enabled=true;
        h.selecting=true;
        assert(remap(w,h,opt,&pad)==w);
        h.selecting=false;
        h.bar=true;
        assert(remap(w,h,opt,&pad)==w);
        h.bar=false;
        h.restricted=true;
        assert(remap(w,h,opt,&pad)==w);
        h.restricted=false;
        if(w&(EW_L|EW_PLUS|EW_MINUS)) assert(remap(w,h,opt,&pad)==w);
        assert((remap(w|0xabcd0000u,h,opt,&pad)>>16)==0xabcd);
    }
    puts("PASS controls: 65536 words, bar/menu passthrough, draw, aim, empty reload, latch, crouch, swap");
}

static void directions(void) {
    const double arc = 6.28318530717958647692 / 65536.0;
    uint16_t angle = 0;
    assert(!direction(0.f,0.f,&angle));
    assert(!direction(.001f,-.04f,&angle));
    assert(!direction(NAN,1.f,&angle));
    assert(!direction(INFINITY,0.f,&angle));
    assert(direction(-1,0,&angle) && angle==16384);
    assert(direction(1,0,&angle) && angle==49152);
    assert(direction(1,1,&angle) && angle==57344);
    assert(direction(0,-1,&angle) && angle==32768);
    int worst=0;
    double err=0.;
    for (int i=0;i<65536;i++) {
        float x=(float)-sin(i*arc),y=(float)cos(i*arc);
        assert(direction(x,y,&angle));
        int diff=(int16_t)(angle-i);
        if(diff<0) diff=-diff;
        if(diff>worst) worst=diff;
        float mx,mz;
        turn_delta(0,1,(uint16_t)i,&mx,&mz);
        double e=hypot(mx+x,mz-y);
        if(e>err) err=e;
    }
    assert(worst<=1 && err<1e-5);
    printf("PASS all 65536 angles: max heading error %d angle units, max delta error %.8f\n",worst,err);
}

int main(void) { controller(); directions(); return 0; }
