#include "fault.h"

/* Keep boot and ordinary gameplay startup independent from the console crash UI. */
void Fault_Init(void) {
}

void Fault_SetFrameBuffer(void* frameBuffer, u16 width, u16 height) {
    (void)frameBuffer;
    (void)width;
    (void)height;
}

void Fault_WaitForInput(void) {
}
