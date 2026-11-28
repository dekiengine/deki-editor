#include "PreviewLook.h"

#include <algorithm>
#include <cstddef>

namespace DekiEditor
{

namespace
{
// The 8 x 8 Bayer matrix: the order pixels of a patch turn to the lighter
// ink as a colour lightens, so a gradient comes out as an even pattern.
constexpr uint8_t kBayer[8][8] = {
    { 0, 32, 8, 40, 2, 34, 10, 42 },    { 48, 16, 56, 24, 50, 18, 58, 26 }, { 12, 44, 4, 36, 14, 46, 6, 38 },
    { 60, 28, 52, 20, 62, 30, 54, 22 }, { 3, 35, 11, 43, 1, 33, 9, 41 },    { 51, 19, 59, 27, 49, 17, 57, 25 },
    { 15, 47, 7, 39, 13, 45, 5, 37 },   { 63, 31, 55, 23, 61, 29, 53, 21 },
};

// The threshold at a pixel, 0 to 1.
float Threshold(int x, int y)
{
    return (kBayer[y & 7][x & 7] + 0.5f) / 64.0f;
}

// `levels` greys from black to white.
void Greys(uint8_t* rgba, int width, int height, int stride, int x0, int y0, int levels)
{
    const float steps = static_cast<float>(levels - 1);
    for (int y = 0; y < height; ++y)
    {
        uint8_t* row = rgba + static_cast<size_t>(y) * stride * 4;
        for (int x = 0; x < width; ++x)
        {
            uint8_t* p = row + x * 4;
            const float grey = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) / 255.0f;
            const int level = std::clamp(static_cast<int>(grey * steps + Threshold(x0 + x, y0 + y)), 0, levels - 1);
            const uint8_t v = static_cast<uint8_t>(level * 255 / (levels - 1));
            p[0] = p[1] = p[2] = v;
            p[3] = 255;
        }
    }
}

// Black, white and the panel's red. Red is a spot colour, as on the panels:
// only what is clearly red takes it, more the redder it is; everything
// else is black and white by its brightness. The two choices read the
// threshold at different places, so their patterns do not line up.
void BlackWhiteRed(uint8_t* rgba, int width, int height, int stride, int x0, int y0)
{
    for (int y = 0; y < height; ++y)
    {
        uint8_t* row = rgba + static_cast<size_t>(y) * stride * 4;
        for (int x = 0; x < width; ++x)
        {
            uint8_t* p = row + x * 4;
            // How far red leads the other two; a slight warm tint is not red.
            const float redness = ((p[0] - std::max(p[1], p[2])) / 255.0f - 0.15f) / 0.85f;
            if (redness * 1.6f > Threshold(x0 + x + 3, y0 + y + 5))
            {
                p[0] = 200;
                p[1] = 24;
                p[2] = 32;
            }
            else
            {
                const float grey = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) / 255.0f;
                const uint8_t v = grey > Threshold(x0 + x, y0 + y) ? 255 : 0;
                p[0] = p[1] = p[2] = v;
            }
            p[3] = 255;
        }
    }
}
}  // namespace

void ApplyPreviewLook(SceneView::PreviewLook look, uint8_t* rgba, int width, int height, int stride, int x0, int y0)
{
    if (!rgba || width <= 0 || height <= 0)
    {
        return;
    }
    switch (look)
    {
        case SceneView::PreviewLook::Colour: break;
        case SceneView::PreviewLook::EinkMono: Greys(rgba, width, height, stride, x0, y0, 2); break;
        case SceneView::PreviewLook::EinkGrey4: Greys(rgba, width, height, stride, x0, y0, 4); break;
        case SceneView::PreviewLook::EinkGrey16: Greys(rgba, width, height, stride, x0, y0, 16); break;
        case SceneView::PreviewLook::EinkRed: BlackWhiteRed(rgba, width, height, stride, x0, y0); break;
    }
}

}  // namespace DekiEditor
