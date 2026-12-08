// Pause / resume whatever is playing (Spotify, browsers, Media Player...)
// through the Windows global media session API.
#pragma once

void PauseMediaIfPlaying();  // remembers whether it paused something
void ResumeMediaIfWePaused();
