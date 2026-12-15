param([Parameter(Mandatory = $true)][string]$SdRoot)

$ErrorActionPreference = 'Stop'
if ([IntPtr]::Size -ne 4 -or $env:PROCESSOR_ARCHITECTURE -ne 'x86') {
    throw 'Use 32-bit x86 Windows PowerShell to execute the PC reference instructions.'
}

Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;

public static class AvpX86Reference
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int Operation(int a, int b, int c);

    private sealed class X86Routine : IDisposable
    {
        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern IntPtr VirtualAlloc(IntPtr address, UIntPtr size, uint type, uint protection);
        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern bool VirtualProtect(IntPtr address, UIntPtr size, uint protection, out uint oldProtection);
        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern bool VirtualFree(IntPtr address, UIntPtr size, uint type);
        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern bool FlushInstructionCache(IntPtr process, IntPtr address, UIntPtr size);

        private readonly IntPtr code;
        public readonly Operation Run;

        public X86Routine(byte[] instructions)
        {
            UIntPtr size = (UIntPtr)instructions.Length;
            code = VirtualAlloc(IntPtr.Zero, size, 0x3000, 0x04);
            if (code == IntPtr.Zero)
                throw new Win32Exception();
            try
            {
                Marshal.Copy(instructions, 0, code, instructions.Length);
                uint previous;
                if (!VirtualProtect(code, size, 0x20, out previous) ||
                    !FlushInstructionCache(new IntPtr(-1), code, size))
                    throw new Win32Exception();
                Run = (Operation)Marshal.GetDelegateForFunctionPointer(code, typeof(Operation));
            }
            catch
            {
                Dispose();
                throw;
            }
        }

        public void Dispose()
        {
            VirtualFree(code, UIntPtr.Zero, 0x8000);
        }
    }

    public static void Write(string path)
    {
        // Instruction sequences from the MSVC path of 3dc/win95/INLINE.H.
        // Only the argument addressing and return instruction are supplied here.
        byte[] mul = {0x8b,0x44,0x24,0x04, 0xf7,0x6c,0x24,0x08, 0x0f,0xac,0xd0,0x10, 0xc3};
        byte[] div = {0x8b,0x44,0x24,0x04, 0x99, 0xc1,0xc0,0x10, 0x66,0x89,0xc2, 0x66,0x31,0xc0,
                      0xf7,0x7c,0x24,0x08, 0xc3};
        byte[] wide = {0x8b,0x44,0x24,0x04, 0xf7,0x6c,0x24,0x08, 0xf7,0x7c,0x24,0x0c, 0xc3};
        byte[] sqrt = {0x9b,0xdb,0xe3, 0xdb,0x44,0x24,0x04, 0xd9,0xfa, 0xdb,0x5c,0x24,0x04,
                       0x9b, 0x8b,0x44,0x24,0x04, 0xc3};

        using (var multiply = new X86Routine(mul))
        using (var divide = new X86Routine(div))
        using (var wider = new X86Routine(wide))
        using (var squareRoot = new X86Routine(sqrt))
        using (var output = new BinaryWriter(File.Create(path)))
        {
            var operations = new[] { multiply, divide, wider, squareRoot };
            var rng = new Random(117);
            var edges = new[] { int.MinValue, int.MinValue + 1, -65537, -65536, -1, 0, 1,
                                65535, 65536, 65537, int.MaxValue };
            for (int operation = 0; operation < operations.Length; ++operation)
            {
                for (int written = 0, attempt = 0; written < 256; ++attempt)
                {
                    int a = attempt < edges.Length ? edges[attempt] : rng.Next(int.MinValue, int.MaxValue);
                    int b = attempt < edges.Length ? edges[edges.Length - 1 - attempt] : rng.Next(int.MinValue, int.MaxValue);
                    int c = attempt < edges.Length ? 65536 : rng.Next(int.MinValue, int.MaxValue);
                    if (operation == 1 && (b == 0 || !Fits((long)a * 65536 / b)))
                        continue;
                    if (operation == 2 && (c == 0 || !Fits((long)a * b / c)))
                        continue;
                    output.Write(operation);
                    output.Write(a);
                    output.Write(b);
                    output.Write(c);
                    output.Write(operations[operation].Run(a, b, c));
                    ++written;
                }
            }
        }
    }

    private static bool Fits(long result)
    {
        return result >= int.MinValue && result <= int.MaxValue;
    }
}
'@

$data = Join-Path $SdRoot 'apps/avp-engine-test/data'
New-Item -ItemType Directory -Path $data -Force | Out-Null
[AvpX86Reference]::Write((Join-Path $data 'x86-math.bin'))
