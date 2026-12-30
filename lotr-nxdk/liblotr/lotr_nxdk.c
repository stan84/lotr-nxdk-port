/****************************************************************************
    lotr_nxdk.c
    Original Xbox (nxdk) SDL2 video, software audio mixer & controller backend
    Replaces lotr_sdl2.c with zero SDL2_mixer / libhqx dependencies.
*****************************************************************************/
#include "lotr.h"
#include "lotr_sdl.h"
#include "lotr_midi_synth.h"
#include "midi.h"

#ifdef NXDK
#include "compat_nxdk.h"
#include <hal/video.h>
#include <hal/debug.h>
#endif

#include <SDL.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* Display geometry for Original Xbox 640x480 NTSC/PAL frame */
#define XBOX_DISP_WIDTH  640
#define XBOX_DISP_HEIGHT 480

/* Persistent SDL2 video objects (avoids per-frame allocation/fragmentation) */
static SDL_Window *main_window = NULL;
static SDL_Renderer *main_renderer = NULL;
static SDL_Texture *screen_texture = NULL;
static SDL_Rect screen_dst_rect;

/* Precomputed ARGB8888 palette + 320x200 staging buffer */
static Uint32 palette_argb[256];
static Uint32 framebuffer32[SCREEN_WIDTH * SCREEN_HEIGHT];

/* Direct SDL2 software audio mixer (replaces SDL2_mixer) */
#define SFX_MAX_CHANNELS 8

typedef struct {
    const Uint8 *data;
    int size;
    int pos;
    int active;
} SfxChannel;

static SDL_AudioDeviceID audio_device = 0;
static SfxChannel sfx_channels[SFX_MAX_CHANNELS];

/* Keyboard / virtual-input FIFO buffer */
#define KEYBOARDBUFFERESIZE 32
static int lotr_keybufferpos = 0;
static int lotr_keybuffer[KEYBOARDBUFFERESIZE];

static int lotr_input_disabled = 0;
static int lotr_key_left_pressed = 0;
static int lotr_key_right_pressed = 0;
static int lotr_key_up_pressed = 0;
static int lotr_key_down_pressed = 0;
static int lotr_key_esc_pressed = 0;
static int lotr_key_shift_pressed = 0;
static int lotr_key_ctrl_pressed = 0;

/* Xbox Controller state */
static SDL_GameController *pad = NULL;
static int stick_left_held = 0;
static int stick_right_held = 0;
static int stick_up_held = 0;
static int stick_down_held = 0;
static int trigger_left_held = 0;
static int trigger_right_held = 0;
static int btn_start_held = 0;
static int btn_back_held = 0;
static int btn_l3_held = 0;
static int btn_r3_held = 0;

/* Simple controller text-entry helper (toggle with L3+R3 for NPC questions) */
static int osk_active = 0;
static int osk_char_idx = 0;
static const char osk_charset[] = "abcdefghijklmnopqrstuvwxyz0123456789 ";

#define STICK_DEADZONE   12000
#define TRIGGER_THRESHOLD 16000

/* ---------- Input Queue Helper ---------- */

static void
push_key(int keysym)
{
    if (lotr_input_disabled)
        return;
    if (lotr_keybufferpos < KEYBOARDBUFFERESIZE) {
        if (keysym >= SDLK_KP_0 && keysym <= SDLK_KP_9)
            keysym = keysym - SDLK_KP_0 + '0';
        lotr_keybuffer[lotr_keybufferpos++] = keysym;
    }
}

/* ---------- Direct SDL2 Audio Callback ---------- */

void
lotr_nxdk_lock_audio(void)
{
    if (audio_device != 0)
        SDL_LockAudioDevice(audio_device);
}

void
lotr_nxdk_unlock_audio(void)
{
    if (audio_device != 0)
        SDL_UnlockAudioDevice(audio_device);
}

