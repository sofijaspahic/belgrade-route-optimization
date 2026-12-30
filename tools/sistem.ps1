param([Parameter(Mandatory=$true)][string]$File)
$ErrorActionPreference = 'Stop'
try {
    $cpu = Get-CimInstance Win32_Processor -ErrorAction Stop
    $cpu | Select-Object Name,NumberOfCores,NumberOfLogicalProcessors,MaxClockSpeed |
        Format-List | Out-String | Set-Content $File -Encoding utf8
} catch {
    if (-not ('FineTechCpu' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class FineTechCpu {
    [DllImport("kernel32.dll", SetLastError=true)]
    private static extern bool GetLogicalProcessorInformationEx(int type, IntPtr ptr, ref int size);
    public static int Cores() {
        int size = 0;
        GetLogicalProcessorInformationEx(0, IntPtr.Zero, ref size);
        if (size <= 0) throw new Exception("Cannot query processor topology");
        var buffer = Marshal.AllocHGlobal(size);
        try {
            if (!GetLogicalProcessorInformationEx(0, buffer, ref size)) throw new Exception("CPU query failed");
            int cores = 0;
            for (int i = 0; i < size;) {
                int length = Marshal.ReadInt32(buffer, i + 4);
                if (length < 8 || i + length > size) throw new Exception("Invalid CPU topology");
                cores++;
                i += length;
            }
            return cores;
        } finally { Marshal.FreeHGlobal(buffer); }
    }
}
'@
    }
    $cpu = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey('HARDWARE\DESCRIPTION\System\CentralProcessor\0')
    $name = $cpu.GetValue('ProcessorNameString')
    $cpu.Dispose()
    @("Name: $name", "NumberOfCores: $([FineTechCpu]::Cores())",
      "NumberOfLogicalProcessors: $([Environment]::ProcessorCount)") | Set-Content $File -Encoding utf8
}
Get-Content $File
