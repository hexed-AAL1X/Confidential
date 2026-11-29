#include "Battle.hpp"
#include "AssetPath.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <string>
#include <vector>

/* ------------------------------------------------------------------------------- data */

enum Elem { E_GOLPE = 0, E_FUEGO, E_ELEC, E_GAS, E_APOYO };
static const int ELEMENTS = 4; /* the first four have affinities */
enum Aff { A_NEUTRAL = 0, A_WEAK, A_RESIST, A_NULL, A_REPEL, A_DRAIN };
enum Outcome { O_WEAK = 0, O_NORMAL, O_MISS, O_NULL }; /* best to worst */
enum State { S_MENU, S_SKILLS, S_TARGET, S_RESOLVE, S_ENEMY_WAIT, S_END };

struct Skill {
    const char *name;
    Elem elem;
    int mp, power, acc;
    bool all, heal, pass;
    const char *desc;
};

static const Skill GOLPE{"Golpe", E_GOLPE, 0, 26, 92, false, false, false, "Golpe fisico a un enemigo (puede ser critico)"};
static const Skill TASER{"Taser", E_ELEC, 4, 30, 96, false, false, false, "Descarga electrica a un enemigo"};
static const Skill MOLOTOV{"Molotov", E_FUEGO, 5, 30, 94, false, false, false, "Fuego a un enemigo"};
static const Skill GAS{"Gas pimienta", E_GAS, 7, 20, 92, true, false, false, "Gas a todos los enemigos"};
static const Skill BOTIQUIN{"Botiquin", E_APOYO, 4, 35, 100, false, true, false, "Cura al hermano"};
static const Skill PASAR{"Pasar", E_APOYO, 0, 0, 100, false, false, true, "Pasa el turno (gasta medio icono)"};
static const Skill PORRAZO{"Porrazo", E_GOLPE, 0, 32, 85, false, false, false, ""};
static const Skill TASER_GUARDIA{"Taser", E_ELEC, 0, 24, 90, false, false, false, ""};
/* Boss attacks, themed to each one's area or power (enemies don't spend MP). */
static const Skill CACHETADA{"Cachetada", E_GOLPE, 0, 24, 95, false, false, false, ""};
static const Skill ENCIERRO{"Orden de encierro", E_GAS, 0, 28, 90, false, false, false, ""};
static const Skill RECLUTAR{"Manipular", E_GAS, 0, 20, 95, true, false, false, ""};         /* she heals her side */
static const Skill RAYO_VOZ{"Voz sintetizada", E_ELEC, 0, 30, 96, false, false, false, ""};
static const Skill AGUJERO{"Agujero negro", E_ELEC, 0, 22, 92, true, false, false, ""};     /* hits everyone */
static const Skill VIRUS{"Virus informatico", E_ELEC, 0, 26, 94, false, false, false, ""};
static const Skill VACUNA{"Vacuna", E_APOYO, 0, 40, 100, false, true, false, ""};
static const Skill INFIERNO{"Fuego del infierno", E_FUEGO, 0, 24, 92, true, false, false, ""};
static const Skill MALDICION{"Maldicion", E_GAS, 0, 28, 95, false, false, false, ""};
static const Skill CANTICO{"Cantico ritual", E_FUEGO, 0, 22, 94, false, false, false, ""};
static const Skill BENDICION{"Bendicion oscura", E_APOYO, 0, 36, 100, false, true, false, ""};
static const Skill TUIT{"Tuit demoledor", E_GAS, 0, 26, 94, false, false, false, ""};
static const Skill DESPIDO{"Estas despedido", E_GOLPE, 0, 32, 90, false, false, false, ""};
static const Skill MURO{"Construir el muro", E_GOLPE, 0, 20, 96, true, false, false, ""};    /* rallies his side */
static const Skill LABIA{"Labia", E_GAS, 0, 24, 96, false, false, false, ""};
static const Skill SAXOFON{"Saxofon", E_ELEC, 0, 22, 94, true, false, false, ""};
static const Skill ACEITE{"Baby oil", E_GAS, 0, 28, 95, false, false, false, ""};
static const Skill FIESTA{"Fiesta privada", E_FUEGO, 0, 24, 92, true, false, false, ""};
static const Skill CONTRATO{"Contrato turbio", E_GOLPE, 0, 26, 95, false, false, false, ""};
static const Skill AMENAZA{"Soborno", E_GAS, 0, 26, 95, false, false, false, ""};
static const Skill DINERO{"Lluvia de billetes", E_FUEGO, 0, 22, 95, true, false, false, ""};
static const Skill ISLA{"Lista de clientes", E_ELEC, 0, 28, 94, true, false, false, ""};

struct Unit {
    std::string name;
    bool hero = false;
    int sprite = -1;
    int hp = 1, max_hp = 1, mp = 0, max_mp = 0, str = 10, mag = 10;
    Aff aff[ELEMENTS]{};
    bool known[ELEMENTS]{};
    std::vector<const Skill *> skills;
    Uint64 flash_until = 0, shake_until = 0;
    bool alive() const { return hp > 0; }
};

struct Icons {
    int full = 0, half = 0;
    int total() const { return full + half; }
    /* One icon: a blinking one goes first. */
    void spend_full()
    {
        if (half > 0) {
            --half;
        } else if (full > 0) {
            --full;
        }
    }
    /* Half an icon: a blinking one goes, or a full one starts blinking. */
    void spend_half()
    {
        if (half > 0) {
            --half;
        } else if (full > 0) {
            --full;
            ++half;
        }
    }
    void clear() { full = half = 0; }
};

struct Popup {
    const Unit *unit;
    std::string text;
    SDL_Color color;
    Uint64 t0;
};

/* FNaF World attack feel: the acting unit lunges toward its target, a hit flashes a burst
   on the one it struck. */
