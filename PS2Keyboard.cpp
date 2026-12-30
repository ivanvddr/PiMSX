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
 */

#include "PS2Keyboard.h"

extern "C" {
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "hardware/gpio.h"
#include "hardware/timer.h"
}

#define PS2_RX_BUFFER_MASK (PS2_BUFFER_SIZE - 1)

// Se tra due fronti di clock passa piu' di questo tempo, il frame in corso e' perso
// e il decoder si riallinea. Un bit PS/2 dura 60..100 us (10..16.7 kHz).
#define PS2_BIT_TIMEOUT_US 500

// Filtro anti-glitch: un fronte vero arriva almeno 60 us dopo il precedente (clock max
// 16.7 kHz) e il clock resta basso 30..50 us. Fronti piu' ravvicinati, o con il clock gia'
// tornato alto quando l'ISR parte, sono disturbi (es. accoppiamento con BCLK I2S o display).
#define PS2_MIN_EDGE_US 20

// Priorita' NVIC del banco GPIO (0 = massima). Il PS/2 tollera ~30 us di latenza.
#define PS2_GPIO_IRQ_PRIORITY 0x40

// Produttore: ISR (core0). Consumatore: MSXKeyboard::update() (core0).
static volatile uint8_t rxBuffer[PS2_BUFFER_SIZE];
static volatile uint8_t rxHead = 0;   // prossimo slot da scrivere (solo ISR)
static volatile uint8_t rxTail = 0;   // prossimo slot da leggere (solo consumatore)

// Diagnostica
static volatile uint32_t ps2FrameErrors = 0;
static volatile uint32_t ps2Overflows = 0;
static volatile uint32_t ps2Glitches = 0;
static volatile uint32_t ps2Bytes = 0;

// Stato del decoder (usato solo dentro l'ISR)
static uint8_t  rxBitCount = 0;
static uint8_t  rxData = 0;
static uint8_t  rxParity = 0;
static uint32_t rxLastEdgeUs = 0;

static int ps2DataPin = -1;
static int ps2ClkPin = -1;
static int ps2HandlerPin = -1;    // pin su cui e' installato il raw handler

static inline void __not_in_flash_func(ps2_push)(uint8_t value) {
    const uint8_t next = (uint8_t)((rxHead + 1) & PS2_RX_BUFFER_MASK);
    if (next == rxTail) {
        ps2Overflows++;
        return;
    }
    rxBuffer[rxHead] = value;
    __compiler_memory_barrier();
    rxHead = next;
    ps2Bytes++;
}

// Raw handler del banco GPIO: gira prima del dispatcher standard (attachInterrupt)
static void __not_in_flash_func(ps2_clk_irq_handler)(void) {
    const uint pin = (uint)ps2ClkPin;
    const uint32_t edgeMask = (uint32_t)GPIO_IRQ_EDGE_FALL << (4u * (pin & 7u));
    io_bank0_irq_ctrl_hw_t* irqCtrl = get_core_irq_ctrl(get_core_num());

    if (!(irqCtrl->ints[pin >> 3] & edgeMask)) {
        return;   // IRQ di un altro GPIO: lo gestisce il dispatcher standard
    }

    // Il dato e' valido per tutta la fase bassa del clock: campionarlo subito,
    // tre volte, a maggioranza (un picco di disturbo sul DATA non cambia il bit)
    const uint32_t dataMask = 1u << (uint)ps2DataPin;
    const uint32_t s1 = sio_hw->gpio_in;
    const uint32_t s2 = sio_hw->gpio_in;
    const uint32_t s3 = sio_hw->gpio_in;
    const uint8_t votes = ((s1 & dataMask) ? 1 : 0) + ((s2 & dataMask) ? 1 : 0) + ((s3 & dataMask) ? 1 : 0);
    const uint8_t bit = votes >= 2 ? 1u : 0u;
    const bool clockStillLow = !(s3 & (1u << pin));
    io_bank0_hw->intr[pin >> 3] = edgeMask;   // ack del fronte (W1C)

    const uint32_t now = time_us_32();

    // Glitch: clock gia' risalito, oppure fronte troppo vicino al precedente
    if (!clockStillLow || (rxBitCount != 0 && (uint32_t)(now - rxLastEdgeUs) < PS2_MIN_EDGE_US)) {
        ps2Glitches++;
        return;
    }
    if (rxBitCount != 0 && (uint32_t)(now - rxLastEdgeUs) > PS2_BIT_TIMEOUT_US) {
        ps2FrameErrors++;          // frame troncato: riparti da capo
        rxBitCount = 0;
    }
    rxLastEdgeUs = now;

    if (rxBitCount == 0) {
        // Attesa start bit: un '1' qui significa che siamo fuori sincronia, ignoralo
        if (bit == 0) {
            rxData = 0;
            rxParity = 0;
            rxBitCount = 1;
        }
        return;
    }

    if (rxBitCount <= 8) {
        rxData |= (uint8_t)(bit << (rxBitCount - 1));
        rxParity ^= bit;
        rxBitCount++;
        return;
    }

    if (rxBitCount == 9) {
        rxParity ^= bit;           // con parita' dispari il totale di '1' deve essere dispari
        rxBitCount++;
        return;
    }

    // rxBitCount == 10: stop bit
    if (bit == 1 && rxParity == 1) {
        ps2_push(rxData);
    } else {
        ps2FrameErrors++;
    }
    rxBitCount = 0;
}

