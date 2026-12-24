/*
 * ps1-bare-metal - (C) 2023 spicyjpeg
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH
 * REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY
 * AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT,
 * INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM
 * LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR
 * OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
 * PERFORMANCE OF THIS SOFTWARE.
 *
 *
 * This example implements a simple controller tester, showing how to send
 * commands to and obtain data from connected controllers.
 *
 * Compared to other consoles where the state of all inputs is sometimes easily
 * accessible through registers, the PS1 has its controllers and memory cards
 * interfaced via a serial bus (similar to SPI). Both communicate using a simple
 * packet-based protocol, listening for request packets sent by the console and
 * replying with appropriate responses. Each packet consists of an address, a
 * command and a series of parameters, while responses will typically contain
 * information about the controller and the current state of its buttons in
 * addition to any data returned by the command.
 *
 * Communication is done over the SIO0 serial interface, similar to the SIO1
 * interface we used in the hello world example. All ports share the same bus,
 * so an addressing system is used to specify which device shall respond to each
 * packet. Understanding this example may require some basic familiarity with
 * serial ports and their usage, although I tried to add as many comments as I
 * could to explain what is going on under the hood.
 */
 
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "ps1/registers.h"
#include "controller.h"
#include "psxproject/system.h"
#include "logging.h"

#if DEBUG_CONTROLLER
#define DEBUG_PRINT(...) printf(__VA_ARGS__)
#else
#define DEBUG_PRINT(...) while (0)
#endif

void initControllerBus(void) {
     // Match official PM FUN_8001c39c (250000 bps, 8 data bits, DSR IRQ enabled)
     // without SIO_CTRL_RESET so /DTR and /SCK never glitch on menu entry, then
     // drain any stale RX bytes and clear SIO0 + INTC IRQ latches in order.
     SIO_MODE(0) = 0
         | SIO_MODE_BAUD_DIV1
         | SIO_MODE_DATA_8;
     SIO_BAUD(0) = F_CPU / 250000;
     SIO_CTRL(0) = 0
         | SIO_CTRL_TX_ENABLE
         | SIO_CTRL_RX_ENABLE
         | SIO_CTRL_DSR_IRQ_ENABLE
         | SIO_CTRL_ACKNOWLEDGE;

     while (SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY) {
         (void)SIO_DATA(0);
     }
     IRQ_STAT = ~(1 << IRQ_SIO0);
}
 
