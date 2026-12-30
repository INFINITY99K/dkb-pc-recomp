// Hardware-accelerated Direct2D + DirectWrite WinUI 3 / Fluent Design 2 pre-launch settings menu for Windows.
// Engineered for locked monitor-refresh animations (zero per-frame allocations, cached gradient brushes and text
// metrics, VSync-paced PeekMessage loop, fractional trackpad scrolling, hardware D2D1 render target) with warm
// obsidian & gold Donkey Kong Bananza styling. Runs before rt_boot() and frees everything before gameplay begins.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "cfg.h"
#include "host.h"
#include "launcher.h"
#include "platform/platform.h"
}

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif

static const IID kIID_ID2D1Factory =
    {0x06152247, 0x6f50, 0x465a, {0x92, 0x45, 0x11, 0x8b, 0xfd, 0x3b, 0x60, 0x07}};
static const IID kIID_IDWriteFactory =
    {0xb859ee5a, 0xd838, 0x4b5b, {0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48}};
static const CLSID kCLSID_WICImagingFactory =
    {0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}};
static const IID kIID_IWICImagingFactory =
    {0xec5ec8a9, 0xc395, 0x4314, {0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70}};
static const GUID kWICPixelFormat32bppPBGRA =
    {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x10}};

using PfnD2D1CreateFactory = HRESULT(WINAPI *)(D2D1_FACTORY_TYPE, REFIID, const D2D1_FACTORY_OPTIONS *, void **);
using PfnDWriteCreateFactory = HRESULT(WINAPI *)(DWRITE_FACTORY_TYPE, REFIID, IUnknown **);

template <typename T>
static void safe_release(T *&p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

static inline D2D1_COLOR_F hex_col(uint32_t rgb, float a = 1.0f) {
    return D2D1::ColorF(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a);
}

static inline D2D1_COLOR_F lerp_col(uint32_t c0, uint32_t c1, float t, float a = 1.0f) {
    t = std::clamp(t, 0.0f, 1.0f);
    float r0 = ((c0 >> 16) & 0xFF) / 255.0f, g0 = ((c0 >> 8) & 0xFF) / 255.0f, b0 = (c0 & 0xFF) / 255.0f;
    float r1 = ((c1 >> 16) & 0xFF) / 255.0f, g1 = ((c1 >> 8) & 0xFF) / 255.0f, b1 = (c1 & 0xFF) / 255.0f;
    return D2D1::ColorF(r0 + (r1 - r0) * t, g0 + (g1 - g0) * t, b0 + (b1 - b0) * t, a);
}

static inline float ease_out_cubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}

static inline float damp(float cur, float target, float speed, float dt) {
    float k = 1.0f - std::exp(-speed * dt);
    float v = cur + (target - cur) * k;
    return (std::fabs(v - target) < 0.002f) ? target : v;
}

// ---- DK Bananza × WinUI 3 Dark Palette
static constexpr uint32_t C_CANVAS        = 0x17161A;
static constexpr uint32_t C_NAV_BG        = 0x121115;
static constexpr uint32_t C_FOOTER_BG     = 0x111014;
static constexpr uint32_t C_CARD          = 0x212025;
static constexpr uint32_t C_CARD_HOV      = 0x29262F;
static constexpr uint32_t C_CARD_SEL      = 0x2B2731;
static constexpr uint32_t C_CARD_DIS      = 0x1B1A1E;
static constexpr uint32_t C_CARD_STROKE   = 0x302D36;
static constexpr uint32_t C_CARD_STROKE_H = 0x4C4438;
static constexpr uint32_t C_CTRL          = 0x2E2B34;
static constexpr uint32_t C_CTRL_HOV      = 0x3A3642;
static constexpr uint32_t C_CTRL_STROKE   = 0x44404C;
static constexpr uint32_t C_CTRL_BEVEL    = 0x585263;
static constexpr uint32_t C_FLYOUT_BG     = 0x25232A;
static constexpr uint32_t C_FLYOUT_HOV    = 0x34303B;
static constexpr uint32_t C_FLYOUT_STROKE = 0x494452;
static constexpr uint32_t C_DIVIDER       = 0x26242B;
static constexpr uint32_t C_NAV_HOV       = 0x1E1C23;
static constexpr uint32_t C_NAV_SEL       = 0x242129;
static constexpr uint32_t C_GOLD          = 0xF5C230;
static constexpr uint32_t C_GOLD_BRIGHT   = 0xFFDC5C;
static constexpr uint32_t C_GOLD_DEEP     = 0xD99614;
static constexpr uint32_t C_GOLD_DARK     = 0x1A1304;
static constexpr uint32_t C_EMERALD       = 0x4ADE80;
static constexpr uint32_t C_TEXT          = 0xFAF8F5;
static constexpr uint32_t C_TEXT_SUB      = 0xCCC7BF;
static constexpr uint32_t C_TEXT_MUTED    = 0x918D86;
static constexpr uint32_t C_TEXT_DIS      = 0x615D5A;
static constexpr uint32_t C_TOGGLE_STROKE = 0x8F8A82;
static constexpr uint32_t C_TOGGLE_KNOB   = 0xE2DDD4;
static constexpr uint32_t C_OK_BG         = 0x152B21;
static constexpr uint32_t C_OK_STROKE     = 0x25503A;
static constexpr uint32_t C_OK_TEXT       = 0x5CE68E;
static constexpr uint32_t C_WARN_BG       = 0x332712;
static constexpr uint32_t C_WARN_STROKE   = 0x5E451D;
static constexpr uint32_t C_WARN_TEXT     = 0xFFD84D;
static constexpr uint32_t C_INFO_BG       = 0x1D2838;
static constexpr uint32_t C_INFO_TEXT     = 0x89C8FF;
static constexpr uint32_t C_MISS_BG       = 0x242228;
static constexpr uint32_t C_MISS_TEXT     = 0x85807D;

// ---- DIP Layout Geometry (96 DPI logical units)
static constexpr float W_LOG         = 1000.0f;
static constexpr float H_LOG         = 668.0f;
static constexpr float NAV_W         = 240.0f;
static constexpr float FOOTER_H      = 68.0f;
static constexpr float BODY_H        = H_LOG - FOOTER_H;
static constexpr float PAGE_HEAD_H   = 96.0f;
static constexpr float GFX_BANNER_H  = 46.0f;
static constexpr float CARD_H        = 60.0f;
static constexpr float CARD_GAP      = 7.0f;
static constexpr float CARD_STEP     = CARD_H + CARD_GAP;
static constexpr float FLYOUT_ITEM_H = 34.0f;
static constexpr int MAX_CHOICES     = 16;
static constexpr int MAX_ROWS        = 64;
static constexpr int NUM_MOTES       = 14;

enum TabId {
    TAB_DISPLAY = 0,
    TAB_GRAPHICS,
    TAB_PERFORMANCE,
    TAB_CONTROLS,
    TAB_GAME,
    TAB_COUNT
};

static const char *const kTabNames[TAB_COUNT] = {
    "Display",
    "Graphics",
    "Performance",
    "Controls & Audio",
    "Game",
};

static const char *const kTabSubtitles[TAB_COUNT] = {
    "Resolution, window mode, frame rate cap and output pacing",
    "Upscaling, anti-aliasing, shadows and low-latency features",
    "Verified CPU, Vulkan replay and memory optimizations — all tuned ON",
    "Audio mix, controller layout, button prompts, rumble and mouse look",
    "Language, console mode, HUD visibility and startup options",
};

static const wchar_t kTabGlyphs[TAB_COUNT][2] = {
    {0xE7F4, 0},  // TVMonitor
    {0xE9E9, 0},  // Equalizer / Sliders
    {0xE945, 0},  // LightningBolt
    {0xE7FC, 0},  // Gamepad
    {0xE774, 0},  // Globe
};
static const wchar_t kGlyphChevronDown[2] = {0xE70D, 0};
static const wchar_t kGlyphCheck[2]       = {0xE73E, 0};
static const wchar_t kGlyphPlay[2]        = {0xE768, 0};

struct Capabilities {
    int has_dlss;
    int has_dlss_dll;
    int has_fsr3;
    int has_fsr4;
    int has_xess;
    int has_dlssg;
    int has_reflex2;
    int is_nvidia;
    int is_amd;
    char gpu_name[128];
};

enum RowKind { ROW_TOGGLE = 0, ROW_CHOICE = 1 };

struct Row {
    TabId tab;
    RowKind kind;
    const char *key;
    const char *label;
    const char *desc;
    int empty_is_auto;
    int nchoices;
    const char *vals[MAX_CHOICES];
    const char *labels[MAX_CHOICES];

    char initial[64];
    char current[64];
    char custom_val[64];
    char custom_lbl[80];
    int choice_idx;
    int from_env;
    int disabled;
    char badge_text[40];
    int badge_kind;
    char override_desc[160];
    int dirty;

    // Pre-measured text widths (DIPs) — zero CreateTextLayout calls per frame!
    float title_w;
    float badge_w;
    wchar_t wlabel[96];
    wchar_t wdesc[192];
    wchar_t wbadge[48];
    wchar_t wlabels[MAX_CHOICES][64];

    // Smooth per-row animation state
    float toggle_anim;
    float hover_anim;
};

struct RowSpec {
    TabId tab;
    RowKind kind;
    const char *key, *label, *desc;
    int empty_is_auto;
    int nchoices;
    const char *vals[MAX_CHOICES];
    const char *labels[MAX_CHOICES];
};

