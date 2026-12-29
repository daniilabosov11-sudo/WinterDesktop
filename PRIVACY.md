# WinterDesktop privacy

WinterDesktop runs locally. It has no analytics, network client or automatic updater.

The overlay uses mouse movement, button events and modifier key states for interactions. It reads window geometry and taskbar control classes and positions for snow placement. It checks local Windhawk settings when detecting the taskbar layout.

With AudioReactive enabled, Windows audio loopback samples are processed in memory to detect bass and loud transients. No microphone input is requested. Set AudioReactive=false in config.ini and select Reload Config to disable this feature.

WinterDesktop does not save or transmit audio, cursor history or window information. It creates config.ini beside the executable to store preferences.
