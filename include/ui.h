#pragma once
#include <Arduino.h>
#include "hardware.h"

// ============================================================
//  Интерфейс на OLED 128x64.
//
//  Стекло двухцветное: строки 0..15 светятся жёлтым, 16..63 — синим.
//  Поэтому табло живёт наверху, сцена игры — внизу, и ни одна строка
//  текста не попадает на стык. Синий игрок сидит слева, зелёный справа.
//
//  Почти все игры рисуют сцену сами (см. gfx.h). Раскладка Ui::split —
//  для экранов, где у каждого свой текст: половины повёрнуты к игрокам,
//  сидящим по торцам консоли.
// ============================================================

struct Panel {
  const char* name = "";
  const char* big  = "";     // крупное значение (счёт, HP, время)
  const char* sub  = "";     // мелкая подпись
  int  bar    = -1;          // 0..100, -1 = полоску не рисовать
  int  dots   = -1;          // сколько кружков-побед показать (0..ROUNDS_TO_WIN)
  int  dotsMax = 0;
  bool active = false;       // подсветить панель (инверсия имени)
};

namespace Ui {

// --- примитивы ---
void header(Display& d, const char* left, const char* right);
void footer(Display& d, const char* text);
void bar(Display& d, int x, int y, int w, int h, int pct);
void dotsRow(Display& d, int cx, int y, int total, int filled);

// --- готовые экраны ---
// Игра на двоих: две половины, повёрнутые к своим игрокам.
void split(Display& d, const char* title, const char* right,
           const Panel& left, const Panel& rightPanel, const char* foot);

// Карточка игры в меню: крупное имя, значок, подсказка, рекорд.
struct Card {
  const char*     name = "";
  const uint16_t* icon = nullptr;    // 16x16, рисуется вдвое крупнее
  const char*     cat = "";          // раздел
  int             index = 0, count = 0;
  const char*     hint = "";         // перенесётся по словам, до 3 строк по 14
  const char*     stat = "";         // рекорд или вечный счёт
};
void card(Display& d, const Card& c, int dx, uint32_t now);

// Окно паузы поверх замершей сцены.
void pause(Display& d, const char* name);

// «Кто играет?» перед игрой на двоих: каждый жмёт свою кнопку, пустое
// место занимает консоль. Синий слева, зелёный справа, как сидят.
struct Seats {
  const char* title = "";
  bool ready[2] = {false, false};    // 0 зелёный, 1 синий
  int  cpuLevel = 1;                 // уровень консоли, если играть с ней
  int  wait = -1;                    // 0..100 — сколько ещё ждём второго, -1 — никого нет
  bool again = false;                // только что сыграли с консолью
  bool coop = false;                 // консоль — напарник, а не соперник
};
void seats(Display& d, const Seats& s, uint32_t now);

// Логотип при включении, phase 0..12.
void logo(Display& d, int phase);

// Экран "как играть": заголовок + страница строк описания + подвал.
void rulesFrame(Display& d, const char* title, const char* right,
                 const char* const* lines, uint8_t count, const char* foot);

}  // namespace Ui
