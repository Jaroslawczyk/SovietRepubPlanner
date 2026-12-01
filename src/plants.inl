// Plants of a park (user, 2026-11-29): trees and bushes can be switched on/off, the kinds picked from the game's own
// forest types, the way they are set out chosen (random / along paths and objects / balance / patterns), and a text
// typed in Latin or Cyrillic is planted in the zone as letters of trees or bushes ("like the Hollywood sign, on the
// ground"). Nothing picked: the set's own choice (poplars for a memorial, pines for a wood, bushes for letters).
// Included from parks.inl.

bool  g_parkTreesOn = true, g_parkBushesOn = true;
std::vector<std::string> g_parkTreeSel;     // game forest type names the player picked (empty = automatic)
int   g_parkTreeMode = 0;                   // 0 the set's own, 1 random, 2 along paths and objects, 3 balance, 4 patterns
bool  g_parkTextOn = false;
bool  g_parkTextMode = false;              // the panel shows the inscription tab: the zone gets only letters
char  g_parkText[64] = "";
int   g_parkTextThick = 1;                 // plants across a letter stroke (user, 2026-12-01: "one row can be too thin")
std::vector<std::string> g_parkTextSel;     // plants for the letters (empty = automatic: bushes, else small trees)

// kind of a game forest type by its name: 0 broadleaf tree, 1 conifer, 2 bush
static int PlantKind(const std::string& n) {
    std::string s; for (char c : n) s += (char)tolower((unsigned char)c);
    if (s.find("kriak") != std::string::npos || s.find("bush") != std::string::npos || s.find("ker") != std::string::npos || s.find("shrub") != std::string::npos) return 2;
    if (s.find("pine") != std::string::npos || s.find("smrek") != std::string::npos || s.find("jedl") != std::string::npos || s.find("spruce") != std::string::npos || s.find("fir") != std::string::npos || s.find("borov") != std::string::npos) return 1;
    return 0;
}
static int GenKind(int idx) { return idx >= 5 ? 2 : (idx == 3 || idx == 4) ? 1 : 0; }   // kParkTrees index -> kind

// the game type to plant for the generator's tree index (kParkTrees) - honours the player's picks and switches
std::string ParkTreeType(int idx) {
    static unsigned turn = 0; ++turn;
    if (idx >= 100) {                                       // a letter dot: index 100 + k into the letter plant list
        const auto& sel = g_parkTextSel;
        if (!sel.empty()) return sel[(idx - 100) % sel.size()];
        return "kriak";
    }
    int want = GenKind(idx);
    if (want == 2 && !g_parkBushesOn) want = 0;
    if (want != 2 && !g_parkTreesOn) want = 2;
    if (!g_parkTreeSel.empty()) {
        std::vector<const std::string*> same;
        for (auto& t : g_parkTreeSel) if (PlantKind(t) == want || (want == 1 && PlantKind(t) == 0 && false)) same.push_back(&t);
        if (same.empty()) for (auto& t : g_parkTreeSel) if ((PlantKind(t) == 2) == (want == 2)) same.push_back(&t);
        if (same.empty()) return g_parkTreeSel[turn % g_parkTreeSel.size()];
        return *same[turn % same.size()];
    }
    if (want == 2) return turn & 1 ? "kriak" : "kriak2";
    if (GenKind(idx) == want) return kParkTrees[idx % 7];
    return want == 1 ? "pine2" : "strom";
}

