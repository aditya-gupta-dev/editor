#pragma once
// Desktop light/dark preference, and forcing one scheme for this process.
//
// The preference reaches GTK through GtkSettings (from the settings portal on
// Wayland). Forcing overrides the interface color scheme and, for themes that
// ship as "Name" + "Name-dark", the theme name; following the desktop again
// resets both.
//
// Standalone: depends only on GTK.

namespace color_scheme {

void capture();             // record the desktop's current values; call before force()
int desktop_preference();   // 1 dark, 0 light, -1 no preference
void force(int mode);       // -1 follow the desktop, 0 light, 1 dark
bool applying();            // true while force() is changing GtkSettings

}  // namespace color_scheme
