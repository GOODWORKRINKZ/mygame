#pragma once
#include <Arduino.h>
#include "config.h"
#include "hardware.h"
#include "fx.h"
#include "ui.h"

// ============================================================
//  Ввод: снимок состояния кнопок на текущий кадр
// ============================================================
struct BtnState {
  bool     pressed  = false;   // фронт "нажали"
  bool     released = false;   // фронт "отпустили"
  bool     held     = false;   // удерживается прямо сейчас
  uint32_t heldMs   = 0;       // сколько удерживается
  uint32_t lastHeldMs = 0;     // длительность последнего завершённого нажатия
  // millis() самого фронта нажатия (а не начала кадра). Нужно играм на
  // реакцию: кто нажал раньше внутри одного кадра, и точное время реакции.
  uint32_t pressedAt = 0;
};

struct Inputs {
  BtnState p1;    // зелёная кнопка, справа
  BtnState p2;    // синяя кнопка, слева
  BtnState menu;
};

// ============================================================
//  Время игры. Это millis() за вычетом всего, что простояли на паузе:
//  фитили, волны и таймеры реакции замирают вместе с картинкой.
//  В играх и эффектах пользуйтесь им, а не millis().
// ============================================================
uint32_t gameMillis();
uint32_t gameTime(uint32_t realMs);   // перевести метку millis() в игровое время
void     gamePause(bool on);
bool     gamePaused();

// ============================================================
//  Контекст кадра: всё железо + время в одном месте
// ============================================================
struct Ctx {
  uint32_t   now;     // gameMillis() на начало кадра: на паузе стоит
  uint32_t   dtMs;    // сколько прошло с прошлого кадра
  float      dt;      // то же в секундах
  LedStrip&  leds;
  Display&   dpy;
  Output&    out;
  Fx&        fx;
};

// ============================================================
//  Текст экрана "как играть" (показывается перед стартом игры).
//  Каждая строка должна помещаться в ширину OLED при size=1 (до 21
//  символа). Экран листается по 4 строки, поэтому фразу из двух строк
//  не разрывай между страницами. Строчные буквы шрифт сам поднимает
//  до заглавных (см. font_ru.h).
// ============================================================
struct RuleText {
  const char* const* lines = nullptr;
  uint8_t count = 0;

  RuleText() {}
  RuleText(const char* const* l, uint8_t c) : lines(l), count(c) {}
};

// Раздел меню.
enum class Cat : uint8_t { Versus, Solo, Coop, System };

// ============================================================
//  Соперник-консоль
// ============================================================
//  Любой игре на двоих хватает одного человека: вторую кнопку жмёт
//  консоль — против него, а в играх «вместе» заодно с ним. Игра отвечает
//  на один вопрос — держал бы ты сейчас кнопку (Game::cpu), а фронты
//  нажатий и лестница уровней общие (Rival).
struct CpuMind {                       // черновик соперника: палец и немного памяти
  bool     down = false;
  uint32_t upAt = 0, freeAt = 0;       // когда отпустит и когда готов нажать снова
  uint32_t thinkAt = 0, seen = 0;      // следующее решение; последнее замеченное событие
  uint32_t planAt = 0;                 // когда сделает задуманное (0 — ничего не задумал)
  float    err = 0;                    // на сколько ошибётся в этот раз

  void press(uint32_t now, uint32_t holdMs, uint32_t restMs) { down = true; upAt = now + holdMs; freeAt = upAt + restMs; }
  bool busy(uint32_t now) { if (down && now >= upAt) down = false; return now < freeAt; }
  bool think(uint32_t now, uint32_t everyMs) { if (now < thinkAt) return false; thinkAt = now + everyMs; return true; }
};

float gauss(float sigma);              // разброс, похожий на человеческий

// ============================================================
//  Базовый класс игры
// ============================================================
class Game {
public:
  virtual ~Game() {}

  virtual const char* name() const = 0;        // как показывать в меню (до 8 букв)
  // Короткий латинский идентификатор (до 11 символов): по нему в NVS живут
  // рекорд и отметка "правила уже показывали". Не менять у готовой игры.
  virtual const char* id() const = 0;
  virtual Cat category() const {
    return coop() ? Cat::Coop : (players() == 1 ? Cat::Solo : Cat::Versus);
  }
  // Значок 16x16 для меню: 16 строк, старший бит — левый пиксель.
  virtual const uint16_t* icon() const { return nullptr; }
  // Что писать в карточке меню вместо рекорда (nullptr — рекорд из NVS).
  virtual const char* recordUnit() const { return ""; }
  virtual const char* hint() const { return ""; }  // подсказка в подвале
  virtual uint8_t players() const { return 2; }    // 1 или 2
  // Кооператив: играют вдвоём, но против консоли и с общим счётом.
  virtual bool    coop() const { return false; }
  virtual Color   theme() const { return rgb(180, 180, 180); }  // цвет в меню
  virtual RuleText rules() const { return RuleText(); }  // экран "как играть"
  // Полный холст: игре нужна вся физическая лента (рукава, кольцо,
  // сердцевина матрицы — см. canvas.h), стен у неё нет. Одномерные
  // игры оставляют false и видят привычную логическую линию с рамкой.
  virtual bool    fullCanvas() const { return false; }
  // Мотив-заставка (см. include/sound.h), играет один раз при старте
  // игры и на экране правил. nullptr — без заставки.
  virtual const MusicTrack* music() const { return nullptr; }
  virtual bool musicLoops() const { return false; }   // тема по кругу, а не заставка
  void playMusic(Ctx& c) { c.out.music(music(), musicLoops()); }
  // Набор звуков игры: переопределяет стандартные эффекты (выстрел,
  // попадание, взрыв...), чтобы каждая игра звучала по-своему.
  virtual const SfxBank* sounds() const { return nullptr; }

