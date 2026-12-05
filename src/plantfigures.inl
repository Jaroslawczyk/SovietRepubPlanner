#include <shellapi.h>
// Figures for the planting tab (user, 2026-12-05: "make the figures not so poor but detailed - like a real picture,
// only in the game and out of different trees"). Two sources, both turned into a mask of colour classes:
//  - built-in figures drawn from Windows' own symbol fonts (Segoe UI Emoji / Symbol: detailed line-art silhouettes)
//    at the chosen detail, and text in a heavy font;
//  - pictures (PNG / JPG / BMP) the player puts into the folder DistrictPlannerPictures next to the game: dark lines,
//    red, yellow, green, blue and grey parts become classes, each planted with its own plant.
// Included from plantbrush.inl.


struct PlFig { const char* name; int group; const wchar_t* text; const wchar_t* font; };
static const PlFig kPlFigs[] = {
    { "серп и молот", 1, L"☭", L"Segoe UI Symbol" }, { "звезда", 1, L"★", L"Segoe UI Symbol" }, { "СССР", 1, L"СССР", L"Arial Black" },
    { "молот и кирка", 1, L"⚒", L"Segoe UI Symbol" }, { "флаг", 1, L"\U0001F6A9", L"Segoe UI Emoji" }, { "шестерня", 1, L"⚙", L"Segoe UI Symbol" },
    { "завод", 1, L"\U0001F3ED", L"Segoe UI Emoji" }, { "Кремль (замок)", 1, L"\U0001F3F0", L"Segoe UI Emoji" },
    { "ракета", 2, L"\U0001F680", L"Segoe UI Emoji" }, { "спутник", 2, L"\U0001F6F0", L"Segoe UI Emoji" }, { "космонавт в скафандре", 2, L"\U0001F9D1‍\U0001F680", L"Segoe UI Emoji" },
    { "Белка и Стрелка", 2, L"\U0001F415\U0001F415", L"Segoe UI Emoji" }, { "Луна", 2, L"\U0001F319", L"Segoe UI Emoji" }, { "планета с кольцом", 2, L"\U0001FA90", L"Segoe UI Emoji" },
    { "Земля", 2, L"\U0001F30D", L"Segoe UI Emoji" }, { "комета", 2, L"☄", L"Segoe UI Symbol" }, { "телескоп", 2, L"\U0001F52D", L"Segoe UI Emoji" }, { "НЛО", 2, L"\U0001F6F8", L"Segoe UI Emoji" },
    { "ёлка", 3, L"\U0001F332", L"Segoe UI Emoji" }, { "дерево", 3, L"\U0001F333", L"Segoe UI Emoji" }, { "цветок", 3, L"\U0001F338", L"Segoe UI Emoji" }, { "подсолнух", 3, L"\U0001F33B", L"Segoe UI Emoji" },
    { "роза", 3, L"\U0001F339", L"Segoe UI Emoji" }, { "солнце", 3, L"☀", L"Segoe UI Symbol" }, { "снежинка", 3, L"❄", L"Segoe UI Symbol" }, { "кленовый лист", 3, L"\U0001F341", L"Segoe UI Emoji" },
    { "гриб", 3, L"\U0001F344", L"Segoe UI Emoji" }, { "сердце", 3, L"❤", L"Segoe UI Symbol" },
    { "собака", 4, L"\U0001F415", L"Segoe UI Emoji" }, { "кошка", 4, L"\U0001F408", L"Segoe UI Emoji" }, { "рыба", 4, L"\U0001F41F", L"Segoe UI Emoji" }, { "голубь", 4, L"\U0001F54A", L"Segoe UI Emoji" },
    { "заяц", 4, L"\U0001F407", L"Segoe UI Emoji" }, { "медведь", 4, L"\U0001F43B", L"Segoe UI Emoji" }, { "олень", 4, L"\U0001F98C", L"Segoe UI Emoji" }, { "конь", 4, L"\U0001F40E", L"Segoe UI Emoji" },
    { "орёл", 4, L"\U0001F985", L"Segoe UI Emoji" }, { "слон", 4, L"\U0001F418", L"Segoe UI Emoji" }, { "белка", 4, L"\U0001F43F", L"Segoe UI Emoji" }, { "лиса", 4, L"\U0001F98A", L"Segoe UI Emoji" },
    { "якорь", 5, L"⚓", L"Segoe UI Symbol" }, { "парусник", 5, L"⛵", L"Segoe UI Emoji" }, { "паровоз", 5, L"\U0001F682", L"Segoe UI Emoji" }, { "трактор", 5, L"\U0001F69C", L"Segoe UI Emoji" },
    { "самолёт", 5, L"✈", L"Segoe UI Symbol" }, { "автомобиль", 5, L"\U0001F697", L"Segoe UI Emoji" }, { "велосипед", 5, L"\U0001F6B2", L"Segoe UI Emoji" }, { "вертолёт", 5, L"\U0001F681", L"Segoe UI Emoji" },
};
static const int kPlFigN = (int)(sizeof(kPlFigs) / sizeof(kPlFigs[0]));
static const char* const kPlFigGroups[] = { "геометрия", "советские символы", "космос", "природа", "животные", "техника", "картинки из папки" };
static const int kPlGroupPics = 6;

// a figure as a grid of colour classes: 0 empty, 1 dark / lines, 2 red, 3 yellow-orange, 4 green, 5 blue, 6 grey
struct PlMask { int W = 0, H = 0; std::vector<unsigned char> c; int at(int x, int y) const { return x < 0 || y < 0 || x >= W || y >= H ? 0 : c[(size_t)y * W + x]; } };
static const ImU32 kPlClassCol[7] = { 0, IM_COL32(30, 30, 30, 255), IM_COL32(230, 40, 40, 255), IM_COL32(255, 200, 30, 255), IM_COL32(40, 170, 60, 255), IM_COL32(50, 120, 240, 255), IM_COL32(160, 160, 160, 255) };
static const char* const kPlClassName[7] = { "", "тёмное / линии", "красное", "жёлтое / оранжевое", "зелёное", "синее", "серое" };

