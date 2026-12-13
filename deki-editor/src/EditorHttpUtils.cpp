#include <deki-editor/EditorHttpUtils.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <array>
#include <vector>
#include <string>
#include <system_error>
#include <filesystem>

#ifdef _WIN32
// The helpers below call MultiByteToWideChar, so windows.h is needed here as
// well as at the WinHTTP block further down (the include is guarded).
#include <windows.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#endif

namespace
{

// ---------------------------------------------------------------------------
// SHA-256 (FIPS 180-4).
//
// Written out here because the editor has no crypto dependency, and OpenSSL
// (or BCrypt plus CommonCrypto) is a lot to add for one function. Used only
// to compare a download against a pinned digest, never for secrets.
// ---------------------------------------------------------------------------
class Sha256
{
public:
    void Update(const uint8_t* data, size_t len)
    {
        m_BitLen += static_cast<uint64_t>(len) * 8;
        while (len > 0)
        {
            const size_t take = std::min(len, size_t{ 64 } - m_BufferLen);
            std::memcpy(m_Buffer + m_BufferLen, data, take);
            m_BufferLen += take;
            data += take;
            len -= take;

            if (m_BufferLen == 64)
            {
                Transform(m_Buffer);
                m_BufferLen = 0;
            }
        }
    }

    std::string HexDigest()
    {
        // Pad: 0x80, zeros, then the message length as a big-endian uint64.
        uint8_t pad[72] = { 0x80 };
        const size_t padLen = (m_BufferLen < 56) ? (56 - m_BufferLen) : (120 - m_BufferLen);
        const uint64_t bitLen = m_BitLen;

        uint8_t lenBytes[8];
        for (int i = 0; i < 8; ++i)
        {
            lenBytes[i] = static_cast<uint8_t>(bitLen >> (56 - i * 8));
        }

        Update2(pad, padLen);
        Update2(lenBytes, 8);

        std::ostringstream out;
        out << std::hex << std::setfill('0');
        for (uint32_t h : m_State)
        {
            out << std::setw(8) << h;
        }
        return out.str();
    }

private:
    // Update without touching m_BitLen. Used by the padding step, whose bytes
    // must not count toward the message length.
    void Update2(const uint8_t* data, size_t len)
    {
        while (len > 0)
        {
            const size_t take = std::min(len, size_t{ 64 } - m_BufferLen);
            std::memcpy(m_Buffer + m_BufferLen, data, take);
            m_BufferLen += take;
            data += take;
            len -= take;
            if (m_BufferLen == 64)
            {
                Transform(m_Buffer);
                m_BufferLen = 0;
            }
        }
    }

    static uint32_t Rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

    void Transform(const uint8_t block[64])
    {
        static const uint32_t kRoundConstants[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
        };

        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
        {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) | (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) | (static_cast<uint32_t>(block[i * 4 + 3]));
        }
        for (int i = 16; i < 64; ++i)
        {
            const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        uint32_t a = m_State[0], b = m_State[1], c = m_State[2], d = m_State[3];
        uint32_t e = m_State[4], f = m_State[5], g = m_State[6], h = m_State[7];

        for (int i = 0; i < 64; ++i)
        {
            const uint32_t s1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
            const uint32_t ch = (e & f) ^ (~e & g);
            const uint32_t t1 = h + s1 + ch + kRoundConstants[i] + w[i];
            const uint32_t s0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = s0 + maj;

            h = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }

        m_State[0] += a;
        m_State[1] += b;
        m_State[2] += c;
        m_State[3] += d;
        m_State[4] += e;
        m_State[5] += f;
        m_State[6] += g;
        m_State[7] += h;
    }

