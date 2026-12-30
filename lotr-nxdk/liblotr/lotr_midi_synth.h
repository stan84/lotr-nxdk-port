/****************************************************************************
    lotr_midi_synth.h
    Lightweight zero-dependency Standard MIDI File (SMF 0/1) FM synthesizer
    for Original Xbox (nxdk) — no SDL2_mixer or external SoundFont required.
*****************************************************************************/
#ifndef _LOTR_MIDI_SYNTH_H
#define _LOTR_MIDI_SYNTH_H

#include <SDL_types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize precomputed lookup tables for the given output sample rate. */
extern void lotr_midi_synth_init(int sample_rate);

/* Start playing an in-memory Standard MIDI File (MThd/MTrk).
 * Caller must hold audio lock if called while audio callback is active.
 * Returns 1 on success, 0 if data is invalid. */
extern int lotr_midi_synth_play(const Uint8 *data, int size, int loop);

/* Stop playback immediately and silence all voices. */
extern void lotr_midi_synth_stop(void);

/* Returns 1 while a track is actively playing. */
extern int lotr_midi_synth_is_playing(void);

/* Render one mono sample scaled roughly to [-96..+96] (safe headroom for
 * mixing with 8-bit SFX in lotr_audio_callback). */
extern int lotr_midi_synth_next_sample(void);

/* Set master MIDI music volume (0..100, default 70). */
extern void lotr_midi_synth_set_volume(int percent);

#ifdef __cplusplus
}
#endif

#endif /* _LOTR_MIDI_SYNTH_H */
