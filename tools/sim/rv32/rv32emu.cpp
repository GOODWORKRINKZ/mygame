// Эмулятор RV32IMAC (один поток, системные вызовы Linux/musl) с моделью
// тактов ESP32-C3: сколько стоит кадр прошивки, можно узнать без платы.
//
//   rv32emu программа.elf [аргументы...]
//
// Модель: команда — такт, загрузка — 2, взятый переход — 3, деление — 17,
// плавающая точка — программная, как на C3. Код и константы читаются через
// кэш флеша 16 КБ (8 каналов по 32 байта), промах — 300 тактов (DIO, 80 МГц).
// Это оценка, а не замер: ±30%. Собирает и запускает frametime.py.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

typedef uint32_t u32;
typedef int32_t  s32;
typedef uint64_t u64;
typedef int64_t  s64;

static const u32 MEM_SIZE = 0x18000000u;       // 384 МБ
static uint8_t* mem;
static u32 x[32], pc;
static u64 cycles = 0, retired = 0, misses = 0;
static u32 flashLo = 0xFFFFFFFFu, flashHi = 0;  // сегменты без записи: код и константы
static u32 brkTop, mmapTop = 0x08000000u, reservation = 0xFFFFFFFFu;

// ---- кэш флеша: 16 КБ, 8 каналов, строка 32 байта ----
static const int SETS = 64, WAYS = 8;
static u32 tagOf[SETS][WAYS];
static u32 usedAt[SETS][WAYS];
static u32 cacheClock = 0;
static u32 MISS_CYCLES = 300;                   // DIO 80 МГц: ~1,9 мкс на строку
static u32 lastLine = 0xFFFFFFFFu;

static inline void touchFlash(u32 address) {
  u32 line = address >> 5;
  if (line == lastLine) return;
  lastLine = line;
  u32 set = line & (SETS - 1);
  int victim = 0;
  cacheClock++;
  for (int w = 0; w < WAYS; w++) {
    if (tagOf[set][w] == line) { usedAt[set][w] = cacheClock; return; }
    if (usedAt[set][w] < usedAt[set][victim]) victim = w;
  }
  tagOf[set][victim] = line;
  usedAt[set][victim] = cacheClock;
  misses++;
  cycles += MISS_CYCLES;
}

static void die(const char* why, u32 value) {
  fprintf(stderr, "emu: %s 0x%08x pc=0x%08x\n", why, value, pc);
  exit(99);
}
static inline uint8_t* at(u32 address, u32 size) {
  if (address >= MEM_SIZE - size) die("bad address", address);
  return mem + address;
}
template <class T> static inline T load(u32 address) { T v; memcpy(&v, at(address, sizeof(T)), sizeof(T)); return v; }
template <class T> static inline void store(u32 address, T v) { memcpy(at(address, sizeof(T)), &v, sizeof(T)); }

static inline u32 dataLoadCost(u32 address) {
  if (address >= flashLo && address < flashHi) { u32 keep = lastLine; lastLine = 0xFFFFFFFFu; touchFlash(address); lastLine = keep; }
  return 2;
}

static u32 syscall_(u32 n, u32 a0, u32 a1, u32 a2, u32 a3) {
  switch (n) {
    case 64: {                                   // write
      FILE* f = a0 == 2 ? stderr : stdout;
      fwrite(at(a1, a2), 1, a2, f);
      return a2;
    }
    case 66: {                                   // writev
      u32 total = 0;
      FILE* f = a0 == 2 ? stderr : stdout;
      for (u32 i = 0; i < a2; i++) {
        u32 base = load<u32>(a1 + i * 8), size = load<u32>(a1 + i * 8 + 4);
        if (size) fwrite(at(base, size), 1, size, f);
        total += size;
      }
      return total;
    }
    case 93: case 94: fflush(stdout); fflush(stderr); exit((int)a0);
    case 214:                                    // brk
      if (a0 >= brkTop && a0 < 0x08000000u) brkTop = a0;
      return brkTop;
    case 222: {                                  // mmap2
      u32 size = (a1 + 4095) & ~4095u, where = mmapTop;
      mmapTop += size;
      if (mmapTop > MEM_SIZE - 0x01000000u) die("mmap out of memory", size);
      memset(mem + where, 0, size);
      return where;
    }
    case 215: case 226: case 233: return 0;      // munmap, mprotect, madvise
    case 29: return (u32)-25;                    // ioctl: не терминал
    case 96: return 1;                           // set_tid_address
    case 99: case 134: case 135: case 98: case 422: return 0;
    case 178: return 1;
    case 403: {                                  // clock_gettime64
      store<u64>(a1, cycles / 160000000ull);
      store<u64>(a1 + 8, (cycles % 160000000ull) * 25 / 4);
      return 0;
    }
    case 278: memset(at(a0, a1), 7, a1); return a1;   // getrandom
    default:
      fprintf(stderr, "emu: syscall %u\n", n);
      return (u32)-38;
  }
}

