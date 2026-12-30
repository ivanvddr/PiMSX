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
// Joystick singolo con switch di porta: l'unico joystick fisico va al
// connettore MSX 1 o 2; il pulsante su JOY_PORT_SWITCH_PIN alterna la porta.
#pragma once
#include <Arduino.h>
#include "PiMSX_config.h"

// Connettore MSX a cui e' collegato il joystick fisico (1 o 2)
extern volatile uint8_t g_joyPort;

// Configura il pulsante di switch (INPUT_PULLUP + interrupt sul fronte di discesa)
void joyPortBegin();

// Dal loop di core0, una volta per frame: esegue lo switch richiesto e mostra il messaggio
void joyPortService();

// Mostra la porta attuale (all'avvio dell'emulazione)
void joyPortShowMessage();
