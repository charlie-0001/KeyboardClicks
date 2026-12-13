#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#include <functional>
#include <windows.h>
#include <random>
#include <filesystem>
#include <unordered_map>
#include <iostream>
#include <vector>

#define WM_TRAYICON (WM_USER +1)
#define ID_TRAY_ICON 1001

#define MENU_EXIT 2999
#define EDIT_OK 2001
#define SET_VOL 2002
#define VOL_0 2000

#define SOUND_ID_BASE 3001


LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK KeyboardProc(int n_code, WPARAM w_param, LPARAM l_param);
void ShowVolumeInput(HWND parent);
int ChangeSound(const std::string path);
void PlayKeySound(const int key);
void RefreshSoundList();

HWND g_input_win = NULL;
HWND g_edit_box  = NULL;

const int MAX_SOUNDS = 25;
int next_sound = 0;
ma_sound sound_instances[MAX_SOUNDS];
ma_engine engine;
int current_volume = 100;
bool key_down[256];

const float MIN_RAND_PITCH = 0.925f;
const float MAX_RAND_PITCH = 1.075f;
std::random_device random_device;
std::mt19937 gen(random_device());
std::uniform_real_distribution<float> random_pitch(MIN_RAND_PITCH, MAX_RAND_PITCH);

struct SoundEntry {
    std::string filepath;
    std::string display_name;
};

std::vector<SoundEntry> sounds;
std::string current_sound_path = "";


int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd) {
    HINSTANCE h_instance = GetModuleHandle(NULL);

    // register window class
    WNDCLASSA window_class = {};
    window_class.lpfnWndProc = WindowProc;
    window_class.hInstance = h_instance;
    window_class.lpszClassName = "KeyboardClicks";
    RegisterClassA(&window_class);

    // hidden window
    HWND hwnd = CreateWindowExA(
        0, 
        window_class.lpszClassName, 
        "HiddenTrayWindow", 
        0, 0, 0, 0, 0, 
        NULL, 
        NULL, 
        h_instance, 
        NULL
    );

    NOTIFYICONDATAA nid = {};
    nid.cbSize = sizeof(NOTIFYICONDATAA);
    nid.hWnd = hwnd;
    nid.uID = ID_TRAY_ICON;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = (HICON)LoadImageA(NULL, "images\\icon.ico", IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE);
    strcpy_s(nid.szTip, "KeyboardClicks");

    // add icon in hidden task bar icons
    Shell_NotifyIconA(NIM_ADD, &nid);

    // prepare sound files
    RefreshSoundList();
    if (sounds.empty()) {
        std::cerr << "No audio files found in sounds folder!";
        return -1;
    }

    // init sound engine
    if (ma_engine_init(NULL, &engine) != MA_SUCCESS) {
        std::cerr << "Failed to initialize miniaudio engine!";
        return -1;
    }

    // load the first discovered sound
    current_sound_path = sounds[0].filepath;
    ma_result result = ma_sound_init_from_file(&engine,
        current_sound_path.c_str(),
        MA_SOUND_FLAG_DECODE,
        NULL, NULL, &sound_instances[0]
    );

    if (result != MA_SUCCESS) {
        std::cerr << "Failed to load sound!\n";
        ma_engine_uninit(&engine);
        return -1;
    }

    for (int i = 1; i < MAX_SOUNDS; i++) {
        ma_sound_init_copy(&engine, &sound_instances[0], 0, NULL, &sound_instances[i]);
    }

    HHOOK keyboard_hook = SetWindowsHookEx(WH_KEYBOARD_LL, KeyboardProc, NULL, 0);
    if (!keyboard_hook) {
        std::cerr << "Failed to set keyboard hook!";
        return -1;
    }

    MSG msg = {};

    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    // program cleanup
    Shell_NotifyIconA(NIM_DELETE, &nid);
    if (nid.hIcon) {
        DestroyIcon(nid.hIcon);
    }

    for (int i = 0; i < MAX_SOUNDS; i++) {
        ma_sound_uninit(&sound_instances[i]);
    }
    ma_engine_uninit(&engine);

    UnhookWindowsHookEx(keyboard_hook);

    return 0;
}


LRESULT CALLBACK WindowProc(HWND hwnd, UINT u_msg, WPARAM w_param, LPARAM l_param) {
    if (u_msg == WM_TRAYICON && l_param == WM_RBUTTONUP) {
        POINT cursor;
        GetCursorPos(&cursor);

        RefreshSoundList();

        HMENU sounds_menu = CreatePopupMenu();
        for (size_t i = 0; i < sounds.size(); i++) {
            UINT flags = MF_STRING | (sounds[i].filepath == current_sound_path ? MF_CHECKED : 0);
            AppendMenuA(sounds_menu, flags, SOUND_ID_BASE + static_cast<UINT>(i), sounds[i].display_name.c_str());
        }

        if (sounds.empty()) {
            AppendMenuA(sounds_menu, MF_STRING | MF_GRAYED, 0, "(No sounds found)");
        }


        HMENU main_menu = CreatePopupMenu();
        AppendMenuA(main_menu, MF_POPUP, (UINT_PTR)sounds_menu, "Sounds");
        AppendMenuA(main_menu, MF_STRING, EDIT_OK, "Set volume %");
        AppendMenuA(main_menu, MF_SEPARATOR, 0, NULL);
        AppendMenuA(main_menu, MF_STRING, MENU_EXIT, "Exit");

        SetForegroundWindow(hwnd); // fixes a bug where the menu would break when closing
        int cmd = TrackPopupMenu(main_menu, TPM_RETURNCMD | TPM_NONOTIFY, cursor.x, cursor.y, 0, hwnd, NULL);
        PostMessage(hwnd, WM_NULL, 0, 0);
        DestroyMenu(main_menu);

        if (cmd >= SOUND_ID_BASE && cmd <= SOUND_ID_BASE + static_cast<int>(sounds.size() - 1)) {
            int index = cmd - SOUND_ID_BASE;
            if (ChangeSound(sounds[index].filepath) == 0) {
                current_sound_path = sounds[index].filepath;
            }
        } else if (cmd == EDIT_OK) {
            ShowVolumeInput(hwnd);
        } else if (cmd == MENU_EXIT) {
            PostQuitMessage(0);
        }

        return 0;
    }

    if (u_msg == WM_COMMAND && LOWORD(w_param) == SET_VOL && hwnd == g_input_win) {
        char buffer[16];
        GetWindowTextA(g_edit_box, buffer, sizeof(buffer));

        int value = std::atoi(buffer);
        if (value < 0) value = 0;
        if (value > 100) value = 100;

        current_volume = value;
        ma_engine_set_volume(&engine, current_volume / 100.0f);
        DestroyWindow(g_input_win);
        return 0;
    }

    if (u_msg == WM_DESTROY && hwnd == g_input_win) {
        g_input_win = NULL;
        g_edit_box = NULL;
        return 0;
    }

    return DefWindowProc(hwnd, u_msg, w_param, l_param);
}