struct Impact {
    const Unit *unit;
    Uint64 t0;
    SDL_Color color;
};
static const Unit *g_actor = nullptr;
static Uint64 g_actor_t0 = 0;
static bool g_actor_lunge = false;
static std::vector<Impact> impacts;
static const float LUNGE_DUR = 0.45f;
static const float IMPACT_DUR = 0.45f;

static const SDL_Color WHITE{240, 240, 240, 255}, GREY{150, 150, 160, 255}, YELLOW{255, 220, 80, 255},
    RED{235, 70, 70, 255}, GREEN{90, 220, 120, 255}, CYAN{80, 200, 255, 255}, PURPLE{200, 120, 255, 255};
static const char *const ELEM_NAME[ELEMENTS] = {"Golpe", "Fuego", "Elec", "Gas"};
static SDL_Color elem_color(int e)
{
    switch (e) {
        case E_FUEGO:
            return {255, 130, 40, 255};
        case E_ELEC:
            return {120, 210, 255, 255};
        case E_GAS:
            return {150, 230, 90, 255};
        default:
            return {255, 245, 220, 255};
    }
}
static const char *const AFF_NAME[6] = {"--", "Debil", "Resiste", "Nulo", "Refleja", "Absorbe"};

/* Stats of the enemies by NPC pack. */
static Unit foe_template(const std::string &type)
{
    Unit u;
    if (type == "guardia") {
        u.name = "Guardia";
        u.max_hp = 42;
        u.str = 9;
        u.mag = 6;
        u.aff[E_ELEC] = A_WEAK;
        u.aff[E_GAS] = A_RESIST;
        u.skills = {&GOLPE, &PORRAZO, &TASER_GUARDIA};
    } else if (type == "maxwell") {
        /* Celdas: the warden who recruits and locks up. */
        u.name = "Nikki Maxwell";
        u.max_hp = 90;
        u.str = 10;
        u.mag = 9;
        u.aff[E_GAS] = A_WEAK;
        u.aff[E_ELEC] = A_RESIST;
        u.skills = {&CACHETADA, &ENCIERRO, &RECLUTAR};
    } else if (type == "hawking") {
        /* Tuberias: the scientist. Frail body, electronic voice. */
        u.name = "Stephen";
        u.max_hp = 120;
        u.str = 4;
        u.mag = 15;
        u.aff[E_GOLPE] = A_WEAK;
        u.aff[E_ELEC] = A_DRAIN;
        u.skills = {&RAYO_VOZ, &AGUJERO, &RAYO_VOZ};
    } else if (type == "gates") {
        u.name = "Hikaru";
        u.max_hp = 95;
        u.str = 7;
        u.mag = 13;
        u.aff[E_FUEGO] = A_WEAK;
        u.aff[E_ELEC] = A_RESIST;
        u.skills = {&VIRUS, &VACUNA, &VIRUS};
    } else if (type == "lavey") {
        /* Templo: the occultist and his hellfire. */
        u.name = "LaVey";
        u.max_hp = 150;
        u.str = 9;
        u.mag = 15;
        u.aff[E_FUEGO] = A_DRAIN;
        u.aff[E_ELEC] = A_WEAK;
        u.skills = {&INFIERNO, &MALDICION, &INFIERNO};
    } else if (type == "cult_priest") {
        u.name = "Sumo sacerdote";
        u.max_hp = 70;
        u.str = 8;
        u.mag = 11;
        u.aff[E_FUEGO] = A_RESIST;
        u.aff[E_GAS] = A_WEAK;
        u.skills = {&CANTICO, &BENDICION, &CANTICO};
    } else if (type == "trump") {
        /* Fiesta: money and power. */
        u.name = "Trump";
        u.max_hp = 170;
        u.str = 11;
        u.mag = 11;
        u.aff[E_GOLPE] = A_RESIST;
        u.aff[E_GAS] = A_WEAK;
        u.skills = {&TUIT, &DESPIDO, &MURO};
    } else if (type == "clinton") {
        u.name = "Clinton";
        u.max_hp = 110;
        u.str = 9;
        u.mag = 12;
        u.aff[E_ELEC] = A_RESIST;
        u.aff[E_FUEGO] = A_WEAK;
        u.skills = {&LABIA, &SAXOFON, &LABIA};
    } else if (type == "diddy") {
        /* Piscinas: the party host. */
        u.name = "P Diddy";
        u.max_hp = 200;
        u.str = 12;
        u.mag = 12;
        u.aff[E_GAS] = A_DRAIN;
        u.aff[E_ELEC] = A_WEAK;
        u.skills = {&ACEITE, &FIESTA, &CONTRATO};
    } else if (type == "springtrap") {
        /* Exterior: the final boss. */
        u.name = "Springtrap";
        u.max_hp = 300;
        u.str = 13;
        u.mag = 15;
        u.aff[E_FUEGO] = A_WEAK;
        //u.aff[E_GOLPE] = A_RESIST;
        u.aff[E_ELEC] = A_NULL;
        u.aff[E_GAS] = A_REPEL;
        u.skills = {&AMENAZA, &DINERO, &ISLA};
    } 
    else {
        u.name = type;
        u.max_hp = 40;
        u.str = 9;
        u.mag = 8;
        u.skills = {&GOLPE};
    }
    if (!u.name.empty()) {
        u.name[0] = (char)SDL_toupper((unsigned char)u.name[0]);
    }
    u.hp = u.max_hp;
    return u;
}

/* -------------------------------------------------------------------------------- state */

static bool active = false;
static BattleResult result = BATTLE_ONGOING;
static Unit hero;
static std::vector<Unit> foes;
static int side = 0; /* 0 the brother, 1 the enemies */
static Icons icons;
static int actor = 0;
static State state = S_MENU;
static Uint64 timer = 0;
static int menu_sel = 0, skill_sel = 0, target_sel = 0;
static const Skill *chosen = nullptr;
static bool won = false;
static Uint64 start_ticks = 0;
static std::deque<std::string> log_lines;
static std::vector<Popup> popups;
static SDL_Texture *icon_full = nullptr;
static SDL_Texture *icon_half = nullptr;
static SDL_Renderer *icon_renderer = nullptr;

