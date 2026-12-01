-- tests/pkg/lua-check.lua - Lua 5.4 in trinix against the same Lua
-- built by the host's cc (tests/pkg/run.sh): every line must match.
-- Floats are printed only where the ternary double gives the same
-- digits as IEEE (no -0.0, no overflow to inf, no %a), and text only
-- in code points a tryte holds (up to U+2671: no emoji).
local out = {}
local function p(...)
  local t = table.pack(...)
  for i = 1, t.n do t[i] = tostring(t[i]) end
  out[#out + 1] = table.concat(t, " ")
end

-- integers: 64-bit two's complement, bitwise, wrap
p(math.maxinteger, math.mininteger, math.maxinteger + 1 == math.mininteger)
p(7 // 2, -7 // 2, 7 % -3, -7 % 3, 2^10, 10 / 4)
p(0xff & 0x0f, 0xf0 | 0x0f, 0xff ~ 0x0f, ~0, 1 << 62, 1 << 63, 1 << 64, -1 >> 60)
p(string.format("%x %X %o %d %5d|%-5d|", 255, 3054, 8, -42, 7, 7))
p(math.tointeger(3.0), math.tointeger(3.5), 3 == 3.0, math.type(1), math.type(1.0), math.type("1"))
p(tonumber("0x10"), tonumber("  12  "), tonumber("1e2"), tonumber("z", 36), tonumber("10", 2), tonumber("abc"))
p(math.abs(-5), math.max(3, 9, 2), math.min(3, 9, 2), math.floor(-3.5), math.ceil(-3.5), math.fmod(7, 3))
p(string.format("%.3f %.2f %g %g %.10g", math.pi, 2 / 3, 0.5, 1e20, 1 / 3))
p(math.sqrt(16), math.sin(0), math.cos(0), math.exp(0), math.log(1), math.log(8, 2))

-- strings and patterns
local s = "The quick brown fox jumps over the lazy dog"
p(#s, s:upper():sub(1, 9), s:find("brown"), s:find("o", 15, true), s:match("(%a+) dog"))
p(s:gsub("o", "0"))
p(("a,b,,c"):gsub(",", ";"), ("hello world"):gsub("(%w+)", "<%1>"))
local words = {}
for w in s:gmatch("%a+") do words[#words + 1] = w end
p(#words, table.concat(words, "-"))
p(("x"):rep(5, ","), ("abc"):reverse(), ("  trim  "):match("^%s*(.-)%s*$"), ("%d"):format(42))
p(string.byte("ABC", 1, 3), string.char(72, 105), ("key=value"):match("(%w+)=(%w+)"))
p(("2024-11-29"):match("(%d+)-(%d+)-(%d+)"))
p(string.format("%q", "line\nquote\"tab\t\0end"))
p(("%5s|%-5s|%.2s"):format("ab", "ab", "abcdef"))

-- tables
local t = { 5, 3, 8, 1, 9, 2 }
table.sort(t)
p(table.concat(t, ","), #t, select("#", table.unpack(t)), select(2, "a", "b", "c"))
table.insert(t, 1, 0); table.insert(t, 100); p(table.remove(t), table.remove(t, 1), table.concat(t, ","))
table.sort(t, function(a, b) return a > b end); p(table.concat(t, ","))
p(table.concat(table.move({1, 2, 3}, 1, 3, 2, {9}), ","))
local keys = {}
for k in pairs({ alpha = 1, beta = 2, gamma = 3 }) do keys[#keys + 1] = k end
table.sort(keys); p(table.concat(keys, " "))
local big = {}
for i = 1, 5000 do big[i] = i * i end
local sum = 0
for _, v in ipairs(big) do sum = sum + v end
p(#big, sum)
local h = {}
for i = 1, 3000 do h["k" .. i] = i; h[i + 0.5] = -i end
local c, fs = 0, 0
for k, v in pairs(h) do c = c + 1; if math.type(k) == "float" then fs = fs + v end end
p(c, fs, h.k1234, h[17.5])

-- metatables, closures, varargs
local V = {}
V.__index = V
V.__add = function(a, b) return setmetatable({ x = a.x + b.x }, V) end
V.__tostring = function(v) return "V(" .. v.x .. ")" end
V.__eq = function(a, b) return a.x == b.x end
V.__lt = function(a, b) return a.x < b.x end
V.__len = function() return 42 end
V.__call = function(self, y) return self.x * y end
local a, b = setmetatable({ x = 2 }, V), setmetatable({ x = 3 }, V)
p(tostring(a + b), a == b, a < b, #a, a(10), rawequal(a, a), rawlen({1, 2}))
local function counter()
  local n = 0
  return function() n = n + 1; return n end
end
local c1, c2 = counter(), counter()
p(c1(), c1(), c1(), c2())
local function va(...) return select("#", ...), ... end
p(va(1, nil, 3))
local ok, e = pcall(function() error({ code = 7 }) end); p(ok, type(e), e.code)
p(select(2, pcall(error, "msg", 0)), select(2, pcall(function() local x = nil; return x.y end)) ~= nil)
p(select(2, xpcall(function() error("deep", 0) end, function(m) return "handled: " .. m end)))

-- coroutines, goto
local gen = coroutine.wrap(function(n) for i = 1, n do coroutine.yield(i * i) end return "done" end)
p(gen(4), gen(), gen(), gen(), gen())
local co = coroutine.create(function(x, y) local z = coroutine.yield(x + y); return z * 2 end)
p(coroutine.resume(co, 1, 2)); p(coroutine.resume(co, 10)); p(coroutine.status(co), coroutine.resume(co))
do
  local i = 1
  ::top::
  if i < 4 then i = i + 1; goto top end
  p("goto", i)
end

-- utf8
p(utf8.char(72, 1103, 8364, 9731), utf8.len("h\xd1\x8f\xe2\x82\xac"), utf8.codepoint("\xd1\x8f"))
p(("привет, мир"):upper(), #"привет", utf8.len("привет"), ("ёлка"):sub(1, 2), ("мир"):rep(2, "-"))
local cps = {}
for _, cp in utf8.codes("a\xd1\x8fb") do cps[#cps + 1] = cp end
p(table.concat(cps, " "))

-- io and os
local name = os.tmpname()
local f = assert(io.open(name, "w"))
f:write("one\n", 2, "\n", "three\n"); f:close()
local lines = {}
for l in io.lines(name) do lines[#lines + 1] = l end
f = io.open(name); local all = f:read("a"); f:seek("set", 4); local second = f:read("l"); f:close()
os.remove(name)
p(table.concat(lines, "|"), #all, second, io.open(name) == nil)
p(type(os.time()), os.date("!%Y-%m-%d %H:%M:%S", 86400 * 365), os.getenv("NO_SUCH_VAR_HERE"))
p(load("return 1 + 2")(), load("syntax error here") == nil, (select(2, load("x ="))) ~= nil)

-- garbage collector under load
local junk = {}
for i = 1, 20000 do junk[i % 100 + 1] = { i, tostring(i), { i } } end
collectgarbage(); p(collectgarbage("count") > 0, #junk)

-- the result: every line, then a checksum of them all
local text = table.concat(out, "\n")
local sum = 0
for i = 1, #text do sum = (sum * 31 + text:byte(i)) % 1000000007 end
for _, l in ipairs(out) do print(l) end
print("lua-check " .. #out .. " " .. sum)