// 5 x 7 letters: 7 rows, bit 4 = left column
struct Glyph { unsigned cp; unsigned char r[7]; };
static const Glyph kGlyphs[] = {
    { 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } }, { 'B', { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E } },
    { 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } }, { 'D', { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E } },
    { 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } }, { 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
    { 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F } }, { 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
    { 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } }, { 'J', { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C } },
    { 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } }, { 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } },
    { 'M', { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 } }, { 'N', { 0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11 } },
    { 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } },
    { 'Q', { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D } }, { 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
    { 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } }, { 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
    { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 } },
    { 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A } }, { 'X', { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 } },
    { 'Y', { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 } }, { 'Z', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F } },
    { '0', { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E } }, { '1', { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E } },
    { '2', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F } }, { '3', { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E } },
    { '4', { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 } }, { '5', { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E } },
    { '6', { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E } }, { '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
    { '8', { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E } }, { '9', { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C } },
    { '!', { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 } }, { '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } },
    { '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04 } }, { '*', { 0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00 } },
    // Cyrillic letters of their own (the ones shaped like Latin ones are mapped below)
    { 0x0411, { 0x1F, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x1E } }, // Б
    { 0x0413, { 0x1F, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10 } }, // Г
    { 0x0414, { 0x06, 0x0A, 0x0A, 0x0A, 0x0A, 0x1F, 0x11 } }, // Д
    { 0x0416, { 0x15, 0x15, 0x15, 0x0E, 0x15, 0x15, 0x15 } }, // Ж
    { 0x0417, { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E } }, // З
    { 0x0418, { 0x11, 0x11, 0x13, 0x15, 0x19, 0x11, 0x11 } }, // И
    { 0x0419, { 0x0A, 0x11, 0x13, 0x15, 0x19, 0x11, 0x11 } }, // Й
    { 0x041B, { 0x07, 0x09, 0x09, 0x09, 0x09, 0x09, 0x11 } }, // Л
    { 0x041F, { 0x1F, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11 } }, // П
    { 0x0423, { 0x11, 0x11, 0x11, 0x0F, 0x01, 0x11, 0x0E } }, // У
    { 0x0424, { 0x04, 0x0E, 0x15, 0x15, 0x15, 0x0E, 0x04 } }, // Ф
    { 0x0426, { 0x12, 0x12, 0x12, 0x12, 0x12, 0x1F, 0x01 } }, // Ц
    { 0x0427, { 0x11, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x01 } }, // Ч
    { 0x0428, { 0x15, 0x15, 0x15, 0x15, 0x15, 0x15, 0x1F } }, // Ш
    { 0x0429, { 0x15, 0x15, 0x15, 0x15, 0x15, 0x1F, 0x01 } }, // Щ
    { 0x042A, { 0x18, 0x08, 0x08, 0x0E, 0x09, 0x09, 0x0E } }, // Ъ
    { 0x042B, { 0x11, 0x11, 0x11, 0x1D, 0x13, 0x13, 0x1D } }, // Ы
    { 0x042C, { 0x10, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x1E } }, // Ь
    { 0x042D, { 0x0E, 0x11, 0x01, 0x07, 0x01, 0x11, 0x0E } }, // Э
    { 0x042E, { 0x12, 0x15, 0x15, 0x1D, 0x15, 0x15, 0x12 } }, // Ю
    { 0x042F, { 0x0F, 0x11, 0x11, 0x0F, 0x05, 0x09, 0x11 } }, // Я
    { 0x0401, { 0x0A, 0x1F, 0x10, 0x1E, 0x10, 0x10, 0x1F } }, // Ё
};
static const Glyph* FindGlyph(unsigned cp) {
    if (cp >= 'a' && cp <= 'z') cp -= 32;
    if (cp >= 0x0430 && cp <= 0x044F) cp -= 0x20;           // Cyrillic lower -> upper
    if (cp == 0x0451) cp = 0x0401;
    static const unsigned same[][2] = { { 0x0410, 'A' }, { 0x0412, 'B' }, { 0x0415, 'E' }, { 0x041A, 'K' }, { 0x041C, 'M' }, { 0x041D, 'H' },
                                        { 0x041E, 'O' }, { 0x0420, 'P' }, { 0x0421, 'C' }, { 0x0422, 'T' }, { 0x0425, 'X' } };
    for (auto& m : same) if (cp == m[0]) cp = m[1];
    for (auto& g : kGlyphs) if (g.cp == cp) return &g;
    return nullptr;
}
static std::vector<unsigned> Utf8Cps(const char* s) {
    std::vector<unsigned> r;
    for (const unsigned char* p = (const unsigned char*)s; *p;) {
        unsigned c = *p;
        if (c < 0x80) { r.push_back(c); ++p; }
        else if ((c & 0xE0) == 0xC0 && p[1]) { r.push_back(((c & 0x1F) << 6) | (p[1] & 0x3F)); p += 2; }
        else if ((c & 0xF0) == 0xE0 && p[1] && p[2]) { r.push_back(((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F)); p += 3; }
        else ++p;
    }
    return r;
}

// Letter dots of the text over the park's free ground: the text reads left to right from the usual view (east = right,
// north = up, whichever way the park's own axes point); one line, or more when the zone is too narrow; a dot every
// 3.5 m or more. Dots that land on a path, a decoration or outside the free ground are left out.
static int ParkPlantText(Park& p, std::vector<std::pair<V2, int>>& out) {
    std::vector<unsigned> cps = Utf8Cps(g_parkText);
    while (!cps.empty() && cps.back() == ' ') cps.pop_back();
    if (cps.empty()) return 0;
    const Area& a = p.a;
    // text axes in the local frame: "right" = the park axis closest to world east, "up" = right turned to north
    float best = -2; V2 R{ 1, 0 };
    const V2 cand[4] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
    for (auto& c : cand) { float wx = a.ux * c.u + a.vx * c.v; if (wx > best) { best = wx; R = c; } }
    float rwx = a.ux * R.u + a.vx * R.v, rwz = a.uz * R.u + a.vz * R.v;
    float upx = -rwz, upz = rwx;                            // world "north" of the text
    V2 U{ upx * a.ux + upz * a.uz, upx * a.vx + upz * a.vz };   // into local u / v
    // free ground: centre and extents along R / U
    double su = 0, sv = 0; int n = 0; float lo = 1e9f, hi = -1e9f, lo2 = 1e9f, hi2 = -1e9f;
    for (int j = 0; j < p.H; ++j) for (int i = 0; i < p.W; ++i) if (p.m[(size_t)j * p.W + i]) {
        float u = p.u0 + (i + 0.5f) * kPC, v = p.v0 + (j + 0.5f) * kPC;
        su += u; sv += v; ++n;
        float x = u * R.u + v * R.v, y = u * U.u + v * U.v;
        lo = std::min(lo, x); hi = std::max(hi, x); lo2 = std::min(lo2, y); hi2 = std::max(hi2, y);
    }
    if (n < 10) return 0;
    float cu = (float)(su / n), cv = (float)(sv / n);
    float width = (hi - lo) * 0.85f, height = (hi2 - lo2) * 0.85f;
    const int N = (int)cps.size();
    // Lines break at spaces (a word is not split; "Слава К / ПСС!!!" read badly); the number of lines is the one that
    // gives the biggest letters. A letter "pixel" is T x T plants (T = stroke thickness, plants 2 m apart at least):
    // when the zone is too small for that thickness the stroke gets thinner instead of the text running out of the
    // zone (one overflowing line lost its ends: "Слава КПСС!!!" came out as "а КПС").
    int Tk = std::clamp(g_parkTextThick, 1, 4);
    std::vector<std::vector<unsigned>> words(1);
    for (unsigned c : cps) { if (c == ' ') { if (!words.back().empty()) words.push_back({}); } else words.back().push_back(c); }
    if (words.back().empty()) words.pop_back();
    auto wrap = [&](int maxLen) {       // greedy: words into lines of at most maxLen characters (a longer word alone)
        std::vector<std::vector<unsigned>> L; std::vector<unsigned> cur;
        for (auto& w : words) {
            if (!cur.empty() && (int)(cur.size() + 1 + w.size()) > maxLen) { L.push_back(cur); cur.clear(); }
            if (!cur.empty()) cur.push_back(' ');
            cur.insert(cur.end(), w.begin(), w.end());
        }
        if (!cur.empty()) L.push_back(cur);
        return L;
    };
    std::vector<std::vector<unsigned>> wl; float bestS = -1;
    for (int maxLen = N; maxLen >= 1; --maxLen) {
        auto L = wrap(maxLen); if ((int)L.size() > 6) break;
        size_t ml = 0; for (auto& l : L) ml = std::max(ml, l.size());
        float sz = std::min(width / (ml * 6.0f - 1), height / (L.size() * 8.0f - 1));
        if (sz > bestS + 0.01f) { bestS = sz; wl = L; }
    }
    if (wl.empty()) wl = wrap(N);
    const int lines = (int)wl.size();
    size_t maxChars = 0; for (auto& l : wl) maxChars = std::max(maxChars, l.size());
    float step = std::min(bestS, 8.0f * Tk);
    if (step < 2.0f * Tk) Tk = std::max(1, (int)(step / 2.0f));    // thinner strokes rather than letters out of the zone
    step = std::max(step, 2.0f);                                   // under 2 m a plant: overflows, trimmed by the free ground
    const float sub = step / Tk;
    float tw = (maxChars * 6 - 1) * step, th = (lines * 8 - 1) * step;
    int planted = 0, k = 0;
    for (int li = 0; li < lines; ++li)
        for (int ci = 0; ci < (int)wl[li].size(); ++ci) {
            const Glyph* g = FindGlyph(wl[li][ci]); if (!g) continue;
            const float lineX = -((float)wl[li].size() * 6 - 1) * step / 2;   // each line centred
            for (int row = 0; row < 7; ++row) for (int col = 0; col < 5; ++col) {
                if (!(g->r[row] & (0x10 >> col))) continue;
                for (int qa = 0; qa < Tk; ++qa) for (int qb = 0; qb < Tk; ++qb) {
                float x = lineX + (ci * 6 + col) * step + (qa - (Tk - 1) * 0.5f) * sub, y = th / 2 - (li * 8 + row) * step + (qb - (Tk - 1) * 0.5f) * sub;
                float u = cu + R.u * x + U.u * y, v = cv + R.v * x + U.v * y;
                if (!ParkFree(u, v)) continue;
                bool onPath = false;
                for (auto& s : p.paths) if (SegDist(s, u, v) < 2.0f) onPath = true;
                for (auto& s : p.links) if (SegDist(s, u, v) < 2.0f) onPath = true;
                for (auto& it : p.items) if (fabsf(u - it.u) < it.w / 2 + 1.5f && fabsf(v - it.v) < it.d / 2 + 1.5f) onPath = true;
                if (onPath) continue;
                out.push_back({ { u, v }, 100 + (k++) }); ++planted;
                }
            }
        }
    // the trees of the park keep clear of the letters
    float pad = step * 1.2f;
    p.trees.erase(std::remove_if(p.trees.begin(), p.trees.end(), [&](const std::pair<V2, int>& t) {
        float x = (t.first.u - cu) * R.u + (t.first.v - cv) * R.v, y = (t.first.u - cu) * U.u + (t.first.v - cv) * U.v;
        return fabsf(x) < tw / 2 + pad && fabsf(y) < th / 2 + pad; }), p.trees.end());
    Log("park text '%s': %d letters, %d lines (%d chars widest), letter pixel %.1f m, %d x %d plants each (%.1f m apart), %d plants", g_parkText, N, lines, (int)maxChars, step, Tk, Tk, sub, planted);
    return planted;
}

// The plant picker grouped like the game's build menu (user, 2026-11-30): each tree tool of the game (tree_beech,
// tree_pine, tree_bush, ... with its own icon) and the forest types it plants (tool record +0x98, eng::TreeTools);
// types no tool names go under "other".
static bool PlantPicker(const char* label, std::vector<std::string>& sel, const char* autoText) {
    bool re = false;
    static std::vector<std::pair<std::string, std::vector<std::string>>> groups; static std::vector<std::string> types; static DWORD lastT = 0;
    if ((types.empty() || groups.empty()) && GetTickCount() - lastT > 2000) {
        lastT = GetTickCount(); types = eng::TreeTypes(); eng::TreeTools(groups);
        std::vector<std::string> rest;
        for (auto& t : types) { bool in = false; for (auto& g : groups) for (auto& k : g.second) if (k == t) in = true; if (!in && !t.empty()) rest.push_back(t); }
        if (!rest.empty() && !groups.empty()) groups.push_back({ "", rest });
    }
    std::string prev = sel.empty() ? std::string(autoText) : std::to_string(sel.size()) + T(" вид(ов)");
    ImGui::SetNextItemWidth(FitW(240));
    if (ImGui::BeginCombo(label, prev.c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::Selectable(autoText, sel.empty(), ImGuiSelectableFlags_NoAutoClosePopups)) { sel.clear(); re = true; }
        const char* kinds[3] = { T("лиственное"), T("хвойное"), T("куст") };
        auto item = [&](const std::string& t, void* ic) {
            bool on = std::find(sel.begin(), sel.end(), t) != sel.end();
            ImGui::PushID(t.c_str());
            if (ic) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(22, 22)); ImGui::SameLine(); }
            std::string lab = t + "  (" + kinds[PlantKind(t)] + ")";
            if (ImGui::Selectable(lab.c_str(), on, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(0, 22))) {
                if (on) sel.erase(std::find(sel.begin(), sel.end(), t)); else sel.push_back(t);
                re = true;
            }
            ImGui::PopID();
        };
        if (groups.empty()) for (auto& t : types) item(t, nullptr);
        for (auto& g : groups) {
            void* ic = g.first.empty() ? nullptr : Icon(g.first.c_str());
            ImGui::PushID(g.first.c_str());
            if (ic) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(28, 28)); ImGui::SameLine(); }
            // the whole group with one click
            bool all = !g.second.empty(); for (auto& k : g.second) if (std::find(sel.begin(), sel.end(), k) == sel.end()) all = false;
            static const std::pair<const char*, const char*> kGroupName[] = {
                { "tree_poplar", "Тополь" }, { "tree_beech", "Лиственные" }, { "tree_pine", "Хвойные" }, { "tree_bush", "Кусты" },
                { "tree_acacia", "Акация" }, { "afgan_bush", "Южный куст" }, { "afghan_tree", "Южное дерево" }, { "afghan_small_tree", "Южное деревце" },
                { "tallkriak1", "Высокий куст 1" }, { "tallkriak2", "Высокий куст 2" }, { "leafkriak_green", "Лиственный куст" },
                { "fjord_oldpine", "Северная старая сосна" }, { "fjord_pine", "Северная сосна" }, { "fjord_bush", "Северный куст" }, { "fjord_small_bush", "Северный кустик" },
                { "jungle_bananabush", "Банановый куст" }, { "jungle_bananapalm", "Банановая пальма" }, { "jungle_cocoapalm", "Кокосовая пальма" },
                { "jungle_jungletree", "Тропическое дерево" }, { "jungle_broadbush", "Тропический куст" } };
            std::string head = g.first.empty() ? std::string(T("другие")) : g.first;
            for (auto& gn : kGroupName) if (g.first == gn.first) head = T(gn.second);
            if (ImGui::Selectable(head.c_str(), all, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(0, 28))) {
                for (auto& k : g.second) { auto it = std::find(sel.begin(), sel.end(), k); if (all && it != sel.end()) sel.erase(it); else if (!all && it == sel.end()) sel.push_back(k); }
                re = true;
            }
            ImGui::Indent(18); for (auto& k : g.second) item(k, ic); ImGui::Unindent(18);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    return re;
}
// panel part: switches, kinds, way of planting, text
static bool ParkPlantsUI() {
    bool re = false;
    ImGui::SeparatorText(T("Растения"));
    re |= ImGui::Checkbox(T("деревья"), &g_parkTreesOn); FlowSameLine(CheckW(T("кусты"))); re |= ImGui::Checkbox(T("кусты"), &g_parkBushesOn);
    re |= PlantPicker(NL(T("виды растений")), g_parkTreeSel, T("авто — по набору"));
    static std::vector<std::string> types; static DWORD lastT = 0;
    if (types.empty() && GetTickCount() - lastT > 2000) { lastT = GetTickCount(); types = eng::TreeTypes(); }
    if (types.empty()) ImGui::TextDisabled("%s", T("виды появятся, когда загружена карта"));
    const char* modes[5] = { T("как в наборе"), T("случайно"), T("вдоль дорожек и объектов"), T("баланс"), T("узоры и фигуры") };
    ImGui::SetNextItemWidth(FitW(220)); re |= ImGui::Combo(NL(T("посадка")), &g_parkTreeMode, modes, 5);
    return re;
}
// the inscription tab: text and the plants for the letters
static bool ParkTextUI() {
    bool re = false;
    ImGui::TextUnformatted(T("текст (латиница или кириллица)"));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##ptext", g_parkText, sizeof(g_parkText))) re = true;
    ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderInt(NL(T("толщина букв, растений")), &g_parkTextThick, 1, 4);
    ImGui::SetItemTooltip("%s", T("Сколько растений поперёк линии буквы: 1 — тонкая строка, 3–4 — жирные буквы (нужна зона побольше)."));
    re |= PlantPicker(NL(T("растения для букв")), g_parkTextSel, T("авто — кусты"));
    return re;
}