static int rnd(int n) { return (int)SDL_rand(n); }

static void add_log(const std::string &s)
{
    log_lines.push_back(s);
    if (log_lines.size() > 5) {
        log_lines.pop_front();
    }
}

static void popup(const Unit &u, const std::string &text, SDL_Color c)
{
    popups.push_back(Popup{&u, text, c, SDL_GetTicks()});
}

static std::vector<Unit *> team_alive(int s)
{
    std::vector<Unit *> v;
    if (s == 0) {
        if (hero.alive()) {
            v.push_back(&hero);
        }
    } else {
        for (Unit &f : foes) {
            if (f.alive()) {
                v.push_back(&f);
            }
        }
    }
    return v;
}

static void next_actor(void)
{
    if (side == 0) {
        actor = 0;
        return;
    }
    const int n = (int)foes.size();
    for (int i = 1; i <= n; ++i) {
        const int k = (actor + i) % n;
        if (foes[k].alive()) {
            actor = k;
            return;
        }
    }
}

static void start_side(int s)
{
    side = s;
    icons.full = (int)team_alive(s).size();
    icons.half = 0;
    actor = s == 0 ? 0 : (int)foes.size() - 1;
    next_actor();
    if (s == 0) {
        state = S_SKILLS;
        skill_sel = SDL_min(skill_sel, (int)hero.skills.size() - 1);
        add_log("-- Tu turno --");
    } else {
        state = S_ENEMY_WAIT;
        timer = SDL_GetTicks() + 800;
        add_log("-- Turno enemigo --");
    }
}

static std::vector<Unit *> candidates(void)
{
    if (chosen && chosen->heal) {
        return team_alive(0);
    }
    return team_alive(1);
}

static void damage(Unit &t, int d)
{
    t.hp = SDL_max(0, t.hp - d);
    const Uint64 now = SDL_GetTicks();
    t.flash_until = now + 250;
    t.shake_until = now + 300;
    popup(t, std::to_string(d), WHITE);
    if (!t.alive()) {
        add_log(t.name + (t.hero ? " esta muertisimo." : " esta mas muerto que mis mod de FNF."));
    }
}

static Outcome hit_one(Unit &a, const Skill &s, Unit &t)
{
    if (rnd(100) >= s.acc) {
        popup(t, "Fallo", GREY);
        add_log(a.name + " falla contra " + t.name + ". Tienes la misma precision que yo jugando al Counter Strike 1.6");
        return O_MISS;
    }
    const int e = s.elem;
    const Aff af = t.aff[e];
    t.known[e] = true;
    const int stat = s.elem == E_GOLPE ? a.str : a.mag;
    float base = s.power * (10 + stat) / 28.0f * (0.9f + 0.2f * SDL_randf());
    bool crit = false;
    switch (af) {
        case A_NULL:
            popup(t, "Nulo", GREY);
            add_log(t.name + " anula tu ataque. No deberían dejarte jugar ni el Mario JRPG.");
            return O_NULL;
        case A_REPEL:
            add_log(t.name + " refleja el ataque! No deberían dejarte jugar ni el Mario JRPG.");
            popup(t, "Refleja", PURPLE);
            damage(a, SDL_max(1, (int)base));
            return O_NULL;
        case A_DRAIN: {
            const int h = SDL_min((int)base, t.max_hp - t.hp);
            t.hp += h;
            popup(t, "+" + std::to_string(h), GREEN);
            add_log(t.name + " absorbe el ataque! No deberían dejarte jugar ni el Mario JRPG.");
            return O_NULL;
        }
        case A_WEAK:
            base *= 1.5f;
            add_log("Debilidad! " + t.name + ". Felicidades, ya no tendremos que enterrarte.");
            break;
        case A_RESIST:
            base *= 0.5f;
            add_log(t.name + " resiste el ataque. Prepárate para la mayor respuesta de tu vida.");
            break;
        default:
            if (s.elem == E_GOLPE && rnd(100) < 10) {
                crit = true;
                base *= 1.5f;
                add_log("Golpe critico! Espero que tengas un lugar seguro en donde lanzar tu teclado.");
            }
    }
    damage(t, SDL_max(1, (int)base));
    return (af == A_WEAK || crit) ? O_WEAK : O_NORMAL;
}

static void finish(void)
{
    state = S_RESOLVE;
    timer = SDL_GetTicks() + 1100;
}

static void perform(Unit &a, const Skill &s, std::vector<Unit *> targets)
{
    a.mp -= s.mp;
    /* The attacker lunges at the enemy side (not when healing or passing). */
    g_actor = &a;
    g_actor_t0 = SDL_GetTicks();
    g_actor_lunge = !s.heal && !s.pass;
    if (s.pass) {
        add_log(a.name + " pasa el turno. Recontra original tu movida.");
        popup(a, "Pasar", YELLOW);
        icons.spend_half();
        finish();
        return;
    }
    if (s.heal) {
        for (Unit *t : targets) {
            const int h = SDL_min(s.power + a.mag * 2, t->max_hp - t->hp);
            t->hp += h;
            popup(*t, "+" + std::to_string(h), GREEN);
            //add_log(a.name + " usa " + s.name + ".");
        }
        icons.spend_full();
        finish();
        return;
    }
    //add_log(a.name + " usa " + s.name + ".");
    Outcome worst = O_WEAK;
    for (Unit *t : targets) {
        const Outcome o = hit_one(a, s, *t);
        if (o != O_MISS) {
            impacts.push_back(Impact{t, SDL_GetTicks(), elem_color(s.elem)});
        }
        worst = std::max(worst, o);
    }
    switch (worst) {
        case O_WEAK:
            icons.spend_half();
            add_log("Felicidades, solo gastaste medio turno. A ver si no fallas el siguiente ataque.");
            break;
        case O_NORMAL:
            icons.spend_full();
            break;
        case O_MISS:
            icons.spend_full();
            icons.spend_full();
            add_log("Tremendo fallo. Sabias que el Mario RPG es mas sencillo que esto, verdad?");
            break;
        case O_NULL:
            icons.clear();
            add_log("Bueno, espero que no te mate el siguiente ataque.");
            break;
    }
    finish();
}

