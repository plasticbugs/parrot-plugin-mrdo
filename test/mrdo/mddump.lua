-- mddump.lua: run by mamerun.sh in a headless MAME (mame.sh). Each frame
-- (at VBLANK start, when MAME's frame_done runs) it applies the inputs the
-- script file gives for that frame and appends the board's state to the
-- dump file, the same records md_host writes:
--   'MDFR', frame (u32), back layer RAM 0x8000-0x87ff, front 0x8800-0x8fff,
--   sprite RAM (the share: it's write only), RAM 0xe000-0xefff, Z80
--   registers (PC SP AF BC DE HL IX IY AF2 BC2 DE2 HL2 WZ as u16, R I IM
--   IFF1 IFF2 HALT as u8)
-- Every write to the two SN76489s goes to MD_PSG as 'chip data seconds
-- attoseconds' lines, and each read of the protection to MD_PROT.
-- MD_SCRIPT, MD_DUMP, MD_FRAMES, MD_PIX and MD_PIXEVERY (every Nth frame's
-- screen:pixels(), after a u32 frame number and u16 width and height)
-- come from the environment.
if not _G.md_dump then
  _G.md_dump = true
  local function env(k) local v = os.getenv(k); if v == "" then return nil end; return v end
  local script = env("MD_SCRIPT")
  local dumpname = env("MD_DUMP")
  local pixname = env("MD_PIX")
  local psgname = env("MD_PSG")
  local protname = env("MD_PROT")
  local pixevery = tonumber(env("MD_PIXEVERY") or "0")
  local frames = tonumber(env("MD_FRAMES") or "600")
  local ports = manager.machine.ioport.ports
  -- the fields the script sets, by port and bit (1 for pressed)
  local function fields_of(port, masks)
    local t = {}
    for _, f in pairs(ports[port].fields) do
      for _, m in ipairs(masks) do if f.mask == m then t[m] = f end end
    end
    for _, m in ipairs(masks) do assert(t[m], "no field " .. port .. " " .. m) end
    return t
  end
  local fields = { p1 = fields_of(":P1", { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40 }),
                   p2 = fields_of(":P2", { 0x40 }) }
  local events = {}
  if script then
    for line in io.lines(script) do
      local f, port, v = line:match("^(%d+)%s+(%a+%d)%s+(%x+)")
      if f then
        f = tonumber(f)
        events[f] = events[f] or {}
        table.insert(events[f], { port, tonumber(v, 16) })
      end
    end
  end
  local main = manager.machine.devices[":maincpu"]
  local mp = main.spaces["program"]
  local spr = manager.machine.memory.shares[":spriteram"]
  local out = dumpname and assert(io.open(dumpname, "wb"))
  local pix = pixname and assert(io.open(pixname, "wb"))
  local psg = psgname and assert(io.open(psgname, "w"))
  local prot = protname and assert(io.open(protname, "w"))
  local screen = manager.machine.screens[":screen"]
  local r16 = { "PC", "SP", "AF", "BC", "DE", "HL", "IX", "IY", "AF2", "BC2", "DE2", "HL2", "WZ" }
  local r8 = { "R", "I", "IM", "IFF1", "IFF2", "HALT" }
  if psg then
    _G.md_psgtap = mp:install_write_tap(0x9801, 0x9802, "psg", function(offset, data, mask)
      local t = manager.machine.time
      psg:write(string.format("%d %02X %d %d\n", offset - 0x9801, data & 0xff, t.seconds, t.attoseconds))
    end)
  end
  local n = 0
  if prot then
    _G.md_prottap = mp:install_read_tap(0x9803, 0x9803, "prot", function(offset, data, mask)
      prot:write(string.format("%d %04X %02X\n", n, main.state["HL"].value, data & 0xff))
    end)
  end
  _G.md_sub = emu.register_frame_done(function()
    n = n + 1
    -- (a field's value as the script says: pressed is 1, the port's bits active low)
    for _, e in ipairs(events[n] or {}) do
      for mask, f in pairs(fields[e[1]]) do f:set_value((e[2] & mask) ~= 0 and 1 or 0) end
    end
    if out then
      local t = { "MDFR", string.pack("<I4", n), mp:read_range(0x8000, 0x8fff, 8) }
      local s = {}
      for i = 0, 255 do s[#s + 1] = string.char(spr:read_u8(i)) end
      t[#t + 1] = table.concat(s)
      t[#t + 1] = mp:read_range(0xe000, 0xefff, 8)
      for _, r in ipairs(r16) do t[#t + 1] = string.pack("<I2", main.state[r].value) end
      for _, r in ipairs(r8) do t[#t + 1] = string.pack("B", main.state[r].value) end
      out:write(table.concat(t))
    end
    if pix and pixevery > 0 and n % pixevery == 0 then
      local px, w, h = screen:pixels()
      pix:write(string.pack("<I4I2I2", n, w or 0, h or 0), px)
    end
    if n >= frames then
      if out then out:close() end
      if pix then pix:close() end
      if psg then psg:close() end
      if prot then prot:close() end
      manager.machine:exit()
    end
  end)
end
