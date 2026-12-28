#pragma once
#include "game.h"
#include "icons.h"
#include "sound.h"

// ============================================================
//  Игры консоли
//
//  Каждая игра целиком живёт в своём файле src/games/*.cpp: класс,
//  настройки, музыка и звуки, а наружу отдаёт один объект через
//  функцию ниже. Добавить игру — написать файл, строку здесь и строку
//  в manager.cpp; проверить её можно на ПК, см. tools/sim.
// ============================================================

// ---- двое ----
Game* gameMix();        // МИКС — двенадцать микроигр подряд
Game* gameTron();       // ТРОН — следы на общей арене
Game* gameSumo();       // СУМО — вытолкни из круга
Game* gameTanks();      // ТАНКИ — вид сверху, рикошеты
Game* gameFight();      // БОЙ — удар, блок, обман
Game* gamePong();       // ПОНГ — на весь экран
Game* gameOrbit();      // ОРБИТА — комета вокруг матрицы
Game* gameRace();       // ГОНКА — одна дорога на двоих
Game* gameTug();        // КАНАТ — перетягивание всей лентой
Game* gameDuel();       // ДУЭЛЬ — на реакцию
Game* gameShooter();    // СТРЕЛОК — пушки по ленте
// ---- один ----
Game* gameRally();      // РАЛЛИ — гонка из-за машины
Game* gameHexagon();    // ГЕКСАГОН — проскочи в щель
Game* gameDoom();       // ДУМ — от первого лица
Game* gameSpace();      // КОСМОС — захватчики
Game* gameSnake();      // ЗМЕЙКА
Game* gameTower();      // БАШНЯ — плита на плиту
Game* gameRhythm();     // РИТМ — сыграй мелодию
Game* gameDino();       // ДИНО — бег по пустыне
Game* gameBird();       // ПТИЦА — между труб
Game* game2048();       // 2048 на матрице 4x4
Game* gameBlocks();     // БЛОКИ
Game* gameMaze();       // ЛАБИРИНТ с минотавром
Game* gameColors();     // ЦВЕТА — три рядом
Game* gameSimon();      // САЙМОН — запомни и повтори
// ---- вместе ----
Game* gameLander();     // ЛУНОЛЕТ — у каждого свой двигатель
Game* gameSiege();      // ОСАДА — держите ворота
Game* gameSync();       // СИНХРОН — нажмите одновременно
// ---- служебное ----
Game* gameSettings();   // НАСТРОЙКИ

// ============================================================
//  GameManager — список игр по разделам
// ============================================================
class GameManager {
public:
  static const int MAX_GAMES = 36;
  GameManager();

  int   count() const { return _n; }
  int   index() const { return _cur; }
  Game* now() const { return _games[_cur]; }
  Game* at(int i) const { return _games[(i % _n + _n) % _n]; }

  void next() { select(_cur + 1); }
  void prev() { select(_cur - 1); }
  void select(int i);
  void nextCategory();                 // к первой игре следующего раздела
  bool selectById(const char* id);     // по имени: память "во что играли" и симулятор

  int  indexInCategory() const;
  int  countInCategory() const;
  void resetCurrent() { now()->reset(); }

private:
  void add(Game* g) { if (_n < MAX_GAMES) _games[_n++] = g; }
  Game* _games[MAX_GAMES];
  int   _n = 0;
  int   _cur = 0;
};
