// LEPB CodePageFile probe. Builds a table from the system file with one changed
// mapping, so it needs no third-party NLS file and shows which table is in use.
#include <Windows.h>
#include <stdio.h>
#include <wchar.h>
#include <vector>
import LocaleEmulatorPlus;

namespace
{
    constexpr WCHAR CustomChar = 0x4E17;
    constexpr char CustomBytes[] = "\x81\x40";

    std::vector<USHORT> ReadTable(UINT CodePage)
    {
        wchar_t Path[MAX_PATH];
        // SysWOW64 has no code page files.
        BOOL Wow64 = FALSE;
        IsWow64Process(GetCurrentProcess(), &Wow64);
        GetWindowsDirectoryW(Path, _countof(Path));
        swprintf_s(Path + wcslen(Path), 32, L"\\%s\\c_%u.nls", Wow64 ? L"Sysnative" : L"System32", CodePage);
        std::vector<USHORT> Table;
        HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (File == INVALID_HANDLE_VALUE)
            return Table;
        DWORD Read = 0;
        Table.resize(GetFileSize(File, nullptr) / 2);
        if (!ReadFile(File, Table.data(), DWORD(Table.size() * 2), &Read, nullptr) || Read != Table.size() * 2)
            Table.clear();
        CloseHandle(File);
        return Table;
    }

    // Header, 256 single-byte words, optional 256 glyph words, lead-byte index.
    bool Customize(std::vector<USHORT>& Table)
    {
        if (Table.size() < 0x10000)
            return false;
        size_t Wide = 13 + Table[13] + 1, Ranges = 14 + 256;
        if (Table[Ranges] != 0)
            Ranges += 256;
        ++Ranges;
        if (Table[Ranges] == 0)
            return false;
        USHORT* Lead = Table.data() + Ranges + 1;
        if (Lead[0x81] == 0)
            return false;
        Lead[Lead[0x81] + 0x40] = CustomChar;
        Table[Wide + CustomChar] = 0x8140;
        return true;
    }

    DWORD Wait(HANDLE Process)
    {
        DWORD Code = 90;
        if (WaitForSingleObject(Process, 15000) != WAIT_OBJECT_0)
            TerminateProcess(Process, Code);
        else
            GetExitCodeProcess(Process, &Code);
        return Code;
    }

    // --child <custom 0|1> <ansi> <oem> <depth> <next executable>
    int CheckChild(wchar_t** argv)
    {
        bool Custom = argv[2][0] == L'1';
        UINT Ansi = _wtoi(argv[3]), Oem = _wtoi(argv[4]);
        if (GetACP() != Ansi || GetOEMCP() != Oem)
            return 30;
        for (UINT CodePage : { UINT(CP_ACP), Ansi })
        {
            WCHAR Wide[4]{};
            CHAR Bytes[4]{};
            MultiByteToWideChar(CodePage, 0, CustomBytes, 2, Wide, _countof(Wide));
            if ((Wide[0] == CustomChar) != Custom)
                return 31;
            if (Custom && (WideCharToMultiByte(CodePage, 0, &CustomChar, 1, Bytes, 4, nullptr, nullptr) != 2 ||
                memcmp(Bytes, CustomBytes, 2) != 0))
                return 32;
        }
        WCHAR OemWide[4]{};
        MultiByteToWideChar(CP_OEMCP, 0, CustomBytes, 2, OemWide, _countof(OemWide));
        if ((OemWide[0] == CustomChar) != (Custom && Oem == Ansi))
            return 33;
        HWND Window = CreateWindowExA(0, "STATIC", CustomBytes, 0, 0, 0, 1, 1, HWND_MESSAGE, nullptr, nullptr, nullptr);
        WCHAR Title[4]{};
        GetWindowTextW(Window, Title, _countof(Title));
        if ((Title[0] == CustomChar) != Custom)
            return 34;

        int Depth = _wtoi(argv[5]);
        if (Depth == 0)
            return 0;
        wchar_t Command[2048];
        swprintf_s(Command, L"\"%s\" --child %s %s %s %d \"%s\"", argv[6], argv[2], argv[3], argv[4], Depth - 1, argv[6]);
        STARTUPINFOW Startup{sizeof(Startup)};
        PROCESS_INFORMATION Process{};
        if (!CreateProcessW(argv[6], Command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &Startup, &Process))
            return 35;
        return int(Wait(Process.hProcess));
    }
}