static void after_action(void)
{
    if (!hero.alive()) {
        state = S_END;
        won = false;
        return;
    }
    if (team_alive(1).empty()) {
        state = S_END;
        won = true;
        return;
    }
    if (icons.total() == 0) {
        start_side(1 - side);
        return;
    }
    next_actor();
    if (side == 0) {
        state = S_SKILLS;
    } else {
        state = S_ENEMY_WAIT;
        timer = SDL_GetTicks() + 700;
    }
}

static float score_of(const Skill &s, const Unit &t)
{
    switch (t.aff[s.elem]) {
        case A_WEAK:
            return 3.0f;
        case A_NEUTRAL:
            return 1.0f;
        case A_RESIST:
            return 0.3f;
        default:
            return -2.0f;
    }
}

/* Goes for weaknesses, heals when low, with a bit of randomness. */
static void enemy_act(void)
{
    Unit &a = foes[actor];
    const Skill *best_s = nullptr;
    std::vector<Unit *> best_t;
    float best = -1e9f;
    for (const Skill *s : a.skills) {
        if (s->heal) {
            Unit *low = nullptr;
            for (Unit &f : foes) {
                if (f.alive() && (!low || f.hp * low->max_hp < low->hp * f.max_hp)) {
                    low = &f;
                }
            }
            float sc = (low && low->hp < low->max_hp / 2) ? 2.5f : -5.0f;
            sc += SDL_randf() * 1.2f;
            if (low && sc > best) {
                best = sc;
                best_s = s;
                best_t = {low};
            }
        } else {
            const float sc = score_of(*s, hero) + SDL_randf() * 1.2f;
            if (sc > best) {
                best = sc;
                best_s = s;
                best_t = {&hero};
            }
        }
    }
    perform(a, best_s ? *best_s : PASAR, best_s ? best_t : std::vector<Unit *>{&a});
}

/* ------------------------------------------------------------------------------ public */

void Battle_Start(const BattleHero &h, const std::vector<BattleFoe> &list)
{
    hero = Unit{};
    hero.name = h.name;
    hero.hero = true;
    hero.sprite = h.sprite;
    hero.max_hp = (int)h.max_hp;
    hero.hp = SDL_max(1, (int)h.hp);
    hero.max_mp = h.max_mp;
    hero.mp = h.mp;
    hero.str = 14;
    hero.mag = 12;
    for (bool &k : hero.known) {
        k = true;
    }
    hero.skills = {&GOLPE, &TASER, &MOLOTOV, &GAS, &BOTIQUIN, &PASAR};
    skill_sel = 0;
    foes.clear();
    for (const BattleFoe &f : list) {
        Unit u = foe_template(f.type);
        u.sprite = f.sprite;
        foes.push_back(u);
    }
    /* Only tell duplicates apart (the two priests), not unique bosses. */
    for (size_t i = 0; i < foes.size(); ++i) {
        int same = 0, before = 0;
        for (size_t j = 0; j < foes.size(); ++j) {
            if (foes[j].name == foes[i].name) {
                ++same;
                if (j < i) {
                    ++before;
                }
            }
        }
        if (same > 1) {
            foes[i].name += " " + std::string(1, (char)('A' + before));
        }
    }
    log_lines.clear();
    popups.clear();
    impacts.clear();
    g_actor = nullptr;
    g_actor_lunge = false;
    won = false;
    result = BATTLE_ONGOING;
    active = true;
    chosen = nullptr;
    start_ticks = SDL_GetTicks();
    add_log(foes.size() > 1 ? "Te rodean!" : "Te descubrieron!");
    start_side(0);
}

bool Battle_Active(void) { return active; }
BattleResult Battle_Result(void) { return result; }
float Battle_HeroHP(void) { return (float)hero.hp; }
int Battle_HeroMP(void) { return hero.mp; }

void Battle_Clear(void)
{
    active = false;
    result = BATTLE_ONGOING;
    foes.clear();
    popups.clear();
}

