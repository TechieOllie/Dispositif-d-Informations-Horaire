#pragma once

// Polls the four active-low buttons (internal pull-ups) and posts
// APP_EVENT_UP/DOWN/SELECT/BACK on each debounced press.
void buttons_start(void);
