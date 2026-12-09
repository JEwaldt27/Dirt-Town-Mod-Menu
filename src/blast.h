#pragma once

// Drilling and dynamite: the site's rock.toml [belt] and [blast] figures, changed while you play.
bool BlastInit();
void BlastOnTick(void* state);   // the game's thread
void BlastUI();                  // the Blasting section of the World tab
