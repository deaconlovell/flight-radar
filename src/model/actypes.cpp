#include "actypes.h"

namespace AcTypes {
struct Entry { const char* code; const char* name; };

// Common types over North America and Europe. Names kept short to fit the round screen.
static const Entry TABLE[] = {
    {"A19N", "Airbus A319neo"}, {"A20N", "Airbus A320neo"}, {"A21N", "Airbus A321neo"},
    {"A318", "Airbus A318"}, {"A319", "Airbus A319"}, {"A320", "Airbus A320"}, {"A321", "Airbus A321"},
    {"A332", "Airbus A330-200"}, {"A333", "Airbus A330-300"}, {"A339", "Airbus A330-900"},
    {"A343", "Airbus A340-300"}, {"A346", "Airbus A340-600"}, {"A359", "Airbus A350-900"},
    {"A35K", "Airbus A350-1000"}, {"A388", "Airbus A380"}, {"BCS1", "Airbus A220-100"},
    {"BCS3", "Airbus A220-300"},
    {"B712", "Boeing 717"}, {"B732", "Boeing 737-200"}, {"B733", "Boeing 737-300"},
    {"B734", "Boeing 737-400"}, {"B735", "Boeing 737-500"}, {"B736", "Boeing 737-600"},
    {"B737", "Boeing 737-700"}, {"B738", "Boeing 737-800"}, {"B739", "Boeing 737-900"},
    {"B37M", "Boeing 737 MAX 7"}, {"B38M", "Boeing 737 MAX 8"}, {"B39M", "Boeing 737 MAX 9"},
    {"B3XM", "Boeing 737 MAX 10"}, {"B744", "Boeing 747-400"}, {"B748", "Boeing 747-8"},
    {"B752", "Boeing 757-200"}, {"B753", "Boeing 757-300"}, {"B762", "Boeing 767-200"},
    {"B763", "Boeing 767-300"}, {"B764", "Boeing 767-400"}, {"B772", "Boeing 777-200"},
    {"B77L", "Boeing 777-200LR"}, {"B773", "Boeing 777-300"}, {"B77W", "Boeing 777-300ER"},
    {"B778", "Boeing 777-8"}, {"B779", "Boeing 777-9"}, {"B788", "Boeing 787-8"},
    {"B789", "Boeing 787-9"}, {"B78X", "Boeing 787-10"},
    {"CRJ2", "Bombardier CRJ200"}, {"CRJ7", "Bombardier CRJ700"}, {"CRJ9", "Bombardier CRJ900"},
    {"CRJX", "Bombardier CRJ1000"}, {"E135", "Embraer ERJ-135"}, {"E145", "Embraer ERJ-145"},
    {"E170", "Embraer E170"}, {"E75L", "Embraer E175"}, {"E75S", "Embraer E175"},
    {"E190", "Embraer E190"}, {"E195", "Embraer E195"}, {"E290", "Embraer E190-E2"},
    {"E295", "Embraer E195-E2"}, {"DH8A", "Dash 8-100"}, {"DH8B", "Dash 8-200"},
    {"DH8C", "Dash 8-300"}, {"DH8D", "Dash 8-400"}, {"AT43", "ATR 42"}, {"AT45", "ATR 42-500"},
    {"AT72", "ATR 72"}, {"AT75", "ATR 72-500"}, {"AT76", "ATR 72-600"},
    {"MD11", "MD-11"}, {"MD82", "MD-82"}, {"MD83", "MD-83"}, {"MD88", "MD-88"}, {"MD90", "MD-90"},
    {"DC10", "DC-10"},
    {"C172", "Cessna 172"}, {"C152", "Cessna 152"}, {"C150", "Cessna 150"}, {"C182", "Cessna 182"},
    {"C206", "Cessna 206"}, {"C208", "Cessna Caravan"}, {"C210", "Cessna 210"},
    {"C25A", "Citation CJ2"}, {"C25B", "Citation CJ3"}, {"C25C", "Citation CJ4"},
    {"C525", "Citation CJ1"}, {"C510", "Citation Mustang"}, {"C560", "Citation V"},
    {"C56X", "Citation Excel"}, {"C680", "Citation Sovereign"}, {"C68A", "Citation Latitude"},
    {"C700", "Citation Longitude"}, {"C750", "Citation X"},
    {"PA28", "Piper Cherokee"}, {"P28A", "Piper Cherokee"}, {"P28R", "Piper Arrow"},
    {"PA32", "Piper Saratoga"}, {"PA34", "Piper Seneca"}, {"PA44", "Piper Seminole"},
    {"PA46", "Piper Malibu"}, {"SR20", "Cirrus SR20"}, {"SR22", "Cirrus SR22"},
    {"SF50", "Cirrus Vision Jet"}, {"BE20", "King Air 200"}, {"B350", "King Air 350"},
    {"BE9L", "King Air 90"}, {"BE36", "Bonanza"}, {"BE58", "Baron"}, {"DA40", "Diamond DA40"},
    {"DA42", "Diamond DA42"}, {"PC12", "Pilatus PC-12"}, {"PC24", "Pilatus PC-24"},
    {"TBM7", "TBM 700"}, {"TBM9", "TBM 900"}, {"M20P", "Mooney M20"},
    {"CL30", "Challenger 300"}, {"CL35", "Challenger 350"}, {"CL60", "Challenger 600"},
    {"GLEX", "Global Express"}, {"GL5T", "Global 5000"}, {"GL7T", "Global 7500"},
    {"GLF4", "Gulfstream IV"}, {"GLF5", "Gulfstream V"}, {"GLF6", "Gulfstream G650"},
    {"G280", "Gulfstream G280"}, {"LJ45", "Learjet 45"}, {"LJ60", "Learjet 60"},
    {"E55P", "Phenom 300"}, {"E50P", "Phenom 100"}, {"F2TH", "Falcon 2000"}, {"FA7X", "Falcon 7X"},
    {"FA8X", "Falcon 8X"}, {"HDJT", "HondaJet"},
    {"R44", "Robinson R44"}, {"R22", "Robinson R22"}, {"R66", "Robinson R66"},
    {"EC35", "Airbus H135"}, {"EC45", "Airbus H145"}, {"EC30", "Airbus H130"},
    {"AS50", "Airbus H125"}, {"A139", "AW139"}, {"A109", "AW109"}, {"B06", "Bell 206"},
    {"B407", "Bell 407"}, {"B429", "Bell 429"}, {"S76", "Sikorsky S-76"}, {"H60", "Black Hawk"},
    {"C130", "C-130 Hercules"}, {"C17", "C-17 Globemaster"}, {"K35R", "KC-135"}, {"C5M", "C-5 Galaxy"},
    {"B52", "B-52"}, {"F16", "F-16"}, {"F18S", "F/A-18"}, {"F35", "F-35"}, {"V22", "V-22 Osprey"},
};

const char* lookup(const char* icao) {
  if (!icao || !icao[0]) return nullptr;
  for (const Entry& e : TABLE)
    if (!strcmp(e.code, icao)) return e.name;
  return nullptr;
}

// "BOEING 737-800" -> "Boeing 737-800"; words with digits and short codes stay as they are.
static void titleCase(const char* in, char* out, size_t n) {
  size_t o = 0;
  const char* w = in;
  while (*w && o < n - 1) {
    while (*w == ' ' && o < n - 1) out[o++] = *w++;
    const char* e = w;
    bool digit = false;
    while (*e && *e != ' ') { if (isdigit((unsigned char)*e)) digit = true; e++; }
    int len = e - w;
    bool keep = digit || len <= 2 || (len == 3 && strncmp(w, "THE", 3) && strncmp(w, "AND", 3));
    for (int i = 0; i < len && o < n - 1; i++) {
      char c = w[i];
      out[o++] = keep || i == 0 ? c : (char)tolower((unsigned char)c);
    }
    w = e;
  }
  out[o] = 0;
}

void friendlyName(const AcReport& r, char* out, size_t n) {
  if (r.desc[0]) { titleCase(r.desc, out, n); return; }
  if (const char* t = lookup(r.type)) { strlcpy(out, t, n); return; }
  if (r.type[0]) { strlcpy(out, r.type, n); return; }
  strlcpy(out, r.flight[0] ? r.flight : r.hex, n);
}

const char* categoryName(const char* c) {
  if (!c || !c[0]) return "-";
  static const char* A[] = {"-", "Light", "Small", "Large", "Large (757)", "Heavy", "Fast jet", "Helicopter"};
  static const char* B[] = {"-", "Glider", "Balloon", "Parachutist", "Ultralight", "-", "Drone", "Space"};
  static const char* C[] = {"-", "Emergency vehicle", "Service vehicle", "Obstacle", "Obstacle", "Obstacle", "-", "-"};
  int k = c[1] - '0';
  if (k < 0 || k > 7) return c;
  if (c[0] == 'A') return A[k];
  if (c[0] == 'B') return B[k];
  if (c[0] == 'C') return C[k];
  return c;
}
}  // namespace AcTypes
