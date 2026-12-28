#include "ui.h"
#include "gfx.h"

namespace Ui {

// ============================================================
//  Раскладка под двухцветный 0.96" OLED (жёлто-синий):
//
//    y= 0..15   ЖЁЛТАЯ зона   — шапка, имя игрока
//    y=16..17   мёртвая полоса (тут ничего не рисуем)
//    y=18..63   СИНЯЯ зона    — крупное число, sub, bar, подвал
//
//  Все размеры ниже подобраны так, чтобы ни один пиксель текста
//  или линии не попадал на стык жёлтой и синей зон.
// ============================================================

static const int SPLIT_X       = 63;   // колонка-разделитель половин

// Y-координаты сетки.
// size=1 глиф = 7 строк + 1 строка под descenders (pg, gy, ц, щ, ю ...).
// size=2 = 14 строк + 1 строка под descenders.
// Нижний край экрана = 63. Для size=1 последняя строка глифа = y+6,
// descender = y+7 — значит курсор не выше y=56.
static const int Y_RULE_TOP    = 15;   // линия под шапкой (внутри жёлтой зоны)
static const int Y_NAME        = 16;   // имя игрока (size=1, y=18..24)
static const int Y_BIG         = 25;   // крупное число (size=2, y=27..40, desc y=41)
static const int Y_SUB         = 41;   // подпись (size=1, y=43..49, desc y=50)
static const int Y_BAR         = 49;   // полоска/bar (6px, y=51..56)
static const int Y_DOTS        = 51;   // ряд точек (r=3, центр y=53 → y=50..56)
static const int Y_FOOT        = 57;   // текст подвала (y=56..62, desc y=63)

// Вертикальная граница между половинами экрана (только в синей зоне).
static const int DIV_Y0 = 18;
static const int DIV_Y1 = 56;

void header(Display& d, const char* left, const char* right) {
  // title живёт в жёлтой зоне (y=0..7 при size=1, начинаем с y=1)
  d.text(0, 1, left, 1);
  if (right && right[0]) {
    int w = Display::textWidth(right, 1);
    d.text(OLED_WIDTH - w, 1, right, 1);
  }
  d.gfx().drawFastHLine(0, Y_RULE_TOP, OLED_WIDTH, SSD1306_WHITE);
}

void footer(Display& d, const char* text) {
  // Без линии-разделителя: она бы съела пиксели у подвала.
  // Достаточно того, что bar/dots выше уже рисуют границу.
  if (text && text[0]) d.textCentered(Y_FOOT, text, 1);
}

void bar(Display& d, int x, int y, int w, int h, int pct) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  d.gfx().drawRect(x, y, w, h, SSD1306_WHITE);
  int fillW = ((w - 2) * pct) / 100;
  if (fillW > 0) d.gfx().fillRect(x + 1, y + 1, fillW, h - 2, SSD1306_WHITE);
}

void dotsRow(Display& d, int cx, int y, int total, int filled) {
  if (total <= 0) return;
  const int step = 8;
  int x = cx - (total * step) / 2 + step / 2;
  for (int i = 0; i < total; i++) {
    if (i < filled) d.gfx().fillCircle(x + i * step, y, 3, SSD1306_WHITE);
    else            d.gfx().drawCircle(x + i * step, y, 3, SSD1306_WHITE);
  }
}

// ============================================================
//  Сплит-экран игр на двоих: каждая половина повёрнута к своему
//  игроку. Тот, кто сидит слева, читает своё табло повёрнутым по
//  часовой стрелке, тот, кто справа — против часовой.
//
//  Жёлтая полоса (y=0..15) остаётся общей и неповёрнутой: там имя
//  игры, номер раунда и строка события — их читают оба, и она всё
//  равно слишком узкая для повёрнутого текста.
//
//  Повороты делает сам Adafruit_GFX: при setRotation(1)/(3) экран
//  для рисования становится 64 (x) на 128 (y), а пиксель ложится
//  на физический так:
//      rot=1: (px, py) = (127 - y, x)      читается СЛЕВА
//      rot=3: (px, py) = (y, 63 - x)       читается СПРАВА
//  Отсюда обе панели живут в y=65..127 (это физические половины по
//  краям от разделителя), а синяя зона по x — это 18..63 при rot=1
//  и 0..45 при rot=3. В обоих случаях строки идут вниз по +y с
//  точки зрения своего игрока — раскладка панели общая.
// ============================================================

static const int RP_Y0   = 65;   // край панели у центра экрана (верх для игрока)
static const int RP_W    = 46;   // ширина синей зоны панели
static const int RP_NAME = 3;    // имя игрока
static const int RP_BIG  = 13;   // крупное значение
static const int RP_SUB  = 37;   // подпись
static const int RP_BAR  = 48;   // полоска / ряд точек