static const RowSpec kRowSpecs[] = {
    // ---- Display
    {TAB_DISPLAY, ROW_CHOICE, "OUTPUT_RES", "Render resolution",
     "Internal game canvas and HUD resolution (16:9 scales cleanly)",
     0, 8,
     {"1280x720", "1600x900", "1920x1080", "2560x1080", "2560x1440", "2880x1620", "3440x1440", "3840x2160"},
     {"1280 x 720 (720p)", "1600 x 900 (900p)", "1920 x 1080 (1080p)", "2560 x 1080 (21:9)",
      "2560 x 1440 (1440p)", "2880 x 1620 (1620p)", "3440 x 1440 (21:9)", "3840 x 2160 (4K)"}},
    {TAB_DISPLAY, ROW_CHOICE, "SCENE_RES", "3D scene resolution",
     "Full renders native 100%; Auto lets the upscaler pick the ratio",
     0, 2, {"auto", "full"}, {"Auto (Game / Upscaler)", "Full (Native 100%)"}},
    {TAB_DISPLAY, ROW_CHOICE, "WINDOW_MODE", "Window mode",
     "Borderless fills the monitor with instant Alt-Tab",
     0, 3, {"windowed", "borderless", "fullscreen"}, {"Windowed", "Borderless", "Fullscreen"}},
    {TAB_DISPLAY, ROW_CHOICE, "VK_PRESENT", "VSync / present mode",
     "Mailbox avoids tearing; FIFO is VSync; Immediate is unlocked",
     0, 3, {"mailbox", "fifo", "immediate"}, {"Mailbox (Low-Latency)", "VSync (FIFO)", "Immediate (Unlocked)"}},
    {TAB_DISPLAY, ROW_CHOICE, "FPS_LIMIT", "Frame rate limit",
     "Above 60 FPS or Unlimited needs Real-time frame step enabled",
     0, 10,
     {"30", "40", "45", "60", "90", "120", "144", "240", "display", "unlimited"},
     {"30 FPS", "40 FPS", "45 FPS", "60 FPS", "90 FPS", "120 FPS", "144 FPS", "240 FPS", "Monitor Refresh", "Unlimited"}},
    {TAB_DISPLAY, ROW_TOGGLE, "REALTIME", "Real-time frame step",
     "Ties simulation speed to clock time (required above 60 FPS)",
     0, 0, {}, {}},
    {TAB_DISPLAY, ROW_TOGGLE, "HDR", "HDR output",
     "Enables HDR swapchain on HDR-capable displays (experimental)",
     0, 0, {}, {}},
    {TAB_DISPLAY, ROW_TOGGLE, "ULTRAWIDE", "Ultrawide support",
     "Expands camera FOV and adapts HUD framing for 21:9 / 32:9",
     0, 0, {}, {}},
    {TAB_DISPLAY, ROW_CHOICE, "PERF_OVERLAY", "Performance overlay",
     "Shows FPS and frame-time telemetry (F10 cycles in-game)",
     0, 5, {"off", "fps", "full", "breakdown", "counter"},
     {"Off", "FPS Only", "Full Stats", "Frame Breakdown", "Large Counter"}},

    // ---- Graphics
    {TAB_GRAPHICS, ROW_CHOICE, "UPSCALER", "Upscaling method",
     "Only available upscalers appear; add DLLs beside dkb.exe to unlock",
     0, 2, {"fsr", "fsr3"}, {"Game Built-in (FSR)", "AMD FSR 3.1 (Built-in)"}},
    {TAB_GRAPHICS, ROW_CHOICE, "DLSS_MODE", "Upscaler quality mode",
     "3D input scale when 3D scene resolution is set to Auto",
     0, 6, {"auto", "dlaa", "quality", "balanced", "performance", "ultra_performance"},
     {"Auto", "DLAA / Native AA", "Quality", "Balanced", "Performance", "Ultra Performance"}},
    {TAB_GRAPHICS, ROW_CHOICE, "WINDOW_FILTER", "Window scaling filter",
     "Filter applied when output resolution differs from window size",
     0, 4, {"fsr1", "linear", "catmull_rom", "lanczos"},
     {"AMD FSR 1", "Bilinear", "Catmull-Rom", "Lanczos"}},
    {TAB_GRAPHICS, ROW_CHOICE, "SHARPNESS", "Image sharpness",
     "Post-scale sharpening intensity (0% = off, 80% = default)",
     0, 11, {"0", "10", "20", "30", "40", "50", "60", "70", "80", "90", "100"},
     {"0%", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"}},
    {TAB_GRAPHICS, ROW_CHOICE, "SMAA", "Anti-aliasing (SMAA)",
     "Additional post-process edge smoothing on the final image",
     0, 5, {"off", "fxaa", "low", "medium", "high"},
     {"Off", "FXAA", "SMAA Low", "SMAA Medium", "SMAA High"}},
    {TAB_GRAPHICS, ROW_CHOICE, "AO", "Ambient occlusion (GTAO)",
     "Screen-space contact shadows for deeper geometry shading",
     0, 3, {"off", "medium", "high"}, {"Off", "Medium", "High"}},
    {TAB_GRAPHICS, ROW_TOGGLE, "SHADOW_HIGH", "High-resolution shadows",
     "Doubles sun shadow map resolution (higher VRAM and GPU cost)",
     0, 0, {}, {}},
    {TAB_GRAPHICS, ROW_TOGGLE, "SHADOW_FAR", "Extended shadow distance",
     "Doubles the sun shadow far cascade distance to 700 m",
     0, 0, {}, {}},
    {TAB_GRAPHICS, ROW_CHOICE, "DRAW_DISTANCE", "Decoration draw distance",
     "Procedural foliage and prop clip distance (100% = stock)",
     0, 8, {"50", "75", "100", "125", "150", "200", "300", "400"},
     {"50%", "75%", "100% (Stock)", "125%", "150%", "200%", "300%", "400%"}},
    {TAB_GRAPHICS, ROW_CHOICE, "FRAME_GEN", "Frame generation",
     "Experimental frame interpolation to multiply smoothness",
     0, 5, {"off", "auto", "2x", "3x", "4x"}, {"Off", "Auto", "2x", "3x", "4x"}},
    {TAB_GRAPHICS, ROW_CHOICE, "REFLEX", "NVIDIA Reflex",
     "Cuts render queue latency on NVIDIA GPUs",
     0, 3, {"0", "1", "2"}, {"Off", "On", "On + Boost"}},
    {TAB_GRAPHICS, ROW_TOGGLE, "ANTILAG", "AMD Anti-Lag 2",
     "Reduces input latency on supported AMD Radeon GPUs",
     0, 0, {}, {}},

    // ---- Performance
    {TAB_PERFORMANCE, ROW_TOGGLE, "REPLAY_ASYNC", "Async GPU replay thread",
     "Overlaps Vulkan replay with guest CPU on a dedicated thread",
     0, 0, {}, {}},
    {TAB_PERFORMANCE, ROW_CHOICE, "REPLAY_THREADS", "Parallel replay threads",
     "Workers recording draw passes (Auto = 6; 8 ideal on 8C/16T)",
     1, 9, {"", "0", "2", "3", "4", "6", "8", "12", "16"},
     {"Auto", "Off (0)", "2 Threads", "3 Threads", "4 Threads", "6 Threads", "8 Threads", "12 Threads", "16 Threads"}},
    {TAB_PERFORMANCE, ROW_CHOICE, "PAR_SLICE_MIN", "Min draws per slice",
     "Minimum draws per worker slice during heavy particle bursts",
     0, 6, {"48", "64", "96", "128", "192", "256"},
     {"48 Draws", "64 Draws", "96 Draws (Default)", "128 Draws", "192 Draws", "256 Draws"}},
    {TAB_PERFORMANCE, ROW_CHOICE, "REC_BATCH", "Recorder ring batching",
     "Batches packet publishes to cut cross-thread cache traffic",
     0, 6, {"0", "4", "8", "16", "32", "64"},
     {"Off (0)", "4 Packets", "8 Packets", "16 Packets (Default)", "32 Packets", "64 Packets"}},
    {TAB_PERFORMANCE, ROW_CHOICE, "CS_BARRIER", "Compute barrier mode",
     "Game Barriers skips redundant full compute barriers (~1.3 ms win)",
     0, 3, {"game", "1", "0"},
     {"Game Barriers (Fastest)", "Compute Barriers", "Full Barriers (Safe)"}},
    {TAB_PERFORMANCE, ROW_TOGGLE, "USNAP_OPT", "Uniform snapshot fast path",
     "Dedup cache, radix sort and WC copies for uniform snapshots",
     0, 0, {}, {}},
    {TAB_PERFORMANCE, ROW_TOGGLE, "NX2_READ_NOWAIT", "Deferred guest texture reads",
     "Eliminates blocking GPU readback stalls during destruction",
     0, 0, {}, {}},
    {TAB_PERFORMANCE, ROW_TOGGLE, "WB_AHEAD", "Ahead-of-read write-back",
     "Copies CPU-read render targets behind their writer submission",
     0, 0, {}, {}},
    {TAB_PERFORMANCE, ROW_TOGGLE, "SCHED_HANDOFF", "Directed core hand-off",
     "Passes virtual cores directly to waiting threads at SVC return",
     0, 0, {}, {}},
    {TAB_PERFORMANCE, ROW_TOGGLE, "TIMER_1MS", "1 ms Windows timer",
     "Raises Windows timer resolution to 1 ms for tighter pacing",
     0, 0, {}, {}},

    // ---- Controls & Audio
    {TAB_CONTROLS, ROW_CHOICE, "VOLUME", "Master volume",
     "Overall game audio output level",
     0, 11, {"0", "10", "20", "30", "40", "50", "60", "70", "80", "90", "100"},
     {"Muted (0%)", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"}},
    {TAB_CONTROLS, ROW_CHOICE, "MUSIC_VOLUME", "Music volume",
     "Background music level relative to sound effects",
     0, 11, {"0", "10", "20", "30", "40", "50", "60", "70", "80", "90", "100"},
     {"Muted (0%)", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"}},
    {TAB_CONTROLS, ROW_CHOICE, "AUDIO_CHANNELS", "Audio channels",
     "Speaker layout (Auto matches your Windows audio output)",
     0, 3, {"auto", "stereo", "5.1"}, {"Auto", "Stereo (2.0)", "Surround (5.1)"}},
    {TAB_CONTROLS, ROW_CHOICE, "PAD_LAYOUT", "Controller layout",
     "Maps face buttons for Nintendo or Xbox controllers",
     0, 4, {"auto", "nintendo", "xbox", "xbox_prompts"},
     {"Auto", "Nintendo", "Xbox", "Xbox + Prompts"}},
    {TAB_CONTROLS, ROW_CHOICE, "PAD_PROMPTS", "Button prompt icons",
     "Controller icon style shown in HUD and tutorials",
     0, 6, {"auto", "switch", "nintendo", "xbox", "playstation", "keyboard"},
     {"Auto", "Switch", "Nintendo", "Xbox", "PlayStation", "Keyboard"}},
    {TAB_CONTROLS, ROW_TOGGLE, "MOTION", "Motion / gyro controls",
     "Enables controller gyroscope aiming and motion gestures",
     0, 0, {}, {}},
    {TAB_CONTROLS, ROW_CHOICE, "RUMBLE_STRENGTH", "Rumble strength",
     "Controller vibration intensity (0% = off, 130% = default)",
     0, 8, {"0", "50", "80", "100", "130", "160", "200", "250"},
     {"Off (0%)", "50%", "80%", "100%", "130% (Default)", "160%", "200%", "250%"}},
    {TAB_CONTROLS, ROW_TOGGLE, "MOUSE_CAMERA", "Mouse camera look",
     "Controls the camera with the mouse on keyboard",
     0, 0, {}, {}},
    {TAB_CONTROLS, ROW_CHOICE, "MOUSE_SENS", "Mouse sensitivity",
     "Camera rotation multiplier for mouse camera look",
     0, 7, {"0.5", "1", "1.5", "2", "3", "4", "5"},
     {"0.5x", "1.0x (Default)", "1.5x", "2.0x", "3.0x", "4.0x", "5.0x"}},
    {TAB_CONTROLS, ROW_TOGGLE, "PAD_BACKGROUND", "Background gamepad input",
     "Accepts controller input even when unfocused",
     0, 0, {}, {}},

    // ---- Game
    {TAB_GAME, ROW_CHOICE, "LANG", "Game language",
     "In-game text and voice language (Auto follows Windows locale)",
     1, 12, {"", "en-US", "en-GB", "ja", "fr", "de", "es", "it", "nl", "pt-BR", "ko", "zh-CN"},
     {"Auto (System)", "English (US)", "English (UK)", "Japanese", "French", "German", "Spanish", "Italian",
      "Dutch", "Portuguese (BR)", "Korean", "Chinese (Simplified)"}},
    {TAB_GAME, ROW_CHOICE, "OPERATION_MODE", "Console mode",
     "Docked uses full clocks; Handheld mimics portable Switch mode",
     0, 2, {"docked", "handheld"}, {"Docked", "Handheld"}},
    {TAB_GAME, ROW_TOGGLE, "HUD_MINIMAL", "Minimal HUD",
     "Hides non-essential HUD counters (gold, chips, balloons)",
     0, 0, {}, {}},
    {TAB_GAME, ROW_CHOICE, "HUD_COUNTERS", "HUD counters",
     "Show collectible counters always, dynamically, or hidden",
     0, 3, {"shown", "dynamic", "hidden"}, {"Always Shown", "Dynamic", "Hidden"}},
    {TAB_GAME, ROW_CHOICE, "HUD_OBJECTIVE", "HUD objective",
     "Visibility mode for the on-screen objective banner",
     0, 3, {"shown", "dynamic", "hidden"}, {"Always Shown", "Dynamic", "Hidden"}},
    {TAB_GAME, ROW_CHOICE, "HUD_HEARTS", "HUD hearts",
     "Visibility mode for the health hearts display",
     0, 3, {"shown", "dynamic", "hidden"}, {"Always Shown", "Dynamic", "Hidden"}},
    {TAB_GAME, ROW_CHOICE, "MENU_THEME", "In-game F1 menu theme",
     "Visual theme of the in-game overlay menu",
     0, 2, {"dk", "classic"}, {"Donkey Kong", "Classic"}},
    {TAB_GAME, ROW_CHOICE, "SPLASH", "Startup splash screen",
     "Off skips straight to the game (default)",
     0, 4, {"0", "1", "2", "3"},
     {"Off (Instant Boot)", "Canyon Sunrise", "Underground Cavern", "Jungle Dawn"}},
    {TAB_GAME, ROW_TOGGLE, "CONSOLE", "Show debug console window",
     "Off by default (logs always write to logs/dkb.log)",
     0, 0, {}, {}},
};

static constexpr int kNumRowSpecs = (int)(sizeof kRowSpecs / sizeof *kRowSpecs);

enum HitKind {
    HIT_NONE = 0,
    HIT_TAB,
    HIT_ROW_BODY,
    HIT_ROW_CTRL,
    HIT_FLYOUT_ITEM,
    HIT_SKIP_CHK,
    HIT_BTN_RESET,
    HIT_BTN_QUIT,
    HIT_BTN_PLAY,
};

struct Mote {
    float x, y;
    float vy;
    float size;
    float phase;
    float alpha;
};

struct CapChip {
    wchar_t text[64];
    float width;
    int avail;
};

struct CachedRes {
    ID2D1SolidColorBrush *solid = nullptr;
    ID2D1RadialGradientBrush *glow_gold = nullptr;      // unit circle (0,0, r=1) — transformed per draw!
    ID2D1RadialGradientBrush *glow_teal = nullptr;      // unit circle (0,0, r=1)
    ID2D1RadialGradientBrush *glow_emerald = nullptr;   // unit circle (0,0, r=1)
    ID2D1LinearGradientBrush *br_play = nullptr;        // play button gradient
    ID2D1LinearGradientBrush *br_play_hov = nullptr;    // play button hover gradient
    ID2D1LinearGradientBrush *br_sheen = nullptr;       // moving sheen stripe (x: -28..28)
    ID2D1Bitmap *icon_bmp = nullptr;                    // embedded dkb.ico 256x256 golden banana

    void release() {
        safe_release(solid);
        safe_release(glow_gold);
        safe_release(glow_teal);
        safe_release(glow_emerald);
        safe_release(br_play);
        safe_release(br_play_hov);
        safe_release(br_sheen);
        safe_release(icon_bmp);
    }
};

struct Launcher {
    HWND hwnd = nullptr;
    float dpi = 96.0f;
    HMODULE mod_d2d = nullptr;
    HMODULE mod_dw  = nullptr;
    ID2D1Factory *d2d = nullptr;
    IDWriteFactory *dw = nullptr;
    ID2D1HwndRenderTarget *hrt = nullptr;
    CachedRes res{};

    IDWriteTextFormat *tf_page     = nullptr;
    IDWriteTextFormat *tf_brand    = nullptr;
    IDWriteTextFormat *tf_mono     = nullptr;
    IDWriteTextFormat *tf_nav      = nullptr;
    IDWriteTextFormat *tf_card_t   = nullptr;
    IDWriteTextFormat *tf_card_s   = nullptr;
    IDWriteTextFormat *tf_val      = nullptr;
    IDWriteTextFormat *tf_pill     = nullptr;
    IDWriteTextFormat *tf_pill_cap = nullptr;
    IDWriteTextFormat *tf_btn      = nullptr;
    IDWriteTextFormat *tf_icon     = nullptr;
    IDWriteTextFormat *tf_icon_s   = nullptr;

    // Pre-widened static strings & cached widths
    wchar_t w_brand[64]{};
    wchar_t w_edition[64]{};
    wchar_t w_mono[8]{};
    wchar_t w_vpill[32]{};
    float vpill_w = 56.0f;
    wchar_t w_tabs[TAB_COUNT][32]{};
    wchar_t w_subs[TAB_COUNT][128]{};
    wchar_t w_hw1[96]{};
    wchar_t w_hw2[96]{};
    wchar_t w_gpu[128]{};
    CapChip chips[5]{};

    Capabilities caps{};
    Row rows[MAX_ROWS]{};
    int nrows = 0;
    TabId tab = TAB_DISPLAY;
    float scroll[TAB_COUNT]{};
    float scroll_target[TAB_COUNT]{};
    int selected_vis = 0;
    HitKind hover_kind = HIT_NONE;
    int hover_idx = -1;

    int flyout_row = -1;
    int flyout_vis = -1;
    D2D1_RECT_F flyout_rc{};
    float flyout_anim = 0.0f;

    LARGE_INTEGER qpc_freq{};
    LARGE_INTEGER qpc_prev{};
    float time_s = 0.0f;
    float intro_anim = 0.0f;
    float page_anim = 0.0f;
    float nav_pill_y = 0.0f;
    float nav_hover_anim[TAB_COUNT]{};
    float btn_play_hover = 0.0f;
    float btn_reset_hover = 0.0f;
    float btn_quit_hover = 0.0f;
    float btn_play_press = 0.0f;
    float mouse_x = -1000.0f, mouse_y = -1000.0f;
    Mote motes[NUM_MOTES]{};

    int skip_next_initial = 0;
    int skip_next = 0;
    int reset_requested = 0;
    int result = 0;
    int done = 0;
};

// ---- Helpers
static void to_wide(const char *utf8, wchar_t *out, int cap) {
    if (!utf8 || !*utf8) { out[0] = 0; return; }
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, cap);
    if (n <= 0) out[0] = 0;
}

static int file_exists_w(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static void exe_dir_w(wchar_t *out, int cap) {
    DWORD n = GetModuleFileNameW(nullptr, out, (DWORD)cap);
    if (!n || n >= (DWORD)cap) { out[0] = 0; return; }
    wchar_t *sep = wcsrchr(out, L'\\');
    wchar_t *sep2 = wcsrchr(out, L'/');
    if (sep2 && (!sep || sep2 > sep)) sep = sep2;
    if (sep) *sep = 0;
}

static int dll_in_dir(const wchar_t *dir, const wchar_t *name) {
    if (!dir || !*dir) return 0;
    wchar_t p[MAX_PATH * 2];
    if (_snwprintf(p, MAX_PATH * 2, L"%ls\\%ls", dir, name) <= 0) return 0;
    p[MAX_PATH * 2 - 1] = 0;
    return file_exists_w(p);
}

static int ci_contains(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return 0;
    size_t nl = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < nl && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nl) return 1;
    }
    return 0;
}

static bool has_font_family(IDWriteFactory *dw, const wchar_t *name) {
    IDWriteFontCollection *col = nullptr;
    if (FAILED(dw->GetSystemFontCollection(&col, FALSE)) || !col) return false;
    UINT32 idx = 0;
    BOOL exists = FALSE;
    col->FindFamilyName(name, &idx, &exists);
    col->Release();
    return exists != FALSE;
}

static float measure_w(Launcher *L, IDWriteTextFormat *tf, const wchar_t *w) {
    if (!w || !*w || !L->dw || !tf) return 0.0f;
    IDWriteTextLayout *lay = nullptr;
    if (FAILED(L->dw->CreateTextLayout(w, (UINT32)wcslen(w), tf, 2000.0f, 100.0f, &lay)) || !lay) return 0.0f;
    DWRITE_TEXT_METRICS m{};
    lay->GetMetrics(&m);
    lay->Release();
    return m.widthIncludingTrailingWhitespace;
}

static void init_motes(Launcher *L) {
    uint32_t s = 0x51A9F03Du;
    auto rnd = [&]() -> float {
        s = s * 1664525u + 1013904223u;
        return (float)(s >> 8) / 16777216.0f;
    };
    for (int i = 0; i < NUM_MOTES; i++) {
        Mote &m = L->motes[i];
        m.x = rnd();
        m.y = rnd();
        m.vy = 0.016f + rnd() * 0.022f;
        m.size = 1.4f + rnd() * 2.2f;
        m.phase = rnd() * 6.28318f;
        m.alpha = 0.08f + rnd() * 0.14f;
    }
}

static void probe_capabilities(Capabilities *c) {
    memset(c, 0, sizeof *c);
    c->has_fsr3 = 1;

    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof dd;
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); i++) {
        char name[128]{};
        WideCharToMultiByte(CP_UTF8, 0, dd.DeviceString, -1, name, sizeof name, nullptr, nullptr);
        if (ci_contains(name, "nvidia") || ci_contains(name, "geforce") || ci_contains(name, "rtx") || ci_contains(name, "quadro")) {
            c->is_nvidia = 1;
            if (!c->gpu_name[0] || !ci_contains(c->gpu_name, "nvidia")) snprintf(c->gpu_name, sizeof c->gpu_name, "%s", name);
        } else if (ci_contains(name, "amd") || ci_contains(name, "radeon")) {
            c->is_amd = 1;
            if (!c->gpu_name[0]) snprintf(c->gpu_name, sizeof c->gpu_name, "%s", name);
        } else if (!c->gpu_name[0] && name[0]) {
            snprintf(c->gpu_name, sizeof c->gpu_name, "%s", name);
        }
    }
    HKEY hk = nullptr;
    int has_ngx_reg = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\nvlddmkm\\NGXCore", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        has_ngx_reg = 1;
        c->is_nvidia = 1;
        RegCloseKey(hk);
    }

    wchar_t dir[MAX_PATH * 2], dlss_dir[MAX_PATH * 2];
    exe_dir_w(dir, MAX_PATH * 2);
    _snwprintf(dlss_dir, MAX_PATH * 2, L"%ls\\dlss", dir);
    dlss_dir[MAX_PATH * 2 - 1] = 0;

    c->has_dlss_dll = dll_in_dir(dir, L"nvngx_dlss.dll");
    c->has_dlss = c->has_dlss_dll && (c->is_nvidia || has_ngx_reg);
    c->has_dlssg = (dll_in_dir(dir, L"nvngx_dlssg.dll") || dll_in_dir(dlss_dir, L"nvngx_dlssg.dll")) && c->is_nvidia;

    int fsr4_here = dll_in_dir(dir, L"amd_fidelityfx_loader_vk.dll") && dll_in_dir(dir, L"amd_fidelityfx_upscaler_vk.dll");
    int fsr4_custom = 0;
    const char *fdir = cfg_get("DKB_FSR_DIR");
    if (fdir && *fdir) {
        wchar_t wf[MAX_PATH * 2];
        to_wide(fdir, wf, MAX_PATH * 2);
        fsr4_custom = dll_in_dir(wf, L"amd_fidelityfx_loader_vk.dll") && dll_in_dir(wf, L"amd_fidelityfx_upscaler_vk.dll");
    }
    c->has_fsr4 = fsr4_here || fsr4_custom;
    c->has_xess = dll_in_dir(dir, L"libxess.dll");

    c->has_reflex2 = dll_in_dir(dir, L"nvngx_latewarp.dll") || dll_in_dir(dlss_dir, L"nvngx_latewarp.dll");
    const char *r2p = cfg_get("DKB_REFLEX2_PATH");
    if (!c->has_reflex2 && r2p && *r2p) {
        wchar_t wr[MAX_PATH * 2];
        to_wide(r2p, wr, MAX_PATH * 2);
        c->has_reflex2 = file_exists_w(wr) || dll_in_dir(wr, L"nvngx_latewarp.dll");
    }
}

static int tab_rows(const Launcher *L, TabId t, int *out, int cap) {
    int n = 0;
    for (int i = 0; i < L->nrows && n < cap; i++)
        if (L->rows[i].tab == t) out[n++] = i;
    return n;
}

static float list_top_y(TabId t) {
    return PAGE_HEAD_H + (t == TAB_GRAPHICS ? GFX_BANNER_H + 10.0f : 0.0f);
}

static float max_scroll(const Launcher *L, TabId t) {
    int idx[MAX_ROWS];
    int n = tab_rows(L, t, idx, MAX_ROWS);
    float content_h = n * CARD_STEP + 16.0f;
    float view_h = BODY_H - list_top_y(t) - 6.0f;
    return content_h > view_h ? content_h - view_h : 0.0f;
}

static void clamp_scroll_target(Launcher *L) {
    float ms = max_scroll(L, L->tab);
    if (L->scroll_target[L->tab] < 0.0f) L->scroll_target[L->tab] = 0.0f;
    if (L->scroll_target[L->tab] > ms) L->scroll_target[L->tab] = ms;
}

static Row *find_row(Launcher *L, const char *key) {
    for (int i = 0; i < L->nrows; i++)
        if (!strcmp(L->rows[i].key, key)) return &L->rows[i];
    return nullptr;
}

static void refresh_row_cache(Launcher *L, Row *r) {
    if (!L->dw || !L->tf_card_t) return;
    to_wide(r->label, r->wlabel, 96);
    const char *sub = r->from_env ? "Overridden by a DKB_* environment variable"
                    : (r->override_desc[0] ? r->override_desc : r->desc);
    to_wide(sub, r->wdesc, 192);
    const char *btxt = r->from_env ? "ENV" : (r->badge_text[0] ? r->badge_text : "");
    to_wide(btxt, r->wbadge, 48);
    r->title_w = measure_w(L, L->tf_card_t, r->wlabel);
    r->badge_w = r->wbadge[0] ? (measure_w(L, L->tf_pill, r->wbadge) + 14.0f) : 0.0f;
    for (int c = 0; c < r->nchoices; c++) {
        to_wide(r->labels[c], r->wlabels[c], 64);
    }
}

static void sync_row_choice_idx(Row *r) {
    r->choice_idx = -1;
    if (r->kind != ROW_CHOICE) return;
    for (int i = 0; i < r->nchoices; i++) {
        if (!_stricmp(r->current, r->vals[i])) {
            r->choice_idx = i;
            return;
        }
    }
    if (r->current[0] && r->nchoices < MAX_CHOICES) {
        snprintf(r->custom_val, sizeof r->custom_val, "%s", r->current);
        snprintf(r->custom_lbl, sizeof r->custom_lbl, "%s", r->current);
        r->vals[r->nchoices] = r->custom_val;
        r->labels[r->nchoices] = r->custom_lbl;
        r->choice_idx = r->nchoices++;
    } else if (r->nchoices > 0) {
        r->choice_idx = 0;
    }
}

static void refresh_dynamic_states(Launcher *L) {
    const Capabilities *c = &L->caps;
    Row *r_up = find_row(L, "UPSCALER");
    Row *r_sc = find_row(L, "SCENE_RES");
    Row *r_dm = find_row(L, "DLSS_MODE");
    Row *r_fg = find_row(L, "FRAME_GEN");
    Row *r_rf = find_row(L, "REFLEX");
    Row *r_al = find_row(L, "ANTILAG");

    if (r_up) {
        r_up->badge_text[0] = 0;
        r_up->badge_kind = 0;
        r_up->override_desc[0] = 0;
        if (!_stricmp(r_up->current, "fsr") || !_stricmp(r_up->current, "bilinear") || !_stricmp(r_up->current, "fsr3")) {
            snprintf(r_up->badge_text, sizeof r_up->badge_text, "Built-in");
            r_up->badge_kind = 1;
        } else if (!_stricmp(r_up->current, "dlss")) {
            snprintf(r_up->badge_text, sizeof r_up->badge_text, c->has_dlss ? "DLL Ready" : "Missing DLL");
            r_up->badge_kind = c->has_dlss ? 1 : 2;
            if (!c->has_dlss)
                snprintf(r_up->override_desc, sizeof r_up->override_desc,
                         "nvngx_dlss.dll missing — will fall back to Game FSR");
        } else if (!_stricmp(r_up->current, "fsr4")) {
            snprintf(r_up->badge_text, sizeof r_up->badge_text, c->has_fsr4 ? "DLL Ready" : "Missing DLL");
            r_up->badge_kind = c->has_fsr4 ? 1 : 2;
            if (!c->has_fsr4)
                snprintf(r_up->override_desc, sizeof r_up->override_desc,
                         "FSR 4 DLLs missing — will fall back to FSR 3.1");
        } else if (!_stricmp(r_up->current, "xess")) {
            snprintf(r_up->badge_text, sizeof r_up->badge_text, c->has_xess ? "DLL Ready" : "Missing DLL");
            r_up->badge_kind = c->has_xess ? 1 : 2;
            if (!c->has_xess)
                snprintf(r_up->override_desc, sizeof r_up->override_desc,
                         "libxess.dll missing — will fall back to Game FSR");
        }
        refresh_row_cache(L, r_up);
    }

    if (r_dm && r_up && r_sc) {
        int temporal = _stricmp(r_up->current, "fsr") != 0 && _stricmp(r_up->current, "bilinear") != 0;
        int auto_scene = _stricmp(r_sc->current, "full") != 0;
        r_dm->disabled = !(temporal && auto_scene);
        r_dm->override_desc[0] = 0;
        if (!temporal) {
            snprintf(r_dm->override_desc, sizeof r_dm->override_desc,
                     "Select FSR 3.1, DLSS, FSR 4 or XeSS above to enable");
        } else if (!auto_scene) {
            snprintf(r_dm->override_desc, sizeof r_dm->override_desc,
                     "Scene resolution is Full — switch to Auto for presets");
        }
        refresh_row_cache(L, r_dm);
    }

    int fg_on = r_fg && _stricmp(r_fg->current, "off") != 0;
    if (r_rf) {
        r_rf->disabled = !c->is_nvidia || fg_on;
        r_rf->badge_text[0] = 0;
        r_rf->badge_kind = 0;
        r_rf->override_desc[0] = 0;
        if (!c->is_nvidia) {
            snprintf(r_rf->badge_text, sizeof r_rf->badge_text, "NVIDIA only");
            r_rf->badge_kind = 3;
            snprintf(r_rf->override_desc, sizeof r_rf->override_desc, "No NVIDIA GPU detected on this system");
        } else if (fg_on) {
            snprintf(r_rf->badge_text, sizeof r_rf->badge_text, "Paused by FG");
            r_rf->badge_kind = 3;
            snprintf(r_rf->override_desc, sizeof r_rf->override_desc, "Disabled while Frame Generation is enabled");
        } else {
            snprintf(r_rf->badge_text, sizeof r_rf->badge_text, "Supported");
            r_rf->badge_kind = 1;
        }
        refresh_row_cache(L, r_rf);
    }
    if (r_al) {
        r_al->disabled = !c->is_amd;
        r_al->badge_text[0] = 0;
        r_al->badge_kind = 0;
        r_al->override_desc[0] = 0;
        if (!c->is_amd) {
            snprintf(r_al->badge_text, sizeof r_al->badge_text, "AMD only");
            r_al->badge_kind = 3;
            snprintf(r_al->override_desc, sizeof r_al->override_desc, "Requires an AMD GPU with VK_AMD_anti_lag");
        } else {
            snprintf(r_al->badge_text, sizeof r_al->badge_text, "Supported");
            r_al->badge_kind = 1;
        }
        refresh_row_cache(L, r_al);
    }
}

static void init_cached_strings(Launcher *L) {
    to_wide(rt_game_version ? "Zelda: TotK" : "DK Bananza", L->w_brand, 64);
    to_wide("PERFORMANCE EDITION", L->w_edition, 64);
    to_wide(rt_game_version ? "TK" : "DK", L->w_mono, 8);
    char vp[32];
    snprintf(vp, sizeof vp, "v%s", rt_game_display);
    to_wide(vp, L->w_vpill, 32);
    L->vpill_w = measure_w(L, L->tf_pill, L->w_vpill) + 18.0f;

    for (int t = 0; t < TAB_COUNT; t++) {
        to_wide(kTabNames[t], L->w_tabs[t], 32);
        to_wide(kTabSubtitles[t], L->w_subs[t], 128);
    }

    auto set_chip = [&](int i, const char *name, int avail, const char *tag) {
        char buf[64];
        snprintf(buf, sizeof buf, "%s: %s", name, tag);
        to_wide(buf, L->chips[i].text, 64);
        L->chips[i].avail = avail;
        L->chips[i].width = measure_w(L, L->tf_pill, L->chips[i].text) + 26.0f;
    };
    set_chip(0, "Game FSR", 1, "Built-in");
    set_chip(1, "FSR 3.1",  1, "Built-in");
    set_chip(2, "DLSS",     L->caps.has_dlss, L->caps.has_dlss ? "Ready" : "No DLL");
    set_chip(3, "FSR 4",    L->caps.has_fsr4, L->caps.has_fsr4 ? "Ready" : "No DLL");
    set_chip(4, "XeSS",     L->caps.has_xess, L->caps.has_xess ? "Ready" : "No DLL");

    to_wide(L->caps.gpu_name[0] ? L->caps.gpu_name : "Vulkan GPU", L->w_gpu, 128);

    for (int i = 0; i < L->nrows; i++) refresh_row_cache(L, &L->rows[i]);
    refresh_dynamic_states(L);
}

static void init_rows(Launcher *L) {
    L->nrows = 0;
    for (int i = 0; i < kNumRowSpecs && L->nrows < MAX_ROWS; i++) {
        const RowSpec *sp = &kRowSpecs[i];
        Row *r = &L->rows[L->nrows++];
        memset(r, 0, sizeof *r);
        r->tab = sp->tab;
        r->kind = sp->kind;
        r->key = sp->key;
        r->label = sp->label;
        r->desc = sp->desc;
        r->empty_is_auto = sp->empty_is_auto;

        if (!strcmp(r->key, "UPSCALER")) {
            int nc = 0;
            r->vals[nc] = "fsr";  r->labels[nc] = "Game Built-in (FSR)";    nc++;
            r->vals[nc] = "fsr3"; r->labels[nc] = "AMD FSR 3.1 (Built-in)"; nc++;
            if (L->caps.has_dlss) { r->vals[nc] = "dlss"; r->labels[nc] = "NVIDIA DLSS"; nc++; }
            if (L->caps.has_fsr4) { r->vals[nc] = "fsr4"; r->labels[nc] = "AMD FSR 4";   nc++; }
            if (L->caps.has_xess) { r->vals[nc] = "xess"; r->labels[nc] = "Intel XeSS";  nc++; }
            r->nchoices = nc;
        } else {
            r->nchoices = sp->nchoices;
            for (int c = 0; c < sp->nchoices; c++) {
                r->vals[c] = sp->vals[c];
                r->labels[c] = sp->labels[c];
            }
        }

        char full[80];
        snprintf(full, sizeof full, "DKB_%s", r->key);
        r->from_env = cfg_from_env(full);
        const char *val = r->empty_is_auto ? cfg_get(full) : cfg_value(full);
        if (!val) val = "";
        if (r->kind == ROW_TOGGLE) {
            snprintf(r->initial, sizeof r->initial, "%s", strcmp(val, "0") != 0 && *val ? "1" : "0");
            r->toggle_anim = (strcmp(r->initial, "0") != 0) ? 1.0f : 0.0f;
        } else {
            snprintf(r->initial, sizeof r->initial, "%s", val);
        }
        snprintf(r->current, sizeof r->current, "%s", r->initial);
        sync_row_choice_idx(r);
        if (!strcmp(r->key, "UPSCALER") && r->custom_val[0]) {
            if (!_stricmp(r->custom_val, "dlss")) snprintf(r->custom_lbl, sizeof r->custom_lbl, "NVIDIA DLSS (No DLL)");
            else if (!_stricmp(r->custom_val, "fsr4")) snprintf(r->custom_lbl, sizeof r->custom_lbl, "AMD FSR 4 (No DLL)");
            else if (!_stricmp(r->custom_val, "xess")) snprintf(r->custom_lbl, sizeof r->custom_lbl, "Intel XeSS (No DLL)");
        }
    }
    L->skip_next_initial = !cfg_bool("DKB_LAUNCHER");
    L->skip_next = L->skip_next_initial;
}

static void row_set_choice(Launcher *L, int row_idx, int choice_idx) {
    Row *r = &L->rows[row_idx];
    if (r->from_env || r->disabled || r->kind != ROW_CHOICE) return;
    if (choice_idx < 0 || choice_idx >= r->nchoices) return;
    r->choice_idx = choice_idx;
    snprintf(r->current, sizeof r->current, "%s", r->vals[choice_idx]);
    r->dirty = _stricmp(r->current, r->initial) != 0;
    refresh_dynamic_states(L);
}

static void row_step(Launcher *L, int row_idx, int dir) {
    Row *r = &L->rows[row_idx];
    if (r->from_env || r->disabled) return;
    if (r->kind == ROW_TOGGLE) {
        int on = strcmp(r->current, "0") != 0;
        snprintf(r->current, sizeof r->current, "%s", on ? "0" : "1");
        r->dirty = _stricmp(r->current, r->initial) != 0;
        refresh_dynamic_states(L);
    } else if (r->nchoices > 0) {
        int idx = r->choice_idx < 0 ? 0 : r->choice_idx;
        idx = (idx + dir + r->nchoices) % r->nchoices;
        row_set_choice(L, row_idx, idx);
    }
}

static void reset_to_defaults(Launcher *L) {
    L->reset_requested = 1;
    L->flyout_row = -1;
    L->flyout_vis = -1;
    for (int i = 0; i < L->nrows; i++) {
        Row *r = &L->rows[i];
        if (r->from_env) continue;
        const CfgMeta *m = cfg_meta(r->key);
        const char *def = (m && m->def) ? m->def : "";
        if (r->kind == ROW_TOGGLE) {
            snprintf(r->current, sizeof r->current, "%s", strcmp(def, "0") != 0 && *def ? "1" : "0");
        } else {
            snprintf(r->current, sizeof r->current, "%s", def);
        }
        sync_row_choice_idx(r);
        r->dirty = _stricmp(r->current, r->initial) != 0;
        refresh_row_cache(L, r);
    }
    L->skip_next = 0;
    refresh_dynamic_states(L);
}

static void commit_settings(Launcher *L) {
    int any = 0;
    if (L->reset_requested) {
        const char *keys[MAX_ROWS + 2];
        int nk = 0;
        for (int i = 0; i < L->nrows; i++) keys[nk++] = L->rows[i].key;
        keys[nk++] = "FULLSCREEN";
        keys[nk++] = "LAUNCHER";
        cfg_reset(keys, nk);
        any = 1;
        for (int i = 0; i < L->nrows; i++) {
            Row *r = &L->rows[i];
            if (r->from_env) continue;
            const CfgMeta *m = cfg_meta(r->key);
            const char *def = (m && m->def) ? m->def : "";
            if (_stricmp(r->current, def) != 0) {
                char full[80];
                snprintf(full, sizeof full, "DKB_%s", r->key);
                cfg_set(full, r->current);
                if (!strcmp(r->key, "WINDOW_MODE"))
                    cfg_set("DKB_FULLSCREEN", strcmp(r->current, "windowed") ? "1" : "0");
            }
        }
        if (L->skip_next) cfg_set("DKB_LAUNCHER", "0");
    } else {
        for (int i = 0; i < L->nrows; i++) {
            Row *r = &L->rows[i];
            if (!r->dirty || r->from_env) continue;
            any = 1;
            if (r->empty_is_auto && !r->current[0]) {
                const char *k = r->key;
                cfg_reset(&k, 1);
            } else {
                char full[80];
                snprintf(full, sizeof full, "DKB_%s", r->key);
                cfg_set(full, r->current);
                if (!strcmp(r->key, "WINDOW_MODE"))
                    cfg_set("DKB_FULLSCREEN", strcmp(r->current, "windowed") ? "1" : "0");
            }
        }
        if (L->skip_next != L->skip_next_initial && !cfg_from_env("DKB_LAUNCHER")) {
            cfg_set("DKB_LAUNCHER", L->skip_next ? "0" : "1");
            any = 1;
        }
    }
    if (any) cfg_save();
}

static int perf_flags_active_count(const Launcher *L, int *total_out) {
    static const char *const kPerfKeys[] = {
        "REPLAY_ASYNC", "CS_BARRIER", "USNAP_OPT", "NX2_READ_NOWAIT", "WB_AHEAD", "SCHED_HANDOFF", "REC_BATCH"
    };
    int on = 0, total = (int)(sizeof kPerfKeys / sizeof *kPerfKeys);
    for (int k = 0; k < total; k++) {
        for (int i = 0; i < L->nrows; i++) {
            if (!strcmp(L->rows[i].key, kPerfKeys[k])) {
                if (strcmp(L->rows[i].current, "0") != 0 && L->rows[i].current[0]) on++;
                break;
            }
        }
    }
    *total_out = total;
    return on;
}

// ---- DIP Rectangles
static D2D1_RECT_F rc_tab(int i) {
    return D2D1::RectF(14.0f, 114.0f + i * 44.0f, NAV_W - 14.0f, 114.0f + i * 44.0f + 38.0f);
}

static D2D1_RECT_F rc_row(const Launcher *L, int vis_idx, float y_off = 0.0f) {
    float y = list_top_y(L->tab) + vis_idx * CARD_STEP - L->scroll[L->tab] + y_off;
    return D2D1::RectF(NAV_W + 28.0f, y, W_LOG - 24.0f, y + CARD_H);
}

static D2D1_RECT_F rc_row_ctrl(D2D1_RECT_F rr, RowKind kind) {
    if (kind == ROW_TOGGLE)
        return D2D1::RectF(rr.right - 96.0f, rr.top + 15.0f, rr.right - 16.0f, rr.bottom - 15.0f);
    return D2D1::RectF(rr.right - 248.0f, rr.top + 14.0f, rr.right - 16.0f, rr.bottom - 14.0f);
}

static D2D1_RECT_F rc_skip_chk()  { return D2D1::RectF(20.0f, H_LOG - FOOTER_H + 16.0f, 368.0f, H_LOG - FOOTER_H + 52.0f); }
static D2D1_RECT_F rc_btn_reset() { return D2D1::RectF(W_LOG - 392.0f, H_LOG - FOOTER_H + 15.0f, W_LOG - 258.0f, H_LOG - FOOTER_H + 53.0f); }
static D2D1_RECT_F rc_btn_quit()  { return D2D1::RectF(W_LOG - 248.0f, H_LOG - FOOTER_H + 15.0f, W_LOG - 164.0f, H_LOG - FOOTER_H + 53.0f); }
static D2D1_RECT_F rc_btn_play()  { return D2D1::RectF(W_LOG - 152.0f, H_LOG - FOOTER_H + 14.0f, W_LOG - 20.0f,  H_LOG - FOOTER_H + 54.0f); }

static bool pt_in(D2D1_RECT_F r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

static void switch_tab(Launcher *L, TabId next) {
    if (next == L->tab) return;
    L->tab = next;
    L->selected_vis = 0;
    L->page_anim = 0.0f;
    L->flyout_row = -1;
    L->flyout_vis = -1;
    L->flyout_anim = 0.0f;
}

static void compute_flyout_rect(Launcher *L) {
    if (L->flyout_row < 0 || L->flyout_vis < 0) return;
    const Row &r = L->rows[L->flyout_row];
    D2D1_RECT_F rr = rc_row(L, L->flyout_vis);
    D2D1_RECT_F cl = rc_row_ctrl(rr, ROW_CHOICE);
    float h = r.nchoices * FLYOUT_ITEM_H + 10.0f;
    float w = std::max(cl.right - cl.left, 232.0f);
    float x = cl.right - w;
    float y = cl.bottom + 5.0f;
    if (y + h > H_LOG - 12.0f) y = cl.top - h - 5.0f;
    if (y < 12.0f) y = 12.0f;
    L->flyout_rc = D2D1::RectF(x, y, x + w, y + h);
}

static ID2D1Bitmap *load_app_icon_bitmap(ID2D1RenderTarget *rt) {
    HICON hico = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 256, 256, LR_DEFAULTCOLOR);
    if (!hico) return nullptr;
    ID2D1Bitmap *out = nullptr;
    IWICImagingFactory *wic = nullptr;
    IWICBitmap *wbmp = nullptr;
    IWICFormatConverter *conv = nullptr;
    if (SUCCEEDED(CoCreateInstance(kCLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   kIID_IWICImagingFactory, (void **)&wic)) && wic) {
        if (SUCCEEDED(wic->CreateBitmapFromHICON(hico, &wbmp)) && wbmp) {
            if (SUCCEEDED(wic->CreateFormatConverter(&conv)) && conv) {
                if (SUCCEEDED(conv->Initialize(wbmp, kWICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                               nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                    rt->CreateBitmapFromWicBitmap(conv, nullptr, &out);
                }
            }
        }
    }
    safe_release(conv);
    safe_release(wbmp);
    safe_release(wic);
    DestroyIcon(hico);
    return out;
}

// ---- Create All Reusable Brushes Once Per Render Target (ZERO per-frame allocations!)
static void create_cached_brushes(ID2D1RenderTarget *rt, CachedRes &res) {
    res.release();
    rt->CreateSolidColorBrush(hex_col(C_TEXT), &res.solid);
    res.icon_bmp = load_app_icon_bitmap(rt);

    auto mk_radial = [&](uint32_t col, float inner_a, ID2D1RadialGradientBrush **out) {
        D2D1_GRADIENT_STOP stops[2] = {{0.0f, hex_col(col, inner_a)}, {1.0f, hex_col(col, 0.0f)}};
        ID2D1GradientStopCollection *gsc = nullptr;
        if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, &gsc)) && gsc) {
            rt->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 0), 1.0f, 1.0f), gsc, out);
            gsc->Release();
        }
    };
    mk_radial(C_GOLD,    1.0f, &res.glow_gold);
    mk_radial(0x1F8A7B,  1.0f, &res.glow_teal);
    mk_radial(C_EMERALD, 1.0f, &res.glow_emerald);

    auto mk_linear = [&](D2D1_POINT_2F p0, D2D1_POINT_2F p1, const D2D1_GRADIENT_STOP *st, UINT n,
                         ID2D1LinearGradientBrush **out) {
        ID2D1GradientStopCollection *gsc = nullptr;
        if (SUCCEEDED(rt->CreateGradientStopCollection(st, n, &gsc)) && gsc) {
            rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(p0, p1), gsc, out);
            gsc->Release();
        }
    };

    D2D1_RECT_F bp = rc_btn_play();
    D2D1_GRADIENT_STOP play_st[2] = {{0.0f, hex_col(C_GOLD_BRIGHT)}, {1.0f, hex_col(C_GOLD_DEEP)}};
    mk_linear(D2D1::Point2F(bp.left, bp.top), D2D1::Point2F(bp.right, bp.bottom), play_st, 2, &res.br_play);

    D2D1_GRADIENT_STOP playh_st[2] = {{0.0f, hex_col(0xFFE782)}, {1.0f, hex_col(C_GOLD)}};
    mk_linear(D2D1::Point2F(bp.left, bp.top), D2D1::Point2F(bp.right, bp.bottom), playh_st, 2, &res.br_play_hov);

    D2D1_GRADIENT_STOP sheen_st[3] = {
        {0.0f, hex_col(0xFFFFFF, 0.0f)},
        {0.5f, hex_col(0xFFFFFF, 0.34f)},
        {1.0f, hex_col(0xFFFFFF, 0.0f)},
    };
    mk_linear(D2D1::Point2F(-28.0f, 0.0f), D2D1::Point2F(28.0f, 40.0f), sheen_st, 3, &res.br_sheen);
}

