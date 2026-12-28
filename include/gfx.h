#pragma once
#include <Arduino.h>
#include "hardware.h"

// ============================================================
//  Быстрая графика для OLED поверх Adafruit_GFX: спрайты строками,
//  вертикальные отрезки со штриховкой прямо в буфер кадра, шапка
//  счёта для игр, где весь экран — общая арена.
// ============================================================
namespace Gfx {

// Синяя зона двухцветного стекла: сюда рисуются сцены и арены.
static const int TOP = 16;
static const int H   = 48;

// Спрайт 16x16: 16 строк, старший бит — левый пиксель.
void sprite16(Adafruit_GFX& g, const uint16_t* rows, int x, int y, int scale = 1,
              uint16_t col = SSD1306_WHITE);

// Вертикальный отрезок x, y0..y1 со штриховкой level 0..16 (0 — чёрный,
// 16 — сплошной). Упорядоченный растр 4x4, пишет прямо в буфер.
void vspan(uint8_t* buf, int x, int y0, int y1, int level);
void hspan(uint8_t* buf, int y, int x0, int x1, int level);      // то же строкой: дороги, земля
void pixel(uint8_t* buf, int x, int y);          // один белый пиксель, с отсечением
void rectDither(uint8_t* buf, int x, int y, int w, int h, int level);

// Закрашенный выпуклый четырёхугольник.
void quad(Adafruit_GFX& g, float x0, float y0, float x1, float y1,
          float x2, float y2, float x3, float y3, uint16_t col);

// Жёлтая шапка общей арены: точки побед по краям, текст посередине.
void arenaBar(Display& d, int winsBlue, int winsGreen, int target, const char* mid);

// Мини-карта арены W x H на матрице 4x4: цвет в клетке, где стоит объект.
void minimap(LedStrip& L, float x, float y, float w, float h, Color c);

// Клетка кольца матрицы в направлении a (рад): 0 — вправо, растёт по
// часовой, -PI/2 — вверх. Для радаров и компасов.
int ringAt(float a);

void heart(Adafruit_GFX& g, int x, int y, bool full);        // 9x8, жизнь

// ---- человечек из палочек ----
// Ступни в точке (x, y), рост ~23 px, face: +1 смотрит вправо, -1 влево.
// Углы в градусах: 0 — вниз, 90 — вперёд, 180 — вверх, минус — назад.
struct Pose { int16_t lean, armA, armB, legA, legB; };
void man(Adafruit_GFX& g, float x, float y, int face, const Pose& p, bool hat = false);

// ---- раскладка ленты, нарисованная на экране ----
// Рукав синего слева сверху, кольцо вокруг центра, рукав зелёного справа
// снизу — как на самой консоли. Точка пути -> пиксель.
static const int BOARD_X = 64, BOARD_Y = 40, BOARD_R = 17;
void place(const Path& p, float pos, float& x, float& y);
void board(Adafruit_GFX& g);                                 // разметка пунктиром

}  // namespace Gfx
