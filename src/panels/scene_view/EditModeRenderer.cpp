#include "EditModeRenderer.h"
#include "PreviewLook.h"
#include "../../services/FrameTiming.h"
#include <deki/Scene.h>
#include <deki/Object.h>
#include <deki/ICamera.h>
#include <deki/providers/IRenderSystem.h>
#include <deki/Engine.h>

#include <deki-editor/EditorTexture.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace DekiEditor
{

namespace
{

// RGB565 to RGBA8 bytes with opaque alpha. Each channel is widened by
// repeating its top bits, as the driver does, so colours match the
// non-streaming upload.
const uint32_t* Rgb565ToRgba()
{
    static const std::vector<uint32_t> kTable = []
    {
        std::vector<uint32_t> t(65536);
        for (uint32_t v = 0; v < 65536; ++v)
        {
            const uint32_t r5 = v >> 11, g6 = (v >> 5) & 63, b5 = v & 31;
            const uint32_t r = (r5 << 3) | (r5 >> 2);
            const uint32_t g = (g6 << 2) | (g6 >> 4);
            const uint32_t b = (b5 << 3) | (b5 >> 2);
            t[v] = r | (g << 8) | (b << 16) | 0xFF000000u;  // bytes R, G, B, A
        }
        return t;
    }();
    return kTable.data();
}

// A buffer row in `format` to RGBA8 bytes, opaque. ARGB8888 is a 0xAARRGGBB
// word a pixel; RGB565A8 is [565 lo, 565 hi, coverage].
void RowToRgba(Deki::ColorFormat format, const uint8_t* src, uint32_t* dst, int count)
{
    const uint32_t* from565 = Rgb565ToRgba();
    switch (format)
    {
        case Deki::ColorFormat::RGB565:
            for (int x = 0; x < count; ++x)
            {
                dst[x] = from565[src[x * 2] | (src[x * 2 + 1] << 8)];
            }
            break;
        case Deki::ColorFormat::RGB565A8:
            for (int x = 0; x < count; ++x)
            {
                dst[x] = from565[src[x * 3] | (src[x * 3 + 1] << 8)];
            }
            break;
        case Deki::ColorFormat::RGB888:
            for (int x = 0; x < count; ++x)
            {
                dst[x] = src[x * 3] | (src[x * 3 + 1] << 8) | (src[x * 3 + 2] << 16) | 0xFF000000u;
            }
            break;
        case Deki::ColorFormat::ARGB8888:
            for (int x = 0; x < count; ++x)
            {
                dst[x] = src[x * 4 + 2] | (src[x * 4 + 1] << 8) | (src[x * 4] << 16) | 0xFF000000u;
            }
            break;
    }
}

// The pixels of a buffer row in `format` at columns cols[0..count) to RGBA8
// bytes, opaque, as RowToRgba converts them.
void GatherToRgba(Deki::ColorFormat format, const uint8_t* src, const int* cols, uint32_t* dst, int count)
{
    const uint32_t* from565 = Rgb565ToRgba();
    switch (format)
    {
        case Deki::ColorFormat::RGB565:
            for (int i = 0; i < count; ++i)
            {
                const uint8_t* p = src + static_cast<size_t>(cols[i]) * 2;
                dst[i] = from565[p[0] | (p[1] << 8)];
            }
            break;
        case Deki::ColorFormat::RGB565A8:
            for (int i = 0; i < count; ++i)
            {
                const uint8_t* p = src + static_cast<size_t>(cols[i]) * 3;
                dst[i] = from565[p[0] | (p[1] << 8)];
            }
            break;
        case Deki::ColorFormat::RGB888:
            for (int i = 0; i < count; ++i)
            {
                const uint8_t* p = src + static_cast<size_t>(cols[i]) * 3;
                dst[i] = p[0] | (p[1] << 8) | (p[2] << 16) | 0xFF000000u;
            }
            break;
        case Deki::ColorFormat::ARGB8888:
            for (int i = 0; i < count; ++i)
            {
                const uint8_t* p = src + static_cast<size_t>(cols[i]) * 4;
                dst[i] = p[2] | (p[1] << 8) | (p[0] << 16) | 0xFF000000u;
            }
            break;
    }
}
}  // namespace

bool EditModeRenderer::PreviewChanged() const
{
    const SceneView& view = SceneView::Get();
    return view.GetPreviewFormat() != m_Format || view.GetPreviewLook() != m_Look;
}

EditModeRenderer::EditModeRenderer()
{
}

EditModeRenderer::~EditModeRenderer()
{
    Shutdown();
}

bool EditModeRenderer::Initialize(int width, int height)
{
    if (width <= 0 || height <= 0)
    {
        return false;
    }

    // Zooming changes the buffer size at nearly every step, and reallocating
    // tens of megabytes each time makes a long frame. So the memory is kept:
    // it grows with headroom, and shrinks only when far larger than needed.
    // Room for the widest format, so a change of format needs no new buffer.
    const size_t need = static_cast<size_t>(width) * height * 4;
    if (need > m_Capacity || need < m_Capacity / 8)
    {
        delete[] m_RenderBuffer;
        m_Capacity = need + need / 4;
        m_RenderBuffer = new uint8_t[m_Capacity];
    }
    m_Width = width;
    m_Height = height;
    // Textures are made at the first upload, at the size uploaded (the
    // buffer's, or a smaller screen-size copy when zoomed out).
    m_Initialized = true;

    return true;
}

void EditModeRenderer::MovePicture(int width, int height, int shiftX, int shiftY)
{
    if (!m_Initialized || width <= 0 || height <= 0)
    {
        return;
    }

    FrameTiming::Scope timing("Scene view: move picture");
    // Into the spare buffer, which then takes the picture's place. Its memory
    // is kept the way Initialize keeps the picture's.
    const size_t need = static_cast<size_t>(width) * height * 4;
    if (need > m_SpareCapacity || need < m_SpareCapacity / 8)
    {
        delete[] m_SpareBuffer;
        m_SpareCapacity = need + need / 4;
        m_SpareBuffer = new uint8_t[m_SpareCapacity];
    }

    // The part of the new picture the old one covers: new (x, y) is old
    // (x + shiftX, y + shiftY).
    const int left = std::max(0, -shiftX);
    const int right = std::min(width, m_Width - shiftX);
    const int top = std::max(0, -shiftY);
    const int bottom = std::min(height, m_Height - shiftY);
    if (left < right && top < bottom)
    {
        const size_t bpp = Deki::FrameBufferBytes(m_Format, 1, 1);
        const size_t rowBytes = static_cast<size_t>(right - left) * bpp;
        for (int y = top; y < bottom; ++y)
        {
            const uint8_t* from =
                m_RenderBuffer + (static_cast<size_t>(y + shiftY) * m_Width + static_cast<size_t>(left + shiftX)) * bpp;
            uint8_t* to = m_SpareBuffer + (static_cast<size_t>(y) * width + static_cast<size_t>(left)) * bpp;
            std::memcpy(to, from, rowBytes);
        }
    }

    std::swap(m_RenderBuffer, m_SpareBuffer);
    std::swap(m_Capacity, m_SpareCapacity);
    m_Width = width;
    m_Height = height;
}

bool EditModeRenderer::CanRenderAreas(Deki::Scene* scene, Deki::ICamera* camera) const
{
    SceneAreaRenderer renderer = GetSceneAreaRenderer();
    // With no areas the renderer only says whether it can.
    return m_Initialized && scene && camera && renderer && !PreviewChanged() &&
           renderer(scene, camera, m_RenderBuffer, m_Width, m_Height, m_Format, nullptr, 0);
}

bool EditModeRenderer::RenderAreas(Deki::Scene* scene, Deki::ICamera* camera, uint8_t clearR, uint8_t clearG,
                                   uint8_t clearB, const Deki::Rect* areas, int areaCount, float displayScale)
{
    SceneAreaRenderer renderer = GetSceneAreaRenderer();
    if (!m_Initialized || !scene || !camera || !renderer || PreviewChanged())
    {
        return false;
    }
    for (int i = 0; i < areaCount; ++i)
    {
        ClearRect(areas[i], clearR, clearG, clearB);
    }
    {
        FrameTiming::Scope timing("Scene view: draw parts");
        if (!renderer(scene, camera, m_RenderBuffer, m_Width, m_Height, m_Format, areas, areaCount))
        {
            return false;
        }
    }
    FrameTiming::Scope timing("Scene view: upload");
    PresentToGPU(displayScale);
    return true;
}

void EditModeRenderer::PrepareTexture(int width, int height)
{
    if (m_Streaming)
    {
        m_Current = (m_Current + 1) % kTextureRing;
    }
    int& capW = m_TexCapW[m_Current];
    int& capH = m_TexCapH[m_Current];

    // Streaming storage grows with headroom and is given back only once far
    // too big, so zooming reuses it; otherwise it is exactly the picture.
    bool realloc;
    int newW = width, newH = height;
    if (m_Streaming)
    {
        // +1: the edge column and row are repeated past the picture (see
        // PresentToGPU).
        const bool tooSmall = width + 1 > capW || height + 1 > capH;
        const bool farTooBig = int64_t(width) * height * 8 < int64_t(capW) * capH;
        realloc = tooSmall || farTooBig;
        if (realloc)
        {
            newW = width + width / 4 + 1;
            newH = height + height / 4 + 1;
        }
    }
    else
    {
        realloc = width != capW || height != capH;
    }

    if (realloc || m_Textures[m_Current] == 0)
    {
        EditorTexture::Destroy(m_Textures[m_Current]);
        m_Textures[m_Current] = EditorTexture::Create(newW, newH);
        capW = newW;
        capH = newH;
    }
    m_TexWidth = width;
    m_TexHeight = height;
}

void EditModeRenderer::Shutdown()
{
    if (!m_Initialized)
    {
        return;
    }

    for (int i = 0; i < kTextureRing; ++i)
    {
        EditorTexture::Destroy(m_Textures[i]);
        m_Textures[i] = 0;
        m_TexCapW[i] = m_TexCapH[i] = 0;
    }
    m_Current = 0;

    delete[] m_RenderBuffer;
    m_RenderBuffer = nullptr;
    m_Capacity = 0;
    delete[] m_SpareBuffer;
    m_SpareBuffer = nullptr;
    m_SpareCapacity = 0;

    m_Width = 0;
    m_Height = 0;
    m_TexWidth = 0;
    m_TexHeight = 0;
    m_Initialized = false;
}

bool EditModeRenderer::Resize(int width, int height)
{
    if (width <= 0 || height <= 0)
    {
        return false;
    }

    if (width == m_Width && height == m_Height)
    {
        return true;
    }

    // Keeps the buffer's memory when it fits (see Initialize).
    return Initialize(width, height);
}

void EditModeRenderer::ClearBuffer(uint8_t r, uint8_t g, uint8_t b)
{
    ClearRect(Deki::Rect{ 0, 0, m_Width, m_Height }, r, g, b);
}

void EditModeRenderer::ClearRect(const Deki::Rect& area, uint8_t r, uint8_t g, uint8_t b)
{
    if (!m_RenderBuffer)
    {
        return;
    }
    const int left = std::max(0, area.left);
    const int top = std::max(0, area.top);
    const int right = std::min(m_Width, area.right);
    const int bottom = std::min(m_Height, area.bottom);
    if (left >= right || top >= bottom)
    {
        return;
    }

    // One pixel in the buffer's format.
    const uint16_t rgb565 = static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    const size_t bpp = Deki::FrameBufferBytes(m_Format, 1, 1);
    uint8_t pixel[4] = {};
    switch (m_Format)
    {
        case Deki::ColorFormat::RGB565:
            pixel[0] = static_cast<uint8_t>(rgb565);
            pixel[1] = static_cast<uint8_t>(rgb565 >> 8);
            break;
        case Deki::ColorFormat::RGB565A8:
            pixel[0] = static_cast<uint8_t>(rgb565);
            pixel[1] = static_cast<uint8_t>(rgb565 >> 8);
            pixel[2] = 255;
            break;
        case Deki::ColorFormat::RGB888:
            pixel[0] = r;
            pixel[1] = g;
            pixel[2] = b;
            break;
        case Deki::ColorFormat::ARGB8888:
            pixel[0] = b;
            pixel[1] = g;
            pixel[2] = r;
            pixel[3] = 255;
            break;
    }

    // The first row pixel by pixel, the others copied from it.
    const size_t rowBytes = static_cast<size_t>(right - left) * bpp;
    uint8_t* first = m_RenderBuffer + (static_cast<size_t>(top) * m_Width + left) * bpp;
    for (size_t i = 0; i < rowBytes; i += bpp)
    {
        std::memcpy(first + i, pixel, bpp);
    }
    for (int y = top + 1; y < bottom; ++y)
    {
        std::memcpy(m_RenderBuffer + (static_cast<size_t>(y) * m_Width + left) * bpp, first, rowBytes);
    }
}

void EditModeRenderer::PresentToGPU(float displayScale)
{
    if (!m_Initialized || !m_RenderBuffer)
    {
        return;
    }

    // Zoomed out, the buffer holds many pixels per screen pixel, and uploading
    // them all (each widened to RGBA on the CPU) is most of
    // a render's cost; drawing the scene is cheap. So shrink it to screen size
    // here, taking for screen pixel i the buffer pixel nearest sampling would take
    // from the full buffer drawn scaled: floor((i + 0.5) / displayScale). Same
    // picture, far smaller upload.
    const bool shrink = displayScale > 0.0f && displayScale < 1.0f;
    int upW = m_Width, upH = m_Height;
    if (shrink)
    {
        upW = std::max(1, static_cast<int>(std::lround(m_Width * displayScale)));
        upH = std::max(1, static_cast<int>(std::lround(m_Height * displayScale)));
        m_ShrinkCols.resize(upW);
        m_ShrinkRows.resize(upH);
        // At whole-number ratios (4:1 at the minimum zoom) the sample point
        // falls exactly between two texels. The GPU picks the lower one, and
        // the small bias here does too, so the picture matches the GPU's and
        // never flips between neighbours.
        constexpr float kEdgeBias = 1e-3f;
        for (int i = 0; i < upW; ++i)
        {
            m_ShrinkCols[i] = std::clamp(static_cast<int>((i + 0.5f) / displayScale - kEdgeBias), 0, m_Width - 1);
        }
        for (int j = 0; j < upH; ++j)
        {
            m_ShrinkRows[j] = std::clamp(static_cast<int>((j + 0.5f) / displayScale - kEdgeBias), 0, m_Height - 1);
        }
    }

    PrepareTexture(upW, upH);

    const uint16_t* src = reinterpret_cast<const uint16_t*>(m_RenderBuffer);
    const bool plain = m_Format == Deki::ColorFormat::RGB565 && m_Look == SceneView::PreviewLook::Colour;
    if (m_Streaming || !plain)
    {
        // The texture is larger than the picture, and where the picture's
        // edge lands part-way into a screen pixel the GPU samples just past
        // it. One more column and row repeat the edge there, as clamping to
        // the edge of an exact-size texture would.
        // (Not streaming, the texture is the picture's size: no edge.)
        const int sendW = m_Streaming ? upW + 1 : upW;
        const int sendH = m_Streaming ? upH + 1 : upH;
        const size_t bpp = Deki::FrameBufferBytes(m_Format, 1, 1);
        m_Rgba.resize(static_cast<size_t>(sendW) * sendH);
        uint32_t* dst = m_Rgba.data();
        for (int j = 0; j < upH; ++j)
        {
            const uint8_t* row = m_RenderBuffer + static_cast<size_t>(shrink ? m_ShrinkRows[j] : j) * m_Width * bpp;
            uint32_t* out = dst + static_cast<size_t>(j) * sendW;
            if (shrink)
            {
                // Only the pixels the screen samples.
                GatherToRgba(m_Format, row, m_ShrinkCols.data(), out, upW);
            }
            else
            {
                RowToRgba(m_Format, row, out, upW);
            }
        }
        // The screen's look: an e-ink panel's inks, dithered.
        ApplyPreviewLook(m_Look, reinterpret_cast<uint8_t*>(dst), upW, upH, sendW);
        if (m_Streaming)
        {
            for (int j = 0; j < upH; ++j)
            {
                uint32_t* out = dst + static_cast<size_t>(j) * sendW;
                out[upW] = out[upW - 1];
            }
            std::memcpy(dst + static_cast<size_t>(upH) * sendW, dst + static_cast<size_t>(upH - 1) * sendW,
                        static_cast<size_t>(sendW) * 4);
        }
        EditorTexture::Update(m_Textures[m_Current], 0, 0, sendW, sendH, EditorTexture::Format::Rgba8, dst);
        return;
    }

    // The buffer is RGB565, which the texture takes as it is.
    const uint16_t* pixels = src;
    if (shrink)
    {
        m_Shrunk.resize(static_cast<size_t>(upW) * upH);
        for (int j = 0; j < upH; ++j)
        {
            const uint16_t* row = src + static_cast<size_t>(m_ShrinkRows[j]) * m_Width;
            uint16_t* out = m_Shrunk.data() + static_cast<size_t>(j) * upW;
            for (int i = 0; i < upW; ++i)
            {
                out[i] = row[m_ShrinkCols[i]];
            }
        }
        pixels = m_Shrunk.data();
    }
    EditorTexture::Update(m_Textures[m_Current], 0, 0, upW, upH, EditorTexture::Format::Rgb565, pixels);
}

void EditModeRenderer::RenderScene(Deki::Scene* scene, Deki::ICamera* camera, uint8_t clearR, uint8_t clearG,
                                   uint8_t clearB, float displayScale)
{
    if (!m_Initialized || !scene || !camera)
    {
        return;
    }

    // In the previewed screen's format, so the views show what it can.
    m_Format = SceneView::Get().GetPreviewFormat();
    m_Look = SceneView::Get().GetPreviewLook();
    {
        FrameTiming::Scope timing("Scene view: clear");
        ClearBuffer(clearR, clearG, clearB);
    }

    // The same render path as play mode.
    auto* rs = Deki::Engine::GetInstance().GetRenderSystem();
    if (rs)
    {
        FrameTiming::Scope timing("Scene view: draw scene");
        rs->RenderToBuffer(scene, camera, m_RenderBuffer, m_Width, m_Height, m_Format);
    }

    FrameTiming::Scope timing("Scene view: upload");
    PresentToGPU(displayScale);
}

}  // namespace DekiEditor