bool Battle_Event(const SDL_Event *event)
{
    if (!active || event->type != SDL_EVENT_KEY_DOWN || event->key.repeat) {
        return false;
    }
    const SDL_Scancode k = event->key.scancode;
    const bool up = k == SDL_SCANCODE_UP || k == SDL_SCANCODE_W;
    const bool down = k == SDL_SCANCODE_DOWN || k == SDL_SCANCODE_S;
    const bool left = k == SDL_SCANCODE_LEFT || k == SDL_SCANCODE_A;
    const bool right = k == SDL_SCANCODE_RIGHT || k == SDL_SCANCODE_D;
    const bool ok = k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_SPACE || k == SDL_SCANCODE_Z || k == SDL_SCANCODE_KP_ENTER;
    const bool back = k == SDL_SCANCODE_ESCAPE || k == SDL_SCANCODE_X || k == SDL_SCANCODE_BACKSPACE;

    if (state == S_END) {
        if (ok && SDL_GetTicks() > timer) {
            result = won ? BATTLE_WON : BATTLE_LOST;
            active = false;
        }
        return false;
    }
    if (side != 0) {
        return k == SDL_SCANCODE_ESCAPE;
    }
    switch (state) {
        case S_MENU:
            if (up || down) {
                menu_sel = 1 - menu_sel;
            }
            if (ok) {
                if (menu_sel == 0) {
                    state = S_SKILLS;
                    skill_sel = 0;
                } else {
                    perform(hero, PASAR, {&hero});
                }
            }
            return k == SDL_SCANCODE_ESCAPE;
        case S_SKILLS: {
            const int n = (int)hero.skills.size();
            if (up) {
                skill_sel = (skill_sel + n - 1) % n;
            }
            if (down) {
                skill_sel = (skill_sel + 1) % n;
            }
            if (k == SDL_SCANCODE_ESCAPE) {
                return true;
            }
            if (ok) {
                const Skill *s = hero.skills[skill_sel];
                if (hero.mp < s->mp) {
                    add_log("MP insuficiente.");
                    break;
                }
                chosen = s;
                if (s->pass) {
                    perform(hero, PASAR, {&hero});
                } else if (s->all || s->heal) {
                    perform(hero, *s, candidates());
                } else {
                    state = S_TARGET;
                    target_sel = 0;
                }
            }
            break;
        }
        case S_TARGET: {
            const std::vector<Unit *> c = candidates();
            const int n = (int)c.size();
            if (n == 0) {
                state = S_MENU;
                break;
            }
            if (left || up) {
                target_sel = (target_sel + n - 1) % n;
            }
            if (right || down) {
                target_sel = (target_sel + 1) % n;
            }
            if (back) {
                state = S_SKILLS;
            }
            if (ok) {
                perform(hero, *chosen, {c[SDL_min(target_sel, n - 1)]});
            }
            break;
        }
        default:
            break;
    }
    return false;
}

void Battle_Update(float dt)
{
    (void)dt;
    if (!active) {
        return;
    }
    const Uint64 now = SDL_GetTicks();
    if (state == S_RESOLVE && now >= timer) {
        after_action();
        if (state == S_END) {
            timer = now + 600;
        }
    } else if (state == S_ENEMY_WAIT && now >= timer) {
        enemy_act();
    }
    popups.erase(std::remove_if(popups.begin(), popups.end(), [now](const Popup &p) { return now - p.t0 > 1000; }),
                 popups.end());
    impacts.erase(std::remove_if(impacts.begin(), impacts.end(),
                                 [now](const Impact &i) { return (now - i.t0) / 1000.0f > IMPACT_DUR; }),
                  impacts.end());
}

/* -------------------------------------------------------------------------------- drawing */

/* Laid out like FNaF World: the boss on the left facing right, the brother's party on the
   right facing left, the attacks as buttons in the middle, the party's health top right. */

static SDL_Renderer *R = nullptr;
static float S = 1.0f;  /* screen pixels per layout pixel (layout is 960x540) */
static float OX = 0.0f; /* left edge of the layout on screen */
static float OY = 0.0f;

static void col(SDL_Color c, Uint8 a = 255) { SDL_SetRenderDrawColor(R, c.r, c.g, c.b, a); }

static void rect(float x, float y, float w, float h, SDL_Color c, bool fill = true, Uint8 a = 255)
{
    const SDL_FRect r{OX + x * S, OY + y * S, w * S, h * S};
    col(c, a);
    if (fill) {
        SDL_RenderFillRect(R, &r);
    } else {
        SDL_RenderRect(R, &r);
    }
}

static float text_scale(float scale) { return SDL_max(1.0f, SDL_roundf(scale * S)); }
static float text_w(const std::string &s, float scale) { return (float)s.size() * 8.0f * text_scale(scale) / S; }

static void text(float x, float y, const std::string &s, SDL_Color c = WHITE, float scale = 1.0f, Uint8 a = 255)
{
    const float k = text_scale(scale);
    col(c, a);
    SDL_SetRenderScale(R, k, k);
    SDL_RenderDebugText(R, (OX + x * S) / k, (OY + y * S) / k, s.c_str());
    SDL_SetRenderScale(R, 1.0f, 1.0f);
}

/* Text with a dark outline, readable over the scenery. */
static void text_outlined(float x, float y, const std::string &s, SDL_Color c, float scale, Uint8 a = 255)
{
    const float o = text_scale(scale) / S;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx || dy) {
                text(x + dx * o, y + dy * o, s, {10, 10, 14, 255}, scale, a);
            }
        }
    }
    text(x, y, s, c, scale, a);
}

static void fill_ellipse(float cx, float cy, float rx, float ry, SDL_Color c, Uint8 a = 255)
{
    const int n = 28;
    SDL_Vertex v[n + 1];
    const SDL_FColor fc{c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, a / 255.0f};
    for (int k = 0; k < n; ++k) {
        const float t = (float)k / n * 2.0f * SDL_PI_F;
        v[k] = SDL_Vertex{{OX + (cx + SDL_cosf(t) * rx) * S, OY + (cy + SDL_sinf(t) * ry) * S}, fc, {0, 0}};
    }
    v[n] = SDL_Vertex{{OX + cx * S, OY + cy * S}, fc, {0, 0}};
    int idx[n * 3];
    for (int k = 0; k < n; ++k) {
        idx[k * 3] = n;
        idx[k * 3 + 1] = k;
        idx[k * 3 + 2] = (k + 1) % n;
    }
    SDL_RenderGeometry(R, nullptr, v, n + 1, idx, n * 3);
}

/* A rounded button: a coloured cap on the left and a glossy body. */
static void pill(float x, float y, float w, float h, SDL_Color body, SDL_Color cap, Uint8 a = 255)
{
    const float r = h * 0.5f;
    const SDL_Color dark{(Uint8)(body.r * 0.55f), (Uint8)(body.g * 0.55f), (Uint8)(body.b * 0.6f), 255};
    fill_ellipse(x + w - r, y + r, r, r, dark, a);
    rect(x + r, y, w - 2 * r, h, dark, true, a);
    rect(x + r, y + 2, w - 2 * r, h * 0.5f - 2, body, true, a);
    fill_ellipse(x + w - r, y + r * 0.85f, r * 0.8f, r * 0.7f, body, a);
    fill_ellipse(x + r, y + r, r, r, cap, a);
    rect(x + r, y, r * 0.6f, h, cap, true, a);
    rect(x + r * 0.5f, y + 3, w - r * 1.2f, 2, {255, 255, 255, 255}, true, (Uint8)(a * 0.35f));
}

