/* update.h - wireless firmware updates for BIMO over TCP PORT_UPDATE (5836).
 * Clients: tools/bimo-update.py (any machine with python3) and the deck. */
#ifndef BIMO_UPDATE_H
#define BIMO_UPDATE_H
void update_init(void);           /* start the listener; refuses everything while cfg update_key is empty */
#endif
