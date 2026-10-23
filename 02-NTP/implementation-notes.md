# Implementation Notes

Eric Makosch | erm327 | 02-NTP

I finished the student TODO functions in ntp-client.c without changing the provided networking code or header. I started by converting system time into NTP timestamps, then worked through byte order, building the request, and calculating offset and delay. The display functions use those pieces to print the packet information and results. One thing worth pointing out is that this client only measures the clock difference. It doesn't actually change my computer's time.

A lot of the work came down to making sure I was using the right field names and converting multi-byte values in the right direction. I used AI assistance to review the code, catch some naming mistakes, and understand why the response's originate timestamp needs to match the timestamp saved from the request. I also turned off a debug print that happened after T1 was recorded because it could add time before the packet was sent. Along with that, I added checks for negative delays and timestamps going backward, and fixed a label that called the request's transmit time T3 when it should have been T1.

The code compiled with GCC using -Wall -Wextra, with no warnings. For testing, I checked byte order, used known values to test timestamp conversions and timing calculations, and made sure invalid timing inputs were rejected. I ran the client myself and also had the agent run tests through WSL on my computer. The successful requests to AWS, Google, and pool.ntp.org are saved in ntp-test-results.txt, though some other requests timed out. Their offsets were pretty different, so I wouldn't use those results alone to say the computer stayed synchronized the whole time or to decide which clock changed between tests.