static void hp_box(float x, float y, float w, float h, float frac, const std::string &label)
{
    rect(x - 2, y - 2, w + 4, h + 4, {240, 240, 240, 255});
    rect(x, y, w, h, {40, 6, 10, 255});
    rect(x, y, w * SDL_clamp(frac, 0.0f, 1.0f), h, {225, 20, 30, 255});
    rect(x, y, w * SDL_clamp(frac, 0.0f, 1.0f), h * 0.35f, {255, 90, 90, 255});
    text_outlined(x + w - text_w(label, 2.0f) - 6, y + (h - 8.0f * text_scale(2.0f) / S) * 0.5f, label, WHITE, 2.0f);
}

static void diamond(float cx, float cy, float r, SDL_Color c, bool fill)
{
    col(c);
    cx = OX + cx * S;
    cy = OY + cy * S;
    r *= S;
    if (fill) {
        for (int dy = -(int)r; dy <= (int)r; ++dy) {
            const float w = r - SDL_fabsf((float)dy);
            SDL_RenderLine(R, cx - w, cy + dy, cx + w, cy + dy);
        }
    } else {
        SDL_RenderLine(R, cx, cy - r, cx + r, cy);
        SDL_RenderLine(R, cx + r, cy, cx, cy + r);
        SDL_RenderLine(R, cx, cy + r, cx - r, cy);
        SDL_RenderLine(R, cx - r, cy, cx, cy - r);
    }
}

static SDL_Texture *load_icon(const char *file)
{
    char *path = nullptr;
    SDL_asprintf(&path, "%sassets/ui/%s", Asset_Root(), file);
    SDL_Surface *s = path ? SDL_LoadPNG(path) : nullptr;
    SDL_free(path);
    if (!s) {
        return nullptr;
    }
    SDL_Texture *t = SDL_CreateTextureFromSurface(R, s);
    SDL_DestroySurface(s);
    return t;
}

/* The press turn icons, centred at the top: full ones, then the blinking halves. */
static void draw_icons(void)
{
    if (icon_renderer != R) {
        icon_full = load_icon("turno_lleno.png");
        icon_half = load_icon("turno_medio.png");
        icon_renderer = R;
    }
    const bool blink_on = (SDL_GetTicks() / 300) % 2 == 0;
    const float size = 30.0f;
    const float gap = 36.0f;
    const int n = icons.total();
    float x = 480.0f - (float)(n - 1) * gap * 0.5f;
    const float cy = 30.0f;
    for (int i = 0; i < n; ++i, x += gap) {
        const bool half = i >= icons.full;
        if (half && !blink_on) {
            continue;
        }
        SDL_Texture *tex = half ? icon_half : icon_full;
        if (tex) {
            const SDL_FRect dst{OX + (x - size / 2) * S, OY + (cy - size / 2) * S, size * S, size * S};
            SDL_RenderTexture(R, tex, nullptr, &dst);
        } else {
            diamond(x, cy, 13, half ? YELLOW : (side == 0 ? CYAN : RED), true);
            diamond(x, cy, 13, WHITE, false);
        }
    }
    const std::string who = side == 0 ? "TU TURNO" : "TURNO ENEMIGO";
    text_outlined(480 - text_w(who, 1.0f) * 0.5f, 52, who, side == 0 ? CYAN : RED, 1.0f);
}

/* Where everyone stands. */
static void foe_spot(size_t i, float *x, float *feet, float *h)
{
    const float big = foes.size() == 1 ? 1.0f : 0.8f;
    *x = 210.0f + (float)(i % 2) * 120.0f;
    *feet = 455.0f - (float)(i / 2) * 70.0f - (float)(i % 2) * 40.0f;
    *h = 300.0f * big;
}

static void hero_spot(float *x, float *feet, float *h)
{
    *x = 790.0f;
    *feet = 470.0f;
    *h = 235.0f;
}

static void popup_anchor(const Unit *u, float *x, float *y)
{
    float sx, feet, h;
    if (u == &hero) {
        hero_spot(&sx, &feet, &h);
        *x = sx;
        *y = feet - h;
        return;
    }
    for (size_t i = 0; i < foes.size(); ++i) {
        if (&foes[i] == u) {
            foe_spot(i, &sx, &feet, &h);
            *x = sx;
            *y = feet - h;
            return;
        }
    }
    *x = 480;
    *y = 200;
}

/* A field with clouds of darker grass and a soft sky, FNaF World style. */
static void draw_scenery(void)
{
    for (int i = 0; i < 20; ++i) {
        const float t = (float)i / 19.0f;
        rect(0, t * 190.0f, 960, 10.5f, {(Uint8)(30 + 40 * t), (Uint8)(70 + 60 * t), (Uint8)(55 + 25 * t), 255});
    }
    for (int i = 0; i < 9; ++i) {
        fill_ellipse(60.0f + i * 115.0f, 175.0f - (i % 3) * 12.0f, 70.0f, 55.0f, {22, 70, 34, 255});
        fill_ellipse(60.0f + i * 115.0f, 160.0f - (i % 3) * 12.0f, 40.0f, 60.0f, {28, 86, 40, 255});
    }
    rect(0, 190, 960, 350, {46, 140, 52, 255});
    Uint32 seed = 1234567;
    for (int i = 0; i < 60; ++i) {
        seed = seed * 1103515245u + 12345u;
        const float x = (float)(seed % 960u);
        seed = seed * 1103515245u + 12345u;
        const float y = 200.0f + (float)(seed % 330u);
        const float r = 20.0f + (float)((seed >> 8) % 40u);
        fill_ellipse(x, y, r * 1.8f, r * 0.55f, (seed >> 3) % 2 ? SDL_Color{38, 120, 44, 255} : SDL_Color{58, 158, 60, 255});
    }
    for (int i = 0; i < 10; ++i) {
        const float t = (float)i / 9.0f;
        rect(0, 470.0f + t * 70.0f, 960, 8, {0, 0, 0, 255}, true, (Uint8)(60.0f * t));
    }
}

