// =============================================================================
//  webconfig.h — Wi-Fi SoftAP setup portal.
//
//  Press the on-board BOOT button (GPIO0) during normal operation to toggle a
//  Wi-Fi access point + web page where ALL settings — including sensor scanning
//  and assignment — can be managed from a phone/laptop. This is the fallback
//  for boards whose resistive touch panel isn't working.
//
//  AP:   SSID "NX-TPMS-Setup", password "tpms1234", page at http://192.168.4.1
// =============================================================================
#pragma once

void webBegin();      // configure the BOOT button (call once in setup)
void webTick();       // poll the button + service the web server (call in loop)
bool webActive();     // true once the AP portal is running (stays up until reboot)
bool webShowingInfo();// true while the full-screen AP info page is being shown
