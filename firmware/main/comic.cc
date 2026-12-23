#include "comic.h"
#include "comic_resize.h"
#include <new>
#include "http.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "esp32s3/rom/tjpgd.h"
}

namespace comic {
namespace {
constexpr int kImageTop = 0;
constexpr int kImageHeight = ui::H;
constexpr int kWorkSize = 32768;

struct State {
    std::string url;
    http::Blob jpeg;
    int width = 0, height = 0;
    int scaled_height = 0;
    int pages = 1;
    int last_page = -1;
};
State state;

struct Context {
    const uint8_t* data;
    size_t size;
    size_t pos = 0;
    Resize* resize = nullptr;
};

UINT ReadInput(JDEC* decoder, BYTE* buffer, UINT length) {
    auto* ctx = static_cast<Context*>(decoder->device);
    size_t available = ctx->size - ctx->pos;
    UINT count = UINT(std::min<size_t>(length, available));
    if (buffer && count) std::memcpy(buffer, ctx->data + ctx->pos, count);
    ctx->pos += count;
    return count;
}

UINT DrawBlock(JDEC* decoder, void* bitmap, JRECT* rect) {
    auto* ctx = static_cast<Context*>(decoder->device);
    const auto* rgb = static_cast<const uint8_t*>(bitmap);
    return ctx->resize->Block(rect->left,rect->top,rect->right,rect->bottom,rgb);
}

int PageOffset(int page) {
    if (state.scaled_height <= kImageHeight || state.pages <= 1) return 0;
    return int(std::nearbyint(double(page) * (state.scaled_height - kImageHeight) / (state.pages - 1)));
}
}  // namespace

int PageCount() { return state.pages; }

bool Prefetch(const echo::Data& data,std::string& error) {
    if (data.comics.empty()) { error = "最近日记没有漫画"; return false; }
    const std::string& url = data.comics.front();
    if (state.url.empty() || state.url != url) {
        State fresh;
        if (!http::Download(url, fresh.jpeg, 6 * 1024 * 1024)) {
            error = fresh.jpeg.error.empty() ? "漫画下载失败" : fresh.jpeg.error;
            return false;
        }
        Context context{fresh.jpeg.data, fresh.jpeg.size};
        void* work = std::malloc(kWorkSize);
        if (!work) { error = "解码内存不足"; return false; }
        JDEC decoder = {};
        JRESULT result = jd_prepare(&decoder, ReadInput, work, kWorkSize, &context);
        if (result != JDR_OK) {
            error = "JPEG 无法解码：" + std::to_string(result);
            std::free(work);
            return false;
        }
        fresh.width = decoder.width;
        fresh.height = decoder.height;
        if (!fresh.width || !fresh.height || fresh.width > 8000 || fresh.height > 20000) {
            error = "图片尺寸不受支持";
            std::free(work);
            return false;
        }
        fresh.url = url;
        fresh.scaled_height = std::max(1, int(std::nearbyint(double(ui::W) * fresh.height / fresh.width)));
        fresh.pages = fresh.scaled_height <= kImageHeight ? 1 :
            int(std::ceil(double(fresh.scaled_height) / kImageHeight));
        fresh.pages = std::max(1, std::min(fresh.pages, 20));
        std::free(work);
        state=std::move(fresh);
    }
    return true;
}

bool Render(ui::Canvas& canvas, const echo::Data& data, int page, std::string& error) {
    if (state.url.empty()) { error="最近日记没有漫画"; return false; }
    page = std::max(0, std::min(page, state.pages - 1));

    auto resize=std::unique_ptr<Resize>(new(std::nothrow) Resize);
    int top=kImageTop+std::max(0,(kImageHeight-state.scaled_height)/2);
    if (!resize || !resize->Init(state.width,state.height,state.scaled_height,
                                PageOffset(page),canvas.Row(top))) {
        error="漫画缩放内存不足"; return false;
    }
    Context context{state.jpeg.data, state.jpeg.size, 0, resize.get()};
    void* work = std::malloc(kWorkSize);
    if (!work) { error = "解码内存不足"; return false; }
    JDEC decoder = {};
    JRESULT result = jd_prepare(&decoder, ReadInput, work, kWorkSize, &context);
    if (result == JDR_OK) result = jd_decomp(&decoder, DrawBlock, 0);
    std::free(work);
    if (result != JDR_OK) { error = "JPEG 解码失败：" + std::to_string(result); return false; }
    if (!resize->Done()) { error="漫画解码不完整"; return false; }
    state.last_page = page;
    return true;
}
}  // namespace comic
