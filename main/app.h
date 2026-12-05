#pragma once

typedef enum {
    APP_EVENT_SELECT,
} app_event_t;

// Hand an input to the UI task. Safe from any task (not from ISRs).
void app_post(app_event_t event);

// Starts everything, then runs the UI state machine. Never returns.
void app_run(void);
