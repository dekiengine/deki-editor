#pragma once

#include <functional>

#include <deki-editor/EditorExport.h>

#include <string>
#include <vector>

namespace DekiEditor
{

/// Serial ports on the machine, sorted (COM1 before COM10 on Windows). In the
/// SDK because a build backend whose devices sit on a serial port offers them
/// as deploy targets (ITargetBuilder::EnumerateDeployTargets); the Serial
/// Monitor panel uses the same list.
DEKI_EDITOR_API std::vector<std::string> EnumerateSerialPorts();

/// Opens `port`, sends `request` and collects what comes back until
/// `isDone(received)` or `timeoutMs` passes. The port is opened without
/// raising DTR or RTS, which would reset an ESP32. False only when the port
/// could not be opened or written; what arrived is in `received` either way.
/// Blocks: call it off the main thread.
DEKI_EDITOR_API bool SerialExchange(const std::string& port, const std::string& request,
                                    const std::function<bool(const std::string&)>& isDone, int timeoutMs,
                                    std::string& received, std::string& error);

/// SerialExchange for an answer that changes the port's speed partway, as a
/// board does to send megabytes over a UART: after each read `rateFor` is
/// given what came so far, and a rate above 0 moves this end to it there and
/// then, with nothing read lost. 0 leaves it. The port starts at 115200.
DEKI_EDITOR_API bool SerialExchange(const std::string& port, const std::string& request,
                                    const std::function<bool(const std::string&)>& isDone, int timeoutMs,
                                    std::string& received, std::string& error,
                                    const std::function<unsigned(const std::string&)>& rateFor);

/// SerialExchange for a conversation: after each read, even one that brought
/// nothing, `replyFor` is given what came so far, and what it returns, if
/// anything, is sent there and then, at the rate the port has then. A board
/// is asked again this way for the lines of a frame that came damaged.
DEKI_EDITOR_API bool SerialExchange(const std::string& port, const std::string& request,
                                    const std::function<bool(const std::string&)>& isDone, int timeoutMs,
                                    std::string& received, std::string& error,
                                    const std::function<unsigned(const std::string&)>& rateFor,
                                    const std::function<std::string(const std::string&)>& replyFor);

}  // namespace DekiEditor
