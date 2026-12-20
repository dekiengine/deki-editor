// The CMake that compiles the standard library headers once per target, and
// the check that keeps it away from compilers that fail with it at random
// (deki-engine/cmake/DekiPrecompiledHeader.cmake).

#include <gtest/gtest.h>

#include <deki-editor/build/CMakeGenUtils.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace DekiEditor;
namespace fs = std::filesystem;

namespace
{

// Asks the check about a program file with the given header fields.
std::string LoadsAtFixedAddress(unsigned char characteristics, unsigned char dllCharacteristics, bool isProgram = true)
{
    const fs::path dir = fs::temp_directory_path() / "deki pch check";
    fs::create_directories(dir);
    std::string image(0x200, '\0');
    // Where the PE header starts, beyond one byte as in real files.
    image[60] = '\x10';
    image[61] = '\x01';
    image.replace(0x110, 4, isProgram ? std::string("PE\0\0", 4) : std::string("none"));
    image[0x110 + 22] = static_cast<char>(characteristics);
    image[0x110 + 24 + 70] = static_cast<char>(dllCharacteristics);
    std::ofstream(dir / "cc1plus.exe", std::ios::binary) << image;
    const std::string at = dir.generic_string();
    std::ofstream(dir / "ask.cmake") << "include(\"" DEKI_PCH_CHECK_SCRIPT "\")\n"
                                     << "deki_loads_at_fixed_address(answer \"" << at << "/cc1plus.exe\")\n"
                                     << "file(WRITE \"" << at << "/answer.txt\" \"${answer}\")\n";
    std::string command = "\"" DEKI_TEST_CMAKE "\" -P \"" + at + "/ask.cmake\"";
#ifdef _WIN32
    // cmd takes the outermost quotes away.
    command = "\"" + command + "\"";
#endif
    std::string answer = "failed";
    if (std::system(command.c_str()) == 0)
    {
        std::ifstream(dir / "answer.txt") >> answer;
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    return answer;
}

}  // namespace

TEST(StandardLibraryPch, ACompilerWindowsMayMoveIsNotTrusted)
{
    // The compilers on a development machine: ESP32-S3 (may be moved) ...
    EXPECT_EQ(LoadsAtFixedAddress(0x26, 0x60), "FALSE");
    // ... ESP32-P4 and C6 (says so, but without the table to do it) ...
    EXPECT_EQ(LoadsAtFixedAddress(0x27, 0x60), "TRUE");
    // ... and Arm's and the editor's own.
    EXPECT_EQ(LoadsAtFixedAddress(0x26, 0x00), "TRUE");
    // Not a program, so nothing is known.
    EXPECT_EQ(LoadsAtFixedAddress(0x27, 0x00, false), "FALSE");
}

TEST(StandardLibraryPch, TheCompilerIsAskedFirst)
{
    std::ostringstream out;
    CMakeGen::EmitStandardLibraryPch(out, { "DekiGame" });
    const std::string s = out.str();
    const size_t asked = s.find("deki_precompiled_header_works(_DEKI_PCH_WORKS)");
    const size_t condition = s.find("if(_DEKI_PCH_WORKS)");
    ASSERT_NE(asked, std::string::npos) << s;
    EXPECT_LT(asked, condition);
    EXPECT_LT(condition, s.find("target_precompile_headers("));
}

TEST(StandardLibraryPch, EveryTargetGetsOneForItsCxxSourcesOnly)
{
    std::ostringstream out;
    CMakeGen::EmitStandardLibraryPch(out, { "deki-engine-core", "DekiGame" });
    const std::string s = out.str();
    EXPECT_NE(s.find("target_precompile_headers(deki-engine-core PRIVATE"), std::string::npos) << s;
    EXPECT_NE(s.find("target_precompile_headers(DekiGame PRIVATE"), std::string::npos);
    // A package's vendored .c file cannot read C++ headers.
    EXPECT_NE(s.find("$<COMPILE_LANGUAGE:CXX>"), std::string::npos);
}

TEST(StandardLibraryPch, HoldsNoHeaderThatAnEditCouldChange)
{
    // Every source is compiled again when a header in it changes, so nothing
    // of the engine, the packages or the project belongs in it.
    std::ostringstream out;
    CMakeGen::EmitStandardLibraryPch(out, { "DekiGame" });
    const std::string s = out.str();
    const size_t start = s.find("set(_DEKI_STD_HEADERS");
    ASSERT_NE(start, std::string::npos);
    const std::string headers = s.substr(start, s.find(")", start) - start);
    EXPECT_EQ(headers.find('/'), std::string::npos) << headers;
    EXPECT_EQ(headers.find(".h"), std::string::npos) << headers;
}