    uint32_t m_State[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                            0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    uint8_t m_Buffer[64] = {};
    size_t m_BufferLen = 0;
    uint64_t m_BitLen = 0;
};

std::string ToLowerAscii(std::string s)
{
    for (char& c : s)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

#ifdef _WIN32
/// Escapes a value for a PowerShell single-quoted string, where the only
/// special character is the apostrophe, escaped by doubling it.
std::string PowerShellSingleQuote(const std::string& value)
{
    std::string out;
    out.reserve(value.size());
    for (char c : value)
    {
        out.push_back(c);
        if (c == '\'')
        {
            out.push_back('\'');
        }
    }
    return out;
}

/// Encodes a script for `powershell -EncodedCommand`: UTF-16LE, then base64.
/// The result uses only the base64 alphabet, so it carries no metacharacter
/// on the process command line.
std::string EncodeCommandUtf16Base64(const std::string& utf8Script)
{
    // UTF-8 -> UTF-16LE
    const int wideLen =
        MultiByteToWideChar(CP_UTF8, 0, utf8Script.c_str(), static_cast<int>(utf8Script.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(wideLen), L'\0');
    if (wideLen > 0)
    {
        MultiByteToWideChar(CP_UTF8, 0, utf8Script.c_str(), static_cast<int>(utf8Script.size()), wide.data(), wideLen);
    }

    const auto* bytes = reinterpret_cast<const uint8_t*>(wide.data());
    const size_t byteLen = wide.size() * sizeof(wchar_t);

    static const char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    std::string out;
    out.reserve(((byteLen + 2) / 3) * 4);
    for (size_t i = 0; i < byteLen; i += 3)
    {
        const uint32_t b0 = bytes[i];
        const uint32_t b1 = (i + 1 < byteLen) ? bytes[i + 1] : 0;
        const uint32_t b2 = (i + 2 < byteLen) ? bytes[i + 2] : 0;
        const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;

        out.push_back(kTable[(triple >> 18) & 0x3F]);
        out.push_back(kTable[(triple >> 12) & 0x3F]);
        out.push_back((i + 1 < byteLen) ? kTable[(triple >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < byteLen) ? kTable[triple & 0x3F] : '=');
    }
    return out;
}
#endif

#ifndef _WIN32
// Spawns a process from an argument vector. Nothing goes through /bin/sh, so
// a quote or semicolon in a path is just a character in a filename.
int RunProcess(const std::vector<std::string>& args)
{
    if (args.empty())
    {
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0)
    {
        return -1;
    }

    if (pid == 0)
    {
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args)
        {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    int st = 0;
    if (waitpid(pid, &st, 0) < 0)
    {
        return -1;
    }
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

// Same, capturing the child's stdout. Used for `curl` fetches and `unzip -Z1`
// listings.
int RunProcessCapture(const std::vector<std::string>& args, std::string& out)
{
    out.clear();
    if (args.empty())
    {
        return -1;
    }

    int fds[2];
    if (pipe(fds) != 0)
    {
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0)
    {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }

    if (pid == 0)
    {
        close(fds[0]);
        dup2(fds[1], STDOUT_FILENO);
        close(fds[1]);
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args)
        {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(fds[1]);
    char buffer[4096];
    for (;;)
    {
        const ssize_t n = read(fds[0], buffer, sizeof(buffer));
        if (n <= 0)
        {
            break;
        }
        out.append(buffer, static_cast<size_t>(n));
    }
    close(fds[0]);

    int st = 0;
    if (waitpid(pid, &st, 0) < 0)
    {
        return -1;
    }
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
#endif

#ifdef _WIN32
// Quote one argument the way CommandLineToArgvW un-quotes it, so a path with a
// space or a quote stays one argument.
std::string QuoteWindowsArgument(const std::string& arg)
{
    if (!arg.empty() && arg.find_first_of(" \t\"") == std::string::npos)
    {
        return arg;
    }
    std::string out = "\"";
    size_t backslashes = 0;
    for (char c : arg)
    {
        if (c == '\\')
        {
            ++backslashes;
            continue;
        }
        if (c == '"')
        {
            out.append(backslashes * 2 + 1, '\\');
            out.push_back('"');
            backslashes = 0;
            continue;
        }
        out.append(backslashes, '\\');
        backslashes = 0;
        out.push_back(c);
    }
    out.append(backslashes * 2, '\\');
    out.push_back('"');
    return out;
}

// UTF-8 to the wide text Windows takes.
std::wstring WideOf(const std::string& utf8)
{
    if (utf8.empty())
    {
        return {};
    }
    const int size = static_cast<int>(utf8.size());
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0);
    std::wstring wide(static_cast<size_t>(length > 0 ? length : 0), L'\0');
    if (length > 0)
    {
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, wide.data(), length);
    }
    return wide;
}

// Runs an argument vector without a window, captures stdout, and kills it
// after `timeoutMs`. Returns the exit code, or -1 when it could not start or
// timed out. No shell is involved: the command line is built with
// QuoteWindowsArgument and parsed back by the child's C runtime. The child
// starts in `workingDir` when that is given.
int RunProcessCaptureWindows(const std::vector<std::string>& args, std::string& out, DWORD timeoutMs,
                             const std::string& workingDir = {})
{
    out.clear();
    if (args.empty())
    {
        return -1;
    }

    std::string command;
    for (const auto& a : args)
    {
        if (!command.empty())
        {
            command += ' ';
        }
        command += QuoteWindowsArgument(a);
    }

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;
    // A large pipe. The default holds about 4 KB, and the loop below sleeps
    // 50 ms whenever it finds the pipe empty, so a child printing a lot (tar
    // listing ESP-IDF's 40 000 entries) spent most of its time blocked on a
    // full pipe: some 80 KB/s, over two minutes for a listing tar writes in
    // under a second.
    constexpr DWORD kPipeBytes = 1u << 20;
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, kPipeBytes))
    {
        return -1;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.hStdInput = nullptr;

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    // The wide call: the command and the folder are UTF-8 here, and a path
    // in any language has to reach the child whole.
    std::wstring cmdBuf = WideOf(command);
    const std::wstring startIn = WideOf(workingDir);
    const BOOL started = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                        startIn.empty() ? nullptr : startIn.c_str(), &si, &pi);
    CloseHandle(writePipe);
    if (!started)
    {
        CloseHandle(readPipe);
        return -1;
    }

    // Drain the pipe while waiting, or a child that prints a lot blocks on a
    // full pipe.
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    bool timedOut = false;
    char buffer[4096];
    for (;;)
    {
        DWORD avail = 0;
        if (PeekNamedPipe(readPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0)
        {
            DWORD n = 0;
            if (ReadFile(readPipe, buffer, sizeof(buffer), &n, nullptr) && n > 0)
            {
                out.append(buffer, n);
            }
            continue;
        }
        if (WaitForSingleObject(pi.hProcess, 50) != WAIT_TIMEOUT)
        {
            // Child exited: take whatever is left.
            DWORD n = 0;
            while (PeekNamedPipe(readPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0 &&
                   ReadFile(readPipe, buffer, sizeof(buffer), &n, nullptr) && n > 0)
            {
                out.append(buffer, n);
            }
            break;
        }
        if (GetTickCount64() >= deadline)
        {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
            timedOut = true;
            break;
        }
    }

    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(readPipe);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return timedOut ? -1 : static_cast<int>(exitCode);
}

std::string WindowsSystemTool(const char* exe)
{
    char sysDir[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryA(sysDir, MAX_PATH);
    std::string dir = (n > 0 && n < MAX_PATH) ? std::string(sysDir) : std::string("C:\\Windows\\System32");
    return dir + "\\" + exe;
}
#endif

}  // namespace

#ifdef _WIN32
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

// Wide string to UTF-8.
static std::string WideToNarrow(const std::wstring& wide)
{
    if (wide.empty())
    {
        return "";
    }
    int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(size - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, &result[0], size, nullptr, nullptr);
    return result;
}

static std::string FormatBytes(DWORD bytes)
{
    if (bytes >= 1024 * 1024)
    {
        char buf[64];
        snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
        return buf;
    }
    else if (bytes >= 1024)
    {
        char buf[64];
        snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
        return buf;
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "%u bytes", bytes);
    return buf;
}
#endif

namespace DekiEditor
{

bool EditorHttpUtils::IsAllowedUrl(const std::string& url, std::string& reason)
{
    if (url.empty())
    {
        reason = "empty URL";
        return false;
    }
    if (url.size() > 2048)
    {
        reason = "URL is longer than 2048 characters";
        return false;
    }
    // https only, on the first request as well as on redirects: everything
    // fetched here is either an index of what to install next or a toolchain
    // that gets executed, so plain http would let anyone on the path replace it.
    if (url.rfind("https://", 0) != 0)
    {
        reason = "URL must start with https://";
        return false;
    }
    for (unsigned char c : url)
    {
        // Nothing here reaches a shell, but shell metacharacters are refused
        // anyway, so a future caller that uses one stays safe.
        if (c < 0x21 || c > 0x7e || c == '"' || c == '\'' || c == '`' || c == '\\' || c == '|' || c == '<' ||
            c == '>' || c == '^' || c == '$' || c == '(' || c == ')' || c == '{' || c == '}' || c == ';')
        {
            reason = "URL contains an invalid character";
            return false;
        }
    }
    return true;
}

std::string EditorHttpUtils::FetchUrl(const std::string& url)
{
    {
        std::string reason;
        if (!IsAllowedUrl(url, reason))
        {
            return "";
        }
    }

#ifdef _WIN32
    std::string result;

    std::wstring wUrl(url.begin(), url.end());

    URL_COMPONENTS urlComp;
    ZeroMemory(&urlComp, sizeof(urlComp));
    urlComp.dwStructSize = sizeof(urlComp);

    wchar_t hostName[256] = { 0 };
    wchar_t urlPath[2048] = { 0 };

    urlComp.lpszHostName = hostName;
    urlComp.dwHostNameLength = sizeof(hostName) / sizeof(wchar_t);
    urlComp.lpszUrlPath = urlPath;
    urlComp.dwUrlPathLength = sizeof(urlPath) / sizeof(wchar_t);

    if (!WinHttpCrackUrl(wUrl.c_str(), 0, 0, &urlComp))
    {
        return "";
    }

    HINTERNET hSession = WinHttpOpen(L"DekiEditor/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);

    if (!hSession)
    {
        return "";
    }
    // The same limits curl gets below: 5 s to connect, 30 s per send and
    // receive. With WinHttp's defaults a null-routed host hangs a fetch thread
    // well past the 30 s every caller waits.
    WinHttpSetTimeouts(hSession, 5000, 5000, 30000, 30000);

    HINTERNET hConnect = WinHttpConnect(hSession, hostName, urlComp.nPort, 0);
    if (!hConnect)
    {
        WinHttpCloseHandle(hSession);
        return "";
    }

    DWORD flags = (urlComp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest =
        WinHttpOpenRequest(hConnect, L"GET", urlPath, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);

    if (!hRequest)
    {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return "";
    }

    // The GitHub API requires a User-Agent header.
    WinHttpAddRequestHeaders(hRequest, L"User-Agent: DekiEditor/1.0", -1, WINHTTP_ADDREQ_FLAG_ADD);

    if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
    {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return "";
    }

    if (!WinHttpReceiveResponse(hRequest, nullptr))
    {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return "";
    }

    // A non-2xx status returns "", not the error body: callers fall back to a
    // mirror when the result is empty, and a 404 page is not.
    {
        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX) &&
            (statusCode < 200 || statusCode >= 300))
        {
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return "";
        }
    }

    // Appended by length, not as a C string: binary downloads (a board pack's
    // zip) contain zero bytes.
    char buffer[4096];
    DWORD bytesRead = 0;
    while (WinHttpReadData(hRequest, buffer, sizeof(buffer), &bytesRead) && bytesRead > 0)
    {
        result.append(buffer, bytesRead);
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    return result;
#else
    // Linux/macOS: use curl.
    //
    // -f so HTTP errors return no body, as on Windows above: callers see ""
    // and fall back to a mirror.
    //
    // -L because the registry's addresses redirect to each other (with a
    // Pages custom domain, the github.io URL redirects to it).
    //
    // Time limits, because a null-routed host (e.g. Cloudflare ranges during
    // ISP-level blocks) does not refuse, it hangs. curl's ~2 minute default
    // would outlast the registry fallback and look like a frozen editor.
    //
    // An argument vector, not a shell string, so nothing in the URL can run.
    // --proto '=https' --proto-redir '=https' keep every hop on TLS.
    std::string result;
    const int rc = RunProcessCapture({ "curl", "-sfL", "--connect-timeout", "5", "--max-time", "30", "--proto",
                                       "=https", "--proto-redir", "=https", "-H", "User-Agent: DekiEditor", "--", url },
                                     result);
    if (rc != 0)
    {
        return "";
    }
    return result;
#endif
}

std::string EditorHttpUtils::Sha256File(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
    {
        return "";
    }

    Sha256 hash;
    std::vector<char> buffer(64 * 1024);
    while (file)
    {
        file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize got = file.gcount();
        if (got > 0)
        {
            hash.Update(reinterpret_cast<const uint8_t*>(buffer.data()), static_cast<size_t>(got));
        }
    }
    if (file.bad())
    {
        return "";
    }

    return hash.HexDigest();
}

bool EditorHttpUtils::DownloadFileVerified(const std::string& url, const std::string& localPath,
                                           const std::string& expectedSha256, std::atomic<bool>* cancelFlag,
                                           HttpStatusCallback status, bool allowUnpinned)
{
    if (expectedSha256.empty() && !allowUnpinned)
    {
        // One unpinned component makes every other pin worthless. The built-in
        // toolchain definitions have a hash for every archive; only a source
        // the user added may go without, with a warning.
        if (status)
        {
            status("Refusing to download " + url + ": no SHA-256 is pinned for it");
        }
        return false;
    }

    if (!DownloadFile(url, localPath, cancelFlag, status))
    {
        return false;
    }

    if (expectedSha256.empty())
    {
        if (status)
        {
            status("WARNING: no SHA-256 pinned for " + url + " - contents not verified");
        }
        return true;
    }

    if (status)
    {
        status("Verifying SHA-256...");
    }

    const std::string actual = Sha256File(localPath);
    if (actual.empty())
    {
        if (status)
        {
            status("Could not hash downloaded file: " + localPath);
        }
        std::error_code ec;
        std::filesystem::remove(localPath, ec);
        return false;
    }

    if (actual != ToLowerAscii(expectedSha256))
    {
        // The file is about to be extracted and executed as a build toolchain,
        // so a mismatch is an error, not a warning.
        if (status)
        {
            status("SHA-256 mismatch for " + url + "\n  expected " + ToLowerAscii(expectedSha256) + "\n  actual   " +
                   actual + "\nDiscarding the download.");
        }
        std::error_code ec;
        std::filesystem::remove(localPath, ec);
        return false;
    }

    if (status)
    {
        status("SHA-256 verified");
    }
    return true;
}

bool EditorHttpUtils::ParseGitHubRelease(const std::string& json, const std::string& assetPattern,
                                         const std::string& repo, std::string& outVersion, std::string& outDownloadUrl)
{
    // A real JSON parse, and the asset must live under the repository that
    // was asked about: a release body can name any URL, and what it names
    // gets executed as a toolchain.
    const nlohmann::json j = nlohmann::json::parse(json, nullptr, false);
    if (!j.is_object())
    {
        return false;
    }

    const std::string tag = j.value("tag_name", "");
    if (tag.empty())
    {
        return false;
    }

    const std::string prefix = repo.empty() ? std::string() : "https://github.com/" + repo + "/releases/download/";

    const auto assets = j.find("assets");
    if (assets == j.end() || !assets->is_array())
    {
        return false;
    }

    for (const auto& asset : *assets)
    {
        if (!asset.is_object())
        {
            continue;
        }
        const std::string downloadUrl = asset.value("browser_download_url", "");
        if (downloadUrl.empty() || downloadUrl.find(assetPattern) == std::string::npos)
        {
            continue;
        }

        if (!prefix.empty() && downloadUrl.rfind(prefix, 0) != 0)
        {
            return false;
        }

        std::string reason;
        if (!IsAllowedUrl(downloadUrl, reason))
        {
            return false;
        }

        outVersion = tag;
        outDownloadUrl = downloadUrl;
        return true;
    }

    return false;
}

// Archive checks: shared by both platforms below.
bool EditorHttpUtils::IsSafeArchiveEntry(const std::string& entry)
{
    if (entry.empty())
    {
        return false;
    }
    std::string e = entry;
    for (char& c : e)
    {
        if (c == '\\')
        {
            c = '/';
        }
    }
    if (e.front() == '/')
    {
        return false;  // absolute
    }
    if (e.size() >= 2 && e[1] == ':')
    {
        return false;  // drive letter
    }
    if (e.rfind("//", 0) == 0)
    {
        return false;  // UNC
    }
    for (unsigned char c : e)
    {
        if (c < 0x20)
        {
            return false;  // control characters
        }
    }
    // Any ".." path segment, wherever it sits.
    size_t start = 0;
    while (start <= e.size())
    {
        const size_t end = e.find('/', start);
        const std::string seg = e.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (seg == "..")
        {
            return false;
        }
        if (end == std::string::npos)
        {
            break;
        }
        start = end + 1;
    }
    return true;
}

#ifdef _WIN32
// Windows' tar.exe opens a path through its own code page, so one with
// letters outside it (a project in a folder named in Greek on a Western
// Windows) cannot be opened by its full path. It is run from the archive's
// folder instead and given the archive's bare name, and any other path
// relative to that folder.
struct TarPlace
{
    // The folder tar starts in: the archive's.
    std::string startIn;
    // The archive, as tar is given it.
    std::string archive;

    // `path` as tar is given it: relative to startIn where that can be said,
    // else as it is.
    std::string Relative(const std::string& path) const
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path relative = fs::relative(fs::path(std::u8string(path.begin(), path.end())),
                                               fs::path(std::u8string(startIn.begin(), startIn.end())), ec);
        if (ec || relative.empty())
        {
            return path;
        }
        const std::u8string text = relative.u8string();
        return std::string(text.begin(), text.end());
    }
};

TarPlace PlaceForTar(const std::string& zipPath)
{
    namespace fs = std::filesystem;
    const fs::path zip(std::u8string(zipPath.begin(), zipPath.end()));
    if (!zip.has_parent_path() || !zip.has_filename())
    {
        return { {}, zipPath };
    }
    const std::u8string folder = zip.parent_path().u8string();
    const std::u8string name = zip.filename().u8string();
    return { std::string(folder.begin(), folder.end()), std::string(name.begin(), name.end()) };
}
#endif

bool EditorHttpUtils::ZipEntriesAreSafe(const std::string& zipPath, std::string& reason)
{
    std::string listing;
#ifdef _WIN32
    const TarPlace place = PlaceForTar(zipPath);
    const int rc = RunProcessCaptureWindows({ WindowsSystemTool("tar.exe"), "-tf", place.archive }, listing,
                                            60u * 1000u, place.startIn);
#else
    const int rc = RunProcessCapture({ "unzip", "-Z1", "--", zipPath }, listing);
#endif
    if (rc != 0)
    {
        reason = "could not list the archive";
        return false;
    }
    std::istringstream lines(listing);
    std::string line;
    while (std::getline(lines, line))
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
        {
            line.pop_back();
        }
        if (line.empty())
        {
            continue;
        }
        if (!IsSafeArchiveEntry(line))
        {
            reason = "archive entry escapes the destination: " + line;
            return false;
        }
    }
    return true;
}

namespace
{

// The non-empty lines of a tool's output, line endings stripped.
std::vector<std::string> OutputLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
        {
            line.pop_back();
        }
        if (!line.empty())
        {
            lines.push_back(line);
        }
    }
    return lines;
}

bool IsWithin(const std::filesystem::path& root, const std::filesystem::path& p)
{
    const std::filesystem::path rel = p.lexically_relative(root);
    return !rel.empty() && *rel.begin() != ".." && !rel.is_absolute();
}

}  // namespace

bool EditorHttpUtils::ParseArchiveLinks(const std::string& names, const std::string& verbose,
                                        std::vector<ArchiveLink>& out, std::string& error)
{
    out.clear();
    const std::vector<std::string> nameLines = OutputLines(names);
    const std::vector<std::string> verboseLines = OutputLines(verbose);
    if (nameLines.size() != verboseLines.size())
    {
        error = "the archive's listings differ (" + std::to_string(nameLines.size()) + " names, " +
                std::to_string(verboseLines.size()) + " entries)";
        return false;
    }
    for (size_t i = 0; i < nameLines.size(); ++i)
    {
        const std::string& line = verboseLines[i];
        if (line[0] != 'l')
        {
            continue;
        }
        // The name is known from the plain listing, so a name with spaces or
        // an arrow in it is still found whole.
        const std::string marker = " " + nameLines[i] + " -> ";
        const size_t at = line.find(marker);
        if (at == std::string::npos || at + marker.size() >= line.size())
        {
            error = "could not read where the link " + nameLines[i] + " points";
            return false;
        }
        out.push_back({ nameLines[i], line.substr(at + marker.size()) });
    }
    return true;
}

bool EditorHttpUtils::MaterializeArchiveLinks(const std::string& destDir, const std::vector<ArchiveLink>& links,
                                              std::string& error)
{
    namespace fs = std::filesystem;
    const fs::path root = fs::path(destDir).lexically_normal();

    struct Pending
    {
        fs::path link;
        fs::path target;
    };
    std::vector<Pending> pending;
    for (const ArchiveLink& l : links)
    {
        const fs::path stored(l.target);
        const fs::path link = (root / l.path).lexically_normal();
        const fs::path target = (link.parent_path() / stored).lexically_normal();
        if (stored.is_absolute() || stored.has_root_name() || stored.has_root_directory() || !IsWithin(root, target) ||
            !IsWithin(root, link))
        {
            error = "the link " + l.path + " points outside the archive (" + l.target + ")";
            return false;
        }
        pending.push_back({ link, target });
    }

    // A target is copied once it is in place and holds no link still to be
    // copied, so a link to a link, or to a directory with a link in it, gets
    // the finished copy. Rounds repeat while one makes progress; what is left
    // points at nothing (or at a loop) and is left out.
    bool progress = true;
    while (progress && !pending.empty())
    {
        progress = false;
        for (size_t i = 0; i < pending.size();)
        {
            const Pending& p = pending[i];
            bool waits = false;
            for (const Pending& other : pending)
            {
                if (&other != &p && (other.link == p.target || IsWithin(p.target, other.link)))
                {
                    waits = true;
                    break;
                }
            }
            std::error_code ec;
            if (waits || !fs::exists(p.target, ec))
            {
                ++i;
                continue;
            }
            fs::create_directories(p.link.parent_path(), ec);
            if (fs::is_directory(p.target, ec))
            {
                fs::copy(p.target, p.link, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
            }
            else
            {
                fs::copy_file(p.target, p.link, fs::copy_options::overwrite_existing, ec);
            }
            if (ec)
            {
                error = "could not copy " + p.target.string() + " for the link " + p.link.string() + ": " +
                        ec.message();
                return false;
            }
            pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(i));
            progress = true;
        }
    }
    return true;
}

#ifdef _WIN32

bool EditorHttpUtils::DownloadFile(const std::string& url, const std::string& localPath, std::atomic<bool>* cancelFlag,
                                   HttpStatusCallback status)
{
    {
        std::string reason;
        if (!IsAllowedUrl(url, reason))
        {
            if (status)
            {
                status("Refusing to download " + url + ": " + reason);
            }
            return false;
        }
    }

    // Redirects are followed in a loop with a hop limit, so a server that
    // redirects to itself cannot loop forever or exhaust the stack.
    std::string currentUrl = url;
    bool startedSecure = false;

    for (int hop = 0; hop <= kMaxRedirects; ++hop)
    {
        std::string host;

        std::wstring wUrl(currentUrl.begin(), currentUrl.end());

        URL_COMPONENTS urlComp;
        ZeroMemory(&urlComp, sizeof(urlComp));
        urlComp.dwStructSize = sizeof(urlComp);

        wchar_t hostName[256] = { 0 };
        wchar_t urlPath[2048] = { 0 };

        urlComp.lpszHostName = hostName;
        urlComp.dwHostNameLength = sizeof(hostName) / sizeof(wchar_t);
        urlComp.lpszUrlPath = urlPath;
        urlComp.dwUrlPathLength = sizeof(urlPath) / sizeof(wchar_t);

        if (!WinHttpCrackUrl(wUrl.c_str(), 0, 0, &urlComp))
        {
            if (status)
            {
                status("Failed to parse URL: " + currentUrl);
            }
            return false;
        }

        const bool isSecure = (urlComp.nScheme == INTERNET_SCHEME_HTTPS);
        if (hop == 0)
        {
            startedSecure = isSecure;
        }
        else if (startedSecure && !isSecure)
        {
            // Never downgrade: the payload is a toolchain the build executes,
            // and a redirect that drops TLS would let anyone on the path
            // replace it.
            if (status)
            {
                status("Refusing redirect from HTTPS to plain HTTP: " + currentUrl);
            }
            return false;
        }

        host = WideToNarrow(hostName);
        if (status)
        {
            status("Connecting to " + host + "...");
        }

        HINTERNET hSession = WinHttpOpen(L"DekiEditor/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                         WINHTTP_NO_PROXY_BYPASS, 0);

        if (!hSession)
        {
            if (status)
            {
                status("Failed to open HTTP session");
            }
            return false;
        }

        HINTERNET hConnect = WinHttpConnect(hSession, hostName, urlComp.nPort, 0);

        if (!hConnect)
        {
            if (status)
            {
                status("Failed to connect to " + host);
            }
            WinHttpCloseHandle(hSession);
            return false;
        }

        DWORD flags = isSecure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", urlPath, nullptr, WINHTTP_NO_REFERER,
                                                WINHTTP_DEFAULT_ACCEPT_TYPES, flags);

        if (!hRequest)
        {
            if (status)
            {
                status("Failed to open request to " + host);
            }
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return false;
        }

        if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
        {
            if (status)
            {
                status("Failed to send request to " + host);
            }
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return false;
        }

        // Closes the three handles for this hop, for both the redirect path
        // and the error paths.
        auto closeAll = [&]
        {
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
        };

        // Reads Location and, if present, arms the next loop iteration.
        auto takeRedirect = [&](DWORD code) -> bool
        {
            wchar_t redirectUrl[2048] = { 0 };
            DWORD redirectUrlSize = sizeof(redirectUrl);
            if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, redirectUrl,
                                     &redirectUrlSize, WINHTTP_NO_HEADER_INDEX))
            {
                return false;
            }

            currentUrl = WideToNarrow(redirectUrl);
            if (status)
            {
                status("Redirecting (HTTP " + std::to_string(code) + ") to " + currentUrl);
            }
            return true;
        };

        if (!WinHttpReceiveResponse(hRequest, nullptr))
        {
            DWORD statusCode = 0;
            DWORD statusCodeSize = sizeof(statusCode);
            WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusCodeSize, WINHTTP_NO_HEADER_INDEX);

            if (statusCode >= 300 && statusCode < 400 && takeRedirect(statusCode))
            {
                closeAll();
                continue;
            }

            if (status)
            {
                status("Failed to receive response from " + host);
            }
            closeAll();
            return false;
        }

        DWORD statusCode = 0;
        DWORD statusCodeSize = sizeof(statusCode);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusCodeSize, WINHTTP_NO_HEADER_INDEX);

        if (statusCode >= 300 && statusCode < 400 && takeRedirect(statusCode))
        {
            closeAll();
            continue;
        }

        if (statusCode != 200)
        {
            if (status)
            {
                status("HTTP error " + std::to_string(statusCode) + " from " + host);
            }
            closeAll();
            return false;
        }

        DWORD contentLength = 0;
        DWORD contentLengthSize = sizeof(contentLength);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &contentLength, &contentLengthSize, WINHTTP_NO_HEADER_INDEX);

