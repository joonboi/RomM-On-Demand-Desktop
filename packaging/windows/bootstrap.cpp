// Built as x86 so both Windows 10 AMD64 and Windows 10 ARM64 can start it.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <string>

namespace {
constexpr int amd64Resource = 101;
constexpr int arm64Resource = 102;

int fail(const wchar_t *message)
{
    MessageBoxW(nullptr, message, L"RomM-On-Demand Desktop Setup", MB_ICONERROR);
    return 1;
}

bool extractInstaller(int resourceId, const std::wstring &path)
{
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (!resource)
        return false;
    HGLOBAL loaded = LoadResource(nullptr, resource);
    const void *data = loaded ? LockResource(loaded) : nullptr;
    DWORD size = SizeofResource(nullptr, resource);
    if (!data || size == 0)
        return false;

    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    bool ok = WriteFile(file, data, size, &written, nullptr) && written == size;
    CloseHandle(file);
    return ok;
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int)
{
    using IsWow64Process2 = BOOL (WINAPI *)(HANDLE, USHORT *, USHORT *);
    auto detectMachine = reinterpret_cast<IsWow64Process2>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2"));
    USHORT processMachine = 0;
    USHORT nativeMachine = 0;
    if (!detectMachine || !detectMachine(GetCurrentProcess(), &processMachine, &nativeMachine)) {
        SYSTEM_INFO systemInfo{};
        GetNativeSystemInfo(&systemInfo);
        if (systemInfo.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64)
            nativeMachine = IMAGE_FILE_MACHINE_AMD64;
    }

    int resourceId = 0;
    switch (nativeMachine) {
    case IMAGE_FILE_MACHINE_AMD64:
        resourceId = amd64Resource;
        break;
    case IMAGE_FILE_MACHINE_ARM64:
        resourceId = arm64Resource;
        break;
    default:
        return fail(L"This installer requires Windows on an AMD64 or ARM64 processor.");
    }

    wchar_t tempPath[MAX_PATH + 1]{};
    DWORD length = GetTempPathW(MAX_PATH + 1, tempPath);
    if (length == 0 || length > MAX_PATH)
        return fail(L"The installer could not locate the temporary directory.");
    GUID guid{};
    wchar_t uniqueName[40]{};
    if (FAILED(CoCreateGuid(&guid)) || StringFromGUID2(guid, uniqueName, 40) == 0)
        return fail(L"The installer could not generate a temporary filename.");
    std::wstring directory = std::wstring(tempPath) + L"RomM-Setup-" + uniqueName;
    if (!CreateDirectoryW(directory.c_str(), nullptr))
        return fail(L"The installer could not create its temporary directory.");

    std::wstring executable = directory + L"\\RomM-Setup.exe";
    DWORD exitCode = 1;
    if (extractInstaller(resourceId, executable)) {
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION child{};
        std::wstring command = L"\"" + executable + L"\" " + arguments;
        if (CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
                           0, nullptr, directory.c_str(), &startup, &child)) {
            if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0)
                GetExitCodeProcess(child.hProcess, &exitCode);
            CloseHandle(child.hThread);
            CloseHandle(child.hProcess);
        } else {
            fail(L"The native graphical installer could not start.");
        }
    } else {
        fail(L"The native graphical installer could not be extracted.");
    }

    DeleteFileW(executable.c_str());
    RemoveDirectoryW(directory.c_str());
    return static_cast<int>(exitCode);
}