static inline s32 sext(u32 v, int bits) { return (s32)(v << (32 - bits)) >> (32 - bits); }

// ---- сжатые команды разворачиваем в обычные ----
static u32 R(u32 f7, u32 rs2, u32 rs1, u32 f3, u32 rd, u32 op) { return f7 << 25 | rs2 << 20 | rs1 << 15 | f3 << 12 | rd << 7 | op; }
static u32 I(s32 imm, u32 rs1, u32 f3, u32 rd, u32 op) { return (u32)(imm & 0xFFF) << 20 | rs1 << 15 | f3 << 12 | rd << 7 | op; }
static u32 S(s32 imm, u32 rs2, u32 rs1, u32 f3, u32 op) { return (u32)((imm >> 5) & 0x7F) << 25 | rs2 << 20 | rs1 << 15 | f3 << 12 | (u32)(imm & 31) << 7 | op; }
static u32 B(s32 imm, u32 rs2, u32 rs1, u32 f3) {
  return (u32)((imm >> 12) & 1) << 31 | (u32)((imm >> 5) & 0x3F) << 25 | rs2 << 20 | rs1 << 15 | f3 << 12 |
         (u32)((imm >> 1) & 15) << 8 | (u32)((imm >> 11) & 1) << 7 | 0x63;
}
static u32 J(s32 imm, u32 rd) {
  return (u32)((imm >> 20) & 1) << 31 | (u32)((imm >> 1) & 0x3FF) << 21 | (u32)((imm >> 11) & 1) << 20 |
         (u32)((imm >> 12) & 0xFF) << 12 | rd << 7 | 0x6F;
}