/* How far a unit has lunged right now, in layout pixels (positive = toward the enemy side). */
static float lunge_offset(const Unit *u)
{
    if (u != g_actor || !g_actor_lunge) {
        return 0.0f;
    }
    const float p = (float)(SDL_GetTicks() - g_actor_t0) / 1000.0f / LUNGE_DUR;
    if (p < 0.0f || p > 1.0f) {
        return 0.0f;
    }
    const float reach = SDL_sinf(p * SDL_PI_F) * 70.0f;    /* out and back */
    return u == &hero ? -reach : reach;                    /* the hero (right) lunges left */
}

/* A FNaF World style burst over a struck unit: an expanding ring and a few spokes. */
static void draw_impact(const Impact &imp)
{
    float x, y;
    popup_anchor(imp.unit, &x, &y);
    y += 70.0f; /* around the chest */
    const float p = (float)(SDL_GetTicks() - imp.t0) / 1000.0f / IMPACT_DUR;
    if (p < 0.0f || p > 1.0f) {
        return;
    }
    const Uint8 a = (Uint8)(255.0f * (1.0f - p));
    const float r = 10.0f + p * 46.0f;
    for (int ring = 0; ring < 2; ++ring) {
        const float rr = r - ring * 8.0f;
        if (rr <= 0.0f) {
            continue;
        }
        const int n = 20;
        SDL_FPoint prev{};
        for (int k = 0; k <= n; ++k) {
            const float ang = (float)k / n * 2.0f * SDL_PI_F;
            SDL_FPoint pt{OX + (x + SDL_cosf(ang) * rr) * S, OY + (y + SDL_sinf(ang) * rr * 0.9f) * S};
            if (k > 0) {
                col(imp.color, (Uint8)(a * (ring ? 0.5f : 1.0f)));
                SDL_RenderLine(R, prev.x, prev.y, pt.x, pt.y);
            }
            prev = pt;
        }
    }
    col({255, 255, 255, 255}, a);
    for (int k = 0; k < 6; ++k) {
        const float ang = (float)k / 6.0f * 2.0f * SDL_PI_F + p * 1.5f;
        const float r0 = r * 0.4f, r1 = r * 0.95f;
        SDL_RenderLine(R, OX + (x + SDL_cosf(ang) * r0) * S, OY + (y + SDL_sinf(ang) * r0 * 0.9f) * S,
                       OX + (x + SDL_cosf(ang) * r1) * S, OY + (y + SDL_sinf(ang) * r1 * 0.9f) * S);
    }
}

