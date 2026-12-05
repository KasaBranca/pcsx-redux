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

#include "main/mipsyncui.h"

#include <atomic>
#include <cstring>

#include "core/gpu.h"
#include "core/pad.h"
#include "core/psxemulator.h"
#include "core/system.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

PCSX::MipsyncUI::MipsyncUI(std::string name) : m_name(std::move(name)) {
    // The host creates and sizes the mapping; we only attach to it.
#ifdef _WIN32
    HANDLE mapping = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, m_name.c_str());
    if (mapping) {
        m_shm = static_cast<MipsyncShm *>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, MipsyncShm::TotalBytes));
        CloseHandle(mapping);
    }
#else
    int fd = shm_open(m_name.c_str(), O_RDWR, 0600);
    if (fd >= 0) {
        void *p = mmap(nullptr, MipsyncShm::TotalBytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        ::close(fd);
        if (p != MAP_FAILED) m_shm = static_cast<MipsyncShm *>(p);
    }
#endif
    if (m_shm && (m_shm->magic != MipsyncShm::Magic || m_shm->version != MipsyncShm::Version)) {
        fprintf(stderr, "mipsync-shm: incompatible shared memory\n");
        m_shm = nullptr;
    }
    if (!m_shm) fprintf(stderr, "mipsync-shm: cannot attach to '%s'\n", m_name.c_str());
}

PCSX::MipsyncUI::~MipsyncUI() {
    if (!m_shm) return;
#ifdef _WIN32
    UnmapViewOfFile(m_shm);
#else
    munmap(m_shm, MipsyncShm::TotalBytes);
#endif
}

void PCSX::MipsyncUI::update(bool vsync) {
    if (m_shm) {
        pollHost();
        if (vsync) publishFrame();
        m_shm->heartbeat = m_shm->heartbeat + 1;
    }
    TUI::update(vsync);
}

void PCSX::MipsyncUI::pollHost() {
    // Pads are active low; overrides clear the bits of pressed buttons.
    for (int port = 0; port < 2; port++) {
        Pads::HostInput input;
        input.overrides = static_cast<uint16_t>(~(port ? m_shm->pad2Pressed : m_shm->pad1Pressed));
        input.analog = m_shm->padAnalog[port] != 0;
        input.lx = m_shm->padSticks[port][0];
        input.ly = m_shm->padSticks[port][1];
        input.rx = m_shm->padSticks[port][2];
        input.ry = m_shm->padSticks[port][3];
        g_emulator->m_pads->setHostInput(port + 1, input);
    }

    const uint32_t seq = m_shm->commandSeq;
    if (seq == m_lastCommandSeq) return;
    m_lastCommandSeq = seq;
    switch (m_shm->command) {
        case MipsyncShm::SoftReset:
            g_system->softReset();
            break;
        case MipsyncShm::HardReset:
            g_system->hardReset();
            break;
        case MipsyncShm::Pause:
            if (g_system->running()) g_system->pause();
            break;
        case MipsyncShm::Resume:
            if (!g_system->running()) g_system->resume();
            break;
        case MipsyncShm::Quit:
            g_system->quit();
            break;
        default:
            break;
    }
    m_shm->paused = g_system->running() ? 0 : 1;
}

void PCSX::MipsyncUI::publishFrame() {
    auto &gpu = g_emulator->m_gpu;
    const Slice vram = gpu->getVRAM();
    if (vram.size() < MipsyncShm::VramBytes) return;

    m_shm->frame = m_shm->frame + 1;  // odd: writing
    std::atomic_thread_fence(std::memory_order_release);
    std::memcpy(reinterpret_cast<uint8_t *>(m_shm) + MipsyncShm::VramOffset, vram.data(), MipsyncShm::VramBytes);
    auto &display = gpu->m_display;
    m_shm->displayX = static_cast<int16_t>(display.start.x());
    m_shm->displayY = static_cast<int16_t>(display.start.y());
    m_shm->displayW = static_cast<int16_t>(display.size.x());
    m_shm->displayH = static_cast<int16_t>(display.size.y());
    m_shm->is24Bit = display.info.depth == GPU::CtrlDisplayMode::CD_24BITS ? 1 : 0;
    // GPUSTAT bit 23 is the display-disable bit (Display::enabled is not kept up to date).
    m_shm->displayEnabled = (gpu->readStatus() & (1 << 23)) ? 0 : 1;
    m_shm->paused = g_system->running() ? 0 : 1;
    // A double-buffered game flips the display start once per finished frame.
    m_shm->vsyncs = m_shm->vsyncs + 1;
    m_shm->isPal = display.info.mode == GPU::CtrlDisplayMode::VM_PAL ? 1 : 0;
    if (display.start.x() != m_lastStartX || display.start.y() != m_lastStartY) {
        m_lastStartX = display.start.x();
        m_lastStartY = display.start.y();
        auto &stats = gpu->m_drawStats;
        m_shm->lastTriangles = stats.triangles;
        m_shm->lastSprites = stats.sprites;
        m_shm->lastLines = stats.lines;
        stats = {};
        m_shm->gameFrames = m_shm->gameFrames + 1;
    }
    std::atomic_thread_fence(std::memory_order_release);
    m_shm->frame = m_shm->frame + 1;  // even: complete
}