static inline void draw_glow(ID2D1RenderTarget *rt, ID2D1RadialGradientBrush *rb, D2D1_RECT_F fill_r,
                             float cx, float cy, float rx, float ry, float opacity) {
    if (!rb || opacity <= 0.002f) return;
    rb->SetOpacity(opacity);
    rb->SetTransform(D2D1::Matrix3x2F::Scale(rx, ry) * D2D1::Matrix3x2F::Translation(cx, cy));
    rt->FillRectangle(fill_r, rb);
}

static inline void draw_wstr_c(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *br, IDWriteTextFormat *tf,
                               D2D1_RECT_F r, const wchar_t *w, uint32_t col, float alpha = 1.0f,
                               DWRITE_TEXT_ALIGNMENT ha = DWRITE_TEXT_ALIGNMENT_LEADING) {
    if (!w || !*w || !tf) return;
    tf->SetTextAlignment(ha);
    br->SetColor(hex_col(col, alpha));
    rt->DrawText(w, (UINT32)wcslen(w), tf, r, br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

static inline void fill_round(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *br, D2D1_RECT_F r, float rad, D2D1_COLOR_F col) {
    br->SetColor(col);
    rt->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), br);
}

static inline void fill_round_hex(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *br, D2D1_RECT_F r, float rad,
                                  uint32_t col, float a = 1.0f) {
    fill_round(rt, br, r, rad, hex_col(col, a));
}

