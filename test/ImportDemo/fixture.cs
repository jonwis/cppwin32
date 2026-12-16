using System.Runtime.InteropServices;

namespace Fixture
{
    public enum SignedWidth : short { Zero }
    public enum UnsignedWidth : uint { Zero }
    public enum PackedKind : byte { PackedActive = 0xff }
    public enum EnumResult : int { Unavailable }

    public struct Frame { public int Value; }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public unsafe struct Packed
    {
        public PackedKind Kind;
        public Frame Value;
        public Link_t* Next;
    }

    public unsafe struct Link_t { public Packed* Previous; }

    public struct _struct { public int Value; }

    [StructLayout(LayoutKind.Explicit)]
    public struct Overlaid
    {
        [FieldOffset(0)] public int Signed;
        [FieldOffset(0)] public uint Unsigned;
    }

    public static unsafe class Apis
    {
        [DllImport("kernel32.dll", EntryPoint = "GetCurrentProcessId", ExactSpelling = true)]
        public static extern uint ProcessId();

        [DllImport("api-ms-win-core-synch-l1-2-0.dll", ExactSpelling = true)]
        public static extern void WakeByAddressSingle(void* address);

        [DllImport("kernel32.dll", EntryPoint = "MulDiv", ExactSpelling = true)]
        public static extern int Scale(int @switch, int num\u00e9rator, int denominator);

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
        public static extern EnumResult MissingEnum([Out] int* value);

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

        [DllImport("api-ms-win-core-synch-l1-2-0.dll", EntryPoint = "WakeByAddressSingle", ExactSpelling = true)]
        public static extern void WakeAddress(void* address);

        [DllImport("kernel32.dll", EntryPoint = "Sleep", ExactSpelling = true)]
        public static extern void Yield(uint milliseconds);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern SignedWidth Widths(sbyte i8, byte u8, short i16, ushort u16, int i32,
            UnsignedWidth u32, long i64, ulong u64, nint iptr, nuint uptr);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern void Opaque(Frame* value);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern void PackedPointer(Packed* value);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern void ExplicitPointer(Overlaid* value);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern void ReservedPointer(_struct* value);

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern void ByValue(Frame value);
    }
}

namespace OtherFixture
{
    public struct _Frame { public long Value; }

    public static unsafe class Apis
    {
        [DllImport("kernel32.dll", EntryPoint = "GetCurrentThreadId", ExactSpelling = true)]
        public static extern uint ProcessId();

        [DllImport("kernel32.dll", EntryPoint = "GetCurrentThreadId", ExactSpelling = true)]
        public static extern uint GetCurrentProcessId();

        [DllImport("kernel32.dll", EntryPoint = "GetCurrentThreadId", ExactSpelling = true)]
        public static extern uint IsScalePresent();

        [DllImport("kernel32.dll", EntryPoint = "GetCurrentThreadId", ExactSpelling = true)]
        public static extern uint Frame();

        [DllImport("kernel32.dll", ExactSpelling = true)]
        public static extern void OtherOpaque(_Frame* value);
    }
}