// a symbol drawn with a Windows font into a mask of side ~res (ink only, cropped)
static PlMask PlRenderGlyph(const PlFig& f, int res) {
    PlMask m; const int S = std::max(16, res) * 2;
    HDC dc = CreateCompatibleDC(nullptr); if (!dc) return m;
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = S * 3; bi.bmiHeader.biHeight = -S; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr; HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp) { DeleteDC(dc); return m; }
    HGDIOBJ ob = SelectObject(dc, bmp);
    HFONT fn = CreateFontW(-S * 3 / 4, 0, 0, 0, FW_HEAVY, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, f.font);
    HGDIOBJ of = SelectObject(dc, fn);
    RECT r{ 0, 0, S * 3, S }; FillRect(dc, &r, (HBRUSH)GetStockObject(WHITE_BRUSH));
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(0, 0, 0));
    DrawTextW(dc, f.text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    const unsigned* p = (const unsigned*)bits; int x0 = S * 3, x1 = -1, y0 = S, y1 = -1;
    for (int y = 0; y < S; ++y) for (int x = 0; x < S * 3; ++x) { unsigned v = p[(size_t)y * S * 3 + x]; int lum = ((v >> 16) & 255) + ((v >> 8) & 255) + (v & 255); if (lum < 384) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); } }
    if (x1 >= x0) {   // down to res across the longer side
        const int bw = x1 - x0 + 1, bh = y1 - y0 + 1; const float sc = (float)std::max(bw, bh) / std::max(8, res);
        m.W = std::max(1, (int)(bw / sc)); m.H = std::max(1, (int)(bh / sc)); m.c.assign((size_t)m.W * m.H, 0);
        for (int y = 0; y < m.H; ++y) for (int x = 0; x < m.W; ++x) {
            int ink = 0, n = 0;
            for (int sy = (int)(y * sc); sy < (int)((y + 1) * sc) || sy == (int)(y * sc); ++sy) for (int sx = (int)(x * sc); sx < (int)((x + 1) * sc) || sx == (int)(x * sc); ++sx) {
                unsigned v = p[(size_t)(y0 + std::min(sy, bh - 1)) * S * 3 + x0 + std::min(sx, bw - 1)]; int lum = ((v >> 16) & 255) + ((v >> 8) & 255) + (v & 255); ++n; if (lum < 384) ++ink; }
            m.c[(size_t)y * m.W + x] = ink * 2 >= n ? 1 : 0;
        }
    }
    SelectObject(dc, of); DeleteObject(fn); SelectObject(dc, ob); DeleteObject(bmp); DeleteDC(dc);
    return m;
}

// a picture into colour classes, ~res cells across its longer side; white / transparent background is left empty
static PlMask PlLoadPicture(const std::wstring& path, int res) {
    PlMask m; std::vector<unsigned char> px; unsigned w = 0, h = 0;
    if (!LoadImageRGBA(path, px, w, h) || !w || !h) return m;
    const float sc = (float)std::max(w, h) / std::max(8, res);
    m.W = std::max(1, (int)(w / sc)); m.H = std::max(1, (int)(h / sc)); m.c.assign((size_t)m.W * m.H, 0);
    for (int y = 0; y < m.H; ++y) for (int x = 0; x < m.W; ++x) {
        int cnt[7] = {};
        for (int sy = (int)(y * sc); sy <= (int)((y + 1) * sc - 0.01f) && sy < (int)h; ++sy) for (int sx = (int)(x * sc); sx <= (int)((x + 1) * sc - 0.01f) && sx < (int)w; ++sx) {
            const unsigned char* q = &px[((size_t)sy * w + sx) * 4]; const int R = q[0], G = q[1], B = q[2], A = q[3];
            int cls = 0;
            if (A >= 128) {
                const int mx = std::max({ R, G, B }), mn = std::min({ R, G, B }), lum = (R * 3 + G * 6 + B) / 10, sat = mx - mn;
                if (sat < 50) cls = lum < 100 ? 1 : lum < 215 ? 6 : 0;   // black / grey / white background
                else { float hh = 0; if (mx == R) hh = 60.0f * (G - B) / sat; else if (mx == G) hh = 120 + 60.0f * (B - R) / sat; else hh = 240 + 60.0f * (R - G) / sat; if (hh < 0) hh += 360;
                    cls = (hh < 18 || hh >= 300) ? 2 : hh < 70 ? 3 : hh < 170 ? 4 : 5;
                    if (mx < 70) cls = 1; }
            }
            ++cnt[cls];
        }
        int best = 0; for (int k = 1; k < 7; ++k) if (cnt[k] > cnt[best] || (best == 0 && cnt[k] * 3 >= cnt[0] && cnt[k] > 0)) best = k;   // (a line a third of the cell wide still counts)
        m.c[(size_t)y * m.W + x] = (unsigned char)best;
    }
    return m;
}

// the pictures in the folder
static std::wstring PlPicDir() { return GameDir() + L"DistrictPlannerPictures\\"; }
static std::vector<std::wstring> PlPictures() {
    std::vector<std::wstring> out; CreateDirectoryW(PlPicDir().c_str(), nullptr);
    for (const wchar_t* ext : { L"*.png", L"*.jpg", L"*.jpeg", L"*.bmp", L"*.gif" }) {
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((PlPicDir() + ext).c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do { out.push_back(fd.cFileName); } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(out.begin(), out.end()); out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}
