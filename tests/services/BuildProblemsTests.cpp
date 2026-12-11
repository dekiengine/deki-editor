// The lines of a build's output that say why it failed (BuildProblems.h).

#include <gtest/gtest.h>

#include "services/BuildProblems.h"

using namespace DekiEditor;

TEST(BuildProblems, CompilerAndLinkerErrorsAreProblems)
{
    EXPECT_TRUE(IsBuildProblem("C:/game/src/Hero.cpp:12:5: error: 'x' was not declared in this scope"));
    EXPECT_TRUE(IsBuildProblem("src/Hero.cpp:3:10: fatal error: Missing.h: No such file or directory"));
    EXPECT_TRUE(IsBuildProblem("Hero.cpp(12,5): error C2065: 'x': undeclared identifier"));
    EXPECT_TRUE(IsBuildProblem("Hero.obj : error LNK2019: unresolved external symbol Jump"));
    EXPECT_TRUE(IsBuildProblem("ld: Hero.cpp.obj: undefined reference to `Jump()'"));
    EXPECT_TRUE(IsBuildProblem("ld: Hero.cpp.obj: multiple definition of `Jump()'"));
}

TEST(BuildProblems, WarningsNotesAndProgressAreNot)
{
    EXPECT_FALSE(IsBuildProblem("src/Hero.cpp:12:5: warning: unused variable 'x' [-Wunused-variable]"));
    EXPECT_FALSE(IsBuildProblem("src/Hero.cpp:12:5: note: declared here"));
    EXPECT_FALSE(IsBuildProblem("cc1plus.exe: all warnings being treated as errors"));
    EXPECT_FALSE(IsBuildProblem("[7/13] Building CXX object main/Hero.cpp.obj"));
    EXPECT_FALSE(IsBuildProblem("Build failed with exit code 2"));
}

TEST(BuildProblems, AProblemInShortIsTheFileItsLineAndWhatIsWrong)
{
    EXPECT_EQ(ShortBuildProblem("C:/game/src/Hero.cpp:12:5: error: 'x' was not declared in this scope"),
              "Hero.cpp:12: 'x' was not declared in this scope");
    EXPECT_EQ(ShortBuildProblem("C:\\game\\src\\Hero.cpp:3:10: fatal error: Missing.h: No such file or directory"),
              "Hero.cpp:3: Missing.h: No such file or directory");
    EXPECT_EQ(ShortBuildProblem("Hero.cpp:7: error: expected ';'"), "Hero.cpp:7: expected ';'");
    // A linker's has no place to shorten.
    EXPECT_EQ(ShortBuildProblem("  ld: Hero.cpp.obj: undefined reference to `Jump()'\r"),
              "ld: Hero.cpp.obj: undefined reference to `Jump()'");
}