PS2Keyboard::PS2Keyboard(uint8_t dataPin, uint8_t clockPin)
    : _dataPin(dataPin), _clockPin(clockPin)
{
}

void PS2Keyboard::begin() {
    // Re-init: ferma l'IRQ prima di toccare pin e stato del decoder
    if (ps2HandlerPin >= 0) {
        gpio_set_irq_enabled((uint)ps2HandlerPin, GPIO_IRQ_EDGE_FALL, false);
    }

    ps2DataPin = _dataPin;
    ps2ClkPin = _clockPin;

    // Ingressi con pull-up (open-collector PS/2) e Schmitt trigger
    gpio_init(_dataPin);
    gpio_set_dir(_dataPin, GPIO_IN);
    gpio_set_pulls(_dataPin, true, false);
    gpio_set_input_hysteresis_enabled(_dataPin, true);

    gpio_init(_clockPin);
    gpio_set_dir(_clockPin, GPIO_IN);
    gpio_set_pulls(_clockPin, true, false);
    gpio_set_input_hysteresis_enabled(_clockPin, true);

    // Decoder e buffer puliti (IRQ del clock disabilitato)
    rxBitCount = 0;
    rxData = 0;
    rxParity = 0;
    rxLastEdgeUs = time_us_32();
    rxTail = rxHead;

    // Raw handler installato UNA sola volta (il pico-sdk va in hard_assert se ripetuto)
    if (ps2HandlerPin != ps2ClkPin) {
        if (ps2HandlerPin >= 0) {
            gpio_remove_raw_irq_handler_masked(1u << ps2HandlerPin, ps2_clk_irq_handler);
        }
        gpio_add_raw_irq_handler_with_order_priority((uint)ps2ClkPin, ps2_clk_irq_handler,
                                                     PICO_SHARED_IRQ_HANDLER_HIGHEST_ORDER_PRIORITY);
        ps2HandlerPin = ps2ClkPin;
    }

    irq_set_priority(IO_IRQ_BANK0, PS2_GPIO_IRQ_PRIORITY);
    gpio_set_irq_enabled((uint)ps2ClkPin, GPIO_IRQ_EDGE_FALL, true);   // azzera anche i fronti pendenti
    irq_set_enabled(IO_IRQ_BANK0, true);

    Serial.printf("PS/2: data=%d clock=%d (raw IRQ, filtro glitch, parita')\n", _dataPin, _clockPin);
}

bool PS2Keyboard::available() {
    return rxHead != rxTail;
}

uint8_t PS2Keyboard::read() {
    const uint8_t t = rxTail;
    if (t == rxHead) {
        return 0;
    }
    __compiler_memory_barrier();
    const uint8_t val = rxBuffer[t];
    rxTail = (uint8_t)((t + 1) & PS2_RX_BUFFER_MASK);
    return val;
}

uint32_t PS2Keyboard::frameErrors() {
    return ps2FrameErrors;
}

uint32_t PS2Keyboard::glitches() {
    return ps2Glitches;
}

uint32_t PS2Keyboard::overflows() {
    return ps2Overflows;
}

uint32_t PS2Keyboard::bytesReceived() {
    return ps2Bytes;
}
