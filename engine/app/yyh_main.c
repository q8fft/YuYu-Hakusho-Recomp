/* yyh_main.c - the program with the game's logic linked in (development; the one given away: yyh_open.c). Holds no game
 * data. */
#include "game.h"
#include "game_rt.h"
#include "yyh_app.h"

int main(int argc, char **argv) { game_set_logic(&game_logic); return yyh_run(argc, argv, NULL); }
