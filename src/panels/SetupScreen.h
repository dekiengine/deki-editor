#pragma once

#include "services/Prerequisites.h"

#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

namespace DekiEditor
{

/// What the hub shows until Deki is set up on this computer: the tools it
/// needs (services/Prerequisites.h), whether each is there, and for each
/// missing one, how to get it, with a button that starts its installer where
/// the system has one. Until every required tool is there, no project opens.
///
/// It checks again by itself every few seconds while something is missing,
/// so installing a tool is enough: there is nothing to press and no restart.
class SetupScreen
{
public:
    SetupScreen();

    /// Every required tool is there. False until the first check answers.
    bool IsComplete() const;

    /// Draws into the current window's content region, and starts a check
    /// when one is due.
    void Draw();

private:
    // A check runs on a thread: it starts programs to read their versions.
    struct Check
    {
        std::mutex mutex;
        std::vector<Prerequisite> results;
        bool done = false;
    };

    void StartCheck();
    void TakeFinishedCheck();
    void DrawItem(const Prerequisite& item, float width);

    std::shared_ptr<Check> m_Running;
    std::vector<Prerequisite> m_Results;
    bool m_HaveResults = false;
    std::chrono::steady_clock::time_point m_LastCheck;
    // The installer was started from here: the screen says to finish it.
    bool m_InstallStarted = false;
    // The running check was asked for with Check again.
    bool m_CheckAsked = false;
};

}  // namespace DekiEditor
