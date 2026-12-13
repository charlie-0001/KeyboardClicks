#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#include <functional>
#include <windows.h>
#include <random>
#include <filesystem>
#include <unordered_map>
#include <iostream>

#define WM_TRAYICON (WM_USER +1)
#define ID_TRAY_ICON 1001

#define MENU_EXIT 2999
#define VOL_100 2100
#define VOL_75 2075
#define VOL_50 2050
#define VOL_25 2025
#define VOL_0 2000

#define CLICK_1 3001
#define CLICK_2 3002
#define CLICK_3 3003
#define CLICK_4 3004
#define CLICK_5 3005
#define CLICK_6 3006
#define CLICK_7 3007


LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK KeyboardProc(int n_code, WPARAM w_param, LPARAM l_param);
int ChangeSound(const std::string path);
void PlayKeySound(int key);

const int MAX_SOUNDS = 25;
int next_sound = 0;
ma_sound sound_instances[MAX_SOUNDS];
ma_engine engine;
int current_volume = 100;
int current_sound = 1;
bool key_down[256];

const float MIN_RAND_PITCH = 0.925f;
const float MAX_RAND_PITCH = 1.075f;
std::random_device random_device;
std::mt19937 gen(random_device());
std::uniform_real_distribution<float> random_pitch(MIN_RAND_PITCH, MAX_RAND_PITCH);

std::unordered_map<int, std::string> sounds = {
    {1, "sounds\\creamy_1.mp3"},
    {2, "sounds\\creamy_2.mp3"},
    {3, "sounds\\creamy_3.mp3"},
    {4, "sounds\\thocky.mp3"},
    {5, "sounds\\mechanical_1.mp3"},
    {6, "sounds\\mechanical_2.mp3"},
    {7, "sounds\\burger.mp3"},
};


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

    // init sound engine
    if (ma_engine_init(NULL, &engine) != MA_SUCCESS) {
        std::cerr << "Failed to initialize miniaudio engine!";
        return -1;
    }

    // load sounds
    ma_result result = ma_sound_init_from_file(&engine, 
        "sounds\\creamy_1.mp3", 
        MA_SOUND_FLAG_DECODE, 
        NULL, 
        NULL, 
        &sound_instances[0]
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

        HMENU vol_menu = CreatePopupMenu();
        AppendMenuA(vol_menu, MF_STRING | (current_volume == 100 ? MF_CHECKED : 0), VOL_100, "100%"); // MF_CHECKED draws a checkmark next to the menu bar if the ternary is true 
        AppendMenuA(vol_menu, MF_STRING | (current_volume == 75  ? MF_CHECKED : 0), VOL_75,  "75%");
        AppendMenuA(vol_menu, MF_STRING | (current_volume == 50  ? MF_CHECKED : 0), VOL_50,  "50%");
        AppendMenuA(vol_menu, MF_STRING | (current_volume == 25  ? MF_CHECKED : 0), VOL_25,  "25%");
        AppendMenuA(vol_menu, MF_SEPARATOR, 0, NULL);
        AppendMenuA(vol_menu, MF_STRING | (current_volume == 0   ? MF_CHECKED : 0), VOL_0, "Mute");

        HMENU sounds_menu = CreatePopupMenu();
        AppendMenuA(sounds_menu, MF_STRING | (current_sound == 1 ? MF_CHECKED : 0), CLICK_1, "Creamy 1");
        AppendMenuA(sounds_menu, MF_STRING | (current_sound == 2 ? MF_CHECKED : 0), CLICK_2, "Creamy 2");
        AppendMenuA(sounds_menu, MF_STRING | (current_sound == 3 ? MF_CHECKED : 0), CLICK_3, "Creamy 3");
        AppendMenuA(sounds_menu, MF_STRING | (current_sound == 4 ? MF_CHECKED : 0), CLICK_4, "Thocky 1");
        AppendMenuA(sounds_menu, MF_STRING | (current_sound == 5 ? MF_CHECKED : 0), CLICK_5, "Mechanical 1");
        AppendMenuA(sounds_menu, MF_STRING | (current_sound == 6 ? MF_CHECKED : 0), CLICK_6, "Mechanical 2");
        AppendMenuA(sounds_menu, MF_STRING | (current_sound == 7 ? MF_CHECKED : 0), CLICK_7, "Burger");


        HMENU main_menu = CreatePopupMenu();
        AppendMenuA(main_menu, MF_POPUP, (UINT_PTR)vol_menu, "Volume");
        AppendMenuA(main_menu, MF_POPUP, (UINT_PTR)sounds_menu, "Sounds");
        AppendMenuA(main_menu, MF_SEPARATOR, 0, NULL);
        AppendMenuA(main_menu, MF_STRING, MENU_EXIT, "Exit");

        SetForegroundWindow(hwnd); // fixes a bug where the menu would break when closing
        int cmd = TrackPopupMenu(main_menu, TPM_RETURNCMD | TPM_NONOTIFY, cursor.x, cursor.y, 0, hwnd, NULL);
        PostMessage(hwnd, WM_NULL, 0, 0);
        DestroyMenu(main_menu);

        if (cmd >= VOL_0 && cmd <= VOL_100) {
            current_volume = cmd - VOL_0; // converts ID (such as 2075) directly to 75
            ma_engine_set_volume(&engine, current_volume / 100.0f);
        } else if (cmd >= CLICK_1 && cmd <= CLICK_7) {
            int selected = cmd - CLICK_1 + 1;
            if (ChangeSound(sounds[selected]) == 0) {
                current_sound = selected;
            }
        } else if (cmd == MENU_EXIT) {
            PostQuitMessage(0);
        }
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

void PlayKeySound(int key) {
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