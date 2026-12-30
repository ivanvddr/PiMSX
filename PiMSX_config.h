/*
 * Questo file fa parte del progetto PiMSX.
 *
 * Copyright (C) 2026 Ivan Vettori
 *
 * Questo file è opera originale dell'autore e viene rilasciato
 * sotto licenza GNU General Public License v3.0.
 * Puoi ridistribuirlo e/o modificarlo secondo i termini della GPLv3.
 *
 * Questo programma è distribuito nella speranza che sia utile,
 * ma SENZA ALCUNA GARANZIA; senza neppure la garanzia implicita
 * di COMMERCIABILITÀ o IDONEITÀ PER UN PARTICOLARE SCOPO.
 * Vedi la licenza GPLv3 per maggiori dettagli.
 */
// ============================================================
// PiMSX - uscita audio, pacing audio-locked e pin che ne dipendono
// ============================================================
#pragma once
#include "hot.h"

// ---- Uscita audio: scegline una ----
#define AUDIO_OUT_I2S            1      // DAC/amplificatore I2S (MAX98357A)
#define AUDIO_OUT_PWM            2      // PWM + filtro RC -> PAM8403 (hardware originale PiMSX)
#ifndef AUDIO_OUTPUT
#define AUDIO_OUTPUT             AUDIO_OUT_I2S     // <-- cambia qui
#endif
#if AUDIO_OUTPUT != AUDIO_OUT_I2S && AUDIO_OUTPUT != AUDIO_OUT_PWM
#error "AUDIO_OUTPUT deve essere AUDIO_OUT_I2S o AUDIO_OUT_PWM"
#endif

// ---- Audio I2S (MAX98357A) ----
#define I2S_BCLK_PIN             26     // BCLK  -> MAX98357A BCLK
                                        // LRCLK = BCLK+1 = GP27 (imposto dalla libreria) -> MAX98357A LRC
#define I2S_DIN_PIN              28     // DATA  -> MAX98357A DIN
#define I2S_GAIN_Q8              90     // 256 = guadagno 1.0 (il MAX98357A e' rumoroso: parti basso)

// ---- Audio PWM (PAM8403) ----
#define PWM_AUDIO_PIN            15     // stesso pin e stesso filtro RC della versione precedente
#define PWM_AUDIO_BITS           11     // risoluzione; portante = clock Pico / 2^bit (~146 kHz a 300 MHz)
#define PWM_GAIN_Q8              36     // ~ AY_MASTER_VOLUME 20 della versione precedente

// Volume regolabile dal menu principale (VOLUME, joystick sinistra/destra): livelli 0..STEPS, 0 = muto.
// Al livello AUDIO_VOLUME_DEFAULT il guadagno e' quello nominale (I2S_GAIN_Q8 / PWM_GAIN_Q8).
#define AUDIO_VOLUME_STEPS       10
#define AUDIO_VOLUME_DEFAULT     7

// ---- Pin che cambiano con l'uscita audio ----
// I2S: MAX98357A su GP26/27/28, PS/2 CLK 15 / DATA 14, reset GP1,
//       un solo joystick su GP2..6 con pulsante di cambio porta su GP22 (vedi sotto).
// PWM = hardware originale di PiMSX: PS/2 28/27, reset 26, due joystick.
#if AUDIO_OUTPUT == AUDIO_OUT_I2S
#define PS2_CLOCK_PIN            15
#define PS2_DATA_PIN             14
#define REBOOT_BUTTON_PIN        1
#define AUDIO_GAIN_Q8            I2S_GAIN_Q8
#define AUDIO_OUT_NAME           "I2S"
#else
#define PS2_CLOCK_PIN            28
#define PS2_DATA_PIN             27
#define REBOOT_BUTTON_PIN        26
#define AUDIO_GAIN_Q8            PWM_GAIN_Q8
#define AUDIO_OUT_NAME           "PWM"
#endif

// ---- Joystick singolo + switch porta  ----
// 1 = un solo joystick fisico (GP2..6, pin JOY1) collegato al connettore MSX 1 o 2;
//     il pulsante su JOY_PORT_SWITCH_PIN (verso GND) alterna la porta, con messaggio a schermo.
// 0 = due joystick fisici (JOY1 -> connettore 1, JOY2 su GP7/8/9/1/0 -> connettore 2).
#ifndef JOY_SINGLE_PORT_SWITCH
#if AUDIO_OUTPUT == AUDIO_OUT_I2S
#define JOY_SINGLE_PORT_SWITCH   1      
#else
#define JOY_SINGLE_PORT_SWITCH   0      // hardware originale PiMSX
#endif
#endif
#define JOY_PORT_SWITCH_PIN      22     
#define JOY_PORT_DEFAULT         1      // MSX: quasi tutti i giochi leggono il connettore 1
#define JOY_PORT_SWITCH_DEBOUNCE_MS 300
#define JOY_MSG_DURATION_MS      3000
#if JOY_SINGLE_PORT_SWITCH
#define ENABLE_JOYSTICK_2        0
#else
#define ENABLE_JOYSTICK_2        1
#endif

// ---- Layout tastiera PS/2 ----
// KB_LAYOUT_US: mappatura posizionale (tasto PS/2 US -> stesso tasto MSX International)
// KB_LAYOUT_IT: tastiera italiana, arriva il simbolo stampato sul tasto (Shift+7 = /,
//               Shift+0 = =, AltGr+ò = @, AltGr+è = [ ...). SHIFT MSX forzato quando serve.
#define KB_LAYOUT_US             0
#define KB_LAYOUT_IT             1
#ifndef KB_LAYOUT
#define KB_LAYOUT                KB_LAYOUT_IT     // <-- cambia qui
#endif

// ---- Clock ----
#define PICO_CLOCK_KHZ           300000      // RP2040 a 300 MHz (vreg 1.30 V)
#define MSX_CPU_CLOCK_HZ         3579545UL   // Z80 MSX1 NTSC
#define AY_CLOCK_HZ              1789772UL   // PSG = CPU / 2
#define AUDIO_SAMPLE_RATE        22050       // Hz (anche 31250 / 44100: le soglie si adattano)

// Tutte le soglie audio sono in millisecondi e si convertono in frame in base ad AUDIO_SAMPLE_RATE
#define MS_TO_FRAMES(ms)         ((uint32_t)(ms) * (uint32_t)AUDIO_SAMPLE_RATE / 1000u)
#define AUDIO_WORDS_PER_BUFFER   32
#define AUDIO_NUM_BUFFERS        ((MS_TO_FRAMES(46) + AUDIO_WORDS_PER_BUFFER - 1) / AUDIO_WORDS_PER_BUFFER)  // ring ~46 ms
#define AUDIO_RING_FRAMES        (AUDIO_NUM_BUFFERS * AUDIO_WORDS_PER_BUFFER)

// ---- Pacing audio-locked (il DMA audio, clock dal quarzo, detta il tempo reale) ----
#define AUDIO_TARGET_FRAMES      MS_TO_FRAMES(20)   // sopra questo livello l'emulatore "dorme"
#define AUDIO_LOW_FRAMES         MS_TO_FRAMES(10)   // il guardrail riporta il ring fin qui
#define AUDIO_CRIT_FRAMES        MS_TO_FRAMES(4)    // sotto = guardrail audio-first
#define AUDIO_PACE_LINES         8                  // controllo del pacing ogni 8 scanline (~0.5 ms)

#define PROFILE_STATS            1      // statistiche audio sul seriale ogni 300 frame (~5 s)
