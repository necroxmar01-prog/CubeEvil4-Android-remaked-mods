// Mods from one device to the other while two players are connected (DevJunior, 24.12.2026: "la opción de pasar mods, y que
// seleccione los que yo quiera, y también en la partida se descarguen los que yo vaya a poner al otro que no los tenga").
//
// Each player chooses in the app which of his packs he shares; only those are ever offered or read. The other device is told
// their names and sizes, compares them with its own packs (the same files of the same sizes: it has them) and asks its player
// whether to take the missing ones. Only after his yes are they fetched, piece by piece at a limited speed, into a hidden
// folder; once every file is whole (size and fingerprint) the pack appears among the mods, switched off.
//
// What comes in is not trusted: names and paths are checked (no way out of the pack's own new folder, nothing hidden, no
// overwriting), counts and sizes limited, room on the device checked first.
#ifndef RE4_NET_MODS_H
#define RE4_NET_MODS_H

#include <string>

struct Re4NetLink;
struct Re4NetMods;

// mods: the folder of the packs. Its own thread; ends with the link.
Re4NetMods* re4_net_mods_open(Re4NetLink* l, const char* mods);

// "mods:share\n<pack>\n<pack>..." the packs shared from now on (kept for later links); "mods:yes", "mods:no" the answer to the
// other one's; "mods:state": "<phase>\t<bytes done>\t<bytes>" and a line "<pack>\t<bytes>" for each missing one. false: no command.
enum { kModsNothing = 0, kModsAsk = 1, kModsLoading = 2, kModsDone = 3, kModsFailed = 4, kModsNoRoom = 5, kModsSending = 6 };
bool re4_net_mods_command(Re4NetMods* m, const char* text, std::string* answer);
// the app's: the link it plays over (0 none), and a command's answer as text; 0: `text` is none of these commands
void re4_net_mods_link(Re4NetLink* l);
extern "C" int re4_net_mods_text(const char* text, char* out, int size);
unsigned re4_net_mods_arrived(void);  // counts the packs that came in

#endif