LRESULT CALLBACK KeyboardProc(int n_code, WPARAM w_param, LPARAM l_param) {
    if (n_code == HC_ACTION) {
        KBDLLHOOKSTRUCT* kb = (KBDLLHOOKSTRUCT*)l_param;
        DWORD vk = kb -> vkCode;

        if (vk < 256) {
            if (w_param == WM_KEYDOWN || w_param == WM_SYSKEYDOWN) {
                if (!key_down[vk]) {
                    PlayKeySound(vk);
                }
                key_down[vk] = true;
            } else if (w_param == WM_KEYUP || w_param == WM_SYSKEYUP) {
                key_down[vk] = false;
            }
        }
    }

    return CallNextHookEx(NULL, n_code, w_param, l_param);
}

int ChangeSound(const std::string path) {
    if (!std::filesystem::exists(path)) {
        std::cerr << "Sound file not found: " << path;
        return -1;
    }

    for (int i = 0; i < MAX_SOUNDS; i++) {
        ma_sound_uninit(&sound_instances[i]);
    }

    ma_result result = ma_sound_init_from_file(
        &engine, 
        path.c_str(), 
        MA_SOUND_FLAG_DECODE, 
        NULL, NULL, &sound_instances[0]
    );
    if (result != MA_SUCCESS) {
        std::cerr << "Failed to load sound!\n";
        return -1;
    }

    for (int i = 1; i < MAX_SOUNDS; i++) {
        ma_sound_init_copy(&engine, &sound_instances[0], 0, NULL, &sound_instances[i]);
    }

    return 0;
}

void PlayKeySound(const int key) {
    float pitch_subtraction = 0.0f;
    switch (key)
    {
        case VK_SPACE:
            pitch_subtraction = 0.3f;
            break;
        case VK_TAB:
            pitch_subtraction = 0.2f;
            break;
        case VK_CAPITAL:
            pitch_subtraction = 0.2f;
            break;
        case VK_LSHIFT:
            pitch_subtraction = 0.25f;
            break;
        case VK_RSHIFT:
            pitch_subtraction = 0.25f;
            break;
        case VK_BACK:
            pitch_subtraction = 0.2f;
            break;
        
        default:
            break;
    }

    // sound pos to 0 and play sound
    ma_sound *current_sound = &sound_instances[next_sound];
    next_sound = (next_sound + 1) % MAX_SOUNDS;

    ma_sound_seek_to_pcm_frame(current_sound, 0);
    ma_sound_set_pitch(current_sound, random_pitch(gen) - pitch_subtraction);
    ma_sound_start(current_sound);
}

void ShowVolumeInput(HWND parent) {
    if (g_input_win) {
        SetForegroundWindow(g_input_win);
        return;
    }

    HINSTANCE h_inst = GetModuleHandle(NULL);
    static bool registered = false;
    if (!registered) {
        WNDCLASSA wc = {};
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = h_inst;
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = "VolumeInputBox";
        RegisterClassA(&wc);
        registered = true;
    }

    POINT cursor;
    GetCursorPos(&cursor);

    g_input_win = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        "VolumeInputBox", 
        "Volume (0-100)",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        cursor.x - 100, cursor.y - 90, 200, 95,
        parent, 
        NULL, 
        h_inst, 
        NULL
    );

    g_edit_box = CreateWindowExA(
        WS_EX_CLIENTEDGE, 
        "EDIT", 
        std::to_string(current_volume).c_str(),
        WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL,
        12, 14, 95, 24,
        g_input_win, 
        (HMENU)EDIT_OK, 
        h_inst, 
        NULL
    );

    CreateWindowExA(
        0, 
        "BUTTON", 
        "OK",
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        115, 14, 60, 24,
        g_input_win, 
        (HMENU)SET_VOL,
        h_inst, 
        NULL
    );

    SetFocus(g_edit_box);
    SendMessage(g_edit_box, EM_SETSEL, 0, -1);
}

void RefreshSoundList() {
    sounds.clear();
    std::filesystem::path folder = "sounds";
    if (!std::filesystem::exists(folder)) return;

    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (!entry.is_regular_file()) continue;

        std::string ext = entry.path().extension().string();
        for (char &c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        if (ext == ".mp3") {
            sounds.push_back({
                entry.path().string(),
                entry.path().stem().string()
        });
        } else {
            std::cerr << "Only mp3 files are accepted!";
        }
    }
}