// <LoaderDll> <case> [other-architecture probe]
int wmain(int argc, wchar_t** argv)
{
    if (argc == 7 && wcscmp(argv[1], L"--child") == 0)
        return CheckChild(argv);
    if (argc < 3)
        return 2;
    HMODULE Loader = LoadLibraryW(argv[1]);
    auto Create = Loader ? reinterpret_cast<LEP::LepCreateProcess2_t>(GetProcAddress(Loader, "LepCreateProcess2")) : nullptr;
    if (Create == nullptr)
        return 3;
    auto Is = [&](PCWSTR Name) { return wcscmp(argv[2], Name) == 0; };

    LEP::LEPB Environment{};
    Environment.Size = sizeof(Environment);
    Environment.Version = LEP::LEP_ENVIRONMENT_VERSION;
    Environment.AnsiCodePage = Environment.OemCodePage = 950;
    Environment.LocaleId = 0x404;
    Environment.FontCharset = CHINESEBIG5_CHARSET;
    wcscpy_s(Environment.TimezoneId, L"Taipei Standard Time");
    if (Is(L"japanese"))
    {
        Environment.AnsiCodePage = Environment.OemCodePage = 932;
        Environment.LocaleId = 0x411;
        Environment.FontCharset = SHIFTJIS_CHARSET;
    }
    if (Is(L"oem-differs"))
        Environment.OemCodePage = 437;

    std::vector<USHORT> Table = ReadTable(Environment.AnsiCodePage);
    if (!Customize(Table))
        return 4;
    if (Is(L"wrong-page")) Table[1] = 936;
    if (Is(L"truncated")) Table.resize(Table.size() / 2);
    if (Is(L"not-nls")) Table[0] = 0x5A4D;
    wchar_t File[MAX_PATH], Folder[MAX_PATH];
    GetTempPathW(_countof(Folder), Folder);
    swprintf_s(File, L"%slep 字碼表 %lu.nls", Folder, GetCurrentProcessId());
    HANDLE Output = CreateFileW(File, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD Written;
    WriteFile(Output, Table.data(), DWORD(Table.size() * 2), &Written, nullptr);
    CloseHandle(Output);

    bool Custom = !Is(L"none") && !Is(L"v4");
    if (Custom) wcscpy_s(Environment.CodePageFile, File);
    if (Is(L"forward-slash")) for (wchar_t& Char : Environment.CodePageFile) if (Char == L'\\') Char = L'/';
    bool Reject = true;
    if (Is(L"missing")) wcscat_s(Environment.CodePageFile, L".none");
    else if (Is(L"relative")) wcscpy_s(Environment.CodePageFile, L"c_950.nls");
    else if (Is(L"device")) wcscpy_s(Environment.CodePageFile, L"\\\\.\\NUL");
    else if (Is(L"directory")) wcscpy_s(Environment.CodePageFile, Folder);
    else if (Is(L"unterminated")) wmemset(Environment.CodePageFile, L'x', _countof(Environment.CodePageFile));
    else Reject = Is(L"wrong-page") || Is(L"truncated") || Is(L"not-nls");
    if (Is(L"v4")) { Environment.Size = 416; Environment.Version = 4; }

    wchar_t Self[MAX_PATH], Command[2048];
    GetModuleFileNameW(nullptr, Self, _countof(Self));
    swprintf_s(Command, L"\"%s\" --child %d %lu %lu %d \"%s\"", Self, Custom, Environment.AnsiCodePage,
        Environment.OemCodePage, Is(L"nested") ? 2 : 0, argc > 3 ? argv[3] : Self);
    STARTUPINFOW Startup{sizeof(Startup)};
    PROCESS_INFORMATION Process{};
    LONG Status = Create(&Environment, Self, Command, nullptr, CREATE_NO_WINDOW, &Startup, &Process, nullptr, nullptr, nullptr, nullptr);
    int Result = Status < 0 ? (Reject ? 0 : 5) : 0;
    if (Status >= 0)
    {
        Result = int(Wait(Process.hProcess));
        if (Reject)
            Result = 6;
    }
    DeleteFileW(File);
    printf("%ls: status=%08lx result=%d\n", argv[2], ULONG(Status), Result);
    return Result;
}
