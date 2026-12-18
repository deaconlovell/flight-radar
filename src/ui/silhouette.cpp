#include "silhouette.h"

namespace Silhouette {
static bool starts(const char* s, const char* p) { return !strncmp(s, p, strlen(p)); }
static bool any(const char* t, std::initializer_list<const char*> list) {
  for (const char* p : list)
    if (starts(t, p)) return true;
  return false;
}

Family familyOf(const AcReport& r) {
  const char* t = r.type;
  if (r.cat[0] == 'A' && r.cat[1] == '7') return HELI;
  if (t[0]) {
    if (any(t, {"B74", "A38"})) return JUMBO;
    if (any(t, {"A30", "A31F", "A33", "A34", "A35", "B76", "B77", "B78", "MD11", "DC10", "IL96", "K35R", "B52"})) return WIDE;
    for (const char* m : {"C17", "C5", "C5M", "C130", "C30J", "A400", "KC46"})  // exact: "C172" is a Cessna
      if (!strcmp(t, m)) return HEAVYLIFT;
    if (any(t, {"CRJ", "E135", "E145", "F70", "F100"})) return REGIONAL;
    if (any(t, {"A19", "A20", "A21", "A318", "A319", "A32", "B73", "B37", "B38", "B39", "B3X", "B75", "BCS",
                "E17", "E19", "E29", "E75", "MD8", "MD9", "B712"}))
      return NARROW;
    if (any(t, {"DH8", "AT4", "AT7", "SF34", "B190", "JS41", "E120", "D328", "SW4"})) return TURBOPROP;
    if (any(t, {"C25", "C5", "C68", "C7", "CL3", "CL6", "GL", "G28", "LJ", "E55P", "E50P", "F2TH", "FA", "HDJT",
                "PC24", "SF50", "H25", "BE40", "PRM1"}))
      return BIZJET;
    if (any(t, {"C15", "C17", "C18", "C20", "C21", "C208", "PA18", "CH7", "KODI", "DHC2", "DHC6", "PC6"})) return HIGHWING;
    if (any(t, {"PA", "P28", "SR2", "BE", "DA4", "M20", "TBM", "PC12", "B35", "RV"})) return LOWWING;
    if (any(t, {"F16", "F18", "F15", "F22", "F35", "EUFI", "TOR", "T38", "A10", "HAWK"})) return FIGHTER;
    if (any(t, {"R22", "R44", "R66", "EC", "AS", "A1", "B06", "B4", "S76", "S92", "H60", "UH1", "AW"})) return HELI;
  }
  // fall back on the emitter category
  if (r.cat[0] == 'A') switch (r.cat[1]) {
      case '1': return LOWWING;
      case '2': return BIZJET;
      case '5': return WIDE;
      case '6': return FIGHTER;
      default: break;
    }
  if (r.cat[0] == 'B') return HIGHWING;  // gliders, ultralights
  return NARROW;
}

const char* familyName(Family f) {
  static const char* N[] = {"Airliner", "Wide-body", "Jumbo jet", "Regional jet", "Business jet", "Turboprop",
                            "Light aircraft", "Light aircraft", "Helicopter", "Fighter", "Military transport"};
  return N[f];
}

// quadrilateral as two triangles
static void quad(LGFX_Sprite& s, float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3,
                 uint16_t c) {
  s.fillTriangle(x0, y0, x1, y1, x2, y2, c);
  s.fillTriangle(x0, y0, x2, y2, x3, y3, c);
}

void draw(LGFX_Sprite& s, Family f, int cx, int cy, int w, uint16_t body, uint16_t detail) {
  float u = w / 100.0f;  // drawing unit: the box is 100 x ~40 units

  if (f == HELI) {
    float bx = cx + 10 * u;
    s.fillEllipse(bx, cy, 20 * u, 10 * u, body);                           // cabin
    s.fillRect(cx - 34 * u, cy - 3 * u, 30 * u, 4 * u, body);              // tail boom
    s.fillTriangle(cx - 38 * u, cy - 12 * u, cx - 32 * u, cy - 1 * u, cx - 40 * u, cy + 2 * u, body);  // fin
    s.fillRect(bx - 2 * u, cy - 14 * u, 3 * u, 5 * u, body);               // mast
    s.fillRect(cx - 34 * u, cy - 15 * u, 82 * u, max(2.0f, 1.6f * u), body);  // rotor
    s.fillRect(bx - 18 * u, cy + 15 * u, 36 * u, max(2.0f, 1.5f * u), body);  // skid
    s.fillRect(bx - 10 * u, cy + 9 * u, 2 * u, 6 * u, body);
    s.fillRect(bx + 8 * u, cy + 9 * u, 2 * u, 6 * u, body);
    s.fillEllipse(bx + 12 * u, cy - 3 * u, 6 * u, 5 * u, detail);          // window
    return;
  }

  if (f == FIGHTER) {
    float x0 = cx - 45 * u, x1 = cx + 45 * u, h = 7 * u;
    s.fillRect(x0 + 8 * u, cy - h / 2, 72 * u, h, body);
    s.fillTriangle(x1 - 10 * u, cy - h / 2, x1 - 10 * u, cy + h / 2, x1 + 6 * u, cy, body);   // pointed nose
    s.fillTriangle(x0 + 20 * u, cy + h / 2, x0 + 58 * u, cy + h / 2, x0 + 22 * u, cy + 9 * u, body);  // wing
    quad(s, x0 + 8 * u, cy - h / 2, x0 + 24 * u, cy - h / 2, x0 + 14 * u, cy - 17 * u, x0 + 6 * u, cy - 17 * u, body);
    s.fillRect(x0 + 2 * u, cy - h / 2 + 1, 8 * u, h - 2, body);           // exhaust
    s.fillEllipse(x1 - 22 * u, cy - h / 2, 9 * u, 4 * u, detail);         // canopy
    return;
  }

  struct P { float len, h; bool highWing, tTail, hump, windows; uint8_t eng; };  // eng: 0 none, 1 under-wing, 2 rear, 3 wing props, 4 nose prop, 5 four under-wing
  P p;
  switch (f) {
    case WIDE: p = {100, 15, false, false, false, true, 1}; break;
    case JUMBO: p = {100, 15, false, false, true, true, 5}; break;
    case REGIONAL: p = {88, 10, false, true, false, true, 2}; break;
    case BIZJET: p = {70, 9, false, true, false, true, 2}; break;
    case TURBOPROP: p = {86, 11, true, true, false, true, 3}; break;
    case HIGHWING: p = {58, 10, true, false, false, false, 4}; break;
    case LOWWING: p = {58, 9, false, false, false, false, 4}; break;
    case HEAVYLIFT: p = {96, 15, true, true, false, false, 3}; break;
    default: p = {96, 12, false, false, false, true, 1}; break;  // NARROW
  }
  float L = p.len * u, h = p.h * u;
  float x0 = cx - L / 2, x1 = cx + L / 2;
  float top = cy - h / 2, bot = cy + h / 2;
  float tc = L * 0.18f;  // tail cone length

  // fuselage with rounded nose and upswept tail cone
  s.fillRoundRect(x0 + tc, top, L - tc, h, h / 2, body);
  s.fillTriangle(x0 + tc, top, x0 + tc + 1, bot, x0, top + h * 0.15f, body);
  s.fillTriangle(x0, top, x0 + tc, top, x0, top + h * 0.15f, body);
  if (p.hump) s.fillRoundRect(x1 - L * 0.42f, top - h * 0.45f, L * 0.36f, h * 0.9f, h * 0.45f, body);

  // vertical fin
  float finH = max(h * 1.5f, 13 * u);
  quad(s, x0 + L * 0.02f, top + 1, x0 + L * 0.19f, top + 1, x0 + L * 0.08f, top - finH, x0 - L * 0.01f, top - finH, body);
  if (p.tTail) s.fillRect(x0 - L * 0.04f, top - finH - 1, L * 0.16f, max(2.0f, 1.6f * u), body);
  else s.fillTriangle(x0 + L * 0.01f, top + h * 0.25f, x0 + L * 0.15f, top + h * 0.3f, x0 + L * 0.03f, top + h * 0.6f, detail);

  // wing (a sliver in side view)
  float wx = cx - L * 0.06f;
  if (p.highWing) quad(s, wx - L * 0.1f, top, wx + L * 0.12f, top, wx + L * 0.1f, top - 2 * u, wx - L * 0.12f, top - 2 * u, body);
  else quad(s, wx - L * 0.14f, bot - 1, wx + L * 0.1f, bot - 1, wx + L * 0.06f, bot + 2.5f * u, wx - L * 0.16f, bot + 2.5f * u, body);

  // engines
  switch (p.eng) {
    case 5:
      s.fillRoundRect(wx - L * 0.12f, bot + 1 * u, L * 0.13f, h * 0.48f, h * 0.2f, detail);
      // fall through: second (nearer) pair
    case 1:
      s.fillRoundRect(wx + L * 0.02f, bot + 1.5f * u, L * 0.15f, h * 0.55f, h * 0.25f, body);
      break;
    case 2:
      s.fillRoundRect(x0 + L * 0.13f, top - h * 0.25f, L * 0.16f, h * 0.5f, h * 0.25f, body);
      break;
    case 3: {
      float nx = wx + L * 0.04f;
      s.fillRoundRect(nx, top - h * 0.45f, L * 0.12f, h * 0.45f, h * 0.2f, body);
      s.fillRect(nx + L * 0.12f + 1, top - h * 0.95f, max(1.0f, u), h * 1.1f, detail);  // propeller disc
      break;
    }
    case 4:
      s.fillRect(x1 + 1, cy - h * 0.8f, max(1.0f, u), h * 1.6f, detail);  // propeller
      break;
    default: break;
  }

  // cockpit and cabin windows
  s.fillTriangle(x1 - h * 0.9f, top + h * 0.25f, x1 - h * 0.25f, top + h * 0.25f, x1 - h * 0.9f, top + h * 0.5f, detail);
  if (p.windows && h >= 8) {
    float wy = top + h * 0.35f;
    for (float x = x0 + tc + 3 * u; x < x1 - h * 1.3f; x += max(3.0f, 2.6f * u)) s.drawPixel(x, wy, detail);
  }
}
}  // namespace Silhouette
