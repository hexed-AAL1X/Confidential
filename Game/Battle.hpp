#pragma once
#include <SDL3/SDL.h>

#include <string>
#include <vector>

/*
 * Turn-based fights with the Press Turn rules of Shin Megami Tensei III (from the press
 * turn demo our teammate wrote): each side gets one icon per member standing; hitting a
 * weakness or landing a critical costs half an icon, passing costs half, missing costs
 * two, and a hit that's nullified, reflected or absorbed loses every icon left.
 *
 * The game starts a fight when the brother runs into a hostile NPC and hands over who's in
 * it; the fight runs on its own screen until it's won or lost.
 */

struct BattleHero {
    std::string name;
    int sprite; /* caller's sprite id */
    float hp;
    float max_hp;
    int mp;
    int max_mp;
};

struct BattleFoe {
    std::string type; /* NPC pack, picks the enemy's stats ("guardia", "epstein"...) */
    int sprite;
};

/* Draws a character's idle animation with its feet at (cx, feet_y), `height` pixels tall,
   facing right (the bosses, on the left) or left (the brother, on the right); `alpha`
   fades it. */
using BattleDrawFn = void (*)(int sprite, float cx, float feet_y, float height, bool faces_right, float t, Uint8 alpha);

enum BattleResult {
    BATTLE_ONGOING,
    BATTLE_WON,
    BATTLE_LOST
};

void Battle_Start(const BattleHero &hero, const std::vector<BattleFoe> &foes);
bool Battle_Active(void);
/* True when the player asks for the pause menu (ESC with nothing to back out of). */
bool Battle_Event(const SDL_Event *event);
void Battle_Update(float dt);
void Battle_Render(SDL_Renderer *renderer, int w, int h, BattleDrawFn draw);
/* Set once the end screen is dismissed; the fight is over then. */
BattleResult Battle_Result(void);
float Battle_HeroHP(void);
int Battle_HeroMP(void);
void Battle_Clear(void);