static void drawPanelRot(Display& d, uint8_t rot, const Panel& p) {
  d.gfx().setRotation(rot);

  const int x0 = (rot == 1) ? 18 : 0;      // синяя зона в повёрнутых координатах
  const int x1 = x0 + RP_W - 1;
  const int cx = (x0 + x1) / 2;
  const int y  = RP_Y0;

  if (p.active) {
    d.gfx().fillRect(x0, y + RP_NAME, RP_W, 8, SSD1306_WHITE);
    d.gfx().setTextColor(SSD1306_BLACK);
    d.textCenteredIn(x0, x1, y + RP_NAME, p.name, 1);
    d.gfx().setTextColor(SSD1306_WHITE);
  } else {
    d.textCenteredIn(x0, x1, y + RP_NAME, p.name, 1);
  }

  // крупное значение занимает всю ширину панели, сколько влезет
  uint8_t size = 1;
  if (Display::textWidth(p.big, 3) <= RP_W)      size = 3;
  else if (Display::textWidth(p.big, 2) <= RP_W) size = 2;
  d.textCenteredIn(x0, x1, y + RP_BIG, p.big, size);

  if (p.sub && p.sub[0]) d.textCenteredIn(x0, x1, y + RP_SUB, p.sub, 1);

  if (p.dots >= 0 && p.dotsMax > 0) {
    dotsRow(d, cx, y + RP_BAR + 3, p.dotsMax, p.dots);
  } else if (p.bar >= 0) {
    bar(d, x0 + 3, y + RP_BAR, RP_W - 6, 6, p.bar);
  }

  d.gfx().setRotation(0);
}

void split(Display& d, const char* title, const char* right,
           const Panel& left, const Panel& rightPanel, const char* foot) {
  if (!d.ready()) return;
  d.clear();

  // общая жёлтая шапка: строка игры и строка события
  d.text(0, 0, title, 1);
  if (right && right[0]) {
    int w = Display::textWidth(right, 1);
    d.text(OLED_WIDTH - w, 0, right, 1);
  }
  if (foot && foot[0]) d.textCentered(8, foot, 1);

  // разделитель половин — только в синей зоне
  d.gfx().drawFastVLine(SPLIT_X, DIV_Y0, DIV_Y1 - DIV_Y0 + 1, SSD1306_WHITE);

  drawPanelRot(d, 1, left);        // левая половина — для игрока слева
  drawPanelRot(d, 3, rightPanel);  // правая половина — для игрока справа

  d.flush();
}

// Сколько видимых символов в UTF-8 строке.
static int glyphs(const char* s) {
  int n = 0;
  for (; *s; s++) if ((*s & 0xC0) != 0x80) n++;
  return n;
}

// Текст с переносом по словам в колонке шириной cols символов.
static int wrapText(Display& d, int x, int y, int cols, int maxLines, const char* s) {
  char line[48];
  int used = 0, len = 0, lines = 0;
  line[0] = 0;
  while (*s && lines < maxLines) {
    const char* e = s;
    while (*e && *e != ' ') e++;
    char word[48];
    size_t wl = (size_t)(e - s);
    if (wl > sizeof word - 1) wl = sizeof word - 1;
    memcpy(word, s, wl);
    word[wl] = 0;
    int wg = glyphs(word);
    if (used && used + 1 + wg > cols) {
      d.text(x, y + lines * 9, line, 1);
      lines++;
      used = len = 0;
      line[0] = 0;
      if (lines >= maxLines) break;
    }
    if (used) { line[len++] = ' '; used++; }
    memcpy(line + len, word, wl + 1);
    len += (int)wl;
    used += wg;
    s = e;
    while (*s == ' ') s++;
  }
  if (used && lines < maxLines) { d.text(x, y + lines * 9, line, 1); lines++; }
  return lines;
}

void card(Display& d, const Card& c, int dx, uint32_t now) {
  if (!d.ready()) return;
  d.clear();
  Adafruit_SSD1306& g = d.gfx();

  // ---- жёлтая зона: имя крупно, справа раздел и номер ----
  d.text(dx, 1, c.name, 2);
  char pos[10];
  snprintf(pos, sizeof pos, "%d/%d", c.index + 1, c.count);
  d.text(OLED_WIDTH - Display::textWidth(c.cat, 1), 0, c.cat, 1);
  d.text(OLED_WIDTH - Display::textWidth(pos, 1), 8, pos, 1);

  // ---- синяя зона: значок 32x32, рядом что делать и рекорд ----
  if (c.icon) Gfx::sprite16(g, c.icon, 2 + dx, 19 + (int)((now / 500) & 1), 2);
  int n = wrapText(d, 40 + dx, 19, 14, 3, c.hint);
  if (c.stat && c.stat[0]) d.text(40 + dx, 19 + (n < 3 ? 3 : n) * 9, c.stat, 1);

  // ---- подвал: стрелки у своих кнопок ----
  g.fillTriangle(0, 60, 4, 57, 4, 63, SSD1306_WHITE);
  g.fillTriangle(127, 60, 123, 57, 123, 63, SSD1306_WHITE);
  d.textCentered(57, "МЕНЮ = ИГРАТЬ", 1);
  d.flush();
}

