/***************************************************************************
 *   Copyright (C) 2026 Mipsync contributors                               *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 ***************************************************************************/

#pragma once

#include <cstdint>
#include <string>

#include "main/textui.h"

namespace PCSX {

// Shared memory layout between the emulator and the Mipsync editor's
// Emulator panel. Keep in sync with Mipsync src/editor/EmulatorBridge.h.
struct MipsyncShm {
    static constexpr uint32_t Magic = 0x4e595350;  // "PSYN"
    static constexpr uint32_t Version = 3;
    static constexpr uint32_t VramOffset = 4096;
    static constexpr uint32_t VramBytes = 1024 * 512 * 2;
    static constexpr uint32_t TotalBytes = VramOffset + VramBytes;

    uint32_t magic;
    uint32_t version;
    // Emulator -> host. `frame` is a seqlock: odd while the frame is written.
    volatile uint32_t frame;
    int16_t displayX, displayY, displayW, displayH;
    uint8_t is24Bit, displayEnabled, paused, reserved0;
    volatile uint32_t heartbeat;  // bumps every update, even while paused
    // Host -> emulator.
    volatile uint16_t pad1Pressed;  // PS1 button bits, set = pressed
    volatile uint16_t pad2Pressed;
    volatile uint32_t commandSeq;  // bumped by the host for each command
    volatile uint32_t command;     // see Command
    // Version 2: non-zero plugs a DualShock into the port, whose sticks read
    // padSticks: left X, left Y, right X, right Y (0..255, 128 = centre,
    // right and down are higher).
    volatile uint8_t padAnalog[2];
    volatile uint8_t padSticks[2][4];
    uint8_t reserved1[2];
    // Version 3, emulator -> host statistics. vsyncs counts emulated vertical
    // blanks; gameFrames counts display flips (a new display start address),
    // i.e. frames the game finished. last* are the GPU primitives received
    // between the two most recent flips (quads count as two triangles).
    volatile uint32_t vsyncs;
    volatile uint32_t gameFrames;
    volatile uint32_t lastTriangles;
    volatile uint32_t lastSprites;
    volatile uint32_t lastLines;
    volatile uint8_t isPal, reserved2[3];
    enum Command : uint32_t { None = 0, SoftReset = 1, HardReset = 2, Pause = 3, Resume = 4, Quit = 5 };
};

// Headless UI (like -no-ui) that publishes the screen over shared memory
// and takes controller input and commands from the host editor.
class MipsyncUI : public TUI {
  public:
    explicit MipsyncUI(std::string name);
    ~MipsyncUI();
    void update(bool vsync = false) override;

  private:
    void publishFrame();
    void pollHost();

    std::string m_name;
    MipsyncShm *m_shm = nullptr;
    int m_lastStartX = -1, m_lastStartY = -1;
    uint32_t m_lastCommandSeq = 0;
};

}  // namespace PCSX
