#pragma once
#include "FreeRTOS.h"
#include <cassert>
struct StaticSemaphore_t {int owner=-1; unsigned depth=0;};
using SemaphoreHandle_t=StaticSemaphore_t *;
extern int taskId;
inline unsigned lockTakes=0;
// Returns true while another task holds a non-recursive mutex. It gives it back to one
// that waits for ever, but not in time for any limit.
inline bool (*heldElsewhere)()=nullptr;
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutexStatic(StaticSemaphore_t *p){return p;}
inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *p){return p;}
inline int xSemaphoreTakeRecursive(SemaphoreHandle_t m,TickType_t wait){
    if(m->owner!=-1 && m->owner!=taskId){assert(wait!=portMAX_DELAY);return 0;}
    m->owner=taskId;++m->depth;++lockTakes;return pdTRUE;
}
inline int xSemaphoreGiveRecursive(SemaphoreHandle_t m){assert(m->owner==taskId && m->depth);if(--m->depth==0)m->owner=-1;return pdTRUE;}
inline int xSemaphoreTake(SemaphoreHandle_t m,TickType_t wait){assert(m->owner!=taskId);if(heldElsewhere && heldElsewhere() && wait!=portMAX_DELAY)return 0;return xSemaphoreTakeRecursive(m,wait);}
inline int xSemaphoreGive(SemaphoreHandle_t m){return xSemaphoreGiveRecursive(m);}