        if (status)
        {
            if (contentLength > 0)
            {
                status("HTTP 200 OK, downloading " + FormatBytes(contentLength) + "...");
            }
            else
            {
                status("HTTP 200 OK, downloading (unknown size)...");
            }
        }

        try
        {
            std::filesystem::create_directories(std::filesystem::path(localPath).parent_path());
        }
        catch (...)
        { /* best effort: the write that follows reports its own failure */
        }

        std::ofstream outFile(localPath, std::ios::binary);
        if (!outFile.is_open())
        {
            if (status)
            {
                status("Failed to open output file: " + localPath);
            }
            closeAll();
            return false;
        }

        char buffer[8192];
        DWORD bytesRead = 0;
        DWORD totalRead = 0;
        DWORD lastReportedMB = 0;

        while (WinHttpReadData(hRequest, buffer, sizeof(buffer), &bytesRead) && bytesRead > 0)
        {
            if (cancelFlag && cancelFlag->load())
            {
                if (status)
                {
                    status("Download cancelled");
                }
                outFile.close();
                // Remove the truncated file, so no caller mistakes it for a
                // complete download.
                std::error_code ec;
                std::filesystem::remove(localPath, ec);
                closeAll();
                return false;
            }

            outFile.write(buffer, bytesRead);
            totalRead += bytesRead;

            // Log every 5 MB
            DWORD currentMB = totalRead / (5 * 1024 * 1024);
            if (status && contentLength > 0 && currentMB > lastReportedMB)
            {
                lastReportedMB = currentMB;
                status("Downloaded " + FormatBytes(totalRead) + " / " + FormatBytes(contentLength));
            }
        }