static inline void stroke_round(ID2D1RenderTarget *rt, ID2D1SolidColorBrush *br, D2D1_RECT_F r, float rad,
                                D2D1_COLOR_F col, float w = 1.0f) {
    D2D1_RECT_F inset = D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f);
    br->SetColor(col);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(inset, rad, rad), br, w);
}

// ---- Animation Step
static void step_animations(Launcher *L, float dt) {
    dt = std::clamp(dt, 0.001f, 0.05f);
    L->time_s += dt;
    L->intro_anim = damp(L->intro_anim, 1.0f, 11.0f, dt);
    L->page_anim  = damp(L->page_anim, 1.0f, 15.0f, dt);

    D2D1_RECT_F target_tab = rc_tab((int)L->tab);
    L->nav_pill_y = damp(L->nav_pill_y, target_tab.top + 9.0f, 22.0f, dt);

    for (int t = 0; t < TAB_COUNT; t++) {
        float h = (L->flyout_row < 0 && L->hover_kind == HIT_TAB && L->hover_idx == t) ? 1.0f : 0.0f;
        L->nav_hover_anim[t] = damp(L->nav_hover_anim[t], h, 18.0f, dt);
    }

    // Crisp, responsive smooth scrolling (zero sluggish rubber feel)
    L->scroll[L->tab] = damp(L->scroll[L->tab], L->scroll_target[L->tab], 22.0f, dt);

    float ft = (L->flyout_row >= 0) ? 1.0f : 0.0f;
    L->flyout_anim = damp(L->flyout_anim, ft, 24.0f, dt);

    L->btn_play_hover  = damp(L->btn_play_hover,  (L->flyout_row < 0 && L->hover_kind == HIT_BTN_PLAY)  ? 1.0f : 0.0f, 18.0f, dt);
    L->btn_reset_hover = damp(L->btn_reset_hover, (L->flyout_row < 0 && L->hover_kind == HIT_BTN_RESET) ? 1.0f : 0.0f, 18.0f, dt);
    L->btn_quit_hover  = damp(L->btn_quit_hover,  (L->flyout_row < 0 && L->hover_kind == HIT_BTN_QUIT)  ? 1.0f : 0.0f, 18.0f, dt);
    L->btn_play_press  = damp(L->btn_play_press, 0.0f, 20.0f, dt);

    int vis[MAX_ROWS];
    int nvis = tab_rows(L, L->tab, vis, MAX_ROWS);
    for (int i = 0; i < L->nrows; i++) {
        Row &r = L->rows[i];
        if (r.kind == ROW_TOGGLE) {
            float tg = (strcmp(r.current, "0") != 0) ? 1.0f : 0.0f;
            r.toggle_anim = damp(r.toggle_anim, tg, 24.0f, dt);
        }
        bool hov = (r.tab == L->tab && L->flyout_row < 0 &&
                    (L->hover_kind == HIT_ROW_BODY || L->hover_kind == HIT_ROW_CTRL) &&
                    L->hover_idx >= 0 && L->hover_idx < nvis && vis[L->hover_idx] == i);
        r.hover_anim = damp(r.hover_anim, hov ? 1.0f : 0.0f, 18.0f, dt);
    }

    for (int i = 0; i < NUM_MOTES; i++) {
        L->motes[i].y -= L->motes[i].vy * dt;
        if (L->motes[i].y < -0.04f) L->motes[i].y = 1.05f;
    }
}

