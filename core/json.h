// JSON minimal (sans bibliothèque) pour les morceaux JossLink : lecture, modification, écriture.
// Les objets gardent l'ordre de leurs clés, et tout ce qu'on ne connaît pas est conservé tel quel,
// pour réécrire un morceau sans rien perdre de ce que le téléphone ou AblejossLink y ont mis.
#pragma once
#include <string>
#include <utility>
#include <vector>

struct Json {
    enum Type { NUL, BOOL, NUM, STR, ARR, OBJ } type = NUL;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    Json() = default;
    static Json number(double v) { Json j; j.type = NUM; j.num = v; return j; }
    static Json string(const std::string& s) { Json j; j.type = STR; j.str = s; return j; }
    static Json boolean(bool v) { Json j; j.type = BOOL; j.b = v; return j; }
    static Json array() { Json j; j.type = ARR; return j; }
    static Json object() { Json j; j.type = OBJ; return j; }

    // Lecture : faux si le texte n'est pas du JSON valide.
    static bool parse(const std::string& text, Json& out);
    // Écriture, indentée de 2 espaces comme les fichiers de JossLink.
    std::string dump() const;

    bool isObj() const { return type == OBJ; }
    bool isArr() const { return type == ARR; }
    const Json* get(const std::string& key) const;
    Json* get(const std::string& key);
    void set(const std::string& key, Json v);   // remplace, ou ajoute à la fin
    void erase(const std::string& key);
    int i(const std::string& key, int def) const;
    double d(const std::string& key, double def) const;
    std::string s(const std::string& key, const std::string& def = "") const;

private:
    void dumpTo(std::string& o, int indent) const;
};