bool waitForAcknowledge(int timeout) {
     // Controllers and memory cards will acknowledge bytes received by sending
     // short pulses over the DSR line, which will be forwarded by the serial
     // interface to the interrupt controller.
     for (; timeout > 0; timeout -= 10) {
         if ((IRQ_STAT & (1 << IRQ_SIO0)) || (SIO_STAT(0) & SIO_STAT_IRQ)) {
             // Wait for /ACK (DSR) to deassert on original Sony controllers before
             // clearing latches and clocking the next byte.
             for (int d = 0; d < 500 && (SIO_STAT(0) & SIO_STAT_DSR); d++) {
                 __asm__ volatile("");
             }
             delayMicroseconds(10);
             // Exact PM FUN_8001c400 order: acknowledge SIO0 FIRST so DSR IRQ
             // deasserts, THEN clear IRQ_STAT so it cannot immediately re-latch!
             SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
             IRQ_STAT     = ~(1 << IRQ_SIO0);

             return true;
         }

         delayMicroseconds(10);
     }

     return false;
}
 
 #define DTR_DELAY       150
 #define DTR_PRE_DELAY   10
 #define DTR_POST_DELAY  50
 #define DTR_PACKET_DELAY 200
 #define DSR_TIMEOUT     600
 
 void selectPort(int port) {
     // Set or clear the bit that controls which set of controller and memory
     // card ports is going to have its DTR (port select) signal asserted. The
     // actual serial bus is shared between all ports, however devices will not
     // process packets if DTR is not asserted on the port they are plugged into.
     if (port)
         SIO_CTRL(0) |= SIO_CTRL_CS_PORT_2;
     else
         SIO_CTRL(0) &= ~SIO_CTRL_CS_PORT_2;
}
 
 uint8_t exchangeByte(uint8_t value) {
     // Wait until the interface is ready to accept a byte to send, then wait for
     // it to finish receiving the byte sent by the device.
     while (!(SIO_STAT(0) & SIO_STAT_TX_NOT_FULL))
         __asm__ volatile("");
 
     SIO_DATA(0) = value;
 
     while (!(SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY))
         __asm__ volatile("");
 
     return SIO_DATA(0);
}
 
 int exchangePacket(
     DeviceAddress address, const uint8_t *request, uint8_t *response,
     int reqLength, int maxRespLength
 ) {
     // Protect SIO0 byte timing from CD-ROM IRQs (cdromINT1 + PAUSE can burn
     // >200 us, causing a dropped poll frame that re-triggers D-pad edges).
     bool reenable = disableInterrupts();

     delayMicroseconds(DTR_PRE_DELAY);
     // Drain any stale RX FIFO bytes and clear SIO0's internal DSR IRQ latch
     // FIRST, then clear INTC IRQ_STAT, BEFORE asserting /DTR. Clearing IRQ_STAT
     // before SIO_CTRL_ACKNOWLEDGE leaves IRQ_SIO0 latched if a prior 0x81
     // memory-card packet (e.g. OWMC GameID) pulsed /DSR, causing a false 0 us
     // ACK that desyncs the next 0x01 0x42 poll and triggers spurious rumble.
     while (SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY) {
         (void)SIO_DATA(0);
     }
     SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
     IRQ_STAT     = ~(1 << IRQ_SIO0);
     SIO_CTRL(0) |= SIO_CTRL_DTR;
     delayMicroseconds(DTR_DELAY);
 
     int respLength = 0;
 
     // Wait for the address byte to finish shifting out cleanly before checking
     // /DSR so byte 1 (0x42) can never collide with byte 0 (0x01) on the bus.
     (void)exchangeByte((uint8_t)address);
 
     if (waitForAcknowledge(DSR_TIMEOUT)) {
         while (SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY)
             (void)SIO_DATA(0);
 
         while (respLength < maxRespLength) {
             if (reqLength > 0) {
                 *(response++) = exchangeByte(*(request++));
                 reqLength--;
             } else {
                 *(response++) = exchangeByte(0);
             }
 
             respLength++;
 
             if (!waitForAcknowledge(DSR_TIMEOUT))
                 break;
         }
     }
 
     // Release DTR, allowing the device to go idle, then clear any trailing DSR latch.
     delayMicroseconds(DTR_DELAY);
     SIO_CTRL(0) &= ~SIO_CTRL_DTR;
     delayMicroseconds(DTR_POST_DELAY);
     while (SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY) {
         (void)SIO_DATA(0);
     }
     SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
     IRQ_STAT     = ~(1 << IRQ_SIO0);

     if (reenable) {
         enableInterrupts();
     }
     return respLength;
}
 
 uint16_t getButtonPress(int port) {
     // Build the request packet.
     uint8_t request[4], response[32];

 
     request[0] = CMD_POLL; // Command
     request[1] = 0x00;     // Multitap address
     request[2] = 0x00;     // Rumble motor control 1
     request[3] = 0x00;     // Rumble motor control 2
 
     // Send the request to the specified controller port and grab the response.
     // Note that this is a relatively slow process and should be done only once
     // per frame, unless higher polling rates are desired.
     selectPort(port);
     int respLength = exchangePacket(
         ADDR_CONTROLLER, request, response, sizeof(request), sizeof(response)
     );
 
     if (respLength < 4 || response[1] != 0x5A) {
         // All controllers reply with at least 4 bytes of data.
    //     ptr += sprintf(ptr, "  No controller connected");
         return 0x00;
     }
     
     // Bytes 2 and 3 hold a bitfield representing the state all buttons. As each
     // bit is active low (i.e. a zero represents a button being pressed), the
     // entire field must be inverted.
     uint16_t buttons = (response[2] | (response[3] << 8)) ^ 0xffff;
     return buttons;
}

