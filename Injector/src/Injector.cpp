#include <iostream>
#include <filesystem>
#include <fstream>
#include <Windows.h>
#include <TlHelp32.h>

// Use user mode privileges to create target process
#define DOWNGRADE_PRIVILEGES
// Inject way
#define INJECT_WAY_LOAD_LIBRARY
// #define INJECT_WAY_MANUAL_MAPPING // TODO

constexpr auto DUMPER_DLL_NAME = "Dumper.dll";

static std::wstring SelectExecutableFile();
static DWORD GetPid(std::wstring_view procName);
static bool InjectDllLoadLibrary(HANDLE hProcess, const std::filesystem::path& dllPath);
static bool InjectDllManualMapping(HANDLE hProcess, const std::filesystem::path& dllPath);

int main()
{
    auto currentPath = std::filesystem::current_path();
    auto dumperPath = DUMPER_DLL_NAME;
    if (!std::filesystem::exists(dumperPath))
    {
        std::cerr << DUMPER_DLL_NAME << " not found in the current directory!\n";
        return -1;
    }
    auto selectedExecutablePath = currentPath / "target.txt";
    std::filesystem::path selectedFile;
    if (!std::filesystem::exists(selectedExecutablePath))
    {
        // open select dialog
        selectedFile = SelectExecutableFile();
        if (selectedFile.empty())
        {
            std::cerr << "No file selected!\n";
            return -1;
        }
        if (!std::filesystem::exists(selectedFile))
        {
            std::cerr << "Selected file does not exist!\n";
            return -1;
        }
        std::ofstream ofs(selectedExecutablePath, std::ios::binary | std::ios::trunc);
        ofs << selectedFile.string();

        std::cout << "Selected executable file path: " << selectedFile.string() << "\n";
    }
    else
    {
        std::ifstream infile(selectedExecutablePath);
        std::string line;
        if (std::getline(infile, line))
        {
            selectedFile = line;
        }
        if (selectedFile.empty() || !std::filesystem::exists(selectedFile))
        {
            std::cerr << "Saved target file does not exist!\n";
            return -1;
        }

        std::cout << "Using saved target: " << selectedFile.string() << "\n";
    }

#ifdef DOWNGRADE_PRIVILEGES
    auto explorerPid = GetPid(L"explorer.exe");
    if (explorerPid == 0)
    {
        std::cerr << "Failed to get explorer.exe PID!\n";
        return -1;
    }
    auto hExplorer = OpenProcess(PROCESS_ALL_ACCESS, FALSE, explorerPid);
    if (hExplorer == nullptr)
    {
        std::cerr << "Failed to open explorer.exe process!\n";
        return -1;
    }
    HANDLE hToken;
    if (!OpenProcessToken(hExplorer, TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_QUERY, &hToken))
    {
        std::cerr << "Failed to open explorer.exe process token!\n";
        CloseHandle(hExplorer);
        return -1;
    }
    HANDLE hNewToken;
    if (!DuplicateTokenEx(hToken, MAXIMUM_ALLOWED, nullptr, SecurityImpersonation, TokenPrimary, &hNewToken))
    {
        std::cerr << "Failed to duplicate token!\n";
        CloseHandle(hToken);
        CloseHandle(hExplorer);
        return -1;
    }
    CloseHandle(hToken);
    CloseHandle(hExplorer);
#endif

    STARTUPINFOW si = {};
    PROCESS_INFORMATION pi = {};
    si.cb = sizeof(STARTUPINFOW);

#ifdef DOWNGRADE_PRIVILEGES
    if (!CreateProcessWithTokenW(hNewToken, 0, selectedFile.wstring().c_str(), nullptr, CREATE_SUSPENDED, nullptr,
                                 currentPath.wstring().c_str(), &si, &pi))
    {
        std::cerr << "Failed to create process with downgraded token! Error: " << GetLastError() << "\n";
        CloseHandle(hNewToken);
        return -1;
    }
#else
    if (!CreateProcessW(selectedFile.wstring().c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
                        currentPath.wstring().c_str(), &si, &pi))
    {
        std::cerr << "Failed to create process! Error: " << GetLastError() << "\n";
        return -1;
    }
#endif

#ifdef DOWNGRADE_PRIVILEGES
    CloseHandle(hNewToken);
#endif

#ifdef INJECT_WAY_LOAD_LIBRARY
    bool injectionResult = InjectDllLoadLibrary(pi.hProcess, dumperPath);
    if (!injectionResult)
    {
        std::cerr << "Failed to inject dll load library! code: " << GetLastError() << "\n";
        TerminateProcess(pi.hProcess, -1);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        Sleep(5000);
        return -1;
    }
    else
    {
        std::cout << "DLL injection phase completed.\n";
    }
#elif defined(INJECT_WAY_MANUAL_MAPPING)
#endif
    
    // 检查进程状态
    DWORD processStatus;
    if (GetExitCodeProcess(pi.hProcess, &processStatus))
    {
        if (processStatus != STILL_ACTIVE)
        {
            std::cerr << "Target process is not running. Exit code: " 
                      << processStatus << " (0x" << std::hex << processStatus << std::dec << ")\n";
            std::cerr << "The DLL was injected but caused the process to crash.\n";
            std::cerr << "Check your DLL's DllMain function and ensure it doesn't perform unsafe operations.\n";
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            
            std::cout << "Press any key to exit...\n";
            std::cin.get();
            return -1;
        }
        else
        {
            std::cout << "Target process is still running. Resuming main thread...\n";
        }
    }
    
    ResumeThread(pi.hThread);
    std::cout << "Main thread resumed. Monitoring target process...\n";
    
    // 监控进程运行状态
    DWORD waitResult = WaitForSingleObject(pi.hProcess, 10000);
    if (waitResult == WAIT_OBJECT_0)
    {
        DWORD exitCode;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        std::cerr << "Target process exited with code: " << exitCode << " (0x" << std::hex << exitCode << std::dec << ")\n";
        
        switch (exitCode)
        {
        case 0:
            std::cout << "Process exited normally.\n";
            break;
        case 0xC0000005:
            std::cerr << "ACCESS_VIOLATION - The DLL is causing memory access violations\n";
            break;
        case 0xC000041D:
            std::cerr << "UNHANDLED_EXCEPTION - Unhandled exception occurred\n";
            break;
        case 0xC0000409:
            std::cerr << "STACK_BUFFER_OVERRUN - Stack buffer overflow\n";
            break;
        default:
            if (exitCode != 0)
            {
                std::cerr << "Process crashed or terminated abnormally\n";
            }
            break;
        }
    }
    else if (waitResult == WAIT_TIMEOUT)
    {
        std::cout << "Target process is running normally after 10 seconds.\n";
        std::cout << "DLL injection appears to be successful!\n";
    }
    else
    {
        std::cerr << "Failed to wait for process! Error: " << GetLastError() << "\n";
    }
    
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    
    std::cout << "Press any key to exit...\n";
    std::cin.get();
    
    return 0;
}