static void SDLCALL
lotr_audio_callback(void *userdata, Uint8 *stream, int len)
{
    int i, ch;
#ifdef CD_VERSION
    /* Signed 8-bit PCM */
    Sint8 *out = (Sint8 *)stream;
    for (i = 0; i < len; ++i) {
        int mix = lotr_midi_synth_next_sample();
        for (ch = 0; ch < SFX_MAX_CHANNELS; ++ch) {
            if (!sfx_channels[ch].active)
                continue;
            mix += (Sint8)sfx_channels[ch].data[sfx_channels[ch].pos++];
            if (sfx_channels[ch].pos >= sfx_channels[ch].size)
                sfx_channels[ch].active = 0;
        }
        if (mix > 127)
            mix = 127;
        else if (mix < -128)
            mix = -128;
        out[i] = (Sint8)mix;
    }
#else
    /* Unsigned 8-bit PCM (silence = 128) */
    for (i = 0; i < len; ++i) {
        int mix = lotr_midi_synth_next_sample();
        for (ch = 0; ch < SFX_MAX_CHANNELS; ++ch) {
            if (!sfx_channels[ch].active)
                continue;
            mix += ((int)sfx_channels[ch].data[sfx_channels[ch].pos++]) - 128;
            if (sfx_channels[ch].pos >= sfx_channels[ch].size)
                sfx_channels[ch].active = 0;
        }
        mix += 128;
        if (mix > 255)
            mix = 255;
        else if (mix < 0)
            mix = 0;
        stream[i] = (Uint8)mix;
    }
#endif
    (void)userdata;
}

/* ---------- Controller Open / Close ---------- */

static void
try_open_controller(int index)
{
    if (pad != NULL)
        return;
    if (SDL_IsGameController(index)) {
        pad = SDL_GameControllerOpen(index);
    }
}

/* ---------- System Init / Shutdown ---------- */

void
lotr_system_init(void)
{
    SDL_AudioSpec desired, obtained;
    int i;
    int target_w, target_h;

#ifdef NXDK
    lotr_nxdk_init_storage();
    XVideoSetMode(XBOX_DISP_WIDTH, XBOX_DISP_HEIGHT, 32, REFRESH_DEFAULT);
#endif

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) < 0) {
#ifdef NXDK
        lotr_nxdk_fatal_screen("SDL_Init failed", SDL_GetError());
#else
        fprintf(stderr, "Could not initialize SDL: %s.\n", SDL_GetError());
#endif
        exit(1);
    }

    main_window = SDL_CreateWindow(
        "Lord of the Rings",
        SDL_WINDOWPOS_UNDEFINED,
        SDL_WINDOWPOS_UNDEFINED,
        XBOX_DISP_WIDTH,
        XBOX_DISP_HEIGHT,
#ifdef NXDK
        SDL_WINDOW_FULLSCREEN
#else
        SDL_WINDOW_SHOWN
#endif
    );

    if (main_window == NULL) {
#ifdef NXDK
        lotr_nxdk_fatal_screen("SDL_CreateWindow failed", SDL_GetError());
#else
        fprintf(stderr, "Couldn't create window: %s\n", SDL_GetError());
#endif
        exit(1);
    }

    main_renderer = SDL_CreateRenderer(main_window, -1, SDL_RENDERER_ACCELERATED);
    if (main_renderer == NULL)
        main_renderer = SDL_CreateRenderer(main_window, -1, 0);

    if (main_renderer == NULL) {
#ifdef NXDK
        lotr_nxdk_fatal_screen("SDL_CreateRenderer failed", SDL_GetError());
#else
        fprintf(stderr, "Couldn't create renderer: %s\n", SDL_GetError());
#endif
        exit(1);
    }

    SDL_RenderSetLogicalSize(main_renderer, XBOX_DISP_WIDTH, XBOX_DISP_HEIGHT);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");

    screen_texture = SDL_CreateTexture(
        main_renderer,
        SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        SCREEN_WIDTH,
        SCREEN_HEIGHT
    );

    if (screen_texture == NULL) {
#ifdef NXDK
        lotr_nxdk_fatal_screen("SDL_CreateTexture failed", SDL_GetError());
#else
        fprintf(stderr, "Couldn't create streaming texture: %s\n", SDL_GetError());
#endif
        exit(1);
    }

    /* Crisp integer 2x scaling: 320x200 -> 640x400 centered in 640x480 */
    target_w = SCREEN_WIDTH * SCREEN_FACT;
    target_h = SCREEN_HEIGHT * SCREEN_FACT;
    if (target_w > XBOX_DISP_WIDTH || target_h > XBOX_DISP_HEIGHT) {
        target_w = XBOX_DISP_WIDTH;
        target_h = (SCREEN_HEIGHT * XBOX_DISP_WIDTH) / SCREEN_WIDTH;
    }
    screen_dst_rect.w = target_w;
    screen_dst_rect.h = target_h;
    screen_dst_rect.x = (XBOX_DISP_WIDTH - target_w) / 2;
    screen_dst_rect.y = (XBOX_DISP_HEIGHT - target_h) / 2;

    memset(palette_argb, 0, sizeof(palette_argb));
    memset(framebuffer32, 0, sizeof(framebuffer32));
    memset(sfx_channels, 0, sizeof(sfx_channels));

    /* Open first connected Original Xbox controller */
    for (i = 0; i < SDL_NumJoysticks(); ++i) {
        try_open_controller(i);
        if (pad)
            break;
    }

    /* Initialize direct SDL2 audio device for SFX playback */
    memset(&desired, 0, sizeof(desired));
    desired.freq = 22050;
