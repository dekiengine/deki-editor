// What the views' e-ink looks promise (PreviewLook.h): only the panel's inks
// come out, black stays black and white white, a grey becomes the share of
// light and dark pixels it is, and a part of a picture comes out as it does
// in the whole.

#include "panels/scene_view/PreviewLook.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <set>
#include <vector>

namespace
{

using DekiEditor::ApplyPreviewLook;
using Look = DekiEditor::SceneView::PreviewLook;

constexpr int kSide = 16;

std::vector<uint8_t> Field(uint8_t r, uint8_t g, uint8_t b)
{
    std::vector<uint8_t> rgba(kSide * kSide * 4);
    for (size_t i = 0; i < rgba.size(); i += 4)
    {
        rgba[i] = r;
        rgba[i + 1] = g;
        rgba[i + 2] = b;
        rgba[i + 3] = 255;
    }
    return rgba;
}

std::set<uint32_t> Inks(const std::vector<uint8_t>& rgba)
{
    std::set<uint32_t> inks;
    for (size_t i = 0; i < rgba.size(); i += 4)
    {
        inks.insert(rgba[i] | (rgba[i + 1] << 8) | (rgba[i + 2] << 16));
    }
    return inks;
}

double MeanGrey(const std::vector<uint8_t>& rgba)
{
    double sum = 0.0;
    for (size_t i = 0; i < rgba.size(); i += 4)
    {
        sum += rgba[i];
    }
    return sum / (rgba.size() / 4);
}

TEST(PreviewLook, ColourLeavesThePictureAsItIs)
{
    std::vector<uint8_t> rgba = Field(12, 200, 90);
    const std::vector<uint8_t> before = rgba;
    ApplyPreviewLook(Look::Colour, rgba.data(), kSide, kSide, kSide);
    EXPECT_EQ(rgba, before);
}

TEST(PreviewLook, BlackAndWhiteKeepsTwoInksAndTheGreysShare)
{
    std::vector<uint8_t> black = Field(0, 0, 0);
    ApplyPreviewLook(Look::EinkMono, black.data(), kSide, kSide, kSide);
    EXPECT_EQ(Inks(black), std::set<uint32_t>{ 0u });
    std::vector<uint8_t> white = Field(255, 255, 255);
    ApplyPreviewLook(Look::EinkMono, white.data(), kSide, kSide, kSide);
    EXPECT_EQ(Inks(white), std::set<uint32_t>{ 0xFFFFFFu });

    std::vector<uint8_t> grey = Field(64, 64, 64);
    ApplyPreviewLook(Look::EinkMono, grey.data(), kSide, kSide, kSide);
    EXPECT_EQ(Inks(grey).size(), 2u);
    EXPECT_NEAR(MeanGrey(grey), 64.0, 8.0) << "a quarter of the pixels white";
}

TEST(PreviewLook, GreysKeepTheirLevels)
{
    for (const auto& [look, levels] : { std::pair{ Look::EinkGrey4, 4 }, std::pair{ Look::EinkGrey16, 16 } })
    {
        std::vector<uint8_t> rgba(kSide * kSide * 4);
        for (int i = 0; i < kSide * kSide; ++i)
        {
            rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = static_cast<uint8_t>(i);  // a ramp
            rgba[i * 4 + 3] = 255;
        }
        ApplyPreviewLook(look, rgba.data(), kSide, kSide, kSide);
        for (uint32_t ink : Inks(rgba))
        {
            const int v = ink & 0xFF;
            EXPECT_EQ(v * (levels - 1) % 255, 0) << "a level of " << levels;
            EXPECT_EQ(ink, static_cast<uint32_t>(v | (v << 8) | (v << 16))) << "grey";
        }
        EXPECT_GE(Inks(rgba).size(), static_cast<size_t>(levels)) << "the ramp uses every level";
    }
}

TEST(PreviewLook, BlackWhiteAndRedUseTheirThreeInks)
{
    std::vector<uint8_t> red = Field(210, 20, 30);
    ApplyPreviewLook(Look::EinkRed, red.data(), kSide, kSide, kSide);
    EXPECT_EQ(Inks(red).size(), 1u) << "red is the panel's red";
    std::vector<uint8_t> mixed = Field(150, 110, 110);
    ApplyPreviewLook(Look::EinkRed, mixed.data(), kSide, kSide, kSide);
    EXPECT_LE(Inks(mixed).size(), 3u);
    // Red is a spot colour: sunlit grass is black and white, never red.
    std::vector<uint8_t> grass = Field(200, 190, 100);
    ApplyPreviewLook(Look::EinkRed, grass.data(), kSide, kSide, kSide);
    EXPECT_EQ(Inks(grass).count(200u | (24u << 8) | (32u << 16)), 0u);
}

TEST(PreviewLook, APartComesOutAsInTheWhole)
{
    std::vector<uint8_t> whole = Field(100, 100, 100);
    ApplyPreviewLook(Look::EinkMono, whole.data(), kSide, kSide, kSide);
    // The right half alone, at its place in the picture.
    std::vector<uint8_t> part = Field(100, 100, 100);
    ApplyPreviewLook(Look::EinkMono, part.data() + (kSide / 2) * 4, kSide / 2, kSide, kSide, kSide / 2, 0);
    for (int y = 0; y < kSide; ++y)
    {
        for (int x = kSide / 2; x < kSide; ++x)
        {
            const size_t i = (static_cast<size_t>(y) * kSide + x) * 4;
            ASSERT_EQ(part[i], whole[i]) << x << ", " << y;
        }
    }
}

}  // namespace