static std::wstring SelectExecutableFile()
{
    wchar_t szFile[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile);
    ofn.lpstrFilter = L"Executable (*.exe)\0*.exe\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;

    if (GetOpenFileNameW(&ofn))
    {
        return szFile;
    }
    return L"";
}

static DWORD GetPid(std::wstring_view procName)
{
    DWORD pid = 0;
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap != INVALID_HANDLE_VALUE)
    {
        PROCESSENTRY32 pe;
        pe.dwSize = sizeof(PROCESSENTRY32);
        if (Process32First(hSnap, &pe))
        {
            do
            {
                if (std::wstring_view(pe.szExeFile) == procName)
                {
                    pid = pe.th32ProcessID;
                    break;
                }
            }
            while (Process32Next(hSnap, &pe));
        }
        CloseHandle(hSnap);
    }
    return pid;
}

static bool InjectDllLoadLibrary(HANDLE hProcess, const std::filesystem::path& dllPath)
{
    BOOL isWow64 = FALSE;
    IsWow64Process(hProcess, &isWow64);
    
#ifdef _WIN64
    if (isWow64)
    {
        std::cerr << "Architecture mismatch: 64-bit injector cannot inject into 32-bit process!\n";
        return false;
    }
#else
    if (!isWow64)
    {
        std::cerr << "Architecture mismatch: 32-bit injector cannot inject into 64-bit process!\n";
        return false;
    }
#endif

    auto absDllPath = std::filesystem::absolute(dllPath).wstring();
    size_t pathLen = (absDllPath.size() + 1) * sizeof(wchar_t);
    
    if (!std::filesystem::exists(absDllPath))
    {
        std::cerr << "DLL file does not exist: " << std::filesystem::path(absDllPath).string() << "\n";
        return false;
    }

    void* pRemotePath = VirtualAllocEx(hProcess, nullptr, pathLen, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (pRemotePath == nullptr)
    {
        std::cerr << "Failed to allocate memory in target process! Error: " << GetLastError() << "\n";
        return false;
    }
    
    if (!WriteProcessMemory(hProcess, pRemotePath, absDllPath.c_str(), pathLen, nullptr))
    {
        std::cerr << "Failed to write DLL path to target process memory! Error: " << GetLastError() << "\n";
        VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
        return false;
    }
    
    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    if (hKernel32 == nullptr)
    {
        std::cerr << "Failed to get handle of kernel32.dll! Error: " << GetLastError() << "\n";
        VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
        return false;
    }
    
    FARPROC pLoadLibraryW = GetProcAddress(hKernel32, "LoadLibraryW");
    if (pLoadLibraryW == nullptr)
    {
        std::cerr << "Failed to get address of LoadLibraryW! Error: " << GetLastError() << "\n";
        VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
        return false;
    }
    
    DWORD threadId;
    HANDLE hThread = CreateRemoteThread(hProcess, nullptr, 0, (LPTHREAD_START_ROUTINE)pLoadLibraryW, pRemotePath, 0, &threadId);
    if (hThread == nullptr)
    {
        DWORD error = GetLastError();
        std::cerr << "Failed to create remote thread in target process! Error: " << error << "\n";
        
        switch (error)
        {
        case ERROR_ACCESS_DENIED:
            std::cerr << "Access denied - insufficient privileges\n";
            break;
        case ERROR_NOT_SUPPORTED:
            std::cerr << "Operation not supported - possibly architecture mismatch\n";
            break;
        default:
            std::cerr << "Unknown error\n";
            break;
        }
        
        VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
        return false;
    }
    
    std::cout << "Remote thread created successfully, waiting for completion...\n";
    
    DWORD waitResult = WaitForSingleObject(hThread, 10000);
    if (waitResult == WAIT_TIMEOUT)
    {
        std::cerr << "Remote thread execution timeout!\n";
        TerminateThread(hThread, 0);
        CloseHandle(hThread);
        VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
        return false;
    }

    if (waitResult != WAIT_OBJECT_0)
    {
        std::cerr << "Failed to wait for remote thread! Error: " << GetLastError() << "\n";
        CloseHandle(hThread);
        VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
        return false;
    }
    
    CloseHandle(hThread);
    VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
    
    return true;
}

static bool InjectDllManualMapping(HANDLE hProcess, const std::filesystem::path& dllPath)
{
    // TODO
    throw std::logic_error("Not implemented");
}
