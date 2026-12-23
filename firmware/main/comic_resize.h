#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>

namespace comic {
// Separable Lanczos3, cropped after scaling. Keep only a JPEG strip and
// the horizontal rows touched by one vertical kernel in PSRAM.
class Resize {
    static constexpr int W=400, H=300, Strip=16;
    struct Filter {
        int first, end;
        float* weights;
        static float Sinc(float x) {
            if (x==0) return 1;
            x*=3.14159265359f;
            return std::sin(x)/x;
        }
        void Init(int pos,int src,int dst,float* buffer) {
            float ratio=float(src)/dst, center=(pos+.5f)*ratio;
            float scale=std::max(1.f,ratio);
            first=std::max(0,int(center-3*scale+.5f));
            end=std::min(src,int(center+3*scale+.5f));
            weights=buffer;
            float sum=0;
            for(int i=first;i<end;++i) {
                float x=(i+.5f-center)/scale;
                float w=std::abs(x)<3 ? Sinc(x)*Sinc(x/3) : 0;
                weights[i-first]=w;
                sum+=w;
            }
            for(int i=0;i<end-first;++i) weights[i]/=sum;
        }
    };
    int width_,height_,scaled_,dest_,limit_,depth_;
    Filter cols_[W], vertical_;
    std::unique_ptr<float,decltype(&std::free)> taps_{nullptr,std::free};
    std::unique_ptr<uint8_t,decltype(&std::free)> rows_{nullptr,std::free};
    uint8_t* ring_=nullptr;
    uint8_t* dst_=nullptr;
    static uint8_t Byte(float v) { return uint8_t(std::clamp(int(v+.5f),0,255)); }
    void Process(const uint8_t* input,int y) {
        if(dest_>=limit_ || y<vertical_.first) return;
        auto* row=ring_+(y%depth_)*W;
        for(int x=0;x<W;++x) {
            const auto& f=cols_[x];
            float val=0;
            for(int i=f.first;i<f.end;++i) val+=f.weights[i-f.first]*input[i];
            row[x]=Byte(val);
        }
        while(dest_<limit_ && vertical_.end<=y+1) {
            for(int x=0;x<W;++x) {
                float val=0;
                for(int i=vertical_.first;i<vertical_.end;++i)
                    val+=vertical_.weights[i-vertical_.first]*ring_[(i%depth_)*W+x];
                dst_[x]=Byte(val);
            }
            dst_+=W;
            if (++dest_<limit_) vertical_.Init(dest_,height_,scaled_,taps_.get());
        }
    }
public:
    bool Init(int width,int height,int scaled,int offset,uint8_t* dst) {
        width_=width; height_=height; scaled_=scaled; dest_=offset; dst_=dst;
        limit_=std::min(scaled,offset+H);
        depth_=std::max(6,int(std::ceil(6.f*height/scaled)))+3;
        int stride=std::max(6,int(std::ceil(6.f*width/W)))+3;
        taps_.reset(static_cast<float*>(std::malloc(sizeof(float)*(depth_+W*stride))));
        rows_.reset(static_cast<uint8_t*>(std::malloc(width*Strip+W*depth_)));
        if (!taps_ || !rows_) return false;
        ring_=rows_.get()+width*Strip;
        for(int x=0;x<W;++x) cols_[x].Init(x,width,W,taps_.get()+depth_+x*stride);
        vertical_.Init(dest_,height,scaled,taps_.get());
        return true;
    }
    bool Done() const { return dest_==limit_; }
    bool Block(int left,int top,int right,int bottom,const uint8_t* rgb) {
        if (bottom-top>=Strip || right>=width_ || bottom>=height_) return false;
        if (Done() || bottom<vertical_.first) return true;
        for(int y=top;y<=bottom;++y) {
            uint8_t* row=rows_.get()+(y-top)*width_;
            for(int x=left;x<=right;++x,rgb+=3)
                row[x]=(19595*rgb[0]+38470*rgb[1]+7471*rgb[2]+32768)>>16;
            if (right==width_-1) Process(row,y);
        }
        return true;
    }
};
} // namespace comic