void Battle_Render(SDL_Renderer *renderer, int w, int h, BattleDrawFn draw)
{
    R = renderer;
    S = SDL_min((float)w / 960.0f, (float)h / 540.0f);
    OX = ((float)w - 960.0f * S) * 0.5f;
    OY = ((float)h - 540.0f * S) * 0.5f;
    const Uint64 now = SDL_GetTicks();
    const float t = (float)(now - start_ticks) / 1000.0f;
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(R, 0, 0, 0, 255);
    SDL_RenderClear(R);
    draw_scenery();

    /* The boss (and whoever is with him), on the left. */
    for (size_t i = foes.size(); i-- > 0;) {
        const Unit &f = foes[i];
        if (!f.alive()) {
            continue;
        }
        float fx, feet, fh;
        foe_spot(i, &fx, &feet, &fh);
        fx += now < f.shake_until ? SDL_sinf((float)now * 0.06f) * 8.0f : 0.0f;
        fx += lunge_offset(&f);
        fill_ellipse(fx, feet, fh * 0.28f, fh * 0.06f, {0, 0, 0, 255}, 90);
        if (draw) {
            draw(f.sprite, OX + fx * S, OY + feet * S, fh * S, true, t, now < f.flash_until ? 110 : 255);
        }
    }

    /* The brother, on the right. */
    {
        float hx, feet, hh;
        hero_spot(&hx, &feet, &hh);
        hx += now < hero.shake_until ? SDL_sinf((float)now * 0.06f) * 6.0f : 0.0f;
        hx += lunge_offset(&hero);
        fill_ellipse(hx, feet, hh * 0.3f, hh * 0.07f, {0, 0, 0, 255}, 90);
        if (side == 0 && state != S_END) {
            fill_ellipse(hx, feet, hh * 0.42f, hh * 0.1f, {255, 255, 255, 255}, 70);
        }
        if (draw) {
            draw(hero.sprite, OX + hx * S, OY + feet * S, hh * S, false, t, now < hero.flash_until ? 110 : 255);
        }
    }

    /* Names: the boss top left (with what you've learnt about him), the party's health top right. */
    {
        float ly = 16.0f;
        for (const Unit &f : foes) {
            if (!f.alive()) {
                continue;
            }
            text_outlined(18, ly, f.name, WHITE, 3.0f);
            ly += 8.0f * text_scale(3.0f) / S + 6.0f;
            rect(18, ly, 200, 6, {30, 10, 10, 255});
            rect(18, ly, 200.0f * (float)f.hp / (float)f.max_hp, 6, {225, 30, 30, 255});
            ly += 12.0f;
            for (int e = 0; e < ELEMENTS; ++e) {
                if (!f.known[e] || f.aff[e] == A_NEUTRAL) {
                    continue;
                }
                const std::string line = std::string(ELEM_NAME[e]) + ": " + AFF_NAME[f.aff[e]];
                text_outlined(20, ly, line, f.aff[e] == A_WEAK ? YELLOW : CYAN, 1.0f);
                ly += 12.0f;
            }
            ly += 8.0f;
        }
        hp_box(790, 12, 160, 26, (float)hero.hp / (float)hero.max_hp, std::to_string(hero.hp));
        rect(790, 42, 160, 5, {10, 20, 50, 255});
        rect(790, 42, hero.max_mp > 0 ? 160.0f * hero.mp / hero.max_mp : 0.0f, 5, {80, 150, 255, 255});
        text_outlined(950 - text_w("MP " + std::to_string(hero.mp), 1.0f), 50, "MP " + std::to_string(hero.mp),
                      {170, 200, 255, 255}, 1.0f);
    }

    draw_icons();

    /* The attacks, as buttons between the two sides. */
    if (side == 0 && (state == S_SKILLS || state == S_TARGET)) {
        const int count = (int)hero.skills.size();
        const float bw = 240.0f, bh = 34.0f, gap = 40.0f;
        const float cx = 480.0f;
        const float by = 300.0f - gap * (float)count * 0.5f;
        for (int i = 0; i < count; ++i) {
            const Skill *s = hero.skills[i];
            const bool sel = i == skill_sel;
            const bool usable = hero.mp >= s->mp;
            const Uint8 a = state == S_TARGET && !sel ? 140 : 255;
            const SDL_Color body = !usable ? SDL_Color{110, 110, 120, 255}
                                   : sel   ? SDL_Color{165, 205, 230, 255}
                                           : SDL_Color{100, 135, 160, 255};
            const SDL_Color cap = sel ? SDL_Color{255, 200, 50, 255} : SDL_Color{215, 35, 55, 255};
            const float grow = sel ? 26.0f : 0.0f;
            const float x = cx - (bw + grow) * 0.5f;
            const float y = by + (float)i * gap - (sel ? 2.0f : 0.0f);
            pill(x, y, bw + grow, bh, body, cap, a);
            const float th = 8.0f * text_scale(2.0f) / S;
            text_outlined(cx - text_w(s->name, 2.0f) * 0.5f + 8, y + (bh - th) * 0.5f, s->name,
                          usable ? WHITE : SDL_Color{190, 190, 190, 255}, 2.0f, a);
            if (s->mp > 0) {
                const std::string mp = std::to_string(s->mp);
                text_outlined(x + bw + grow - 20 - text_w(mp, 1.0f), y + bh - 11, mp, {170, 210, 255, 255}, 1.0f, a);
            }
        }
    }

    /* Choosing whom to hit: an arrow over him. */
    if (state == S_TARGET && chosen) {
        const std::vector<Unit *> cands = candidates();
        for (size_t i = 0; i < foes.size(); ++i) {
            if (cands.empty() || !foes[i].alive() || cands[SDL_min((size_t)target_sel, cands.size() - 1)] != &foes[i]) {
                continue;
            }
            float fx, feet, fh;
            foe_spot(i, &fx, &feet, &fh);
            const float bob = SDL_sinf((float)now * 0.008f) * 6.0f;
            text_outlined(fx - text_w("v", 3.0f) * 0.5f, feet - fh - 40 + bob, "v", YELLOW, 3.0f);
            fill_ellipse(fx, feet, fh * 0.34f, fh * 0.08f, {255, 220, 80, 255}, 80);
        }
    }

    /* What's happening, bottom left; what the selected attack does, bottom centre. */
    {
        float ly = 540.0f - 14.0f - 13.0f * (float)SDL_min((size_t)3, log_lines.size());
        const size_t from = log_lines.size() > 3 ? log_lines.size() - 3 : 0;
        for (size_t i = from; i < log_lines.size(); ++i) {
            text_outlined(12, ly, log_lines[i], WHITE, 1.0f);
            ly += 13.0f;
        }
        std::string hint;
        if (side == 0 && state == S_SKILLS) {
            hint = hero.skills[skill_sel]->desc;
        } else if (state == S_TARGET && chosen) {
            hint = std::string("Elige objetivo: ") + chosen->name;
        }
        if (!hint.empty()) {
            text_outlined(480 - text_w(hint, 1.5f) * 0.5f, 512, hint, {255, 240, 200, 255}, 1.5f);
        }
    }

    for (const Impact &imp : impacts) {
        draw_impact(imp);
    }

    for (const Popup &p : popups) {
        const float pt = (float)(now - p.t0) / 1000.0f;
        float px, py;
        popup_anchor(p.unit, &px, &py);
        text_outlined(px - text_w(p.text, 3.0f) * 0.5f, py - 10 - 45 * pt, p.text, p.color, 3.0f,
                      (Uint8)(255 * (1.0f - pt * pt)));
    }

    if (state == S_END) {
        rect(0, 0, 960, 540, {0, 0, 0, 255}, true, 150);
        const std::string title = won ? "HAS SOBREVIVIDO" : "ESTAS MUERTISIMO";
        text_outlined(480 - text_w(title, 5.0f) * 0.5f, 210, title, won ? YELLOW : RED, 5.0f);
        const std::string sub = won ? "ENTER para continuar" : "ENTER para hacernos los locos con tu muerte";
        text_outlined(480 - text_w(sub, 2.0f) * 0.5f, 290, sub, WHITE, 2.0f);
    }

    /* Flash in from white when the fight starts. */
    const float intro = (float)(now - start_ticks) / 450.0f;
    if (intro < 1.0f) {
        SDL_SetRenderDrawColor(R, 255, 255, 255, (Uint8)(255.0f * (1.0f - intro)));
        const SDL_FRect all{0, 0, (float)w, (float)h};
        SDL_RenderFillRect(R, &all);
    }
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
}