#ifdef CD_VERSION
    desired.format = AUDIO_S8;
#else
    desired.format = AUDIO_U8;
#endif
    desired.channels = 1;
    desired.samples = 1024;
    desired.callback = lotr_audio_callback;

    audio_device = SDL_OpenAudioDevice(NULL, 0, &desired, &obtained, 0);
    if (audio_device != 0) {
        lotr_midi_synth_init(obtained.freq > 0 ? obtained.freq : 22050);
        lotr_midi_synth_set_volume(75);
        midi_disabled = 0;
        SDL_PauseAudioDevice(audio_device, 0);
    } else {
        midi_disabled = 1;
    }

    lotr_reset_keyboard();
    lotr_input_disabled = 0;
    srand((unsigned int)time(NULL));
}

void
lotr_system_close(void)
{
    if (audio_device != 0) {
        SDL_CloseAudioDevice(audio_device);
        audio_device = 0;
    }
    if (pad != NULL) {
        SDL_GameControllerClose(pad);
        pad = NULL;
    }
    if (screen_texture != NULL) {
        SDL_DestroyTexture(screen_texture);
        screen_texture = NULL;
    }
    if (main_renderer != NULL) {
        SDL_DestroyRenderer(main_renderer);
        main_renderer = NULL;
    }
    if (main_window != NULL) {
        SDL_DestroyWindow(main_window);
        main_window = NULL;
    }
    SDL_Quit();
}

/* ---------- SFX Playback ---------- */

void
play_sample(Uint8 *data, int size)
{
    int i;
    if (audio_device == 0 || data == NULL || size <= 0)
        return;

    SDL_LockAudioDevice(audio_device);
    for (i = 0; i < SFX_MAX_CHANNELS; ++i) {
        if (!sfx_channels[i].active) {
            sfx_channels[i].data = data;
            sfx_channels[i].size = size;
            sfx_channels[i].pos = 0;
            sfx_channels[i].active = 1;
            break;
        }
    }
    SDL_UnlockAudioDevice(audio_device);
}

void
stop_sample(Uint8 *data)
{
    int i;
    if (audio_device == 0)
        return;

    SDL_LockAudioDevice(audio_device);
    for (i = 0; i < SFX_MAX_CHANNELS; ++i) {
        if (sfx_channels[i].active && sfx_channels[i].data == data)
            sfx_channels[i].active = 0;
    }
    SDL_UnlockAudioDevice(audio_device);
}

int
playing_sample(void)
{
    int i, active = 0;
    if (audio_device == 0)
        return 0;

    SDL_LockAudioDevice(audio_device);
    for (i = 0; i < SFX_MAX_CHANNELS; ++i) {
        if (sfx_channels[i].active) {
            active = 1;
            break;
        }
    }
    SDL_UnlockAudioDevice(audio_device);
    return active;
}

/* ---------- Input Event Handling ---------- */

static void
handle_dir_state(int pressed, int *prev_state, int *key_flag, int keysym)
{
    if (pressed && !(*prev_state)) {
        *key_flag = 1;
        push_key(keysym);
    } else if (!pressed && *prev_state) {
        *key_flag = 0;
    }
    *prev_state = pressed;
}