  virtual void reset() = 0;
  virtual void update(const Inputs& in, Ctx& c) = 0;

  // Сыграть за игрока p (0 — зелёный, 1 — синий): держал бы он кнопку прямо
  // сейчас? Есть у каждой игры на двоих, зовётся раз в кадр до update().
  // Сила — rival.scale(слабый, сильный), память — mind[p].
  virtual bool cpu(int p, Ctx& c) { (void)p; (void)c; return false; }
  CpuMind mind[2];

  // Игра может попросить выйти в меню (например, после GAME OVER).
  virtual bool wantsExit() const { return false; }
  // Служебные экраны (настройки) паузы не имеют: MENU сразу выходит.
  virtual bool pausable() const { return true; }
};

// Кто сидит за вторую кнопку и насколько он силён. Победил консоль —
// уровень выше, проиграл — ниже: соперник сам подстраивается под игрока.
class Rival {
public:
  static const int LEVELS = 9;
  int  level = 2;
  bool demo = false;                                  // витрина: консоль играет сама с собой

  void off() { _side = -1; demo = false; _doneAt = 0; }
  void against(Game& g, int human);                   // сесть напротив игрока human (0 или 1)
  void show(Game& g);                                 // витрина
  bool on() const { return _side >= 0; }
  bool plays(int p) const { return demo || p == _side; }
  int  human() const { return 1 - _side; }
  float scale(float weak, float strong) const { return weak + (strong - weak) * (level - 1) / (LEVELS - 1); }

  void hands(Inputs& in, Game& g, Ctx& c);            // подменить кнопки, за которые играет консоль
  void matchOver(int winner, uint32_t now);
  bool matchDone(uint32_t now) const { return _doneAt && now - _doneAt > 4200; }
  bool won() const { return _won; }                   // победил ли человек в последнем матче
  static int levelOf(const char* gameId);             // до какого уровня дошли в этой игре

private:
  void sit(Game& g);
  const char* _id = "";
  int      _side = -1;
  bool     _won = false, _was[2] = {false, false};
  uint32_t _doneAt = 0, _since[2] = {0, 0}, _held[2] = {0, 0};
};
extern Rival rival;

// ============================================================
//  Матч "до N побед" — общая механика для игр на двоих
// ============================================================
enum class MatchPhase : uint8_t {
  Playing,        // идёт раунд
  RoundOver,      // показываем победителя раунда
  MatchOver       // показываем победителя матча
};

struct Match {
  int score[2] = {0, 0};
  int round = 1;
  int winner = 0;                       // 1 или 2 — кто выиграл раунд/матч
  int target = ROUNDS_TO_WIN;           // до скольких побед играем
  MatchPhase phase = MatchPhase::Playing;
  uint32_t until = 0;

  void reset();
  // Зафиксировать победу игрока p (1 или 2). Сама решает, конец матча или нет.
  void winRound(int p, uint32_t now, Ctx& c);
  // Вызывать каждый кадр. Возвращает true, когда пора начинать новый раунд
  // (для MatchOver вместо этого сбрасывает матч и тоже возвращает true).
  bool tick(uint32_t now);

  bool playing() const { return phase == MatchPhase::Playing; }
  bool over() const { return phase == MatchPhase::MatchOver; }
};

// Общая отрисовка "празднования" на ленте: заливка цветом победителя,
// бегущие искры, для победы в матче — фейерверк.
void drawCelebration(Ctx& c, int winner, bool matchOver);

// Общая отрисовка результата на OLED для игр на двоих.
void drawMatchOled(Ctx& c, const char* title, const Match& m,
                   const Panel& left, const Panel& right, const char* foot);

// ============================================================
//  Рекорды и настройки в энергонезависимой памяти (NVS)
// ============================================================
struct Settings {
  uint8_t light  = LED_LEVEL_DEFAULT;   // ступень яркости 0..4
  uint8_t volume = 2;                   // 0 выкл, 1 тихо, 2 громко
  bool    vibro  = true;
};

class Store {
public:
  void begin();
  int  best(const char* key);
  // Возвращает true, если рекорд обновлён.
  bool submit(const char* key, int value);
  void wipe();                          // стереть рекорды (настройки остаются)

  int  get(const char* key, int def = 0);
  void put(const char* key, int value);

  Settings& settings() { return _set; }
  void saveSettings();

  // Правила показываем сами только при первом запуске игры.
  bool seen(const char* id);
  void markSeen(const char* id);

  // Вечный счёт консоли: сколько матчей за всё время взял каждый цвет.
  int  wins(int player) { return get(player == 1 ? "w_green" : "w_blue"); }
  void addWin(int player);

private:
  Settings _set;
};

extern Store store;

// ============================================================
//  Одиночный забег: счёт, рекорд и единый экран итога
// ============================================================
struct SoloRun {
  const char* key = "";
  int      score = 0;
  int      best = 0;
  bool     over = false;
  bool     record = false;
  uint32_t overAt = 0;

  void begin(const char* storeKey);
  void finish(Ctx& c);                  // записать рекорд, дать звук и вспышку
  // Рисует итог. Возвращает true, когда игрок нажал "ещё раз".
  bool result(const Inputs& in, Ctx& c, const char* title, const char* line, Color theme);
};

// Обратный отсчёт 3-2-1 в жёлтой полосе. left — сколько мс осталось.
void drawCountdown(Ctx& c, uint32_t left);
