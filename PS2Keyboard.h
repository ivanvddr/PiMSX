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
 *
 * - Driver PS/2 per Raspberry Pi Pico
 *
 * Il protocollo PS/2 è seriale sincrono, campionato sul fronte di discesa del clock:
 *  - 1 start bit (0)
 *  - 8 bit dati (LSB first)
 *  - 1 bit parità (dispari)
 *  - 1 stop bit (1)
 *
 * Ricezione robusta:
 *  - raw handler del banco GPIO in RAM: convive con attachInterrupt() (reset, switch
 *    porta joystick), che altrimenti sostituirebbe il callback GPIO unico del core
 *  - Schmitt trigger sugli ingressi, dato campionato 3 volte a maggioranza
 *  - filtro anti-glitch sui fronti del clock (disturbi da BCLK I2S / display)
 *  - timeout fra i bit: un frame troncato non desincronizza i successivi
 *  - parità e stop bit verificati: i byte corrotti vengono scartati
 */

#ifndef PS2KEYBOARD_H
#define PS2KEYBOARD_H

#include <Arduino.h>
#include "hardware/gpio.h"

// Dimensione buffer scancode (potenza di 2)
#define PS2_BUFFER_SIZE 64

class PS2Keyboard {
public:
    PS2Keyboard(uint8_t dataPin, uint8_t clockPin);

    void    begin();
    bool    available();          // True se c'è un byte nel buffer
    uint8_t read();               // Legge il prossimo byte (scancode raw)

    // Diagnostica (contatori cumulativi)
    static uint32_t frameErrors();   // start/parità/stop errati o frame troncati
    static uint32_t glitches();      // fronti di clock scartati dal filtro
    static uint32_t overflows();     // byte persi a buffer pieno
    static uint32_t bytesReceived(); // byte validi ricevuti

    // Scancode set 2 → key released (preceduto da 0xF0)
    // Scancode con estensione (preceduto da 0xE0)

private:
    uint8_t  _dataPin;
    uint8_t  _clockPin;
};

#endif // PS2KEYBOARD_H
