// Host regression tests, C++17. No device or user data needed.
#include "../main/comic_resize.h"
#include "../main/gray16.h"
#include <cassert>
#include <vector>

static void CheckScale(int w,int h,int scaled,int offset) {
    std::vector<uint8_t> dest(400*300+2,255);
    comic::Resize filter;
    assert(filter.Init(w,h,scaled,offset,dest.data()+1));
    for(int y=0;y<h;y+=16) for(int x=0;x<w;x+=16) {
        uint8_t block[16*16*3]={};
        for(int i=0;i<16*16;++i) block[3*i]=255;
        assert(filter.Block(x,y,std::min(w,x+16)-1,std::min(h,y+16)-1,block));
    }
    assert(filter.Done());
    assert(dest.front()==255 && dest.back()==255);
    for(int i=0;i<400*300;++i)
        assert(dest[i+1]==(i<400*std::min(300,scaled-offset) ? 76 : 255));
}
int main() {
    CheckScale(1,1,400,100);
    CheckScale(311,125,161,0);
    CheckScale(1025,1535,599,299);
    CheckScale(8000,10,1,0);
    gray16::Encoder<400> enc;
    std::vector<uint8_t> src(400*300),packed(200*300);
    for(int i=0;i<400*300;++i) src[i]=i%2 ? 255 : 0;
    enc.Pack(src.data(),300,packed.data());
    for(auto p:packed) assert(p==0x0f);
    std::fill(src.begin(),src.end(),128);
    enc.Pack(src.data(),300,packed.data());
    double avg=0;
    for(auto p:packed) avg+=gray16::levels[p>>4]+gray16::levels[p&15];
    assert(std::abs(avg/120000-55.044)<.1);
    auto previous=packed;
    enc.Pack(src.data(),300,packed.data());
    assert(packed==previous);
    enc.Pack(src.data(),300,packed.data(),true);
    double comic=0;
    for(auto p:packed) comic+=gray16::comicLevels[p>>4]+gray16::comicLevels[p&15];
    assert(comic/120000>59 && comic/120000<61);
    enc.Pack(src.data(),300,packed.data());
    assert(packed==previous);
    for(int i=0;i<400*300;++i) src[i]=i%2 ? 255 : 0;
    enc.Pack(src.data(),300,packed.data(),true);
    for(auto p:packed) assert(p==0x0f);
}
