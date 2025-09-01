#pragma once

#include <cstdio>
#include <Windows.h>
#include "UnityResolve.hpp"

// constexpr auto MODULE_NAME = "UserAssembly.dll";
constexpr auto MODULE_NAME = "GameAssembly.dll";

static void Run(HMODULE* phModule)
{
    Sleep(3000);

    AllocConsole();
    freopen_s((FILE**)stdin, "CONIN$", "r", stdin);
    freopen_s((FILE**)stdout, "CONOUT$", "w", stdout);
    freopen_s((FILE**)stderr, "CONOUT$", "w", stderr);
    SetConsoleOutputCP(CP_UTF8);
    EnableMenuItem(GetSystemMenu(GetConsoleWindow(), FALSE), SC_CLOSE, MF_DISABLED);

    HMODULE hUserAssembly;
    printf_s("Waiting for %s to be initialized...\n", MODULE_NAME);
    while ((hUserAssembly = GetModuleHandleA(MODULE_NAME)) == nullptr)
    {
        Sleep(1000);
    }
    printf_s("Found %s at 0x%p\n", MODULE_NAME, hUserAssembly);
    printf_s("Initializing UnityResolve...\n");
    UnityResolve::Init(hUserAssembly, UnityResolve::Mode::Il2Cpp);
    printf_s("UnityResolve initialized!\n");

    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(hUserAssembly, path, MAX_PATH);
    std::filesystem::path p(path);
    p = p.parent_path() / "DumpOutput";
    if (!std::filesystem::exists(p))
        std::filesystem::create_directories(p);
    printf_s("Output path: %s\n", p.string().c_str());

    printf_s("Start dumping...\n");
    UnityResolve::DumpToFile(p);
    printf_s("Finished dump.\n");

    printf_s("Disposing...\n");
    EnableMenuItem(GetSystemMenu(GetConsoleWindow(), FALSE), SC_CLOSE, MF_ENABLED);
    FreeConsole();
    FreeLibraryAndExitThread(*phModule, 0);
}
