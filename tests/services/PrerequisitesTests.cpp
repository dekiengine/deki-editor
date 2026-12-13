#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

#include "services/PluginToolchain.h"
#include "services/Prerequisites.h"

using namespace DekiEditor;

// The editor built with GCC/Clang (Itanium ABI) builds packages with that same
// family; only an MSVC-ABI editor needs clang-cl. Asking for clang-cl on the
// supported MinGW setup would skip the first build and leave every component
// unresolved.
TEST(Prerequisites, HostAbiFollowsTheCompiler)
{
#if defined(_MSC_VER)
    EXPECT_EQ(PluginToolchain::HostAbi(), PluginAbi::Msvc);
#else
    EXPECT_EQ(PluginToolchain::HostAbi(), PluginAbi::Gnu);
#endif
}

TEST(Prerequisites, GnuAbiNeverAsksForClangCl)
{
    if (PluginToolchain::HostAbi() != PluginAbi::Gnu)
    {
        GTEST_SKIP() << "MSVC-ABI editor: clang-cl is a legitimate requirement";
    }

    const auto results = CheckPrerequisites();
    ASSERT_FALSE(results.empty());
    for (const auto& p : results)
    {
        EXPECT_NE(p.name, "clang-cl") << "clang-cl required under the GNU ABI";
    }
}

// When the toolchain resolves, the reflection-compiler entry is the one the
// build invokes, so a valid toolchain must not coexist with a failed probe.
TEST(Prerequisites, ValidToolchainMeansCompilerPrerequisiteHolds)
{
    const PluginToolchainInfo& tc = PluginToolchain::Get();
    if (!tc.valid)
    {
        GTEST_SKIP() << "no plugin toolchain on this machine: " << tc.error;
    }

    const auto results = CheckPrerequisites();
    const auto it = std::find_if(results.begin(), results.end(),
                                 [](const Prerequisite& p) { return p.name == "Deki's compiler (GCC 16)"; });
    ASSERT_NE(it, results.end());
    EXPECT_TRUE(it->ok) << it->install;
}

TEST(Prerequisites, SatisfiedIgnoresOptionalTools)
{
    std::vector<Prerequisite> v(2);
    v[0].name = "cmake";
    v[0].required = true;
    v[0].ok = true;
    v[1].name = "curl";
    v[1].required = false;
    v[1].ok = false;
    EXPECT_TRUE(PrerequisitesSatisfied(v));

    v[0].ok = false;
    EXPECT_FALSE(PrerequisitesSatisfied(v));

    const auto lines = DescribeMissing(v);
    EXPECT_EQ(lines.size(), 6u);  // three lines per missing tool, optional ones included
}

// Deki is not set up without git: the Setup screen stays and no project opens.
TEST(Prerequisites, GitIsRequired)
{
    const std::vector<Prerequisite> results = CheckPrerequisites();
    const auto it = std::find_if(results.begin(), results.end(), [](const Prerequisite& p)
                                 { return p.name == "Git" || p.name == "Apple's Command Line Tools"; });
    ASSERT_NE(it, results.end());
    EXPECT_TRUE(it->required);
    EXPECT_FALSE(it->install.empty());
    EXPECT_FALSE(it->page.empty());
}

// Git installed from the Setup screen lands in Windows' PATH, not in the
// running editor's: the folders it gained are added, nothing is repeated.
TEST(Prerequisites, NewFoldersOfTheSystemPathAreAdded)
{
    EXPECT_EQ(MergeSearchPath("/usr/bin:/bin", "/bin:/opt/git/bin", ':'), "/usr/bin:/bin:/opt/git/bin");
    EXPECT_EQ(MergeSearchPath("", "/a:/b", ':'), "/a:/b");
    EXPECT_EQ(MergeSearchPath("/a", "", ':'), "/a");
    EXPECT_EQ(MergeSearchPath("/a:", "/b", ':'), "/a:/b");
#ifdef _WIN32
    EXPECT_EQ(MergeSearchPath(R"(C:\Windows;C:\Tools\)", R"(c:\windows;C:\tools;C:\Program Files\Git\cmd)", ';'),
              R"(C:\Windows;C:\Tools\;C:\Program Files\Git\cmd)");
#endif
}

// DEKI_PRETEND_MISSING shows the Setup screen on a computer that has the tools.
TEST(Prerequisites, PretendMissingReportsATool)
{
#ifdef _WIN32
    _putenv_s("DEKI_PRETEND_MISSING", "GIT");
#else
    setenv("DEKI_PRETEND_MISSING", "GIT", 1);
#endif
    const std::vector<Prerequisite> results = CheckPrerequisites();
#ifdef _WIN32
    _putenv_s("DEKI_PRETEND_MISSING", "");
#else
    unsetenv("DEKI_PRETEND_MISSING");
#endif
    const auto it = std::find_if(results.begin(), results.end(), [](const Prerequisite& p) { return p.name == "Git"; });
    if (it != results.end())
    {
        EXPECT_FALSE(it->ok);
        EXPECT_FALSE(PrerequisitesSatisfied(results));
    }
}
