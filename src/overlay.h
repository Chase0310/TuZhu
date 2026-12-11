#pragma once

#include "localization.h"

#include <windows.h>

bool StartOverlay(HWND owner, imglable::Language uiLanguage, imglable::Language annotationLanguage);
bool OverlayActive();
void CancelOverlay();
bool HandleOverlayMessage(MSG& message);
