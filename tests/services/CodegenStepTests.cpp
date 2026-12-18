// The reflection codegen's build step (deki-engine/cmake/
// DekiReflectionCodegenStep.cmake) does nothing when the configure has just
// made its output, and must run in every other case: skipping once too often
// leaves reflection tables of an older header in the build.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

namespace
{

class CodegenStepTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // A space in the path, as a user's folder may have.
        m_Dir = fs::temp_directory_path() /
                ("deki codegen step " + std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
        fs::remove_all(m_Dir);
        fs::create_directories(m_Dir);
        Write("unit.h", "a");
        Write("base.h", "b");
        Age("unit.h", 60);
        Age("base.h", 60);
        WriteStep("first");
        Write("out.stamp", "made by the configure");
        Write("read.d", "out.stamp: \\\n " + Escaped("unit.h") + " \\\n " + Escaped("base.h") + "\n");
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_Dir, ec);
    }

    void Write(const std::string& name, const std::string& text)
    {
        std::ofstream(m_Dir / name, std::ios::binary) << text;
    }

    std::string Read(const std::string& name) const
    {
        std::ifstream f(m_Dir / name, std::ios::binary);
        std::ostringstream s;
        s << f.rdbuf();
        return s.str();
    }

    void Age(const std::string& name, int seconds)
    {
        fs::last_write_time(m_Dir / name, fs::file_time_type::clock::now() - std::chrono::seconds(seconds));
    }

    std::string Path(const std::string& name) const { return (m_Dir / name).generic_string(); }

    // As the compiler writes a path in its list of headers.
    std::string Escaped(const std::string& name) const
    {
        std::string out;
        for (const char c : Path(name))
        {
            out += c == ' ' ? std::string("\\ ") : std::string(1, c);
        }
        return out;
    }

    // The step "generates" by writing `flags` into its output.
    void WriteStep(const std::string& flags, const std::string& result = "0")
    {
        Write("unit.step.cmake", "set(DEKI_STEP_NAME [==[unit]==])\n"
                                 "set(DEKI_STEP_OUTPUT [==[" +
                                     Path("out.stamp") +
                                     "]==])\n"
                                     "set(DEKI_STEP_READ [==[" +
                                     Path("read.d") +
                                     "]==])\n"
                                     "set(DEKI_STEP_DEPFILE [==[" +
                                     Path("build.d") +
                                     "]==])\n"
                                     "set(DEKI_STEP_INPUTS [==[" +
                                     Path("unit.h") +
                                     "]==])\n"
                                     "function(deki_step_run out)\n"
                                     "  file(WRITE [==[" +
                                     Path("out.stamp") + "]==] \"" + flags +
                                     "\")\n"
                                     "  set(${out} " +
                                     result +
                                     " PARENT_SCOPE)\n"
                                     "endfunction()\n");
    }

    // What the configure leaves after making the output itself.
    void MarkDone()
    {
        Write("mark.cmake", "file(MD5 [==[" + Path("unit.step.cmake") +
                                "]==] h)\n"
                                "file(WRITE [==[" +
                                Path("unit.step.cmake.done") + "]==] \"${h}\")\n");
        ASSERT_EQ(Cmake("-P \"" + Path("mark.cmake") + "\""), 0);
    }

    int RunStep()
    {
        return Cmake("\"-DSTEP=" + Path("unit.step.cmake") + "\" \"-DDONE=" + Path("unit.step.cmake.done") +
                     "\" -P \"" DEKI_CODEGEN_STEP_SCRIPT "\"");
    }

    bool Ran() const { return Read("out.stamp") != "made by the configure"; }

private:
    static int Cmake(const std::string& args)
    {
        const std::string command = "\"" DEKI_TEST_CMAKE "\" " + args;
#ifdef _WIN32
        // cmd takes the outermost quotes away.
        return std::system(("\"" + command + "\"").c_str());
#else
        return std::system(command.c_str());
#endif
    }

protected:
    fs::path m_Dir;
};

}  // namespace

TEST_F(CodegenStepTest, WhatTheConfigureJustMadeIsNotMadeAgain)
{
    MarkDone();
    EXPECT_EQ(RunStep(), 0);
    EXPECT_FALSE(Ran());
    // The build tool still gets the list of headers.
    EXPECT_EQ(Read("build.d"), Read("read.d"));
}

TEST_F(CodegenStepTest, TheMarkerCountsOnce)
{
    // A build asks for the step again only when it has a reason to.
    MarkDone();
    EXPECT_EQ(RunStep(), 0);
    EXPECT_FALSE(Ran());
    EXPECT_EQ(RunStep(), 0);
    EXPECT_TRUE(Ran());
}

TEST_F(CodegenStepTest, WithoutAMarkerItRuns)
{
    EXPECT_EQ(RunStep(), 0);
    EXPECT_TRUE(Ran());
}

TEST_F(CodegenStepTest, AHeaderEditedSinceTheConfigureRunsIt)
{
    MarkDone();
    Age("unit.h", -60);
    EXPECT_EQ(RunStep(), 0);
    EXPECT_TRUE(Ran());
}

TEST_F(CodegenStepTest, AHeaderOnlyTheCompilerListsCountsToo)
{
    MarkDone();
    Age("base.h", -60);
    EXPECT_EQ(RunStep(), 0);
    EXPECT_TRUE(Ran());
}

TEST_F(CodegenStepTest, AHeaderThatIsGoneRunsIt)
{
    MarkDone();
    fs::remove(m_Dir / "base.h");
    EXPECT_EQ(RunStep(), 0);
    EXPECT_TRUE(Ran());
}

TEST_F(CodegenStepTest, OtherFlagsRunIt)
{
    // Two configures before the first build, the second with another define.
    MarkDone();
    WriteStep("second");
    Age("unit.step.cmake", 30);
    EXPECT_EQ(RunStep(), 0);
    EXPECT_EQ(Read("out.stamp"), "second");
}

TEST_F(CodegenStepTest, AFailedCommandFailsTheBuild)
{
    WriteStep("half", "1");
    EXPECT_NE(RunStep(), 0);
}