static u32 expand(u32 c) {
  u32 op = c & 3, f3 = c >> 13 & 7;
  u32 rd = c >> 7 & 31, rs2 = c >> 2 & 31, rdp = (c >> 2 & 7) + 8, rs1p = (c >> 7 & 7) + 8;
  if (op == 0) {
    u32 lw = (c >> 10 & 7) << 3 | (c >> 6 & 1) << 2 | (c >> 5 & 1) << 6;
    if (f3 == 0) {
      u32 imm = (c >> 11 & 3) << 4 | (c >> 7 & 15) << 6 | (c >> 6 & 1) << 2 | (c >> 5 & 1) << 3;
      return imm ? I((s32)imm, 2, 0, rdp, 0x13) : 0;
    }
    if (f3 == 2) return I((s32)lw, rs1p, 2, rdp, 0x03);
    if (f3 == 6) return S((s32)lw, rdp, rs1p, 2, 0x23);
    return 0;
  }
  if (op == 1) {
    s32 imm6 = sext((c >> 12 & 1) << 5 | (c >> 2 & 31), 6);
    s32 j = sext((c >> 12 & 1) << 11 | (c >> 11 & 1) << 4 | (c >> 9 & 3) << 8 | (c >> 8 & 1) << 10 | (c >> 7 & 1) << 6 |
                 (c >> 6 & 1) << 7 | (c >> 3 & 7) << 1 | (c >> 2 & 1) << 5, 12);
    s32 b = sext((c >> 12 & 1) << 8 | (c >> 10 & 3) << 3 | (c >> 5 & 3) << 6 | (c >> 3 & 3) << 1 | (c >> 2 & 1) << 5, 9);
    switch (f3) {
      case 0: return I(imm6, rd, 0, rd, 0x13);
      case 1: return J(j, 1);
      case 2: return I(imm6, 0, 0, rd, 0x13);
      case 3:
        if (rd == 2) {
          s32 sp = sext((c >> 12 & 1) << 9 | (c >> 6 & 1) << 4 | (c >> 5 & 1) << 6 | (c >> 3 & 3) << 7 | (c >> 2 & 1) << 5, 10);
          return I(sp, 2, 0, 2, 0x13);
        }
        return ((u32)imm6 << 12) | rd << 7 | 0x37;
      case 4: {
        u32 kind = c >> 10 & 3, shamt = (c >> 12 & 1) << 5 | (c >> 2 & 31);
        if (kind == 0) return R(0, shamt & 31, rs1p, 5, rs1p, 0x13);
        if (kind == 1) return R(0x20, shamt & 31, rs1p, 5, rs1p, 0x13);
        if (kind == 2) return I(imm6, rs1p, 7, rs1p, 0x13);
        switch (c >> 5 & 3) {
          case 0: return R(0x20, rdp, rs1p, 0, rs1p, 0x33);
          case 1: return R(0, rdp, rs1p, 4, rs1p, 0x33);
          case 2: return R(0, rdp, rs1p, 6, rs1p, 0x33);
          default: return R(0, rdp, rs1p, 7, rs1p, 0x33);
        }
      }
      case 5: return J(j, 0);
      case 6: return B(b, 0, rs1p, 0);
      default: return B(b, 0, rs1p, 1);
    }
  }
  switch (f3) {
    case 0: return R(0, c >> 2 & 31, rd, 1, rd, 0x13);
    case 2: return I((s32)((c >> 12 & 1) << 5 | (c >> 4 & 7) << 2 | (c >> 2 & 3) << 6), 2, 2, rd, 0x03);
    case 4:
      if (!(c >> 12 & 1)) return rs2 ? R(0, rs2, 0, 0, rd, 0x33) : I(0, rd, 0, 0, 0x67);
      if (!rs2) return rd ? I(0, rd, 0, 1, 0x67) : 0x00100073;
      return R(0, rs2, rd, 0, rd, 0x33);
    case 6: return S((s32)((c >> 9 & 15) << 2 | (c >> 7 & 3) << 6), rs2, 2, 2, 0x23);
    default: return 0;
  }
}

