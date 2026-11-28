#ifndef NEXT_STATE_H
#define NEXT_STATE_H

#include <stdint.h>

enum NextStateOperation { NEXT_SAVE, NEXT_RESTORE, NEXT_CAPTURE_START, NEXT_RESTART,
    NEXT_SAVE_UNDO, NEXT_RESTORE_UNDO, NEXT_HAS_UNDO, NEXT_DISCARD_UNDO };
uint32_t next_state_transfer(uint32_t argument, uint8_t operation);

#endif
