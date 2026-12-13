#pragma once

// Game-side hooks: finds the per-tick update in dirttown.exe and the balance offset,
// then hooks the tick so money changes are applied on the game's own thread.
bool GameInit();

struct GameStatus {
    bool hooked;        // tick function found and hooked
    bool in_site;       // a tick ran recently (you are on a site)
    double balance;     // last balance seen by the tick
    double earned;      // last "total earned" seen by the tick
    int tick;
};
GameStatus GameGetStatus();
// The site's tick counter offset, read from the tick function (0: not found).
unsigned GameTickOffset();

// Queue money to add; applied at the start of the next game tick.
void GameAddMoney(double amount);
// Queue money to remove. With floor_at_zero the balance stops at $0 instead of going negative.
void GameRemoveMoney(double amount, bool floor_at_zero);
// Queue setting the balance to an exact value.
void GameSetMoney(double amount);
