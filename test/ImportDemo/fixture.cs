using System.Runtime.InteropServices;

namespace Fixture
{
    public static unsafe class Apis
    {
        [DllImport("kernel32.dll", EntryPoint = "GetCurrentProcessId", ExactSpelling = true)]
        public static extern uint ProcessId();

        [DllImport("api-ms-win-core-synch-l1-2-0.dll", ExactSpelling = true)]
        public static extern void WakeByAddressSingle(void* address);

        [DllImport("kernel32.dll", EntryPoint = "MulDiv", ExactSpelling = true)]
        public static extern int Scale(int value, int numerator, int denominator);

        [DllImport("kernel32.dll", EntryPoint = "Cppwin32UnexpectedExport", ExactSpelling = true)]
        public static extern uint MissingExport();

        [DllImport("cppwin32-delay-fixture-e52f0a.dll", EntryPoint = "Probe", ExactSpelling = true)]
        public static extern uint MissingModule([Out] uint* value);

        [DllImport("kernel32.dll", EntryPoint = "Cppwin32UnexpectedExport", ExactSpelling = true)]
        public static extern int MissingHResult([Out] uint* value, [In, Out] uint* state, [Out] uint* untouched,
            [Out] uint** address);

        [DllImport("kernel32.dll", EntryPoint = "Cppwin32UnexpectedExport", ExactSpelling = true)]
        public static extern int MissingBool([Out] int* value);

        [DllImport("kernel32.dll", EntryPoint = "Cppwin32UnexpectedExport", ExactSpelling = true)]
        public static extern void* MissingPointer();

        [DllImport("kernel32.dll", EntryPoint = "Cppwin32UnexpectedExport", ExactSpelling = true)]
        public static extern void* MissingHandle();

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern int FreeLibrary(nint module);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern uint GetLastError();

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern nint GetProcAddress(nint module, nint name);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern nint LoadLibraryExW(nint path, nint file, uint flags);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern void SetLastError(uint error);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern void ExitProcess(uint status);
    }
}
