#include <windows.h>

int main()
{
    return GetDpiForSystem() != 0 && GetCurrentProcessId() != 0 ? 0 : 1;
}