// ---- Render (100% Zero Heap / GPU Object Allocations!)
static void render_scene(Launcher *L, ID2D1RenderTarget *rt, CachedRes &R) {
    ID2D1SolidColorBrush *br = R.solid;
    if (!br) return;

    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    rt->BeginDraw();

    float intro = ease_out_cubic(L->intro_anim);
    float page_t = ease_out_cubic(L->page_anim);
    float page_slide = (1.0f - page_t) * 12.0f;

    rt->Clear(hex_col(C_CANVAS));

    // ---- Subtle Ambient Backdrop & Drifting Gold Motes (no cheesy diamonds!)
    rt->PushAxisAlignedClip(D2D1::RectF(NAV_W, 0.0f, W_LOG, BODY_H), D2D1_ANTIALIAS_MODE_ALIASED);
    draw_glow(rt, R.glow_gold, D2D1::RectF(NAV_W, 0.0f, W_LOG, 260.0f), W_LOG - 110.0f, 10.0f, 380.0f, 200.0f, 0.11f);
    draw_glow(rt, R.glow_teal, D2D1::RectF(NAV_W, 0.0f, W_LOG, 260.0f), NAV_W + 200.0f, 0.0f, 300.0f, 190.0f, 0.06f);
    for (int i = 0; i < NUM_MOTES; i++) {
        const Mote &m = L->motes[i];
        float px = NAV_W + m.x * (W_LOG - NAV_W) + std::sin(L->time_s * 0.85f + m.phase) * 8.0f;
        float py = m.y * BODY_H;
        float tw = 0.55f + 0.45f * std::sin(L->time_s * 1.8f + m.phase * 1.6f);
        float a = m.alpha * tw * intro;
        br->SetColor(hex_col((i % 5 == 0) ? C_EMERALD : C_GOLD, a));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, py), m.size, m.size), br);
    }
    rt->PopAxisAlignedClip();

    // ---- Left NavigationView Pane
    br->SetColor(hex_col(C_NAV_BG));
    rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, NAV_W, BODY_H), br);
    br->SetColor(hex_col(C_DIVIDER));
    rt->DrawLine(D2D1::Point2F(NAV_W - 0.5f, 0.0f), D2D1::Point2F(NAV_W - 0.5f, BODY_H), br, 1.0f);

    // Clean Centered Golden Banana Icon (title bar carries "Performance Edition")
    float ico_cx = NAV_W * 0.5f;
    float bob = std::sin(L->time_s * 1.9f) * 1.4f;
    draw_glow(rt, R.glow_gold, D2D1::RectF(0.0f, 0.0f, NAV_W, 96.0f), ico_cx, 48.0f + bob, 58.0f, 40.0f,
              0.17f + 0.04f * std::sin(L->time_s * 2.0f));
    if (R.icon_bmp) {
        float isz = 58.0f;
        D2D1_RECT_F dst = D2D1::RectF(ico_cx - isz * 0.5f, 19.0f + bob, ico_cx + isz * 0.5f, 19.0f + isz + bob);
        rt->DrawBitmap(R.icon_bmp, dst, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }

    br->SetColor(hex_col(C_DIVIDER));
    rt->DrawLine(D2D1::Point2F(16.0f, 94.5f), D2D1::Point2F(NAV_W - 16.0f, 94.5f), br, 1.0f);

    // Nav items
    for (int t = 0; t < TAB_COUNT; t++) {
        D2D1_RECT_F r = rc_tab(t);
        bool active = (t == (int)L->tab);
        float hv = L->nav_hover_anim[t];
        if (active) {
            fill_round_hex(rt, br, r, 7.0f, C_NAV_SEL);
            stroke_round(rt, br, r, 7.0f, hex_col(0x36313E, 0.9f), 1.0f);
        } else if (hv > 0.01f) {
            fill_round_hex(rt, br, r, 7.0f, C_NAV_HOV, hv);
        }
        uint32_t icol = active ? C_GOLD : (hv > 0.2f ? C_TEXT : C_TEXT_SUB);
        draw_wstr_c(rt, br, L->tf_icon, D2D1::RectF(r.left + 13.0f, r.top, r.left + 35.0f, r.bottom),
                    kTabGlyphs[t], icol, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
        draw_wstr_c(rt, br, L->tf_nav, D2D1::RectF(r.left + 43.0f, r.top, r.right - 10.0f, r.bottom),
                    L->w_tabs[t], active ? C_TEXT : (hv > 0.2f ? C_TEXT : C_TEXT_SUB));
    }
    fill_round_hex(rt, br, D2D1::RectF(14.0f, L->nav_pill_y, 17.5f, L->nav_pill_y + 20.0f), 1.75f, C_GOLD);

    // Bottom Perf Engine & System Card
    int perf_tot = 0, perf_on = perf_flags_active_count(L, &perf_tot);
    bool all_perf = (perf_on == perf_tot);
    D2D1_RECT_F scard = D2D1::RectF(12.0f, BODY_H - 124.0f, NAV_W - 12.0f, BODY_H - 14.0f);
    fill_round_hex(rt, br, scard, 9.0f, C_CARD, 0.96f);
    stroke_round(rt, br, scard, 9.0f, hex_col(C_CARD_STROKE), 1.0f);

    D2D1_RECT_F ppill = D2D1::RectF(22.0f, BODY_H - 114.0f, NAV_W - 22.0f, BODY_H - 88.0f);
    fill_round_hex(rt, br, ppill, 6.0f, all_perf ? C_OK_BG : C_WARN_BG);
    stroke_round(rt, br, ppill, 6.0f, hex_col(all_perf ? C_OK_STROKE : C_WARN_STROKE), 1.0f);
    float b_pulse = 0.55f + 0.45f * std::sin(L->time_s * 3.0f);
    float dot_x = ppill.left + 15.0f, dot_y = (ppill.top + ppill.bottom) * 0.5f;
    br->SetColor(hex_col(all_perf ? C_EMERALD : C_WARN_TEXT, 0.24f * b_pulse));
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dot_x, dot_y), 5.5f, 5.5f), br);
    br->SetColor(hex_col(all_perf ? C_EMERALD : C_WARN_TEXT, 1.0f));
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dot_x, dot_y), 3.0f, 3.0f), br);
    wchar_t wptxt[48];
    _snwprintf(wptxt, 48, L"Perf Engine: %d/%d ON", perf_on, perf_tot);
    draw_wstr_c(rt, br, L->tf_pill, D2D1::RectF(ppill.left + 25.0f, ppill.top, ppill.right - 6.0f, ppill.bottom),
                wptxt, all_perf ? C_OK_TEXT : C_WARN_TEXT);

    draw_wstr_c(rt, br, L->tf_pill, D2D1::RectF(22.0f, BODY_H - 80.0f, NAV_W - 20.0f, BODY_H - 61.0f), L->w_hw1, C_TEXT_SUB);
    draw_wstr_c(rt, br, L->tf_pill, D2D1::RectF(22.0f, BODY_H - 60.0f, NAV_W - 20.0f, BODY_H - 42.0f), L->w_hw2, C_TEXT_MUTED);
    draw_wstr_c(rt, br, L->tf_pill, D2D1::RectF(22.0f, BODY_H - 41.0f, NAV_W - 20.0f, BODY_H - 22.0f), L->w_gpu, C_TEXT_MUTED);

    // ---- Content Header
    float head_y = 20.0f + page_slide * 0.5f;
    draw_wstr_c(rt, br, L->tf_page, D2D1::RectF(NAV_W + 28.0f, head_y, W_LOG - 180.0f, head_y + 38.0f),
                L->w_tabs[L->tab], C_TEXT, page_t);
    draw_wstr_c(rt, br, L->tf_card_s, D2D1::RectF(NAV_W + 28.0f, head_y + 39.0f, W_LOG - 140.0f, head_y + 59.0f),
                L->w_subs[L->tab], C_TEXT_MUTED, page_t);

    D2D1_RECT_F vr = D2D1::RectF(W_LOG - 24.0f - L->vpill_w, 26.0f, W_LOG - 24.0f, 50.0f);
    fill_round_hex(rt, br, vr, 12.0f, C_CARD, 0.85f);
    stroke_round(rt, br, vr, 12.0f, hex_col(C_GOLD, 0.35f), 1.0f);
    draw_wstr_c(rt, br, L->tf_pill, vr, L->w_vpill, C_GOLD, 0.95f, DWRITE_TEXT_ALIGNMENT_CENTER);

    // ---- Live Upscaler DLL Strip on Graphics Tab
    if (L->tab == TAB_GRAPHICS) {
        D2D1_RECT_F bar = D2D1::RectF(NAV_W + 28.0f, PAGE_HEAD_H + page_slide * 0.4f,
                                      W_LOG - 24.0f, PAGE_HEAD_H + GFX_BANNER_H + page_slide * 0.4f);
        fill_round_hex(rt, br, bar, 7.0f, C_CARD, 0.94f * page_t);
        stroke_round(rt, br, bar, 7.0f, hex_col(C_CARD_STROKE, page_t), 1.0f);
        float cx = NAV_W + 40.0f, cy = bar.top + 10.0f;
        for (int i = 0; i < 5; i++) {
            const CapChip &ch = L->chips[i];
            D2D1_RECT_F r = D2D1::RectF(cx, cy, cx + ch.width, cy + 26.0f);
            fill_round_hex(rt, br, r, 13.0f, ch.avail ? C_OK_BG : C_MISS_BG, page_t);
            stroke_round(rt, br, r, 13.0f, hex_col(ch.avail ? C_OK_STROKE : C_CARD_STROKE, page_t), 1.0f);
            br->SetColor(hex_col(ch.avail ? C_OK_TEXT : C_MISS_TEXT, page_t));
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 11.0f, cy + 13.0f), 3.0f, 3.0f), br);
            draw_wstr_c(rt, br, L->tf_pill, D2D1::RectF(cx + 19.0f, cy, cx + ch.width - 6.0f, cy + 26.0f),
                        ch.text, ch.avail ? C_OK_TEXT : C_MISS_TEXT, page_t);
            cx += ch.width + 8.0f;
        }
    }

    // ---- Scrollable Cards (Zero per-frame allocations!)
    int vis[MAX_ROWS];
    int nvis = tab_rows(L, L->tab, vis, MAX_ROWS);
    float top_y = list_top_y(L->tab);
    rt->PushAxisAlignedClip(D2D1::RectF(NAV_W + 1.0f, top_y - 2.0f, W_LOG, BODY_H), D2D1_ANTIALIAS_MODE_ALIASED);

    for (int v = 0; v < nvis; v++) {
        float stag = ease_out_cubic(std::clamp((L->page_anim - v * 0.025f) / 0.85f, 0.0f, 1.0f));
        float cy_off = (1.0f - stag) * 12.0f;
        D2D1_RECT_F lr = rc_row(L, v, cy_off);
        if (lr.bottom < top_y - 2.0f || lr.top > BODY_H + 2.0f) continue;

        const Row &r = L->rows[vis[v]];
        bool inactive = r.from_env || r.disabled;
        bool is_sel = (v == L->selected_vis);
        float hv = r.hover_anim;
        float ca = std::clamp(stag * intro, 0.0f, 1.0f);

        D2D1_COLOR_F bg = inactive ? hex_col(C_CARD_DIS, 0.84f * ca)
                                   : lerp_col(is_sel ? C_CARD_SEL : C_CARD, C_CARD_HOV, hv, 0.96f * ca);
        D2D1_COLOR_F bd = (is_sel && !inactive) ? hex_col(C_GOLD, 0.72f * ca)
                                                : lerp_col(C_CARD_STROKE, C_CARD_STROKE_H, hv, ca);
        fill_round(rt, br, lr, 7.0f, bg);

        if (!inactive && hv > 0.02f && pt_in(lr, L->mouse_x, L->mouse_y)) {
            rt->PushAxisAlignedClip(lr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            draw_glow(rt, R.glow_gold, lr, L->mouse_x, L->mouse_y, 180.0f, 110.0f, 0.06f * hv);
            rt->PopAxisAlignedClip();
        }
        stroke_round(rt, br, lr, 7.0f, bd, (is_sel && !inactive) ? 1.25f : 1.0f);

        if (r.dirty) {
            fill_round_hex(rt, br, D2D1::RectF(lr.left + 1.5f, lr.top + 14.0f, lr.left + 4.5f, lr.bottom - 14.0f),
                           1.5f, C_GOLD, ca);
        }

        float text_right = (r.kind == ROW_TOGGLE) ? (lr.right - 108.0f) : (lr.right - 264.0f);
        draw_wstr_c(rt, br, L->tf_card_t, D2D1::RectF(lr.left + 16.0f, lr.top + 10.0f, text_right, lr.top + 30.0f),
                    r.wlabel, inactive ? C_TEXT_DIS : C_TEXT, ca);

        if (r.wbadge[0]) {
            int bkind = r.from_env ? 4 : r.badge_kind;
            float bx = lr.left + 24.0f + r.title_w;
            if (bx + r.badge_w <= text_right) {
                D2D1_RECT_F pr = D2D1::RectF(bx, lr.top + 11.0f, bx + r.badge_w, lr.top + 29.0f);
                uint32_t bbg = bkind == 1 ? C_OK_BG : bkind == 2 ? C_WARN_BG : bkind == 4 ? C_INFO_BG : C_MISS_BG;
                uint32_t bfg = bkind == 1 ? C_OK_TEXT : bkind == 2 ? C_WARN_TEXT : bkind == 4 ? C_INFO_TEXT : C_MISS_TEXT;
                fill_round_hex(rt, br, pr, 9.0f, bbg, ca);
                draw_wstr_c(rt, br, L->tf_pill, pr, r.wbadge, bfg, ca, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }

        draw_wstr_c(rt, br, L->tf_card_s, D2D1::RectF(lr.left + 16.0f, lr.top + 32.0f, text_right, lr.bottom - 9.0f),
                    r.wdesc, inactive ? C_TEXT_DIS : C_TEXT_MUTED, ca);

        D2D1_RECT_F cl = rc_row_ctrl(lr, r.kind);
        if (r.kind == ROW_TOGGLE) {
            float ta = r.toggle_anim;
            bool on = ta > 0.5f;
            draw_wstr_c(rt, br, L->tf_val, D2D1::RectF(cl.left, cl.top, cl.right - 50.0f, cl.bottom),
                        on ? L"On" : L"Off", inactive ? C_TEXT_DIS : (on ? C_GOLD_BRIGHT : C_TEXT_SUB), ca,
                        DWRITE_TEXT_ALIGNMENT_TRAILING);
            D2D1_RECT_F track = D2D1::RectF(cl.right - 42.0f, cl.top + 5.0f, cl.right, cl.top + 25.0f);
            float cy = (track.top + track.bottom) * 0.5f;
            if (!inactive) {
                fill_round(rt, br, track, 10.0f, lerp_col(C_CARD, C_GOLD, ta, ca));
                stroke_round(rt, br, track, 10.0f, lerp_col(C_TOGGLE_STROKE, C_GOLD_BRIGHT, ta, ca * (1.0f - ta * 0.6f)), 1.2f);
                float kx = (track.left + 10.0f) + ta * (track.right - track.left - 20.0f);
                br->SetColor(lerp_col(C_TOGGLE_KNOB, C_GOLD_DARK, ta, ca));
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, cy), 6.0f + hv * 0.5f, 6.0f + hv * 0.5f), br);
            } else {
                fill_round_hex(rt, br, track, 10.0f, C_CARD_DIS, ca);
                stroke_round(rt, br, track, 10.0f, hex_col(C_TEXT_DIS, ca), 1.2f);
                float kx = (track.left + 10.0f) + ta * (track.right - track.left - 20.0f);
                br->SetColor(hex_col(C_TEXT_DIS, ca));
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, cy), 5.5f, 5.5f), br);
            }
        } else {
            bool open_here = (L->flyout_row == vis[v]);
            bool h_ctrl = !inactive && (open_here || (L->flyout_row < 0 && L->hover_idx == v && L->hover_kind == HIT_ROW_CTRL));
            fill_round_hex(rt, br, cl, 6.0f, inactive ? C_CARD_DIS : (h_ctrl ? C_CTRL_HOV : C_CTRL), ca);
            stroke_round(rt, br, cl, 6.0f,
                         open_here ? hex_col(C_GOLD, ca) : hex_col(inactive ? C_CARD_STROKE : C_CTRL_STROKE, ca), 1.0f);
            if (!inactive && !open_here) {
                br->SetColor(hex_col(C_CTRL_BEVEL, ca));
                rt->DrawLine(D2D1::Point2F(cl.left + 5.0f, cl.bottom - 0.5f),
                             D2D1::Point2F(cl.right - 5.0f, cl.bottom - 0.5f), br, 1.0f);
            }
            const wchar_t *wv = (r.choice_idx >= 0 && r.choice_idx < r.nchoices) ? r.wlabels[r.choice_idx] : r.wlabel;
            draw_wstr_c(rt, br, L->tf_val, D2D1::RectF(cl.left + 12.0f, cl.top, cl.right - 30.0f, cl.bottom),
                        wv, inactive ? C_TEXT_DIS : C_TEXT, ca);
            draw_wstr_c(rt, br, L->tf_icon_s, D2D1::RectF(cl.right - 28.0f, cl.top, cl.right - 6.0f, cl.bottom),
                        kGlyphChevronDown, inactive ? C_TEXT_DIS : (open_here ? C_GOLD : C_TEXT_SUB), ca,
                        DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    rt->PopAxisAlignedClip();

    // Scrollbar
    float ms = max_scroll(L, L->tab);
    if (ms > 0.0f) {
        float track_y = top_y + 2.0f;
        float track_h = BODY_H - top_y - 10.0f;
        fill_round_hex(rt, br, D2D1::RectF(W_LOG - 12.0f, track_y, W_LOG - 7.0f, track_y + track_h), 2.5f, 0x201E24);
        float content_h = nvis * CARD_STEP + 16.0f;
        float thumb_h = std::max(34.0f, track_h * (BODY_H - top_y) / content_h);
        float thumb_y = track_y + std::clamp(L->scroll[L->tab] / ms, 0.0f, 1.0f) * (track_h - thumb_h);
        fill_round_hex(rt, br, D2D1::RectF(W_LOG - 12.0f, thumb_y, W_LOG - 7.0f, thumb_y + thumb_h), 2.5f, 0x5A544D);
    }

    // ---- Footer
    float foot_y = H_LOG - FOOTER_H;
    br->SetColor(hex_col(C_FOOTER_BG));
    rt->FillRectangle(D2D1::RectF(0.0f, foot_y, W_LOG, H_LOG), br);
    br->SetColor(hex_col(C_DIVIDER));
    rt->DrawLine(D2D1::Point2F(0.0f, foot_y + 0.5f), D2D1::Point2F(W_LOG, foot_y + 0.5f), br, 1.0f);

    draw_glow(rt, R.glow_gold, D2D1::RectF(W_LOG - 240.0f, foot_y, W_LOG, H_LOG),
              W_LOG - 86.0f, foot_y + 34.0f, 120.0f, 44.0f, 0.12f + 0.10f * L->btn_play_hover);

    D2D1_RECT_F chk_a = rc_skip_chk();
    D2D1_RECT_F chk_b = D2D1::RectF(chk_a.left, chk_a.top + 8.0f, chk_a.left + 18.0f, chk_a.top + 26.0f);
    bool chk_hov = (L->flyout_row < 0 && L->hover_kind == HIT_SKIP_CHK);
    if (L->skip_next) {
        fill_round_hex(rt, br, chk_b, 4.0f, C_GOLD);
        draw_wstr_c(rt, br, L->tf_icon_s, chk_b, kGlyphCheck, C_GOLD_DARK, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        fill_round_hex(rt, br, chk_b, 4.0f, chk_hov ? C_CTRL_HOV : C_FOOTER_BG);
        stroke_round(rt, br, chk_b, 4.0f, hex_col(chk_hov ? C_TEXT_SUB : C_TOGGLE_STROKE), 1.25f);
    }
    draw_wstr_c(rt, br, L->tf_val, D2D1::RectF(chk_a.left + 26.0f, chk_a.top + 1.0f, chk_a.right, chk_a.top + 19.0f),
                L"Don't show launcher on startup", chk_hov ? C_TEXT : C_TEXT_SUB);
    draw_wstr_c(rt, br, L->tf_pill, D2D1::RectF(chk_a.left + 26.0f, chk_a.top + 19.0f, chk_a.right + 40.0f, chk_a.top + 35.0f),
                L"Hold Shift at launch or pass --launcher to reopen anytime", C_TEXT_MUTED);

    D2D1_RECT_F b_reset = rc_btn_reset();
    fill_round(rt, br, b_reset, 6.0f, lerp_col(C_CTRL, C_CTRL_HOV, L->btn_reset_hover));
    stroke_round(rt, br, b_reset, 6.0f, lerp_col(C_CTRL_STROKE, C_CARD_STROKE_H, L->btn_reset_hover), 1.0f);
    draw_wstr_c(rt, br, L->tf_val, b_reset, L"Reset defaults", C_TEXT, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);

    D2D1_RECT_F b_quit = rc_btn_quit();
    fill_round(rt, br, b_quit, 6.0f, lerp_col(C_CTRL, C_CTRL_HOV, L->btn_quit_hover));
    stroke_round(rt, br, b_quit, 6.0f, lerp_col(C_CTRL_STROKE, C_CARD_STROKE_H, L->btn_quit_hover), 1.0f);
    draw_wstr_c(rt, br, L->tf_val, b_quit, L"Exit", C_TEXT, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);

    // Golden Play button (cached gradient + cached sheen transform!)
    float p_off = L->btn_play_press * 1.5f;
    D2D1_RECT_F b_play = rc_btn_play();
    b_play.left += p_off; b_play.top += p_off; b_play.right -= p_off; b_play.bottom -= p_off;
    ID2D1LinearGradientBrush *pb = (L->btn_play_hover > 0.35f) ? R.br_play_hov : R.br_play;
    if (pb) rt->FillRoundedRectangle(D2D1::RoundedRect(b_play, 6.0f, 6.0f), pb);

    float cycle = std::fmod(L->time_s, 3.8f);
    if (cycle < 0.95f && R.br_sheen) {
        float sx = b_play.left - 50.0f + (cycle / 0.95f) * ((b_play.right - b_play.left) + 100.0f);
        rt->PushAxisAlignedClip(b_play, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        R.br_sheen->SetTransform(D2D1::Matrix3x2F::Translation(sx, b_play.top));
        rt->FillRectangle(b_play, R.br_sheen);
        rt->PopAxisAlignedClip();
    }
    draw_wstr_c(rt, br, L->tf_icon_s, D2D1::RectF(b_play.left + 28.0f, b_play.top, b_play.left + 48.0f, b_play.bottom),
                kGlyphPlay, C_GOLD_DARK, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
    draw_wstr_c(rt, br, L->tf_btn, D2D1::RectF(b_play.left + 16.0f, b_play.top, b_play.right, b_play.bottom),
                L"Play", C_GOLD_DARK, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);

    // ---- Animated Fluent ComboBox Flyout Overlay
    if (L->flyout_row >= 0 && L->flyout_anim > 0.01f) {
        compute_flyout_rect(L);
        const Row &r = L->rows[L->flyout_row];
        float fa = ease_out_cubic(L->flyout_anim);
        float y_slide = (1.0f - fa) * -8.0f;
        D2D1_RECT_F fr = D2D1::RectF(L->flyout_rc.left, L->flyout_rc.top + y_slide,
                                     L->flyout_rc.right, L->flyout_rc.bottom + y_slide);
        for (int s = 3; s >= 1; s--) {
            float off = (float)s * 3.0f;
            fill_round_hex(rt, br, D2D1::RectF(fr.left - off * 0.5f, fr.top + off * 0.6f,
                                               fr.right + off * 0.5f, fr.bottom + off),
                           10.0f, 0x000000, 0.17f * fa);
        }
        fill_round_hex(rt, br, fr, 8.0f, C_FLYOUT_BG, 0.98f * fa);
        stroke_round(rt, br, fr, 8.0f, hex_col(C_FLYOUT_STROKE, fa), 1.0f);

        for (int c = 0; c < r.nchoices; c++) {
            D2D1_RECT_F ir = D2D1::RectF(fr.left + 5.0f, fr.top + 5.0f + c * FLYOUT_ITEM_H,
                                         fr.right - 5.0f, fr.top + 5.0f + (c + 1) * FLYOUT_ITEM_H - 2.0f);
            bool sel = (c == r.choice_idx);
            bool hov = (L->hover_kind == HIT_FLYOUT_ITEM && L->hover_idx == c);
            if (hov) fill_round_hex(rt, br, ir, 5.0f, C_FLYOUT_HOV, fa);
            else if (sel) fill_round_hex(rt, br, ir, 5.0f, 0x2F2B36, fa);
            if (sel) {
                fill_round_hex(rt, br, D2D1::RectF(ir.left + 1.0f, ir.top + 7.0f, ir.left + 4.0f, ir.bottom - 7.0f),
                               1.5f, C_GOLD, fa);
            }
            draw_wstr_c(rt, br, L->tf_val, D2D1::RectF(ir.left + 14.0f, ir.top, ir.right - 10.0f, ir.bottom),
                        r.wlabels[c], sel ? C_TEXT : C_TEXT_SUB, fa);
        }
    }

    HRESULT hr = rt->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET && rt == L->hrt) {
        L->res.release();
        safe_release(L->hrt);
    }
}

static HitKind hit_test(Launcher *L, float dx, float dy, int *idx_out) {
    *idx_out = -1;
    if (L->flyout_row >= 0) {
        compute_flyout_rect(L);
        if (pt_in(L->flyout_rc, dx, dy)) {
            const Row &r = L->rows[L->flyout_row];
            int c = (int)((dy - (L->flyout_rc.top + 5.0f)) / FLYOUT_ITEM_H);
            if (c >= 0 && c < r.nchoices) {
                *idx_out = c;
                return HIT_FLYOUT_ITEM;
            }
        }
        return HIT_NONE;
    }

    if (pt_in(rc_btn_play(), dx, dy))  return HIT_BTN_PLAY;
    if (pt_in(rc_btn_quit(), dx, dy))  return HIT_BTN_QUIT;
    if (pt_in(rc_btn_reset(), dx, dy)) return HIT_BTN_RESET;
    if (pt_in(rc_skip_chk(), dx, dy))  return HIT_SKIP_CHK;

    for (int t = 0; t < TAB_COUNT; t++) {
        if (pt_in(rc_tab(t), dx, dy)) { *idx_out = t; return HIT_TAB; }
    }

    float top_y = list_top_y(L->tab);
    if (dx >= NAV_W && dy >= top_y && dy < BODY_H) {
        int vis[MAX_ROWS];
        int nvis = tab_rows(L, L->tab, vis, MAX_ROWS);
        for (int v = 0; v < nvis; v++) {
            D2D1_RECT_F rr = rc_row(L, v);
            if (!pt_in(rr, dx, dy)) continue;
            *idx_out = v;
            const Row &row = L->rows[vis[v]];
            if (row.from_env || row.disabled) return HIT_ROW_BODY;
            D2D1_RECT_F cl = rc_row_ctrl(rr, row.kind);
            if (pt_in(cl, dx, dy)) return HIT_ROW_CTRL;
            return HIT_ROW_BODY;
        }
    }
    return HIT_NONE;
}

static bool init_d2d_dw(Launcher *L) {
    L->mod_d2d = LoadLibraryW(L"d2d1.dll");
    L->mod_dw  = LoadLibraryW(L"dwrite.dll");
    if (!L->mod_d2d || !L->mod_dw) return false;

    auto fn_d2d = (PfnD2D1CreateFactory)GetProcAddress(L->mod_d2d, "D2D1CreateFactory");
    auto fn_dw  = (PfnDWriteCreateFactory)GetProcAddress(L->mod_dw, "DWriteCreateFactory");
    if (!fn_d2d || !fn_dw) return false;

    if (FAILED(fn_d2d(D2D1_FACTORY_TYPE_SINGLE_THREADED, kIID_ID2D1Factory, nullptr, (void **)&L->d2d))) return false;
    if (FAILED(fn_dw(DWRITE_FACTORY_TYPE_SHARED, kIID_IDWriteFactory, (IUnknown **)&L->dw))) return false;

    const wchar_t *f_text = has_font_family(L->dw, L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
    const wchar_t *f_disp = has_font_family(L->dw, L"Segoe UI Variable Display") ? L"Segoe UI Variable Display" : L"Segoe UI";
    const wchar_t *f_icon = has_font_family(L->dw, L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";

    auto mk = [&](const wchar_t *fam, DWRITE_FONT_WEIGHT wt, float sz, IDWriteTextFormat **out) {
        if (SUCCEEDED(L->dw->CreateTextFormat(fam, nullptr, wt, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                              sz, L"en-us", out)) && *out) {
            (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            IDWriteInlineObject *ell = nullptr;
            if (SUCCEEDED(L->dw->CreateEllipsisTrimmingSign(*out, &ell)) && ell) {
                DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                (*out)->SetTrimming(&trim, ell);
                ell->Release();
            }
        }
    };

    mk(f_disp, DWRITE_FONT_WEIGHT_BOLD,      29.0f, &L->tf_page);
    mk(f_disp, DWRITE_FONT_WEIGHT_BOLD,      17.0f, &L->tf_brand);
    mk(f_disp, DWRITE_FONT_WEIGHT_BLACK,     15.5f, &L->tf_mono);
    mk(f_text, DWRITE_FONT_WEIGHT_NORMAL,    14.0f, &L->tf_nav);
    mk(f_text, DWRITE_FONT_WEIGHT_SEMI_BOLD, 14.0f, &L->tf_card_t);
    mk(f_text, DWRITE_FONT_WEIGHT_NORMAL,    12.0f, &L->tf_card_s);
    mk(f_text, DWRITE_FONT_WEIGHT_NORMAL,    13.5f, &L->tf_val);
    mk(f_text, DWRITE_FONT_WEIGHT_SEMI_BOLD, 11.0f, &L->tf_pill);
    mk(f_text, DWRITE_FONT_WEIGHT_BOLD,      10.5f, &L->tf_pill_cap);
    mk(f_text, DWRITE_FONT_WEIGHT_BOLD,      14.5f, &L->tf_btn);
    mk(f_icon, DWRITE_FONT_WEIGHT_NORMAL,    15.0f, &L->tf_icon);
    mk(f_icon, DWRITE_FONT_WEIGHT_NORMAL,    11.0f, &L->tf_icon_s);
    return L->tf_page && L->tf_card_t && L->tf_val;
}

static void shutdown_d2d_dw(Launcher *L) {
    L->res.release();
    safe_release(L->hrt);
    safe_release(L->tf_page);
    safe_release(L->tf_brand);
    safe_release(L->tf_mono);
    safe_release(L->tf_nav);
    safe_release(L->tf_card_t);
    safe_release(L->tf_card_s);
    safe_release(L->tf_val);
    safe_release(L->tf_pill);
    safe_release(L->tf_pill_cap);
    safe_release(L->tf_btn);
    safe_release(L->tf_icon);
    safe_release(L->tf_icon_s);
    safe_release(L->dw);
    safe_release(L->d2d);
    if (L->mod_dw)  FreeLibrary(L->mod_dw),  L->mod_dw = nullptr;
    if (L->mod_d2d) FreeLibrary(L->mod_d2d), L->mod_d2d = nullptr;
}

static bool ensure_hwnd_rt(Launcher *L) {
    if (L->hrt) return true;
    RECT cr{};
    GetClientRect(L->hwnd, &cr);
    D2D1_SIZE_U sz = D2D1::SizeU((UINT32)std::max(1L, cr.right - cr.left), (UINT32)std::max(1L, cr.bottom - cr.top));
    D2D1_RENDER_TARGET_PROPERTIES rtp_hw = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_HARDWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
        L->dpi, L->dpi);
    D2D1_HWND_RENDER_TARGET_PROPERTIES hrtp = D2D1::HwndRenderTargetProperties(L->hwnd, sz, D2D1_PRESENT_OPTIONS_NONE);
    if (FAILED(L->d2d->CreateHwndRenderTarget(rtp_hw, hrtp, &L->hrt))) {
        D2D1_RENDER_TARGET_PROPERTIES rtp_def = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
            L->dpi, L->dpi);
        if (FAILED(L->d2d->CreateHwndRenderTarget(rtp_def, hrtp, &L->hrt))) return false;
    }
    L->hrt->SetDpi(L->dpi, L->dpi);
    create_cached_brushes(L->hrt, L->res);
    return L->res.solid != nullptr;
}

static void ensure_selected_visible(Launcher *L) {
    if (L->selected_vis < 0) return;
    float top = L->selected_vis * CARD_STEP;
    float bot = top + CARD_H;
    float view_h = BODY_H - list_top_y(L->tab) - 6.0f;
    if (top < L->scroll_target[L->tab]) L->scroll_target[L->tab] = top;
    if (bot > L->scroll_target[L->tab] + view_h) L->scroll_target[L->tab] = bot - view_h;
    clamp_scroll_target(L);
}

static LRESULT CALLBACK launcher_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Launcher *L = (Launcher *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        auto *cs = (CREATESTRUCTW *)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    if (!L) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_PAINT:
        ValidateRect(hwnd, nullptr);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE: {
        float dx = (float)GET_X_LPARAM(lp) * 96.0f / L->dpi;
        float dy = (float)GET_Y_LPARAM(lp) * 96.0f / L->dpi;
        L->mouse_x = dx;
        L->mouse_y = dy;
        int idx = -1;
        L->hover_kind = hit_test(L, dx, dy, &idx);
        L->hover_idx = idx;
        TRACKMOUSEEVENT tme{sizeof tme, TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        L->hover_kind = HIT_NONE;
        L->hover_idx = -1;
        L->mouse_x = -1000.0f;
        L->mouse_y = -1000.0f;
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            bool hand = (L->hover_kind == HIT_TAB || L->hover_kind == HIT_ROW_CTRL || L->hover_kind == HIT_FLYOUT_ITEM ||
                         L->hover_kind == HIT_SKIP_CHK || L->hover_kind == HIT_BTN_RESET ||
                         L->hover_kind == HIT_BTN_QUIT || L->hover_kind == HIT_BTN_PLAY);
            SetCursor(LoadCursorA(nullptr, hand ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEWHEEL: {
        if (L->flyout_row >= 0) {
            L->flyout_row = -1;
            L->flyout_vis = -1;
            return 0;
        }
        // Fractional precision support for both mice and precision touchpads
        float notches = (float)GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
        L->scroll_target[L->tab] -= notches * CARD_STEP * 1.15f;
        clamp_scroll_target(L);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        float dx = (float)GET_X_LPARAM(lp) * 96.0f / L->dpi;
        float dy = (float)GET_Y_LPARAM(lp) * 96.0f / L->dpi;
        int idx = -1;
        HitKind hk = hit_test(L, dx, dy, &idx);

        if (L->flyout_row >= 0) {
            if (hk == HIT_FLYOUT_ITEM && idx >= 0) row_set_choice(L, L->flyout_row, idx);
            L->flyout_row = -1;
            L->flyout_vis = -1;
            L->flyout_anim = 0.0f;
            return 0;
        }

        float ms = max_scroll(L, L->tab);
        float top_y = list_top_y(L->tab);
        if (ms > 0.0f && dx >= W_LOG - 20.0f && dy >= top_y && dy < BODY_H) {
            float track_h = BODY_H - top_y - 10.0f;
            float rel = std::clamp(dy - (top_y + 2.0f), 0.0f, track_h);
            L->scroll_target[L->tab] = (track_h > 0.0f) ? (rel / track_h) * ms : 0.0f;
            clamp_scroll_target(L);
            return 0;
        }

        int vis[MAX_ROWS];
        int nvis = tab_rows(L, L->tab, vis, MAX_ROWS);
        if (hk == HIT_TAB && idx >= 0 && idx < TAB_COUNT) {
            switch_tab(L, (TabId)idx);
        } else if ((hk == HIT_ROW_CTRL || hk == HIT_ROW_BODY) && idx >= 0 && idx < nvis) {
            L->selected_vis = idx;
            Row &r = L->rows[vis[idx]];
            if (!r.from_env && !r.disabled) {
                if (r.kind == ROW_TOGGLE) {
                    row_step(L, vis[idx], 1);
                } else if (hk == HIT_ROW_CTRL && r.nchoices > 0) {
                    L->flyout_row = vis[idx];
                    L->flyout_vis = idx;
                    L->flyout_anim = 0.0f;
                }
            }
        } else if (hk == HIT_SKIP_CHK) {
            L->skip_next = !L->skip_next;
        } else if (hk == HIT_BTN_RESET) {
            reset_to_defaults(L);
        } else if (hk == HIT_BTN_QUIT) {
            L->result = 0;
            L->done = 1;
            DestroyWindow(hwnd);
        } else if (hk == HIT_BTN_PLAY) {
            L->btn_play_press = 1.0f;
            commit_settings(L);
            L->result = 1;
            L->done = 1;
            DestroyWindow(hwnd);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        int vis[MAX_ROWS];
        int nvis = tab_rows(L, L->tab, vis, MAX_ROWS);
        if (wp == VK_ESCAPE) {
            if (L->flyout_row >= 0) {
                L->flyout_row = -1;
                L->flyout_vis = -1;
                L->flyout_anim = 0.0f;
                return 0;
            }
            L->result = 0;
            L->done = 1;
            DestroyWindow(hwnd);
            return 0;
        }
        if (wp == VK_RETURN) {
            if (L->flyout_row >= 0) {
                L->flyout_row = -1;
                L->flyout_vis = -1;
                L->flyout_anim = 0.0f;
                return 0;
            }
            commit_settings(L);
            L->result = 1;
            L->done = 1;
            DestroyWindow(hwnd);
            return 0;
        }
        if (L->flyout_row >= 0) {
            if (wp == VK_UP)   row_step(L, L->flyout_row, -1);
            if (wp == VK_DOWN) row_step(L, L->flyout_row,  1);
            return 0;
        }
        if (wp == VK_TAB || wp == 'E') {
            int dir = (wp == VK_TAB && (GetKeyState(VK_SHIFT) & 0x8000)) ? -1 : 1;
            switch_tab(L, (TabId)(((int)L->tab + dir + TAB_COUNT) % TAB_COUNT));
            return 0;
        }
        if (wp == 'Q') {
            switch_tab(L, (TabId)(((int)L->tab - 1 + TAB_COUNT) % TAB_COUNT));
            return 0;
        }
        if (wp == VK_DOWN && nvis > 0) {
            L->selected_vis = (L->selected_vis + 1) % nvis;
            ensure_selected_visible(L);
            return 0;
        }
        if (wp == VK_UP && nvis > 0) {
            L->selected_vis = (L->selected_vis <= 0) ? nvis - 1 : L->selected_vis - 1;
            ensure_selected_visible(L);
            return 0;
        }
        if ((wp == VK_LEFT || wp == VK_RIGHT || wp == VK_SPACE) && L->selected_vis >= 0 && L->selected_vis < nvis) {
            row_step(L, vis[L->selected_vis], wp == VK_LEFT ? -1 : 1);
            return 0;
        }
        return 0;
    }
    case WM_CLOSE:
        L->result = 0;
        L->done = 1;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void fill_hw_info(Launcher *L) {
    DEVMODEW dm{};
    dm.dmSize = sizeof dm;
    int mw = GetSystemMetrics(SM_CXSCREEN), mh = GetSystemMetrics(SM_CYSCREEN), hz = 60;
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) {
        if (dm.dmPelsWidth && dm.dmPelsHeight) mw = (int)dm.dmPelsWidth, mh = (int)dm.dmPelsHeight;
        if (dm.dmDisplayFrequency >= 24) hz = (int)dm.dmDisplayFrequency;
    }
    _snwprintf(L->w_hw1, 96, L"Display: %dx%d @ %d Hz", mw, mh, hz);
    _snwprintf(L->w_hw2, 96, L"CPU: %u logical threads", (unsigned)plat_cpu_usable());
}

static void render_offscreen_shot(Launcher *L, const char *shot_spec) {
    char path[PLAT_PATH_MAX];
    snprintf(path, sizeof path, "%s", shot_spec);
    int open_flyout = 0;
    char *colon = strrchr(path, ':');
    if (colon && colon > path + 2 && !strcmp(colon + 1, "open")) {
        open_flyout = 1;
        *colon = 0;
        colon = strrchr(path, ':');
    }
    if (colon && colon > path + 2 && isdigit((unsigned char)colon[1])) {
        int t = atoi(colon + 1);
        if (t >= 0 && t < TAB_COUNT) L->tab = (TabId)t;
        *colon = 0;
    }
    L->intro_anim = 1.0f;
    L->page_anim = 1.0f;
    L->nav_pill_y = rc_tab((int)L->tab).top + 9.0f;
    L->time_s = 1.6f;
    if (open_flyout) {
        int vis[MAX_ROWS];
        int nvis = tab_rows(L, L->tab, vis, MAX_ROWS);
        if (nvis > 0 && L->rows[vis[0]].kind == ROW_CHOICE) {
            L->flyout_row = vis[0];
            L->flyout_vis = 0;
            L->flyout_anim = 1.0f;
        }
    }

    L->dpi = 120.0f;
    UINT pw = (UINT)lrintf(W_LOG * L->dpi / 96.0f);
    UINT ph = (UINT)lrintf(H_LOG * L->dpi / 96.0f);

    HRESULT hr_com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory *wic = nullptr;
    IWICBitmap *bmp = nullptr;
    ID2D1RenderTarget *wrt = nullptr;
    CachedRes wres{};
    if (SUCCEEDED(CoCreateInstance(kCLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   kIID_IWICImagingFactory, (void **)&wic)) && wic) {
        if (SUCCEEDED(wic->CreateBitmap(pw, ph, kWICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)) && bmp) {
            D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                L->dpi, L->dpi);
            if (SUCCEEDED(L->d2d->CreateWicBitmapRenderTarget(bmp, rtp, &wrt)) && wrt) {
                wrt->SetDpi(L->dpi, L->dpi);
                create_cached_brushes(wrt, wres);
                render_scene(L, wrt, wres);
                IWICBitmapLock *lock = nullptr;
                WICRect wr{0, 0, (INT)pw, (INT)ph};
                if (SUCCEEDED(bmp->Lock(&wr, WICBitmapLockRead, &lock)) && lock) {
                    UINT stride = 0, bsz = 0;
                    BYTE *data = nullptr;
                    if (SUCCEEDED(lock->GetStride(&stride)) && SUCCEEDED(lock->GetDataPointer(&bsz, &data)) && data) {
                        auto *rgba = (uint8_t *)malloc((size_t)pw * ph * 4);
                        if (rgba) {
                            for (UINT y = 0; y < ph; y++) {
                                const uint8_t *src = data + (size_t)y * stride;
                                uint8_t *dst = rgba + (size_t)y * pw * 4;
                                for (UINT x = 0; x < pw; x++) {
                                    dst[x * 4 + 0] = src[x * 4 + 2];
                                    dst[x * 4 + 1] = src[x * 4 + 1];
                                    dst[x * 4 + 2] = src[x * 4 + 0];
                                    dst[x * 4 + 3] = 255;
                                }
                            }
                            rt_write_png(path, rgba, pw, ph);
                            free(rgba);
                            rt_logf("launcher: saved fast D2D screenshot %s (%ux%u, tab %s)\n", path, pw, ph, kTabNames[L->tab]);
                        }
                    }
                    lock->Release();
                }
            }
        }
    }
    wres.release();
    safe_release(wrt);
    safe_release(bmp);
    safe_release(wic);
    if (SUCCEEDED(hr_com)) CoUninitialize();
}

extern "C" int launcher_should_show(int force_show, int force_hide) {
    if (force_hide) return 0;
    if (force_show) return 1;
    const char *gpu = rt_config()->gpu;
    if ((gpu && !strcmp(gpu, "null")) || rt_config()->seconds > 0 || rt_config()->shot) return 0;
    const char *hl = cfg_get("DKB_HEADLESS");
    if (hl && *hl && strcmp(hl, "0") != 0) return 0;
    const char *script = cfg_get("DKB_INPUT_SCRIPT");
    if (script && *script) return 0;
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) return 1;
    return cfg_bool("DKB_LAUNCHER");
}

extern "C" int launcher_run(const char *shot_spec) {
    Launcher L{};
    L.dpi = (float)GetDpiForSystem();
    if (L.dpi < 96.0f) L.dpi = 96.0f;
    init_motes(&L);
    probe_capabilities(&L.caps);
    init_rows(&L);
    fill_hw_info(&L);
    L.nav_pill_y = rc_tab((int)L.tab).top + 9.0f;
    QueryPerformanceFrequency(&L.qpc_freq);
    QueryPerformanceCounter(&L.qpc_prev);

    if (!init_d2d_dw(&L)) {
        shutdown_d2d_dw(&L);
        return shot_spec ? 0 : 1;
    }
    init_cached_strings(&L);

    if (shot_spec && *shot_spec) {
        render_offscreen_shot(&L, shot_spec);
        shutdown_d2d_dw(&L);
        return 0;
    }

    HRESULT hr_com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    HINSTANCE hinst = GetModuleHandleW(nullptr);
    const wchar_t *cls_name = L"DkbBananzaFluentLauncherWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = launcher_wndproc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = cls_name;
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT wr{0, 0, (LONG)lrintf(W_LOG * L.dpi / 96.0f), (LONG)lrintf(H_LOG * L.dpi / 96.0f)};
    AdjustWindowRectExForDpi(&wr, style, FALSE, 0, (UINT)L.dpi);
    int win_w = wr.right - wr.left, win_h = wr.bottom - wr.top;
    int sx = std::max(0, (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2);
    int sy = std::max(0, (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2);

    const wchar_t *wtitle = rt_game_version ? L"Tears of the Kingdom" : L"Donkey Kong Bananza — Performance Edition";
    L.hwnd = CreateWindowExW(0, cls_name, wtitle, style, sx, sy, win_w, win_h, nullptr, nullptr, hinst, &L);
    if (!L.hwnd) {
        shutdown_d2d_dw(&L);
        return 1;
    }

    BOOL dark = TRUE;
    if (FAILED(DwmSetWindowAttribute(L.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark))) {
        DwmSetWindowAttribute(L.hwnd, 19, &dark, sizeof dark);
    }
    DWORD corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(L.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof corner);
    COLORREF cap_col = RGB(0x12, 0x11, 0x15);
    DwmSetWindowAttribute(L.hwnd, DWMWA_CAPTION_COLOR, &cap_col, sizeof cap_col);
    COLORREF bdr_col = RGB(0x3A, 0x33, 0x24);
    DwmSetWindowAttribute(L.hwnd, DWMWA_BORDER_COLOR, &bdr_col, sizeof bdr_col);

    UINT win_dpi = GetDpiForWindow(L.hwnd);
    if (win_dpi >= 96 && (float)win_dpi != L.dpi) {
        L.dpi = (float)win_dpi;
        RECT r2{0, 0, (LONG)lrintf(W_LOG * L.dpi / 96.0f), (LONG)lrintf(H_LOG * L.dpi / 96.0f)};
        AdjustWindowRectExForDpi(&r2, style, FALSE, 0, (UINT)L.dpi);
        win_w = r2.right - r2.left;
        win_h = r2.bottom - r2.top;
        sx = std::max(0, (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2);
        sy = std::max(0, (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2);
        SetWindowPos(L.hwnd, nullptr, sx, sy, win_w, win_h, SWP_NOZORDER);
    }

    ShowWindow(L.hwnd, SW_SHOW);
    UpdateWindow(L.hwnd);
    SetForegroundWindow(L.hwnd);

    // True VSync-locked render loop (runs smoothly at full monitor refresh — 144 Hz / 60 Hz — with zero WM_TIMER jitter!)
    MSG m{};
    while (!L.done) {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) {
                L.done = 1;
                break;
            }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (L.done) break;
        if (IsIconic(L.hwnd)) {
            WaitMessage();
            QueryPerformanceCounter(&L.qpc_prev);
            continue;
        }
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        float dt = L.qpc_freq.QuadPart > 0
            ? (float)(now.QuadPart - L.qpc_prev.QuadPart) / (float)L.qpc_freq.QuadPart
            : (1.0f / 60.0f);
        L.qpc_prev = now;
        step_animations(&L, dt);
        if (ensure_hwnd_rt(&L)) {
            render_scene(&L, L.hrt, L.res);  // EndDraw() paces directly to display VSync
        } else {
            Sleep(16);
        }
    }

    shutdown_d2d_dw(&L);
    if (SUCCEEDED(hr_com)) CoUninitialize();
    UnregisterClassW(cls_name, hinst);
    return L.result;
}
