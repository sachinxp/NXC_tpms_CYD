// =============================================================================
//  ui.h — Touch UI: dashboard, tyre detail, scan/pair, settings.
// =============================================================================
#pragma once

void uiBegin();    // draw the first screen
void uiTick();     // poll touch + redraw (call every loop iteration)
