#pragma once
#include <Arduino.h>
#include "hardware.h"

// ============================================================
//  Рейкастер на 1 бит для сцены 128x48 в синей зоне экрана.
//  Общий для ДУМА и ЛАБИРИНТА.
//
//  Стены залиты растром: чем ближе, тем светлее, грани разных сторон
//  отличаются, рёбра и кромки обведены. Пол — шахматка в честной
//  перспективе: без неё на одноцветном экране не чувствуется ход.
//
//  У ESP32-C3 нет аппаратной плавающей точки, поэтому на луч здесь
//  приходится одно деление, а пол считается в целых числах.
// ============================================================
namespace Ray {

static const int   Y0 = 16, Y1 = 63;      // строки сцены
static const int   HORIZON = 39;
static const float PLANE = 0.70f;         // половина плоскости камеры, FOV ~70 градусов
static const float WALL_H = 54.0f;        // высота стены в пикселях на расстоянии 1

struct View {
  float x = 0, y = 0;                     // клетки карты
  float a = 0;                            // взгляд, рад; растёт по часовой
};

// Что стоит в клетке: 0 — пусто, иначе стена. За картой возвращать стену.
typedef uint8_t (*CellFn)(int x, int y);

// Пол, стены и рёбра. z — расстояние до стены в каждом столбце экрана.
void scene(uint8_t* buf, const View& v, CellFn cell, float* z, int bob);

// Спрайт 16x16, стоящий в точке (x, y). size — рост в долях стены,
// lift — насколько приподнят над полом. Возвращает экранный x или -999.
int sprite(uint8_t* buf, const View& v, const float* z, float x, float y,
           const uint16_t* rows, float size, float lift, int bob);

// Куда на экране попадает точка: false, если она за спиной.
bool project(const View& v, float x, float y, int& sx, float& depth);

float cast(const View& v, float a, CellFn cell);          // до стены по лучу
bool  sees(const View& v, float x, float y, CellFn cell); // нет ли стены между
void  slide(float& x, float& y, float dx, float dy, float r, CellFn cell);

// Карта расстояний (в клетках) до точки (tx, ty): по ней ходят враги.
static const uint8_t FAR = 255;
void  flow(CellFn cell, int w, int h, int tx, int ty, uint8_t* dist);

float wrap(float a);                                      // угол в -PI..PI

}  // namespace Ray