static void
handle_controller_button(Uint8 button, int pressed)
{
    if (button == SDL_CONTROLLER_BUTTON_START)
        btn_start_held = pressed;
    else if (button == SDL_CONTROLLER_BUTTON_BACK)
        btn_back_held = pressed;
    else if (button == SDL_CONTROLLER_BUTTON_LEFTSTICK)
        btn_l3_held = pressed;
    else if (button == SDL_CONTROLLER_BUTTON_RIGHTSTICK)
        btn_r3_held = pressed;

    /* BACK + START chord cleanly exits back to Xbox dashboard */
    if (btn_back_held && btn_start_held) {
        exit(0);
    }

    /* L3 + R3 toggles quick letter entry helper for NPC question prompts */
    if (pressed && btn_l3_held && btn_r3_held) {
        osk_active = !osk_active;
        return;
    }

    switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
            lotr_key_left_pressed = pressed;
            if (pressed) {
                if (osk_active) {
                    int len = (int)sizeof(osk_charset) - 1;
                    osk_char_idx = (osk_char_idx - 1 + len) % len;
                    push_key(KEY_BACKSPACE);
                    push_key((int)osk_charset[osk_char_idx]);
                } else {
                    push_key(SDLK_LEFT);
                }
            }
            break;

        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
            lotr_key_right_pressed = pressed;
            if (pressed) {
                if (osk_active) {
                    int len = (int)sizeof(osk_charset) - 1;
                    osk_char_idx = (osk_char_idx + 1) % len;
                    push_key(KEY_BACKSPACE);
                    push_key((int)osk_charset[osk_char_idx]);
                } else {
                    push_key(SDLK_RIGHT);
                }
            }
            break;

        case SDL_CONTROLLER_BUTTON_DPAD_UP:
            lotr_key_up_pressed = pressed;
            if (pressed)
                push_key(osk_active ? (int)osk_charset[osk_char_idx] : SDLK_UP);
            break;

        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
            lotr_key_down_pressed = pressed;
            if (pressed)
                push_key(osk_active ? KEY_BACKSPACE : SDLK_DOWN);
            break;

        case SDL_CONTROLLER_BUTTON_A:
            if (pressed)
                push_key(KEY_ENTER);
            break;

        case SDL_CONTROLLER_BUTTON_B:
            if (pressed)
                push_key(osk_active ? KEY_BACKSPACE : 'x');
            break;

        case SDL_CONTROLLER_BUTTON_X:
            if (pressed)
                push_key(' ');
            break;

        case SDL_CONTROLLER_BUTTON_Y:
            if (pressed)
                push_key('g');
            break;

        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
            if (pressed)
                push_key('u');
            break;

        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
            if (pressed)
                push_key('t');
            break;

        case SDL_CONTROLLER_BUTTON_START:
            if (pressed)
                lotr_key_esc_pressed = 1;
            break;

        case SDL_CONTROLLER_BUTTON_BACK:
            if (pressed)
                push_key('c');
            break;

        case SDL_CONTROLLER_BUTTON_RIGHTSTICK:
            if (pressed && !btn_l3_held)
                push_key('m');
            break;

        case SDL_CONTROLLER_BUTTON_LEFTSTICK:
            if (pressed && !btn_r3_held)
                push_key('h');
            break;

        default:
            break;
    }
}

void
lotr_poll_events(void)
{
    SDL_Event event;

    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_CONTROLLERDEVICEADDED:
                try_open_controller(event.cdevice.which);
                break;

            case SDL_CONTROLLERDEVICEREMOVED:
                if (pad &&
                    SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) ==
                        event.cdevice.which) {
                    SDL_GameControllerClose(pad);
                    pad = NULL;
                }
                break;

            case SDL_CONTROLLERBUTTONDOWN:
                handle_controller_button(event.cbutton.button, 1);
                break;

            case SDL_CONTROLLERBUTTONUP:
                handle_controller_button(event.cbutton.button, 0);
                break;

            case SDL_CONTROLLERAXISMOTION:
                if (event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) {
                    handle_dir_state(event.caxis.value < -STICK_DEADZONE,
                                     &stick_left_held, &lotr_key_left_pressed,
                                     SDLK_LEFT);
                    handle_dir_state(event.caxis.value > STICK_DEADZONE,
                                     &stick_right_held, &lotr_key_right_pressed,
                                     SDLK_RIGHT);
                } else if (event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
                    handle_dir_state(event.caxis.value < -STICK_DEADZONE,
                                     &stick_up_held, &lotr_key_up_pressed,
                                     SDLK_UP);
                    handle_dir_state(event.caxis.value > STICK_DEADZONE,
                                     &stick_down_held, &lotr_key_down_pressed,
                                     SDLK_DOWN);
                } else if (event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
                    int held = event.caxis.value > TRIGGER_THRESHOLD;
                    lotr_key_shift_pressed = held;
                    if (held && !trigger_left_held)
                        push_key('v');
                    trigger_left_held = held;
                } else if (event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
                    int held = event.caxis.value > TRIGGER_THRESHOLD;
                    lotr_key_ctrl_pressed = held;
                    if (held && !trigger_right_held)
                        push_key('a');
                    trigger_right_held = held;
                }
                break;

            /* USB Keyboard passthrough on Xbox / Desktop testing */
            case SDL_KEYDOWN:
                push_key(event.key.keysym.sym);
                switch (event.key.keysym.sym) {
                    case SDLK_ESCAPE:
                        lotr_key_esc_pressed = 1;
                        break;
                    case SDLK_LEFT:
                        lotr_key_left_pressed = 1;
                        break;
                    case SDLK_RIGHT:
                        lotr_key_right_pressed = 1;
                        break;
                    case SDLK_UP:
                        lotr_key_up_pressed = 1;
                        break;
                    case SDLK_DOWN:
                        lotr_key_down_pressed = 1;
                        break;
                    case SDLK_LSHIFT:
                    case SDLK_RSHIFT:
                        lotr_key_shift_pressed = 1;
                        break;
                    case SDLK_LCTRL:
                    case SDLK_RCTRL:
                        lotr_key_ctrl_pressed = 1;
                        break;
                    default:
                        break;
                }
                break;

            case SDL_KEYUP:
                switch (event.key.keysym.sym) {
                    case SDLK_LEFT:
                        lotr_key_left_pressed = 0;
                        break;
                    case SDLK_RIGHT:
                        lotr_key_right_pressed = 0;
                        break;
                    case SDLK_UP:
                        lotr_key_up_pressed = 0;
                        break;
                    case SDLK_DOWN:
                        lotr_key_down_pressed = 0;
                        break;
                    case SDLK_LSHIFT:
                    case SDLK_RSHIFT:
                        lotr_key_shift_pressed = 0;
                        break;
                    case SDLK_LCTRL:
                    case SDLK_RCTRL:
                        lotr_key_ctrl_pressed = 0;
                        break;
                    default:
                        break;
                }
                break;

            case SDL_QUIT:
                exit(0);
                break;

            default:
                break;
        }
    }
}