void pause(Display& d, const char* name) {
  if (!d.ready()) return;
  Adafruit_SSD1306& g = d.gfx();
  // сцена игры остаётся под окном — видно, где остановились
  g.fillRect(6, 17, 116, 47, SSD1306_BLACK);
  g.drawRect(6, 17, 116, 47, SSD1306_WHITE);
  d.textCenteredIn(6, 121, 20, "ПАУЗА", 2);
  d.textCenteredIn(6, 121, 37, "ЗЕЛЕНАЯ = ДАЛЬШЕ", 1);
  d.textCenteredIn(6, 121, 46, "СИНЯЯ = ЗАНОВО", 1);
  d.textCenteredIn(6, 121, 55, "МЕНЮ = ВЫХОД", 1);
  (void)name;
  d.flush();
}

void seats(Display& d, const Seats& s, uint32_t now) {
  if (!d.ready()) return;
  Adafruit_SSD1306& g = d.gfx();
  d.clear();
  d.textCentered(1, s.title, 2);
  bool one = s.ready[0] != s.ready[1];
  for (int p = 0; p < 2; p++) {
    int x = p == 1 ? 1 : 66, w = 61;
    bool cpu = one && !s.ready[p];
    if (s.ready[p]) g.fillRoundRect(x, 18, w, 28, 4, SSD1306_WHITE);
    else            g.drawRoundRect(x, 18, w, 28, 4, SSD1306_WHITE);
    g.setTextColor(s.ready[p] ? SSD1306_BLACK : SSD1306_WHITE);
    d.textCenteredIn(x, x + w - 1, 22, p == 1 ? "СИНИЙ" : "ЗЕЛЕНЫЙ", 1);
    char text[24];
    if (s.ready[p])                snprintf(text, sizeof text, "ГОТОВ");
    else if (cpu && s.again)       snprintf(text, sizeof text, "УРОВЕНЬ %d", s.cpuLevel);
    else if ((now / 350) % 3 == 0) text[0] = 0;
    else                           snprintf(text, sizeof text, "ЖМИ!");
    d.textCenteredIn(x, x + w - 1, 33, text, 1);
    g.setTextColor(SSD1306_WHITE);
  }
  if (!one) {
    d.textCentered(48, "ОДИН? ЖМИ СВОЮ:", 1);
    d.textCentered(57, s.coop ? "ПОМОЖЕТ КОНСОЛЬ" : "СЫГРАЕТ КОНСОЛЬ", 1);
  } else {
    char text[48];
    snprintf(text, sizeof text, "КОНСОЛЬ, УРОВЕНЬ %d", s.cpuLevel);
    d.textCentered(48, s.coop ? "КОНСОЛЬ - НАПАРНИК" : text, 1);
    bar(d, 14, 58, 100, 5, 100 - s.wait);
  }
  d.flush();
}

void logo(Display& d, int phase) {
  d.clear();
  // буквы въезжают с двух сторон и встречаются в центре
  int off = (12 - phase) * 9;
  if (off < 0) off = 0;
  d.text(10 - off, 26, "АРК", 3);
  d.text(64 + off, 26, "АДА", 3);
  if (phase >= 12) {
    d.textCentered(4, "LED ARCADE", 1);
    d.textCentered(54, "32 ПИКСЕЛЯ ВЕСЕЛЬЯ", 1);
  }
  d.flushNow();
}

void rulesFrame(Display& d, const char* title, const char* right,
                 const char* const* lines, uint8_t count, const char* foot) {
  if (!d.ready()) return;
  d.clear();
  header(d, title, right);

  // те же 4 строки, что и в меню: y=18,27,36,45 (шаг 9, size=1)
  const int ROW_Y0 = 18;
  const int ROW_DY = 9;
  for (uint8_t i = 0; i < count && i < 4; i++) {
    d.textCentered(ROW_Y0 + i * ROW_DY, lines[i], 1);
  }

  footer(d, foot);
  d.flush();
}

}  // namespace Ui
