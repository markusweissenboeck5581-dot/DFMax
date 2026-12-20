/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include "fir_filter.h"

int main(void) {
    const unsigned widths[] = {14,16,18,20,24};
    const unsigned preset[5][4] = {{0,1,2,2},{0,1,2,2},{0,1,1,2},{0,0,1,1},{0,0,0,0}};
    dspmax_channel_state_t a,b;
    for (unsigned w=0; w<5; ++w) {
        unsigned bits = widths[w];
        int step = 1 << (24-bits);
        dspmax_channel_init(&a,0x12345678);
        dspmax_channel_init(&b,0x87654321);
        double x=0,y=0,xx=0,yy=0,xy=0;
        const int n=65536;
        for (int i=0; i<n; ++i) {
            double l=dspmax_quantize_dither(&a,0,bits,true,0,8)/step;
            double r=dspmax_quantize_dither(&b,0,bits,true,0,8)/step;
            x+=l; y+=r; xx+=l*l; yy+=r*r; xy+=l*r;
        }
        assert(fabs(x/n)<0.01 && fabs(y/n)<0.01);
        assert(fabs(xx/n-0.25)<0.01 && fabs(yy/n-0.25)<0.01);
        assert(fabs(xy/sqrt(xx*yy))<0.02);
        for (unsigned j=0; j<4; ++j) {
            dspmax_channel_init(&a,42);
            dspmax_channel_init(&b,42);
            for (int i=0; i<4096; ++i) {
                int v = i<64 ? (i%2 ? INT32_MIN : INT32_MAX) : 0;
                int q = dspmax_quantize_dither(&a,v,bits,true,DSPMAX_SHAPER_AUTO,1u<<j);
                assert(q == dspmax_quantize_dither(&b,v,bits,true,preset[w][j],1u<<j));
                assert(q%step==0 && q>=-8388608 && q<8388608);
                if (i>100) assert(abs(q) <= 8*step);
            }
            assert(a.peak_abs_q29 == 0x80000000u);
            dspmax_channel_reset_shaper(&a);
            assert(!a.ns_err1_q32 && !a.ns_err2_q32);
        }
    }
    /* Coherent 997 Hz projection at 48 kHz. Average one second per
     * level to distinguish sub-LSB tones from the wideband noise. */
    const int db[] = {-1,-60,-90,-100,-120};
    for (unsigned j=0; j<5; ++j) {
        dspmax_channel_init(&a,42);
        double amp = pow(10.0,db[j]/20.0), sum = 0;
        for (int i=0; i<48000; ++i) {
            double sine = sin(6.283185307179586*997*i/48000);
            int32_t x = lround(536870912.0*amp*sine);
            int32_t q = dspmax_quantize_dither(&a,x,24,true,0,1);
            sum += sine*q;
        }
        assert(fabs(2*sum/(48000*8388608.0*amp)-1) < 0.005);
    }
    dspmax_filter_design_init();
    dspmax_runtime_config_t cfg = DSPMAX_RUNTIME_CONFIG_DEFAULT;
    cfg.osr_factor=1;
    cfg.output_bits=24;
    cfg.shaper_order=0;
    cfg.dither_enabled=false;
    dspmax_channel_init(&a,1);
    for (int direction=0; direction<2; ++direction) {
        int32_t target=direction ? 0 : INT32_MAX;
        for (int i=0; i<2048; ++i) {
            int32_t before=a.vol_gain_q31, out[8];
            dspmax_process_sample(&a,INT32_MAX,&cfg,target,1<<26,out);
            assert(direction ? a.vol_gain_q31<=before : a.vol_gain_q31>=before);
        }
        assert(a.vol_gain_q31==target);
    }
    FILE *fp=fopen("build_host/test_audio_quality/tones.bin","wb");
    assert(fp);
    for (unsigned order=0; order<3; ++order) {
        dspmax_channel_init(&a,42);
        for (int i=0; i<16384; ++i) {
            int32_t v=lround(536870912.0*0.001*sin(6.283185307179586*85*i/16384));
            int32_t q=dspmax_quantize_dither(&a,v,16,true,order,4);
            assert(fwrite(&q,sizeof q,1,fp)==1);
        }
    }
    assert(fclose(fp)==0);
}