void
lotr_reset_keyboard(void)
{
    lotr_poll_events();
    lotr_keybufferpos = 0;
    lotr_key_left_pressed = 0;
    lotr_key_right_pressed = 0;
    lotr_key_up_pressed = 0;
    lotr_key_down_pressed = 0;
    lotr_key_esc_pressed = 0;
    lotr_key_shift_pressed = 0;
    lotr_key_ctrl_pressed = 0;
}

int
lotr_kb_hit(void)
{
    lotr_poll_events();
    return lotr_keybufferpos != 0;
}

int
lotr_get_key(void)
{
    int i, key;
    lotr_poll_events();
    if (lotr_keybufferpos == 0)
        return 0;
    key = lotr_keybuffer[0];
    lotr_keybufferpos--;
    for (i = 0; i < lotr_keybufferpos; ++i)
        lotr_keybuffer[i] = lotr_keybuffer[i + 1];
    return key;
}

void
lotr_input_disable(void)
{
    lotr_input_disabled = 1;
}

void
lotr_input_enable(void)
{
    lotr_input_disabled = 0;
}

int lotr_key_left()  { return lotr_key_left_pressed; }
int lotr_key_right() { return lotr_key_right_pressed; }
int lotr_key_up()    { return lotr_key_up_pressed; }
int lotr_key_down()  { return lotr_key_down_pressed; }
int lotr_key_esc()   { return lotr_key_esc_pressed; }
int lotr_key_shift() { return lotr_key_shift_pressed; }
int lotr_key_ctrl()  { return lotr_key_ctrl_pressed; }

/* ---------- Video Output (320x200x8 -> persistent ARGB8888 texture) ---------- */

void
lotr_show_screen(Uint8 *newscreen)
{
    int i;
    const int total = SCREEN_WIDTH * SCREEN_HEIGHT;

    for (i = 0; i < total; ++i)
        framebuffer32[i] = palette_argb[newscreen[i]];

    SDL_UpdateTexture(screen_texture, NULL, framebuffer32,
                      SCREEN_WIDTH * (int)sizeof(Uint32));
    SDL_SetRenderDrawColor(main_renderer, 0, 0, 0, 255);
    SDL_RenderClear(main_renderer);
    SDL_RenderCopy(main_renderer, screen_texture, NULL, &screen_dst_rect);
    SDL_RenderPresent(main_renderer);
}

void
lotr_system_set_palette(Uint8 *palette, int firstcolor, int ncolors)
{
    int i, c;
    if (ncolors > 0x100 || firstcolor < 0 || firstcolor + ncolors > 0x100)
        return;
    for (i = 0; i < ncolors; ++i) {
        Uint32 r, g, b;
        c = firstcolor + i;
        r = (Uint32)(palette[3 * c + 0] * 4);
        g = (Uint32)(palette[3 * c + 1] * 4);
        b = (Uint32)(palette[3 * c + 2] * 4);
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        palette_argb[c] = 0xFF000000U | (r << 16) | (g << 8) | b;
    }
}