// Poll both Port 0 and Port 1 (matching PM FUN_8001c80c: Digital, DualShock, NeGcon, Mouse)
uint16_t getButtons(uint16_t openMask, uint16_t backMask) {
    static uint16_t s_lastPortButtons[2] = { 0, 0 };
    static uint8_t  s_missCount[2] = { 0, 0 };
    uint8_t request[8] = { CMD_POLL, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    uint8_t response[32];

    for (int port = 0; port < 2; port++) {
        if (port == 1) {
            delayMicroseconds(250);
        }
        memset(response, 0, sizeof(response));
        selectPort(port);
        int respLength = exchangePacket(
            ADDR_CONTROLLER, request, response, sizeof(request), sizeof(response)
        );
        bool hdrOk = (response[1] == 0x5Au) ||
                     (response[1] == 0x00u &&
                      (response[0] == 0x73u || response[0] == 0x41u || response[0] == 0x53u));
        if (respLength < 4 || !hdrOk) {
            // Tolerate a single transient missed poll (e.g. wireless/BlueRetro)
            // without injecting a fake release+repress edge that jumps lines.
            if (s_missCount[port] < 2) {
                s_missCount[port]++;
            } else {
                s_lastPortButtons[port] = 0;
            }
            continue;
        }
        s_missCount[port] = 0;

        uint16_t cur = 0;
        uint8_t devType = (uint8_t)(response[0] >> 4);
        if (devType == 0x4 || devType == 0x5 || devType == 0x7) {
            cur = (uint16_t)((response[2] | (response[3] << 8)) ^ 0xFFFFu);
        } else if (devType == 0x1 && respLength >= 6) {
            // PlayStation Mouse
            uint16_t m = 0;
            if ((response[3] & 0x04u) == 0) m |= backMask;
            if ((response[3] & 0x08u) == 0) m |= openMask;
            if (response[4] > 0x20u) {
                if ((int8_t)response[4] < 0) {
                    if (response[4] < 0xE0u) m |= BUTTON_MASK_LEFT;
                } else {
                    m |= BUTTON_MASK_RIGHT;
                }
            }
            if (response[5] > 0x20u) {
                if ((int8_t)response[5] < 0) {
                    if (response[5] < 0xE0u) m |= BUTTON_MASK_UP;
                } else {
                    m |= BUTTON_MASK_DOWN;
                }
            }
            cur = m;
        } else if (devType == 0x2 && respLength >= 8) {
            // NeGcon
            uint16_t n = (uint16_t)((response[2] | (response[3] << 8)) ^ 0xFFFFu);
            if ((int8_t)response[5] < 0) n |= BUTTON_MASK_X;
            if ((int8_t)response[6] < 0) n |= BUTTON_MASK_SQUARE;
            if ((int8_t)response[7] < 0) n |= BUTTON_MASK_L1;
            cur = n;
        }
        s_lastPortButtons[port] = cur;
    }

    return (uint16_t)(s_lastPortButtons[0] | s_lastPortButtons[1]);
}

bool padPollRaw(int port, uint8_t motorSmall, uint8_t motorLarge, PadRawState *out) {
    if (!out) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->rx = 128;
    out->ry = 128;
    out->lx = 128;
    out->ly = 128;

    uint8_t request[8] = {
        CMD_POLL,
        0x00,
        motorSmall ? 0xFFu : 0x00u,
        motorLarge,
        0x00, 0x00, 0x00, 0x00
    };
    uint8_t response[16];
    memset(response, 0, sizeof(response));

    selectPort(port ? 1 : 0);
    int respLen = exchangePacket(
        ADDR_CONTROLLER, request, response, sizeof(request), 10
    );
    int copyLen = (respLen > 10) ? 10 : ((respLen > 0) ? respLen : 0);
    if (copyLen > 0) {
        memcpy(out->raw, response, (size_t)copyLen);
    }
    out->respLen = (uint8_t)copyLen;

    if (respLen >= 2 && response[0] == 0xF3u && response[1] == 0x5Au) {
        (void)padConfigMode(port, false);
        return false;
    }
    bool hdrOk = (response[1] == 0x5Au) ||
                 (response[1] == 0x00u &&
                  (response[0] == 0x73u || response[0] == 0x41u || response[0] == 0x53u));
    if (respLen < 4 || !hdrOk) {
        return false;
    }

    out->connected = true;
    out->idByte    = response[0];
    out->devType   = (uint8_t)(response[0] >> 4);

    if (out->devType == 0x4 || out->devType == 0x5 || out->devType == 0x7) {
        out->buttons = (uint16_t)((response[2] | ((uint16_t)response[3] << 8)) ^ 0xFFFFu);
        if ((out->devType == 0x5 || out->devType == 0x7) && respLen >= 8) {
            out->rx = response[4];
            out->ry = response[5];
            out->lx = response[6];
            out->ly = response[7];
        }
    } else if (out->devType == 0x2 && respLen >= 8) {
        uint16_t n = (uint16_t)((response[2] | ((uint16_t)response[3] << 8)) ^ 0xFFFFu);
        if ((int8_t)response[5] < 0) n |= BUTTON_MASK_X;
        if ((int8_t)response[6] < 0) n |= BUTTON_MASK_SQUARE;
        if ((int8_t)response[7] < 0) n |= BUTTON_MASK_L1;
        out->buttons = n;
        out->rx = response[4];
        out->ry = response[5];
        out->lx = response[6];
        out->ly = response[7];
    } else if (out->devType == 0x1 && respLen >= 6) {
        uint16_t m = 0;
        if ((response[3] & 0x04u) == 0) m |= BUTTON_MASK_CIRCLE;
        if ((response[3] & 0x08u) == 0) m |= BUTTON_MASK_X;
        out->buttons = m;
        out->mouseDx = (int8_t)response[4];
        out->mouseDy = (int8_t)response[5];
    }

    return true;
}

bool padConfigMode(int port, bool enter) {
    uint8_t request[8] = {
        CMD_CONFIG_MODE, 0x00, enter ? 0x01u : 0x00u, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    uint8_t response[16];
    memset(response, 0, sizeof(response));

    selectPort(port ? 1 : 0);
    int respLen = exchangePacket(
        ADDR_CONTROLLER, request, response, sizeof(request), 10
    );
    delayMicroseconds(16000);
    bool hdrOk = (response[1] == 0x5Au) ||
                 (enter && response[1] == 0x00u &&
                  (response[0] == 0x73u || response[0] == 0x41u || response[0] == 0x53u));
    return (respLen >= 2 && hdrOk);
}

bool padSetAnalogMode(int port, bool analogOn, bool lockLed) {
    if (!padConfigMode(port, true)) {
        return false;
    }
    uint8_t request[8] = {
        CMD_SET_ANALOG, 0x00, analogOn ? 0x01u : 0x00u, lockLed ? 0x03u : 0x00u,
        0x00, 0x00, 0x00, 0x00
    };
    uint8_t response[16];
    memset(response, 0, sizeof(response));

    selectPort(port ? 1 : 0);
    int respLen = exchangePacket(
        ADDR_CONTROLLER, request, response, sizeof(request), 10
    );
    delayMicroseconds(16000);
    if (!padConfigMode(port, false)) {
        (void)padConfigMode(port, false);
    }
    return (respLen >= 2 && response[1] == 0x5A);
}

bool padEnableRumble(int port) {
    if (!padConfigMode(port, true)) {
        return false;
    }
    uint8_t request[8] = {
        CMD_REQUEST_CONFIG, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF
    };
    uint8_t response[16];
    memset(response, 0, sizeof(response));

    selectPort(port ? 1 : 0);
    int respLen = exchangePacket(
        ADDR_CONTROLLER, request, response, sizeof(request), 10
    );
    delayMicroseconds(16000);
    if (!padConfigMode(port, false)) {
        (void)padConfigMode(port, false);
    }
    return (respLen >= 2 && response[0] == 0xF3u && response[1] == 0x5Au);
}

void padStopMotors(int port) {
    PadRawState tmp;
    (void)padPollRaw(port, 0, 0, &tmp);
    delayMicroseconds(1500);
    (void)padPollRaw(port, 0, 0, &tmp);
}


void sendPacketNoAcknowledge(
    DeviceAddress address, const uint8_t *request, int reqLength
) {
    // Exact PM FUN_8001cda8 timing (60 us/byte, DTR pre/post 10 us, DTR 150 us)
    // for 100% compatibility with OWMC, MemCard PRO, MemCard PRO 2, and SD2PSX!
    bool reenable = disableInterrupts();

    delayMicroseconds(DTR_PRE_DELAY);
    while (SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY) {
        (void)SIO_DATA(0);
    }
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    IRQ_STAT     = ~(1 << IRQ_SIO0);
    SIO_CTRL(0) |= SIO_CTRL_DTR;
    delayMicroseconds(DTR_DELAY);

    exchangeByte((uint8_t)address);
    delayMicroseconds(BYTE_DELAY);

    for (; reqLength > 0; reqLength--) {
        exchangeByte(*(request++));
        delayMicroseconds(BYTE_DELAY);
    }

    delayMicroseconds(DTR_DELAY);
    SIO_CTRL(0) &= ~SIO_CTRL_DTR;
    delayMicroseconds(DTR_POST_DELAY);

    // Clear SIO0's internal DSR IRQ latch (from OWMC/MemCard PRO ACKs during
    // 0x81 0x21 GameID) FIRST, then IRQ_STAT, so the next 0x01 0x42 poll
    // starts completely synchronized and scrubs any shared SPI RX buffer.
    while (SIO_STAT(0) & SIO_STAT_RX_NOT_EMPTY) {
        (void)SIO_DATA(0);
    }
    SIO_CTRL(0) |= SIO_CTRL_ACKNOWLEDGE;
    IRQ_STAT     = ~(1 << IRQ_SIO0);

    if (reenable) {
        enableInterrupts();
    }
}

uint8_t checkMCPpresent(void)
{
	uint8_t ret = 0;
	uint8_t request[5] = {CMD_GAME_ID_PING, 0, 0, 0, 0 };
	uint8_t response  [5];
	uint8_t requestID = CMD_CARD_IDENTIFY;
	uint8_t responseID[9];
	
	for (int i = 0; i < 2; i++)
	{
		memset(response  , 0, 5);
		memset(responseID, 0, 9);
		selectPort(i);
		int respLength = exchangePacket(ADDR_MEMORY_CARD, &requestID, responseID, 1, sizeof(responseID));
		
		respLength = exchangePacket(ADDR_MEMORY_CARD, request, response, sizeof(request), sizeof(response));
		
		if (respLength == 5 && response[3] == 0x27 && response[4] == 0xFF)
		{
			ret |= (1 << i);
		}
#if DEBUG_CONTROLLER
		DEBUG_PRINT("Port %d response: ", i);
		for (int n = 0; n < 5; n++)
		{
			DEBUG_PRINT("%02X ", response[n]);
		}
		DEBUG_PRINT("\n");
#endif
	}
	
	return ret;
}

void sendGameID(const char *str, uint8_t card) {
    uint8_t request[64];
    size_t  strLen = strlen(str);
    if (strLen > 59) strLen = 59;
    if (card == 0u) card = 0x03u;

    // Exact PM FUN_8001cef0 wire format:
    //   [0x21, 0x00, strlen(str)+1, str..., '\0'] sent to ports selected by `card` bitmask.
    request[0] = CMD_GAME_ID_SEND; // 0x21
    request[1] = 0x00;
    request[2] = (uint8_t)(strLen + 1);
    memcpy(&request[3], str, strLen);
    request[3 + strLen] = '\0';

    for (int i = 0; i < 2; i++) {
        if ((card & (uint8_t)(1u << i)) == 0u) {
            continue;
        }
        selectPort(i);
        sendPacketNoAcknowledge(ADDR_MEMORY_CARD, request, (int)(strLen + 4));
    }
}

bool pmFormatCanonicalGameId(const char *bootPath, char *out, size_t outSize) {
    if (!bootPath || !bootPath[0] || !out || outSize < 10u) {
        if (out && outSize > 0u) out[0] = '\0';
        return false;
    }

    const char *base = bootPath;
    for (const char *p = bootPath; *p; p++) {
        if (*p == '\\') {
            base = p + 1;
        } else if (*p == ':' && base == bootPath) {
            base = p + 1;
        }
    }

    char name[48];
    size_t n = 0;
    while (base[n] && n < sizeof(name) - 3u) {
        name[n] = base[n];
        n++;
    }
    while (n > 0u && (name[n - 1u] == ' ' || name[n - 1u] == '\t' ||
                      name[n - 1u] == '\r' || name[n - 1u] == '\n')) {
        n--;
    }
    name[n] = '\0';

    if (n == 0u) {
        out[0] = '\0';
        return false;
    }

    if (strstr(name, ";1") == NULL) {
        if (n + 2u < sizeof(name)) {
            name[n++] = ';';
            name[n++] = '1';
            name[n] = '\0';
        }
    }

    int written = snprintf(out, outSize, "cdrom:\\%s", name);
    if (written <= 0 || (size_t)written >= outSize) {
        out[outSize - 1u] = '\0';
        return false;
    }
    return true;
}

