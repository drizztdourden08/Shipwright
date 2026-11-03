<#
  Runs one program on a separate, hidden Windows desktop (CreateDesktop in WinSta0 plus CreateProcess with
  STARTUPINFO.lpDesktop), so no window ever shows on the user's screen.

  Protocol on stdout, one line each (the Node harness reads them):
    PID <n>          the program started; n is its process id (kill it by pid to stop it)
    EXIT <code>      the program ended; the desktop is closed afterwards
    ERROR <text>     the launch failed (exit code 2)

  The program is put in a job object that kills it when this script ends, so closing or killing this wrapper
  never leaves the program behind.

  Usage:
    powershell -NoProfile -ExecutionPolicy Bypass -File hidden-desktop.ps1 -Exe C:\x\soh.exe -WorkDir C:\run `
      [-ArgLine "--flag value"] [-Desktop ArchipeliaTest]
  The environment of this script is the environment of the program (set ARCHIPELIA_AUTOTEST before calling).
#>
param(
  [Parameter(Mandatory = $true)][string]$Exe,
  [Parameter(Mandatory = $true)][string]$WorkDir,
  [string]$ArgLine = '',
  [string]$Desktop = ('ArchipeliaTest' + $PID)
)

$ErrorActionPreference = 'Stop'

$source = @'
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class HiddenDesktop {
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
  public struct STARTUPINFO {
    public int cb; public string lpReserved; public string lpDesktop; public string lpTitle;
    public int dwX; public int dwY; public int dwXSize; public int dwYSize; public int dwXCountChars; public int dwYCountChars;
    public int dwFillAttribute; public int dwFlags; public short wShowWindow; public short cbReserved2;
    public IntPtr lpReserved2; public IntPtr hStdInput; public IntPtr hStdOutput; public IntPtr hStdError;
  }

  [StructLayout(LayoutKind.Sequential)]
  public struct PROCESS_INFORMATION {
    public IntPtr hProcess; public IntPtr hThread; public int dwProcessId; public int dwThreadId;
  }

  [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
  static extern IntPtr CreateDesktopW(string name, string device, IntPtr devmode, int flags, uint access, IntPtr sa);
  [DllImport("user32.dll", SetLastError = true)]
  static extern bool CloseDesktop(IntPtr desktop);
  [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
  static extern bool CreateProcessW(string app, StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string cwd, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
  [DllImport("kernel32.dll", SetLastError = true)]
  static extern uint WaitForSingleObject(IntPtr handle, uint ms);
  [DllImport("kernel32.dll", SetLastError = true)]
  static extern bool GetExitCodeProcess(IntPtr handle, out uint code);
  [DllImport("kernel32.dll", SetLastError = true)]
  static extern bool CloseHandle(IntPtr handle);
  [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
  static extern IntPtr CreateJobObjectW(IntPtr sa, string name);
  [DllImport("kernel32.dll", SetLastError = true)]
  static extern bool SetInformationJobObject(IntPtr job, int infoClass, IntPtr info, int size);
  [DllImport("kernel32.dll", SetLastError = true)]
  static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);

  const uint GENERIC_ALL = 0x10000000;
  const int JobObjectExtendedLimitInformation = 9;
  const uint JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE = 0x2000;

  public static IntPtr Desktop = IntPtr.Zero;
  public static IntPtr Process = IntPtr.Zero;
  public static IntPtr Job = IntPtr.Zero;
  public static string JobWarning = "";

  static void MakeJob() {
    // JOBOBJECT_EXTENDED_LIMIT_INFORMATION is 144 bytes on x64 (112 on x86); LimitFlags sits at offset 16 (x64) / 16 (x86).
    int size = IntPtr.Size == 8 ? 144 : 112;
    Job = CreateJobObjectW(IntPtr.Zero, null);
    if (Job == IntPtr.Zero) { JobWarning = "CreateJobObject failed " + Marshal.GetLastWin32Error(); return; }
    IntPtr info = Marshal.AllocHGlobal(size);
    try {
      for (int i = 0; i < size; i += 4) Marshal.WriteInt32(info, i, 0);
      Marshal.WriteInt32(info, 16, (int)JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE);
      if (!SetInformationJobObject(Job, JobObjectExtendedLimitInformation, info, size)) JobWarning = "SetInformationJobObject failed " + Marshal.GetLastWin32Error();
    } finally { Marshal.FreeHGlobal(info); }
  }

  public static int Start(string exe, string cmdline, string cwd, string desktopName) {
    Desktop = CreateDesktopW(desktopName, null, IntPtr.Zero, 0, GENERIC_ALL, IntPtr.Zero);
    if (Desktop == IntPtr.Zero) throw new Exception("CreateDesktop failed, error " + Marshal.GetLastWin32Error());
    MakeJob();
    STARTUPINFO si = new STARTUPINFO();
    si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
    si.lpDesktop = "WinSta0\\" + desktopName;
    PROCESS_INFORMATION pi;
    StringBuilder line = new StringBuilder(cmdline);
    if (!CreateProcessW(exe, line, IntPtr.Zero, IntPtr.Zero, false, 0, IntPtr.Zero, cwd, ref si, out pi))
      throw new Exception("CreateProcess failed, error " + Marshal.GetLastWin32Error());
    Process = pi.hProcess;
    CloseHandle(pi.hThread);
    if (Job != IntPtr.Zero && !AssignProcessToJobObject(Job, Process)) JobWarning = "AssignProcessToJobObject failed " + Marshal.GetLastWin32Error();
    return pi.dwProcessId;
  }

  // true when the program has ended
  public static bool Wait(uint ms) { return WaitForSingleObject(Process, ms) == 0; }

  public static uint ExitCode() { uint code; GetExitCodeProcess(Process, out code); return code; }

  public static void Close() {
    if (Process != IntPtr.Zero) { CloseHandle(Process); Process = IntPtr.Zero; }
    if (Job != IntPtr.Zero) { CloseHandle(Job); Job = IntPtr.Zero; }   // kills the program if it still runs
    if (Desktop != IntPtr.Zero) { CloseDesktop(Desktop); Desktop = IntPtr.Zero; }
  }
}
'@

function Say([string]$line) {
  [Console]::Out.WriteLine($line)
  [Console]::Out.Flush()
}

try {
  Add-Type -TypeDefinition $source
  $exePath = (Resolve-Path -LiteralPath $Exe).Path
  $cwd = (Resolve-Path -LiteralPath $WorkDir).Path
  $cmd = '"' + $exePath + '"'
  if ($ArgLine -ne '') { $cmd = $cmd + ' ' + $ArgLine }
  $processId = [HiddenDesktop]::Start($exePath, $cmd, $cwd, $Desktop)
  if ([HiddenDesktop]::JobWarning -ne '') { [Console]::Error.WriteLine('WARN ' + [HiddenDesktop]::JobWarning) }
  Say ("PID " + $processId)
  while (-not [HiddenDesktop]::Wait(500)) { }
  $code = [HiddenDesktop]::ExitCode()
  Say ("EXIT " + [int64]$code)
  [HiddenDesktop]::Close()
  exit 0
} catch {
  try { [HiddenDesktop]::Close() } catch { }
  Say ("ERROR " + $_.Exception.Message)
  exit 2
}