        outFile.close();
        closeAll();

        if (status)
        {
            status("Download complete (" + FormatBytes(totalRead) + ")");
        }

        return true;
    }

    if (status)
    {
        status("Too many redirects (" + std::to_string(kMaxRedirects) + ") downloading " + url);
    }
    return false;
}

bool EditorHttpUtils::ExtractZip(const std::string& zipPath, const std::string& destDir, HttpStatusCallback status,
                                 std::string* error)
{
    auto fail = [&](const std::string& why)
    {
        if (status)
        {
            status("Extraction failed: " + why);
        }
        if (error)
        {
            *error = why;
        }
        return false;
    };

    if (status)
    {
        status("Extracting archive to " + destDir + "...");
    }

    // Two layers against zip-slip. The listing check refuses any entry with a
    // ".." segment, an absolute path or a drive letter before anything is
    // written; then bsdtar (tar.exe, in every Windows since 1803) extracts,
    // and it refuses such entries too. Do not use PowerShell's
    // Expand-Archive: the version Windows ships has no such protection.
    {
        std::string reason;
        if (!ZipEntriesAreSafe(zipPath, reason))
        {
            return fail("refusing " + zipPath + ": " + reason);
        }
    }

    // Symbolic links. tar.exe cannot create one without administrator rights
    // or Developer Mode, and fails the whole extract on it (ESP-IDF has
    // some), so links are left out of the extract and put in afterwards as
    // copies of what they point to (MaterializeArchiveLinks).
    std::vector<ArchiveLink> links;
    {
        std::string names, verbose;
        const DWORD kListTimeoutMs = 60u * 1000u;
        const TarPlace place = PlaceForTar(zipPath);
        if (RunProcessCaptureWindows({ WindowsSystemTool("tar.exe"), "-tf", place.archive }, names, kListTimeoutMs,
                                     place.startIn) != 0 ||
            RunProcessCaptureWindows({ WindowsSystemTool("tar.exe"), "-tvf", place.archive }, verbose, kListTimeoutMs,
                                     place.startIn) != 0)
        {
            return fail("could not list " + zipPath);
        }
        std::string reason;
        if (!ParseArchiveLinks(names, verbose, links, reason))
        {
            return fail(reason);
        }
    }

    std::error_code ec;
    std::filesystem::create_directories(destDir, ec);

    // The links' names as exclude patterns: bsdtar matches them as globs, so
    // a glob character in a name is bracketed to stand for itself.
    std::string excludeFile;
    if (!links.empty())
    {
        excludeFile = (std::filesystem::temp_directory_path(ec) /
                       ("deki-extract-" + std::to_string(GetCurrentProcessId()) + "-" +
                        std::to_string(GetTickCount64()) + ".txt"))
                          .string();
        std::ofstream out(excludeFile, std::ios::binary);
        for (const ArchiveLink& l : links)
        {
            for (char c : l.path)
            {
                if (c == '*' || c == '?' || c == '[' || c == '\\')
                {
                    out << '[' << c << ']';
                }
                else
                {
                    out << c;
                }
            }
            out << '\n';
        }
        if (!out)
        {
            return fail("could not write " + excludeFile);
        }
    }

    const TarPlace place = PlaceForTar(zipPath);
    std::vector<std::string> args = { WindowsSystemTool("tar.exe"), "-xf", place.archive, "-C",
                                      place.Relative(destDir) };
    if (!excludeFile.empty())
    {
        args.push_back("-X");
        args.push_back(place.Relative(excludeFile));
    }
    std::string output;
    const DWORD kUnzipTimeoutMs = 10u * 60u * 1000u;
    const int rc = RunProcessCaptureWindows(args, output, kUnzipTimeoutMs, place.startIn);
    if (!excludeFile.empty())
    {
        std::filesystem::remove(excludeFile, ec);
    }

    if (rc < 0)
    {
        return fail("tar.exe did not start, or ran past 10 minutes");
    }
    if (rc != 0)
    {
        // tar names every entry it could not write; the last lines say why.
        const std::vector<std::string> lines = OutputLines(output);
        std::string tail;
        for (size_t i = lines.size() > 5 ? lines.size() - 5 : 0; i < lines.size(); ++i)
        {
            tail += (tail.empty() ? "" : "\n") + lines[i];
        }
        return fail("tar.exe exited with code " + std::to_string(rc) + (tail.empty() ? "" : ":\n" + tail));
    }

    if (!links.empty())
    {
        std::string reason;
        if (!MaterializeArchiveLinks(destDir, links, reason))
        {
            return fail(reason);
        }
        if (status)
        {
            status("Put in " + std::to_string(links.size()) +
                   " symbolic link(s) as copies of what they point to (Windows creates links only with "
                   "administrator rights)");
        }
    }

    if (status)
    {
        status("Extraction complete");
    }
    return true;
}

