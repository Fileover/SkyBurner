-- Mesen 2.2.1 headless verification dumper (--testRunner --enableStdout --doNotSaveSettings).
-- Uses stdout (print) only so Mesen's default AllowIoOsAccess=False requires no settings changes.
-- Optional global SKYBURNER_CFG = { frames = N, start_stage = 0..24, events = { {s=..., e=..., p1="...", p2="..."}, ... } }

local cfg = SKYBURNER_CFG or {}
local max_frames = cfg.frames or 180
local start_stage = cfg.start_stage or 0
local events = cfg.events or {}

if start_stage >= 2 and start_stage <= 24 then
    emu.addMemoryCallback(function()
        local demo = emu.read(0x009A, emu.memType.nesInternalRam)
        local c0 = emu.read(0x00C0, emu.memType.nesInternalRam)
        if demo == 0 and c0 == 0xFF then
            emu.write(0x00C0, start_stage - 2, emu.memType.nesInternalRam)
        end
    end, emu.callbackType.exec, 0xDD12)
end

local function parse_buttons(tok)
    local out = {
        a = false, b = false, ["select"] = false, start = false,
        up = false, down = false, left = false, right = false
    }
    if not tok or tok == "" or tok == "NONE" then
        return out
    end
    for part in tok:gmatch("[^|+]+") do
        if part == "A" then out.a = true
        elseif part == "B" then out.b = true
        elseif part == "SELECT" then out["select"] = true
        elseif part == "START" then out.start = true
        elseif part == "UP" then out.up = true
        elseif part == "DOWN" then out.down = true
        elseif part == "LEFT" then out.left = true
        elseif part == "RIGHT" then out.right = true
        end
    end
    return out
end

local function merge_buttons(a, b)
    for k, v in pairs(b) do
        if v then a[k] = true end
    end
end

-- IEEE 802.3 CRC-32 matching skyburner_crc32()
local crc_table = {}
for i = 0, 255 do
    local c = i
    for _ = 1, 8 do
        if (c & 1) ~= 0 then
            c = 0xEDB88320 ~ (c >> 1)
        else
            c = c >> 1
        end
    end
    crc_table[i] = c
end

local function crc32_bytes(bytes)
    local crc = 0xFFFFFFFF
    for i = 1, #bytes do
        crc = crc_table[(crc ~ bytes[i]) & 0xFF] ~ (crc >> 8)
    end
    return (~crc) & 0xFFFFFFFF
end

local function crc32_argb_le(sb)
    local crc = 0xFFFFFFFF
    local tbl = crc_table
    for i = 1, #sb do
        local px = (sb[i] & 0xFFFFFF) | 0xFF000000
        crc = tbl[(crc ~ (px & 0xFF)) & 0xFF] ~ (crc >> 8)
        crc = tbl[(crc ~ ((px >> 8) & 0xFF)) & 0xFF] ~ (crc >> 8)
        crc = tbl[(crc ~ ((px >> 16) & 0xFF)) & 0xFF] ~ (crc >> 8)
        crc = tbl[(crc ~ ((px >> 24) & 0xFF)) & 0xFF] ~ (crc >> 8)
    end
    return (~crc) & 0xFFFFFFFF
end

local function screen_to_hex_le(sb)
    local hex = {}
    for i = 1, #sb do
        local px = sb[i]
        hex[i] = string.format("%02X%02X%02XFF",
            px & 0xFF, (px >> 8) & 0xFF, (px >> 16) & 0xFF)
    end
    return table.concat(hex)
end

local function read_mem_bytes(mem_type, size, mask)
    local out = {}
    for i = 0, size - 1 do
        local v = emu.read(i, mem_type)
        if mask then v = v & mask end
        out[i + 1] = v
    end
    return out
end

local function bytes_to_hex(bytes)
    local hex = {}
    for i = 1, #bytes do
        hex[i] = string.format("%02X", bytes[i])
    end
    return table.concat(hex)
end

local frame_index = 0

local function on_input_polled()
    local p1 = parse_buttons("NONE")
    for _, ev in ipairs(events) do
        if frame_index >= ev.s and frame_index <= ev.e then
            merge_buttons(p1, parse_buttons(ev.p1))
        end
    end
    emu.setInput(p1, 0)
end

