// DeviceCodeProfile: a board's samples read, named and added up by function.

#include <deki-editor/DeviceCodeProfile.h>

#include <gtest/gtest.h>

using namespace DekiEditor;

TEST(DeviceCodeProfile, ReadsTheBoardsSamples)
{
    const std::string received = "boot noise\r\n"
                                 "\nDEKI:SAMPLES kept=7 total=30000 slowFrames=2 frames=600 periodUs=400\r\n"
                                 "DEKI:SAMPLE 4000a000 4000b000 4\r\n"
                                 "DEKI:SAMPLE 4000a010 4000b000 3\r\n"
                                 "DEKI:SAMPLES:END\r\n";
    DeviceCodeSamples samples;
    std::string error;
    ASSERT_TRUE(ParseDeviceCodeSamples(received, samples, error)) << error;
    EXPECT_EQ(samples.kept, 7);
    EXPECT_EQ(samples.total, 30000);
    EXPECT_EQ(samples.slowFrames, 2);
    EXPECT_EQ(samples.frames, 600);
    EXPECT_EQ(samples.periodUs, 400);
    ASSERT_EQ(samples.samples.size(), 2u);
    EXPECT_EQ(samples.samples[0].address, 0x4000a000u);
    EXPECT_EQ(samples.samples[0].returnsTo, 0x4000b000u);
    EXPECT_EQ(samples.samples[1].count, 3u);
}

TEST(DeviceCodeProfile, AnAnswerCutShortOrMissingIsAnError)
{
    DeviceCodeSamples samples;
    std::string error;
    EXPECT_FALSE(ParseDeviceCodeSamples("DEKI:STATS fps=50\n", samples, error));
    EXPECT_NE(error.find("older"), std::string::npos);
    EXPECT_FALSE(ParseDeviceCodeSamples("DEKI:SAMPLES kept=1 total=1 slowFrames=1 frames=1 periodUs=400\n"
                                        "DEKI:SAMPLE 1 2 1\n",
                                        samples, error));
    EXPECT_NE(error.find("cut short"), std::string::npos);
    EXPECT_FALSE(ParseDeviceCodeSamples("\nDEKI:SAMPLES:ERROR no memory\n", samples, error));
    EXPECT_NE(error.find("no memory"), std::string::npos);
}

TEST(DeviceCodeProfile, ReadsAddr2LinesNamesInlinedOnesFirst)
{
    const std::string output = "0x4000a000\n"
                               "TableBlend565\n"
                               "C:/deki/QuadBlit.cpp:1140\n"
                               "void QuadBlit::TintRows_RGB565<false, true, 2l>(QuadBlit::Source const&, long)\n"
                               "C:/deki/QuadBlit.cpp:1290\n"
                               "0x4000b000\n"
                               "memcpy\n"
                               "/builds/newlib/memcpy.c:89\n"
                               "0x4000c000\n"
                               "??\n"
                               "??:0\n";
    DeviceCodeNames names;
    ParseAddr2Line(output, names);
    ASSERT_EQ(names.size(), 3u);
    ASSERT_EQ(names[0x4000a000u].size(), 2u);
    EXPECT_EQ(names[0x4000a000u][0], "TableBlend565");
    EXPECT_EQ(names[0x4000b000u], std::vector<std::string>{ "memcpy" });
    EXPECT_EQ(names[0x4000c000u], std::vector<std::string>{ "??" });
}

TEST(DeviceCodeProfile, AddsUpByFunctionMostTimeFirst)
{
    DeviceCodeSamples samples;
    samples.slowFrames = 2;
    samples.periodUs = 400;
    samples.samples = {
                        // inlined into TintRows
                        { 0x100, 0x900, 10 },
                        // TintRows itself
                        { 0x104, 0x900, 5 },
                        // memcpy from PresentStrip
                        { 0x200, 0x300, 20 },
                        // memcpy from TintRows
                        { 0x200, 0x104, 5 },
                        // no name
                        { 0x400, 0x900, 10 } };
    DeviceCodeNames names;
    names[0x100] = { "TableBlend565", "void QuadBlit::TintRows_RGB565<false, true, 2l>(QuadBlit::Source const&)" };
    names[0x104] = { "void QuadBlit::TintRows_RGB565<false, true, 2l>(QuadBlit::Source const&)" };
    names[0x200] = { "memcpy" };
    names[0x300] = { "DekiDisplay::DsiDisplay::PresentStrip(DekiRendering::ScanStrip const&)" };
    names[0x400] = { "??" };
    names[0x900] = { "DekiEsp32::(anonymous namespace)::Draw(int)" };

    const std::vector<DeviceCodeRow> rows = SummariseDeviceCode(samples, names);
    ASSERT_EQ(rows.size(), 4u);
    // 20 samples of 400 us over 2 frames: 4 ms a frame.
    EXPECT_EQ(rows[0].function, "memcpy");
    EXPECT_EQ(rows[0].calledFrom, "DekiDisplay::DsiDisplay::PresentStrip");
    EXPECT_DOUBLE_EQ(rows[0].msPerFrame, 4.0);
    EXPECT_DOUBLE_EQ(rows[0].percent, 40.0);
    // The inlined blend counts for the function it is in; arguments are
    // left off, a template's kept.
    EXPECT_EQ(rows[1].function, "QuadBlit::TintRows_RGB565<false, true, 2l>");
    EXPECT_DOUBLE_EQ(rows[1].msPerFrame, 3.0);
    EXPECT_TRUE(rows[1].calledFrom.empty());
    EXPECT_DOUBLE_EQ(rows[2].msPerFrame, 2.0);
    EXPECT_NE(rows[2].function.find("without a name"), std::string::npos);
    EXPECT_EQ(rows[3].function, "memcpy");
    EXPECT_EQ(rows[3].calledFrom, "QuadBlit::TintRows_RGB565<false, true, 2l>");
}
