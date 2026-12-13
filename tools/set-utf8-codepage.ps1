# Makes the toolchain's programs read file paths as UTF-8.
#
# GCC's own programs (gcc, g++, cc1plus) and ninja already carry the Windows
# setting for it, activeCodePage, in their manifests. Binutils and GCC's
# helpers (ld, as, ar, collect2, windres, ...) do not: they take their
# arguments in the system code page, so a folder with letters outside that
# code page - a Greek name on a Western European Windows, a Japanese one on a
# Greek Windows - reaches them as question marks and every link fails with
# "cannot open output file ...: Invalid argument".
#
# This adds the setting to the manifest of every .exe under -Root that lacks
# it, keeping the rest of the manifest as it is. Windows 10 1903 and later
# honour it; older ones ignore it and behave as before.
#
# cmake, ctest and cpack are left alone: they use the wide-character Windows
# calls themselves.
#
#   pwsh tools/set-utf8-codepage.ps1 -Root dist\DekiEditor-windows-x86_64\toolchain
param(
    [Parameter(Mandatory = $true)][string]$Root,
    [string[]]$Skip = @('cmake.exe', 'ctest.exe', 'cpack.exe')
)

$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;

public static class DekiManifest
{
    const int RT_MANIFEST = 24;
    const uint LOAD_LIBRARY_AS_DATAFILE = 0x2;

    delegate bool EnumLangProc(IntPtr module, IntPtr type, IntPtr name, ushort language, IntPtr param);

    [DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern IntPtr LoadLibraryExW(string file, IntPtr reserved, uint flags);
    [DllImport("kernel32", SetLastError = true)]
    static extern bool FreeLibrary(IntPtr module);
    [DllImport("kernel32", SetLastError = true)]
    static extern bool EnumResourceLanguagesW(IntPtr module, IntPtr type, IntPtr name, EnumLangProc proc, IntPtr param);
    [DllImport("kernel32", SetLastError = true)]
    static extern IntPtr FindResourceExW(IntPtr module, IntPtr type, IntPtr name, ushort language);
    [DllImport("kernel32", SetLastError = true)]
    static extern IntPtr LoadResource(IntPtr module, IntPtr resource);
    [DllImport("kernel32", SetLastError = true)]
    static extern IntPtr LockResource(IntPtr data);
    [DllImport("kernel32", SetLastError = true)]
    static extern uint SizeofResource(IntPtr module, IntPtr resource);
    [DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern IntPtr BeginUpdateResourceW(string file, bool deleteExisting);
    [DllImport("kernel32", SetLastError = true)]
    static extern bool UpdateResourceW(IntPtr update, IntPtr type, IntPtr name, ushort language, byte[] data, uint size);
    [DllImport("kernel32", SetLastError = true)]
    static extern bool EndUpdateResourceW(IntPtr update, bool discard);

    const string Setting =
        "  <application xmlns=\"urn:schemas-microsoft-com:asm.v3\">\n" +
        "    <windowsSettings>\n" +
        "      <activeCodePage xmlns=\"http://schemas.microsoft.com/SMI/2019/WindowsSettings\">UTF-8</activeCodePage>\n" +
        "    </windowsSettings>\n" +
        "  </application>\n";

    const string Whole =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n" +
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\n" +
        Setting +
        "</assembly>\n";

    // "set" when the setting was added, "already" when the program had it,
    // "skipped" when its manifest could not be extended safely.
    public static string SetUtf8(string file)
    {
        var manifests = new Dictionary<ushort, string>();
        IntPtr module = LoadLibraryExW(file, IntPtr.Zero, LOAD_LIBRARY_AS_DATAFILE);
        if (module == IntPtr.Zero)
        {
            throw new Win32Exception(Marshal.GetLastWin32Error(), "cannot read " + file);
        }
        try
        {
            EnumLangProc collect = (m, type, name, language, param) =>
            {
                IntPtr resource = FindResourceExW(m, type, name, language);
                IntPtr data = resource == IntPtr.Zero ? IntPtr.Zero : LockResource(LoadResource(m, resource));
                if (data != IntPtr.Zero)
                {
                    var bytes = new byte[SizeofResource(m, resource)];
                    Marshal.Copy(data, bytes, 0, bytes.Length);
                    manifests[language] = Encoding.UTF8.GetString(bytes);
                }
                return true;
            };
            EnumResourceLanguagesW(module, (IntPtr)RT_MANIFEST, (IntPtr)1, collect, IntPtr.Zero);
            GC.KeepAlive(collect);
        }
        finally
        {
            FreeLibrary(module);
        }

        var replaced = new Dictionary<ushort, string>();
        if (manifests.Count == 0)
        {
            replaced[0] = Whole;
        }
        foreach (var entry in manifests)
        {
            if (entry.Value.Contains("activeCodePage"))
            {
                continue;
            }
            int end = entry.Value.LastIndexOf("</assembly>", StringComparison.Ordinal);
            // A manifest with settings of its own would need merging, and none
            // of the toolchain's has one: leave such a program as it is.
            if (end < 0 || entry.Value.Contains("windowsSettings"))
            {
                return "skipped";
            }
            replaced[entry.Key] = entry.Value.Substring(0, end) + Setting + entry.Value.Substring(end);
        }
        if (replaced.Count == 0)
        {
            return "already";
        }

        IntPtr update = BeginUpdateResourceW(file, false);
        if (update == IntPtr.Zero)
        {
            throw new Win32Exception(Marshal.GetLastWin32Error(), "cannot open " + file);
        }
        foreach (var entry in replaced)
        {
            byte[] bytes = Encoding.UTF8.GetBytes(entry.Value);
            if (!UpdateResourceW(update, (IntPtr)RT_MANIFEST, (IntPtr)1, entry.Key, bytes, (uint)bytes.Length))
            {
                int error = Marshal.GetLastWin32Error();
                EndUpdateResourceW(update, true);
                throw new Win32Exception(error, "cannot update " + file);
            }
        }
        if (!EndUpdateResourceW(update, false))
        {
            throw new Win32Exception(Marshal.GetLastWin32Error(), "cannot write " + file);
        }
        return "set";
    }
}
'@

$counts = @{ set = 0; already = 0; skipped = 0 }
Get-ChildItem $Root -Recurse -Filter '*.exe' -File | Where-Object { $_.Name -notin $Skip } | ForEach-Object {
    $result = [DekiManifest]::SetUtf8($_.FullName)
    $counts[$result]++
    if ($result -eq 'skipped') { Write-Host "    ! left as it is: $($_.FullName)" }
}
Write-Host ("    UTF-8 paths: {0} programs set, {1} already had it, {2} left as they are" -f $counts.set, $counts.already, $counts.skipped)
