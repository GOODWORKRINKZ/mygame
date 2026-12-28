#include "games.h"

// ============================================================
//  GameManager — список игр и переключение между ними
// ============================================================
//  Порядок здесь — порядок в меню. Разделы идут подряд: двое, один,
//  вместе, служебное. Лучшее — первым.

GameManager::GameManager() {
  // ---- двое ----
  add(gameMix());
  add(gameTron());
  add(gameFight());
  add(gameSumo());
  add(gameTanks());
  add(gamePong());
  add(gameOrbit());
  add(gameRace());
  add(gameTug());
  add(gameDuel());
  add(gameShooter());
  // ---- один ----
  add(gameRally());
  add(gameDoom());
  add(gameHexagon());
  add(gameSpace());
  add(gameSnake());
  add(gameTower());
  add(gameRhythm());
  add(gameDino());
  add(gameBird());
  add(game2048());
  add(gameBlocks());
  add(gameMaze());
  add(gameColors());
  add(gameSimon());
  // ---- вместе ----
  add(gameLander());
  add(gameSiege());
  add(gameSync());
  // ---- служебное ----
  add(gameSettings());
}

void GameManager::select(int i) {
  if (i < 0) i = _n - 1;
  if (i >= _n) i = 0;
  _cur = i;
}

void GameManager::nextCategory() {
  Cat was = now()->category();
  for (int k = 0; k < _n; k++) {
    select(_cur + 1);
    if (now()->category() != was) return;
  }
}

bool GameManager::selectById(const char* id) {
  for (int i = 0; i < _n; i++)
    if (strcmp(_games[i]->id(), id) == 0) { _cur = i; return true; }
  return false;
}

int GameManager::indexInCategory() const {
  int k = 0;
  for (int i = 0; i < _cur; i++) if (_games[i]->category() == now()->category()) k++;
  return k;
}

int GameManager::countInCategory() const {
  int k = 0;
  for (int i = 0; i < _n; i++) if (_games[i]->category() == now()->category()) k++;
  return k;
}
