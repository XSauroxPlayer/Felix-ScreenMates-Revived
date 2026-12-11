/* Keeps the game inside its folder.

   - DeskToppers.ini (the "Customize" musician names) is opened by bare name, which Windows resolves to the Windows
     folder and, for writes, redirects to VirtualStore: it goes to the game folder instead.
   - "Run on Startup" (popup menu command 0x6a, code at 0x406800) copies the exe to C:\Program Files\ScreenMates,
     writes HKCU\Software\Microsoft\Windows\CurrentVersion\Run and makes a Start menu shortcut (IShellLink): the
     menu item is removed, and the registry writes, file copies, folder creation and the shell link are refused
     even if something reaches them.
   - The game lowers itself to IDLE_PRIORITY_CLASS (0x406000): on a busy PC an idle process only runs when no
     other program wants the CPU, so the 100 ms animation tick comes late or not at all and the cat stutters and
     stops. The call is ignored (FELIX_IDLE_PRIORITY=1 keeps it, for comparisons).
   - The music player (absent from this mate: no IDM_MUSIC resource) would write a temporary .mid file: the
     temporary folder is the game folder. */
#include "common.h"
#include <string.h>

#define CMD_RUN_ON_STARTUP 0x6a

static DWORD (WINAPI *real_GetPrivateProfileStringA)(LPCSTR, LPCSTR, LPCSTR, LPSTR, DWORD, LPCSTR);
static BOOL (WINAPI *real_WritePrivateProfileStringA)(LPCSTR, LPCSTR, LPCSTR, LPCSTR);
static LONG (WINAPI *real_RegOpenKeyExA)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
static HMENU (WINAPI *real_LoadMenuA)(HINSTANCE, LPCSTR);

/* a bare file name -> the same name in the game folder; paths are left alone */
static LPCSTR ini_path(LPCSTR name, char *buf)
{
    if (!name || strpbrk(name, "\\/:")) return name;
    game_path(buf, name);
    return buf;
}

static DWORD WINAPI my_GetPrivateProfileStringA(LPCSTR app, LPCSTR key, LPCSTR def, LPSTR out, DWORD n, LPCSTR file)
{
    char buf[MAX_PATH];
    return real_GetPrivateProfileStringA(app, key, def, out, n, ini_path(file, buf));
}

static BOOL WINAPI my_WritePrivateProfileStringA(LPCSTR app, LPCSTR key, LPCSTR value, LPCSTR file)
{
    char buf[MAX_PATH];
    log_debug("WritePrivateProfileString [%s] %s=%s in %s", app ? app : "", key ? key : "", value ? value : "",
              ini_path(file, buf));
    return real_WritePrivateProfileStringA(app, key, value, ini_path(file, buf));
}

/* reads stay possible (the browser lookup reads the .htm association), writes never reach the registry */
static LONG WINAPI my_RegOpenKeyExA(HKEY key, LPCSTR sub, DWORD opts, REGSAM sam, PHKEY out)
{
    return real_RegOpenKeyExA(key, sub, opts, KEY_READ | (sam & (KEY_WOW64_32KEY | KEY_WOW64_64KEY)), out);
}

static LONG WINAPI my_RegCreateKeyA(HKEY key, LPCSTR sub, PHKEY out)
{
    (void)key;
    log_line("refused: RegCreateKey %s", sub ? sub : "");
    if (out) *out = NULL;
    return ERROR_ACCESS_DENIED;
}

static LONG WINAPI my_RegSetValueExA(HKEY key, LPCSTR name, DWORD res, DWORD type, const BYTE *data, DWORD size)
{
    (void)key, (void)res, (void)type, (void)data, (void)size;
    log_line("refused: RegSetValueEx %s", name ? name : "");
    return ERROR_ACCESS_DENIED;
}

static LONG WINAPI my_RegDeleteValueA(HKEY key, LPCSTR name)
{
    (void)key;
    log_line("refused: RegDeleteValue %s", name ? name : "");
    return ERROR_ACCESS_DENIED;
}

static BOOL WINAPI my_CopyFileA(LPCSTR from, LPCSTR to, BOOL fail)
{
    (void)fail;
    log_line("refused: CopyFile %s -> %s", from, to);
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

static BOOL WINAPI my_CreateDirectoryA(LPCSTR path, LPSECURITY_ATTRIBUTES sa)
{
    (void)sa;
    log_line("refused: CreateDirectory %s", path);
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

static BOOL WINAPI my_SetFileAttributesA(LPCSTR path, DWORD attr)
{
    log_line("refused: SetFileAttributes %s 0x%lx", path, attr);
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

static HRESULT WINAPI my_CoCreateInstance(const CLSID *clsid, void *outer, DWORD ctx, const IID *iid, void **out)
{
    (void)clsid, (void)outer, (void)ctx, (void)iid;
    log_line("refused: CoCreateInstance (the Start menu shortcut)");
    if (out) *out = NULL;
    return E_NOINTERFACE;
}

static DWORD WINAPI my_GetTempPathA(DWORD n, LPSTR out)
{
    DWORD len = (DWORD)lstrlenA(g_dir);
    if (n <= len) return len + 1;
    lstrcpyA(out, g_dir);
    return len;
}

static BOOL WINAPI my_SetPriorityClass(HANDLE proc, DWORD cls)
{
    char v[8];
    if (GetEnvironmentVariableA("FELIX_IDLE_PRIORITY", v, sizeof v) && v[0] == '1') {
        log_line("priority class 0x%lx kept (FELIX_IDLE_PRIORITY)", cls);
        return SetPriorityClass(proc, cls);
    }
    log_debug("priority class 0x%lx ignored", cls);
    return TRUE;
}

static HMENU WINAPI my_LoadMenuA(HINSTANCE inst, LPCSTR name)
{
    HMENU menu = real_LoadMenuA(inst, name);
    if (menu) {
        HMENU sub = GetSubMenu(menu, 0);
        if (sub && DeleteMenu(sub, CMD_RUN_ON_STARTUP, MF_BYCOMMAND))
            log_debug("popup menu: \"Run on Startup\" removed");
    }
    return menu;
}

void system_install_hooks(HMODULE exe)
{
#define HOOK(dll, fn) hook_iat(exe, dll, #fn, my_##fn, NULL)
#define HOOK_REAL(dll, fn) hook_iat(exe, dll, #fn, my_##fn, (void **)&real_##fn)
    HOOK_REAL("kernel32.dll", GetPrivateProfileStringA);
    HOOK_REAL("kernel32.dll", WritePrivateProfileStringA);
    HOOK("kernel32.dll", CopyFileA);
    HOOK("kernel32.dll", CreateDirectoryA);
    HOOK("kernel32.dll", SetFileAttributesA);
    HOOK("kernel32.dll", GetTempPathA);
    HOOK("kernel32.dll", SetPriorityClass);
    HOOK_REAL("advapi32.dll", RegOpenKeyExA);
    HOOK("advapi32.dll", RegCreateKeyA);
    HOOK("advapi32.dll", RegSetValueExA);
    HOOK("advapi32.dll", RegDeleteValueA);
    HOOK("ole32.dll", CoCreateInstance);
    HOOK_REAL("user32.dll", LoadMenuA);
#undef HOOK
#undef HOOK_REAL
}