local function on_end_frame()
    frame_index = frame_index + 1

    local ram = read_mem_bytes(emu.memType.nesInternalRam, 2048, nil)
    local oam = read_mem_bytes(emu.memType.nesSpriteRam, 256, nil)
    local ciram = read_mem_bytes(emu.memType.nesNametableRam, 2048, nil)
    local pal = read_mem_bytes(emu.memType.nesPaletteRam, 32, 0x3F)

    local ram_crc = crc32_bytes(ram)
    local oam_crc = crc32_bytes(oam)
    local ciram_crc = crc32_bytes(ciram)
    local pal_crc = crc32_bytes(pal)
    local sb = emu.getScreenBuffer()
    local fb_crc = crc32_argb_le(sb)

    local st = emu.getState()
    local pc = (st and (st["cpu.pc"] or st.pc)) or 0
    local zp_f9 = ram[0xF9 + 1]
    local e0_e7 = string.format("%02X%02X%02X%02X%02X%02X%02X%02X",
        ram[0xE0+1], ram[0xE1+1], ram[0xE2+1], ram[0xE3+1],
        ram[0xE4+1], ram[0xE5+1], ram[0xE6+1], ram[0xE7+1])
    local fc_ff = string.format("%02X%02X%02X%02X",
        ram[0xFC+1], ram[0xFD+1], ram[0xFE+1], ram[0xFF+1])
    local f5_f8 = string.format("%02X%02X%02X%02X",
        ram[0xF5+1], ram[0xF6+1], ram[0xF7+1], ram[0xF8+1])

    local apu_json = string.format(
        '"apu":{"sq1":[%d,%d,%d,%d,%d,%d],"sq2":[%d,%d,%d,%d,%d,%d],' ..
        '"tri":[%d,%d,%d,%d,%d],"noi":[%d,%d,%d,%d,%d,%d],' ..
        '"dmc":[%d,%d,%d,%d,%d,%d,%d],"fc":[%d,%d,%d]}',
        st["apu.square1.envelope.lengthCounter.enabled"] and 1 or 0,
        st["apu.square1.duty"] or 0,
        st["apu.square1.realPeriod"] or 0,
        st["apu.square1.envelope.volume"] or 0,
        st["apu.square1.envelope.constantVolume"] and 1 or 0,
        st["apu.square1.envelope.lengthCounter.counter"] or 0,
        st["apu.square2.envelope.lengthCounter.enabled"] and 1 or 0,
        st["apu.square2.duty"] or 0,
        st["apu.square2.realPeriod"] or 0,
        st["apu.square2.envelope.volume"] or 0,
        st["apu.square2.envelope.constantVolume"] and 1 or 0,
        st["apu.square2.envelope.lengthCounter.counter"] or 0,
        st["apu.triangle.lengthCounter.enabled"] and 1 or 0,
        st["apu.triangle.timer.period"] or 0,
        st["apu.triangle.linearCounterReload"] or 0,
        st["apu.triangle.linearControlFlag"] and 1 or 0,
        st["apu.triangle.lengthCounter.counter"] or 0,
        st["apu.noise.envelope.lengthCounter.enabled"] and 1 or 0,
        st["apu.noise.timer.period"] or 0,
        st["apu.noise.modeFlag"] and 1 or 0,
        st["apu.noise.envelope.volume"] or 0,
        st["apu.noise.envelope.constantVolume"] and 1 or 0,
        st["apu.noise.envelope.lengthCounter.counter"] or 0,
        st["apu.dmc.sampleAddr"] or 0,
        st["apu.dmc.sampleLength"] or 0,
        st["apu.dmc.loopFlag"] and 1 or 0,
        st["apu.dmc.irqEnabled"] and 1 or 0,
        st["apu.dmc.timer.period"] or 0,
        st["apu.dmc.bytesRemaining"] or 0,
        st["apu.dmc.outputLevel"] or 0,
        st["apu.frameCounter.stepMode"] or 0,
        st["apu.frameCounter.inhibitIRQ"] and 1 or 0,
        st["apu.frameCounter.irqFlag"] and 1 or 0
    )

    print(string.format(
        'SB_JSON:{"frame":%d,"pc":%d,"zp_f9":%d,"ram_crc32":"%08X","oam_crc32":"%08X",' ..
        '"ciram_crc32":"%08X","pal_crc32":"%08X","fb_crc32":"%08X",' ..
        '"zp_e0_e7":"%s","zp_fc_ff":"%s","zp_f5_f8":"%s",%s}',
        frame_index, pc, zp_f9, ram_crc, oam_crc, ciram_crc, pal_crc, fb_crc,
        e0_e7, fc_ff, f5_f8, apu_json))

    if frame_index >= max_frames then
        print("SB_BIN:ram=" .. bytes_to_hex(ram))
        print("SB_BIN:oam=" .. bytes_to_hex(oam))
        print("SB_BIN:ciram=" .. bytes_to_hex(ciram))
        print("SB_BIN:palette=" .. bytes_to_hex(pal))
        print("SB_BIN:fb=" .. screen_to_hex_le(sb))
        emu.stop(0)
    end
end

emu.addEventCallback(on_input_polled, emu.eventType.inputPolled)
emu.addEventCallback(on_end_frame, emu.eventType.endFrame)
