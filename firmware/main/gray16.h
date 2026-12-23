#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gray16 {
// kVendorGray16Targets in ssd2683_waveform.h, rounded to linear 8-bit brightness.
constexpr uint8_t levels[] = {0,14,34,52,57,92,100,119,144,149,176,194,201,221,237,255};

// NOTE4 3.7.10 Gray16 palette found alongside the Gray4 response.
// Use it only for successfully decoded diary images.
constexpr uint8_t comicLevels[] = {0,11,35,52,65,79,89,101,113,133,154,168,188,211,232,255};

template<int W>
class Encoder {
    float linear_[256];
    float comic_[256];
    float rows_[2][W];
public:
    Encoder() {
        for (int i=0; i<256; ++i) {
            float v = i / 255.f;
            // Gentle lift, at most 5.1 sRGB steps at mid-gray. Preserve both endpoints.
            float u = v + .08f*v*(1.f-v);
            comic_[i] = 255.f*(u <= .04045f ? u/12.92f : std::pow((u+.055f)/1.055f,2.4f));
            float l = v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
            linear_[i] = 255.f * (.2126f*l + .7152f*l + .0722f*l);
        }
    }
    // Match sdk/src/image.rs, including the lowest-code tie break and MSB-first packing.
    void Pack(const uint8_t* src, int height, uint8_t* out, bool comic=false) {
        const auto* lut=comic ? comic_ : linear_;
        const auto* palette=comic ? comicLevels : levels;
        static_assert(W%2==0);
        for (int y=0; y<height; ++y) {
            float* row = rows_[y&1];
            float* next = rows_[(y+1)&1];
            for (int x=0; x<W; ++x) {
                if (!y) row[x] = lut[src[x]];
                if (y+1<height) next[x] = lut[src[(y+1)*W+x]];
            }
            for (int x=0; x<W; ++x) {
                float v=std::clamp(row[x],0.f,255.f);
                int k=0;
                while (k<15 && v*2 > palette[k]+palette[k+1]) ++k;
                if (x&1) *out++ |= k;
                else *out = k<<4;
                float e=(v-palette[k])/16.f;
                if (x+1<W) row[x+1]+=7*e;
                if (y+1<height) {
                    if (x) next[x-1]+=3*e;
                    next[x]+=5*e;
                    if (x+1<W) next[x+1]+=e;
                }
            }
        }
    }
};
} // namespace gray16
