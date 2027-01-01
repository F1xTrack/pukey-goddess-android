#include "pk_maingame.h"
#include "pk_trick.h"
#include "pk_trophy.h"
#include "pk_uprops.h"
#include "pk_zen.h"

void pkt_coin_open(PkMainGame *m, int speed_pct) { (void)m; (void)speed_pct; }
int pkt_coin_tick(PkMainGame *m, float dt, int confirm) { (void)m; (void)dt; (void)confirm; return 0; }
void pkt_coin_result(PkMainGame *m, int front) { (void)m; (void)front; }
void pkt_coin_close(PkMainGame *m) { (void)m; }

int pk_maingame_find_skill(const PkMainGame *m, int skill_id) { (void)m; (void)skill_id; return -1; }
int pk_maingame_add_card(PkMainGame *m, int skill_id) { (void)m; (void)skill_id; return -1; }

int pkmg_rand(PkMainGame *m) { (void)m; return 0; }
int pkmg_rand_range(PkMainGame *m, int a, int b) { (void)m; return a; }
const char *pkmg_soft(const PkZenPackage *z, const uint8_t *d, char *out, size_t cap) { (void)z; (void)d; if (out && cap) out[0]=0; return out; }
int pkmg_int(const PkPropVal *v, int n, const char *name, int def) { (void)v; (void)n; (void)name; return def; }
int pkmg_bool(const PkPropVal *v, int n, const char *name, int def) { (void)v; (void)n; (void)name; return def; }
void pkmg_se(PkMainGame *m, const char *name) { (void)m; (void)name; }
int pkmg_can_use(const PkMainGame *m, const PkHandCard *hc, int *reason) { (void)m; (void)hc; if (reason) *reason=0; return 1; }
void pkmg_refresh_limits(PkMainGame *m) { (void)m; }
int pkmg_drink_unlocked(const PkMainGame *m, int drink_id) { (void)m; (void)drink_id; return 0; }

void pk_trophy_hand_card(int skill_id) { (void)skill_id; }
int pk_trophy_unlock(int id) { (void)id; return 0; }
void pk_trophy_drink(int drink_id) { (void)drink_id; }

/* PkChobi stubs */
#include "pk_chobi.h"
int pk_chobi_fam_anim_tag(PkChobi *c, const char *tag) { (void)c; (void)tag; return 0; }
void pk_chobi_player_anim_hide(PkChobi *c) { (void)c; }
int pk_chobi_player_anim_ex(PkChobi *c, const char *arr, int loop, int max_frame, int auto_remove,
                             int use_reverse, float off_x, float off_y, float rev_x, float rev_y) { (void)c;(void)arr;(void)loop;(void)max_frame;(void)auto_remove;(void)use_reverse;(void)off_x;(void)off_y;(void)rev_x;(void)rev_y; return 0; }
void pk_chobi_player_anim_fade_in(PkChobi *c) { (void)c; }
int pk_chobi_player_anim_done(const PkChobi *c) { (void)c; return 1; }
int pk_chobi_run(PkChobi *c, const char *s) { (void)c; (void)s; return 0; }
void pk_chobi_stop_bgm(PkChobi *c, float f) { (void)c; (void)f; }