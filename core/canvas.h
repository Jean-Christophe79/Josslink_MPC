// Surface de dessin en mémoire (pixels 0xRRGGBB), indépendante de la plate-forme.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

const uint8_t* glyphRows(uint32_t codepoint);

struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

class Canvas {
public:
    Canvas(int w, int h) : w(w), h(h), px((size_t)w * h, 0) {}
    int width() const { return w; }
    int height() const { return h; }
    uint32_t* pixels() { return px.data(); }
    const uint32_t* pixels() const { return px.data(); }

    void clear(uint32_t c);
    void fill(int x, int y, int rw, int rh, uint32_t c);
    void fill(const Box& r, uint32_t c) { fill(r.x, r.y, r.w, r.h, c); }
    void frame(int x, int y, int rw, int rh, uint32_t c, int t = 1);
    // Assombrit une zone (k = part gardée, de 0 à 1).
    void dim(int x, int y, int rw, int rh, float k);
    // Jauge en arc de 270° (de bas-gauche à bas-droite, sens horaire), remplie jusqu'à frac (0..1).
    void gauge(int cx, int cy, int rOut, int rIn, float frac, uint32_t on, uint32_t off);
    void frame(const Box& r, uint32_t c, int t = 1) { frame(r.x, r.y, r.w, r.h, c, t); }
    void hline(int x, int y, int len, uint32_t c) { fill(x, y, len, 1, c); }
    void vline(int x, int y, int len, uint32_t c) { fill(x, y, 1, len, c); }
    void triangleRight(int x, int y, int size, uint32_t c);
    void disc(int cx, int cy, int r, uint32_t c);

    // Texte UTF-8, police 5×7 agrandie « scale » fois. Retourne la largeur dessinée.
    int text(int x, int y, const std::string& s, int scale, uint32_t c);
    void textCentered(const Box& r, const std::string& s, int scale, uint32_t c);
    static int textWidth(const std::string& s, int scale);
    // Texte qui tient toujours dans « b » : sur 1 ou 2 lignes (coupé entre les mots), en taille maxScale ou plus
    // petit (jamais sous 2, illisible), coupé en dernier recours. Centré verticalement ; « center » : aussi en largeur.
    void textFit(const Box& b, const std::string& s, int maxScale, uint32_t c, bool center = false);
    void fitted(int x, int y, int w, const std::string& s, int scale, uint32_t c);   // une ligne, coupée avec « … »
    static int textHeight(int scale) { return 7 * scale; }

    // Éléments qu'on peut choisir à la molette, notés pendant le dessin (dans l'ordre de lecture).
    // param != NOPARAM : un curseur (après un appui, la molette en change la valeur).
    static constexpr int NOPARAM = -999999;
    struct Focus { Box box; int param = NOPARAM; };
    std::vector<Focus> focus;
    bool focusModal = false;
    void focusable(const Box& r, int param = NOPARAM) { focus.push_back({r, param}); }
    void focusOnly() { focus.clear(); focusModal = true; }   // fenêtre par-dessus : seuls ses éléments

    // Copie une autre surface (sans mise à l'échelle).
    void blit(const Canvas& src, int dx, int dy);

private:
    int w, h;
    std::vector<uint32_t> px;
};

// Couleurs utilitaires
uint32_t mix(uint32_t a, uint32_t b, float t);       // t = 0 → a, 1 → b
uint32_t scaleColor(uint32_t c, float k);
std::vector<uint32_t> decodeUtf8(const std::string& s);