static void run() {
  // сжатая команда -> обычная: таблица на все 64К вариантов
  static u32 wide[65536];
  for (u32 i = 0; i < 65536; i++) wide[i] = (i & 3) == 3 ? 0 : expand(i);
  for (;;) {
    touchFlash(pc);
    u32 raw;
    memcpy(&raw, mem + pc, 4);
    u32 size = 4, w = raw;
    if ((raw & 3) != 3) { w = wide[raw & 0xFFFF]; size = 2; if (!w) die("bad compressed", raw & 0xFFFF); }
    u32 op = w & 127, rd = w >> 7 & 31, f3 = w >> 12 & 7, rs1 = w >> 15 & 31, rs2 = w >> 20 & 31, f7 = w >> 25;
    u32 a = x[rs1], b = x[rs2], r = 0, next = pc + size;
    bool writeBack = true;
    cycles++;
    retired++;
    switch (op) {
      case 0x37: r = w & 0xFFFFF000u; break;
      case 0x17: r = pc + (w & 0xFFFFF000u); break;
      case 0x6F: {
        s32 imm = sext((w >> 31) << 20 | (w >> 21 & 0x3FF) << 1 | (w >> 20 & 1) << 11 | (w >> 12 & 0xFF) << 12, 21);
        r = next;
        next = pc + imm;
        cycles += 1;
        break;
      }
      case 0x67:
        r = next;
        next = (a + (u32)((s32)w >> 20)) & ~1u;
        cycles += 2;
        break;
      case 0x63: {
        s32 imm = sext((w >> 31) << 12 | (w >> 25 & 0x3F) << 5 | (w >> 8 & 15) << 1 | (w >> 7 & 1) << 11, 13);
        bool take = false;
        switch (f3) {
          case 0: take = a == b; break;
          case 1: take = a != b; break;
          case 4: take = (s32)a < (s32)b; break;
          case 5: take = (s32)a >= (s32)b; break;
          case 6: take = a < b; break;
          case 7: take = a >= b; break;
          default: die("bad branch", w);
        }
        if (take) { next = pc + imm; cycles += 2; }
        writeBack = false;
        break;
      }
      case 0x03: {
        u32 address = a + ((s32)w >> 20);
        cycles += dataLoadCost(address) - 1;
        switch (f3) {
          case 0: r = (u32)(s32)load<int8_t>(address); break;
          case 1: r = (u32)(s32)load<int16_t>(address); break;
          case 2: r = load<u32>(address); break;
          case 4: r = load<uint8_t>(address); break;
          case 5: r = load<uint16_t>(address); break;
          default: die("bad load", w);
        }
        break;
      }
      case 0x23: {
        u32 address = a + (((s32)w >> 25) << 5 | (w >> 7 & 31));
        if (f3 == 0) store<uint8_t>(address, (uint8_t)b);
        else if (f3 == 1) store<uint16_t>(address, (uint16_t)b);
        else if (f3 == 2) store<u32>(address, b);
        else die("bad store", w);
        writeBack = false;
        break;
      }
      case 0x13: {
        s32 imm = (s32)w >> 20;
        u32 shamt = rs2;
        switch (f3) {
          case 0: r = a + imm; break;
          case 1: r = a << shamt; break;
          case 2: r = (s32)a < imm; break;
          case 3: r = a < (u32)imm; break;
          case 4: r = a ^ imm; break;
          case 5: r = (f7 & 0x20) ? (u32)((s32)a >> shamt) : a >> shamt; break;
          case 6: r = a | imm; break;
          default: r = a & imm; break;
        }
        break;
      }
      case 0x33:
        if (f7 == 1) {
          switch (f3) {
            case 0: r = a * b; break;
            case 1: r = (u32)((s64)(s32)a * (s64)(s32)b >> 32); cycles += 1; break;
            case 2: r = (u32)((s64)(s32)a * (s64)(u64)b >> 32); cycles += 1; break;
            case 3: r = (u32)((u64)a * b >> 32); cycles += 1; break;
            case 4: r = b == 0 ? 0xFFFFFFFFu : (a == 0x80000000u && b == 0xFFFFFFFFu) ? a : (u32)((s32)a / (s32)b); cycles += 16; break;
            case 5: r = b == 0 ? 0xFFFFFFFFu : a / b; cycles += 16; break;
            case 6: r = b == 0 ? a : (a == 0x80000000u && b == 0xFFFFFFFFu) ? 0 : (u32)((s32)a % (s32)b); cycles += 16; break;
            default: r = b == 0 ? a : a % b; cycles += 16; break;
          }
        } else {
          switch (f3) {
            case 0: r = (f7 & 0x20) ? a - b : a + b; break;
            case 1: r = a << (b & 31); break;
            case 2: r = (s32)a < (s32)b; break;
            case 3: r = a < b; break;
            case 4: r = a ^ b; break;
            case 5: r = (f7 & 0x20) ? (u32)((s32)a >> (b & 31)) : a >> (b & 31); break;
            case 6: r = a | b; break;
            default: r = a & b; break;
          }
        }
        break;
      case 0x2F: {                               // атомарные: один поток, поэтому просто
        u32 kind = f7 >> 2;
        u32 old = kind == 3 ? 0 : load<u32>(a);
        switch (kind) {
          case 2: reservation = a; break;
          case 3: r = reservation == a ? 0 : 1; if (!r) store<u32>(a, b); old = r; reservation = 0xFFFFFFFFu; break;
          case 1: store<u32>(a, b); break;
          case 0: store<u32>(a, old + b); break;
          case 4: store<u32>(a, old ^ b); break;
          case 12: store<u32>(a, old & b); break;
          case 8: store<u32>(a, old | b); break;
          case 16: store<u32>(a, (s32)old < (s32)b ? old : b); break;
          case 20: store<u32>(a, (s32)old > (s32)b ? old : b); break;
          case 24: store<u32>(a, old < b ? old : b); break;
          case 28: store<u32>(a, old > b ? old : b); break;
          default: die("bad amo", w);
        }
        r = old;
        break;
      }
      case 0x0F: writeBack = false; break;       // fence
      case 0x73:
        if (f3) {                                // чтение счётчиков
          u32 csr = w >> 20;
          r = csr == 0xC00 ? (u32)cycles : csr == 0xC80 ? (u32)(cycles >> 32) : csr == 0xC02 ? (u32)retired : csr == 0xC03 ? (u32)misses : 0;
        } else if ((w >> 20) == 0) {
          x[10] = syscall_(x[17], x[10], x[11], x[12], x[13]);
          writeBack = false;
        } else die("ebreak", w);
        break;
      default: die("bad opcode", w);
    }
    if (writeBack && rd) x[rd] = r;
    pc = next;
  }
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  FILE* f = fopen(argv[1], "rb");
  if (!f) { fprintf(stderr, "no file\n"); return 2; }
  std::vector<uint8_t> elf;
  uint8_t chunk[65536];
  for (size_t n; (n = fread(chunk, 1, sizeof chunk, f)) > 0;) elf.insert(elf.end(), chunk, chunk + n);
  fclose(f);
  auto rd32 = [&](u32 o) { u32 v; memcpy(&v, &elf[o], 4); return v; };
  auto rd16 = [&](u32 o) { uint16_t v; memcpy(&v, &elf[o], 2); return v; };
  mem = (uint8_t*)calloc(1, MEM_SIZE);
  u32 bias = rd16(16) == 3 ? 0x10000u : 0;       // PIE или обычный
  u32 phoff = rd32(28), phnum = rd16(44), phentsize = rd16(42), phAddr = 0, end = 0;
  for (u32 i = 0; i < phnum; i++) {
    u32 p = phoff + i * phentsize, type = rd32(p), off = rd32(p + 4), va = rd32(p + 8) + bias, fsz = rd32(p + 16), msz = rd32(p + 20), flags = rd32(p + 24);
    if (type == 6) phAddr = va;
    if (type != 1) continue;
    memcpy(mem + va, &elf[off], fsz);
    if (!phAddr && phoff >= off && phoff < off + fsz) phAddr = va + (phoff - off);
    if (!(flags & 2)) { if (va < flashLo) flashLo = va; if (va + msz > flashHi) flashHi = va + msz; }
    if (va + msz > end) end = va + msz;
  }
  brkTop = (end + 4095) & ~4095u;
  memset(tagOf, 0xFF, sizeof tagOf);
  // стек: строки, argv, envp, auxv
  u32 sp = MEM_SIZE - 0x10000u;
  std::vector<u32> args;
  for (int i = 1; i < argc; i++) {
    u32 n = (u32)strlen(argv[i]) + 1;
    sp -= n;
    memcpy(mem + sp, argv[i], n);
    args.push_back(sp);
  }
  sp -= 16;
  u32 rnd = sp &= ~15u;
  std::vector<u32> stack;
  stack.push_back((u32)args.size());
  for (u32 v : args) stack.push_back(v);
  stack.push_back(0);
  stack.push_back(0);
  const u32 aux[][2] = { {3, phAddr}, {4, phentsize}, {5, phnum}, {6, 4096}, {9, rd32(24) + bias}, {25, rnd}, {23, 0}, {0, 0} };
  for (auto& v : aux) { stack.push_back(v[0]); stack.push_back(v[1]); }
  sp = (sp - (u32)stack.size() * 4) & ~15u;
  memcpy(mem + sp, stack.data(), stack.size() * 4);
  x[2] = sp;
  pc = rd32(24) + bias;
  run();
}
