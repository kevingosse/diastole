// diastole.exe in the standalone kit: starts the tools with the Node.js that lies next to it. It's a program and not a batch
// file because those garble quotation marks, and agents write a lot of them: diastole shot --do 'click "Next song"'
#include <windows.h>

#include <cstdio>
#include <string>

int wmain() {
  std::wstring folder(32768, L'\0');
  folder.resize(GetModuleFileNameW(nullptr, folder.data(), static_cast<DWORD>(folder.size())));
  folder.resize(folder.find_last_of(L'\\') + 1);

  // What follows our own name goes on exactly as it was typed.
  const wchar_t* rest = GetCommandLineW();
  for (bool quoted = false; *rest && (quoted || (*rest != L' ' && *rest != L'\t')); ++rest)
    if (*rest == L'"') quoted = !quoted;
  const std::wstring node = folder + L"node.exe";
  std::wstring line = L"\"" + node + L"\" \"" + folder + L"src\\cli.mjs\"" + rest;

  // If somebody ends this program, the tools and the preview end with it.
  const HANDLE job = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);

  STARTUPINFOW start{sizeof start};
  PROCESS_INFORMATION tools{};
  if (!CreateProcessW(node.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &start, &tools)) {
    std::fwprintf(stderr, L"diastole: %ls can't be started (error %lu). The kit's folder isn't complete.\n", node.c_str(), GetLastError());
    return 3;
  }
  AssignProcessToJobObject(job, tools.hProcess);
  SetConsoleCtrlHandler(nullptr, TRUE);  // Ctrl+C is for the tools. They end, and then so do we
  ResumeThread(tools.hThread);
  WaitForSingleObject(tools.hProcess, INFINITE);
  DWORD code = 3;
  GetExitCodeProcess(tools.hProcess, &code);
  return static_cast<int>(code);
}