#else
// Linux/macOS implementations

bool EditorHttpUtils::DownloadFile(const std::string& url, const std::string& localPath, std::atomic<bool>* cancelFlag,
                                   HttpStatusCallback status)
{
    (void)cancelFlag;
    {
        std::string reason;
        if (!IsAllowedUrl(url, reason))
        {
            if (status)
            {
                status("Refusing to download " + url + ": " + reason);
            }
            return false;
        }
    }
    if (status)
    {
        status("Downloading with curl: " + url);
    }

    // --proto '=https' --proto-redir '=https' keep the first request and every
    // redirect on TLS, as on Windows. --max-redirs limits the hops the same way.
    std::vector<std::string> args = { "curl",
                                      "-fL",
                                      "--proto",
                                      "=https",
                                      "--proto-redir",
                                      "=https",
                                      "--max-redirs",
                                      std::to_string(kMaxRedirects),
                                      "-o",
                                      localPath,
                                      "--",
                                      url };
    bool ok = RunProcess(args) == 0;
    if (!ok)
    {
        std::error_code ec;
        std::filesystem::remove(localPath, ec);
    }
    if (status)
    {
        status(ok ? "Download complete" : "Download failed");
    }
    return ok;
}

bool EditorHttpUtils::ExtractZip(const std::string& zipPath, const std::string& destDir, HttpStatusCallback status,
                                 std::string* error)
{
    if (status)
    {
        status("Extracting archive to " + destDir + "...");
    }
    {
        std::string reason;
        if (!ZipEntriesAreSafe(zipPath, reason))
        {
            if (status)
            {
                status("Refusing to extract " + zipPath + ": " + reason);
            }
            if (error)
            {
                *error = "refusing " + zipPath + ": " + reason;
            }
            return false;
        }
    }
    // An argument vector, not a shell string, so a quote in either path is
    // just a character. unzip also strips "../" itself, but the listing check
    // above refuses such an archive instead of quietly rewriting it. unzip
    // creates the archive's symbolic links as links.
    const int rc = RunProcess({ "unzip", "-o", "--", zipPath, "-d", destDir });
    const bool ok = rc == 0;
    if (status)
    {
        status(ok ? "Extraction complete" : "Extraction failed");
    }
    if (!ok && error)
    {
        *error = "unzip exited with code " + std::to_string(rc);
    }
    return ok;
}
#endif

}  // namespace DekiEditor
