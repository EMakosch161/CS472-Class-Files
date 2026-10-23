# NTP Protocol Design Investigation
##### Eric Makosch | erm327  | 02-NTP
## Investigation 1: Network Byte Order

### Implementation Context
I started with ntp_ts_to_net() and ntp_ts_to_host(), since I understood that they converted timestamps but was not entirely sure why both pieces of the timestamp needed it. I also wanted to know whether skipping a conversion would actually break anything.

#### Q1. Why convert both timestamp fields?
**What I asked:** Why do seconds and fraction both need htonl() and ntohl()? How does 0x12345678 look on my computer compared to what gets sent?

**What I learned from AI:**
I originally thought it might be enough to convert the timestamp as one big value. The issue is that seconds and fraction are separate 32-bit fields. For example, on a little-endian computer, 0x12345678 is stored as 78 56 34 12, while network byte order uses 12 34 56 78. The packet does not automatically change those bytes when it is sent. So each field has to be converted on its own. If I reversed all eight bytes together, I would also end up swapping where the seconds and fraction go.

#### Q2. What happens if orig_time is not converted?
**What I asked:** Would my client still work if I only converted the response's xmit_time? How would this affect validate_ntp_response()?

**What I learned from AI:**
This one made more sense once I looked at what validate_ntp_response() compares. The server takes the timestamp I sent and puts it in orig_time. My client then compares that with the original xmit_time saved in host order. If I forget to convert orig_time back, I could reject a perfectly valid response just because the byte order is different. Converting the server's xmit_time does not solve that, since it represents a different time. I had been thinking about byte order mostly in terms of calculations, but it matters for validating the response too.

#### Q3. Why are some fields left alone?
**What I asked:** Why do li_vn_mode, stratum, poll, and precision stay unchanged? Does packing bits make a difference, and would these functions work on a big-endian computer?

**What I learned from AI:**
The main difference is that these fields are only one byte each. There is nothing to rearrange, even with several bits packed into li_vn_mode. One thing I caught was that the AI called poll signed. I checked the header, and poll is actually uint8_t, while precision is int8_t. That does not change the byte-order answer, but I wanted the types to be right. I also learned that on a big-endian computer the conversion functions do not have to swap anything.

#### Q4. What would this look like in an actual test?
**What I asked:** Can we use my conversion functions to print the bytes before conversion, after converting to network order, and after converting back?

**What I learned from AI:**
To see this instead of just reading about it, I had the AI make byte-order-experiment.c with seconds = 0x12345678 and fraction = 0x11223344. We ran it using WSL on my computer and got this:

```text
Before conversion:
  seconds : 78 56 34 12
  fraction: 44 33 22 11
After ntp_ts_to_net():
  seconds : 12 34 56 78
  fraction: 11 22 33 44
After ntp_ts_to_host():
  seconds : 78 56 34 12
  fraction: 44 33 22 11
```

I could actually see each group of four bytes reverse when it changed to network order. The two fields did not trade places. Then converting back gave me the original layout again.

#### Q5. Does getting the original bytes back prove it works?
**What I asked:** Could two incorrect functions undo each other's mistakes? Why should I check the bytes in the middle of the test?

**What I learned from AI:**
At first I was treating getting the original bytes back as proof that the functions were correct. But if both functions did nothing, I would still get the original bytes back. Even reversing all eight bytes incorrectly and then reversing them again would pass that kind of test. The important part is checking what the bytes look like right after ntp_ts_to_net(), since those are the bytes meant for the network. They matched what I expected for these test values, although that obviously is not a test of every timestamp.

#### Q6. Why not send the timestamps as text?
**What I asked:** Would decimal text avoid these conversions? How would this change the size, precision, and ability to communicate with existing servers?

**What I learned from AI:**
I wondered if sending the numbers as text would avoid the whole byte-order problem. It could, assuming both ends agreed to read that format, and writing both integers exactly would not lose precision. The downside is size. Each 32-bit number might take 10 decimal digits, so with a separator the timestamp could take 21 bytes instead of 8. If I used that for all four timestamps and kept the remaining fields the same, the packet would be 100 bytes rather than 48. That is only one possible text format, but any version would need its own parsing rules. More importantly, a regular NTP server would not understand my changed packet.

### Design Rationale
I think the main reason for keeping the conversions is compatibility. Two computers might store the same number differently, so agreeing on network byte order makes sure they interpret the timestamp the same way. It also lets NTP keep using a compact binary packet. Using text is possible in a protocol designed for it, but it would take more room and would not work with existing NTP servers. 

### Implementation Insight
The experiment was probably the most useful part of this investigation because it made the byte order visible. I was not changing the actual seconds or fraction values, just how their bytes are arranged. I also realized that a round-trip test by itself can be misleading. I need to check the network-order bytes in the middle, and I need values in the same byte order when validate_ntp_response() compares them.

## Investigation 2: Four-Timestamp Algorithm

### Implementation Context
For the second investigation, I looked at calculate_ntp_offset(). I knew it used four timestamps, but I wanted a better understanding of why I could not just subtract my receive time from the server's time. I also looked at what happens when network delays are uneven and how much I can trust the results I got from real servers.

#### Q1. Why not just compare the server time with my receive time?

**What I asked:** Where do T1, T2, T3, and T4 come from in my code? Why is T3 minus T4 not enough to find the offset?

**What I learned from AI:**
I traced the four values back to the code: T1 is request->xmit_time, T2 is response->recv_time, T3 is response->xmit_time, and T4 is the local recv_time recorded after the response arrives. The server also copies T1 into orig_time, which is useful for validation. It cannot know T4, though, because that timestamp has to be recorded by my client.

The AI walked me through an example with the server clock 100 ms ahead, 20 ms of travel time each way, and 5 ms spent processing at the server. That gives T1 = 1000, T2 = 1120, T3 = 1125, and T4 = 1045 ms. If I just do T3 - T4, I get 80 ms instead of the actual 100 ms. Using the formulas in my code gives:

```text
offset = ((1120 - 1000) + (1125 - 1045)) / 2 = 100 ms
delay  = (1045 - 1000) - (1125 - 1120)       = 40 ms
```

What I had missed is that the offset calculation accounts for travel in both directions, assuming those times are equal. The delay calculation also removes the 5 ms spent at the server.

#### Q2. What if the two trips take different amounts of time?
**What I asked:** What changes if the outbound trip takes 35 ms and the return takes 5 ms, with the actual offset still at 100 ms?

**What I learned from AI:**
With 35 ms going out and only 5 ms coming back, the values change to T2 = 1135, T3 = 1140, and T4 = 1045 ms. The total delay still comes out to 40 ms, but now the calculated offset is 115 ms instead of 100 ms. So the estimate is 15 ms off, which is half the difference between the two travel times.

What surprised me was that the exact same timestamps could also mean the real offset is 115 ms and both trips took 20 ms. Looking at just one request and response, my client cannot tell which situation happened. It can figure out the combined delay, not the delay in each direction.

#### Q3. How does this compare to my actual results?
**What I asked:** Could unequal travel times explain the offsets from AWS, Google, and pool.ntp.org? What can I conclude when the runs happened at different times?

**What I learned from AI:**
I had the AI run my client against three servers in WSL, spacing the requests at least a minute apart. The output is saved in ntp-test-results.txt.

| Server | Local query time, October 22, 2026 | Stratum | Offset (ms) | Delay (ms) | Final dispersion (ms) |
|---|---|---:|---:|---:|---:|
| time.aws.com | 20:18:46 | 4 | -0.753 | 16.905 | 8.903 |
| time.google.com | 20:21:05 | 1 | -649.403 | 24.085 | 12.134 |
| pool.ntp.org | 20:22:18 | 2 | 105.555 | 13.416 | 9.974 |

I tried to see whether unequal travel times could explain these numbers. If the timestamps are accurate, travel times are nonnegative, and the clocks stay stable during each request, the error caused by unequal delays can be at most half of the measured delay. That works out to about 8.453 ms for AWS, 12.043 ms for Google, and 6.708 ms for the pool. AWS was close enough to zero that uneven travel times could explain its offset. Google and the pool were much farther from zero, so that alone would not explain their results.

I cannot really say from this which server was wrong, or even whether a server was the problem. I ran the requests at different times and did not check if my computer clock changed in between.

#### Q4. Why add the server's uncertainty?
**What I asked:** Why does final_dispersion include root delay and root dispersion instead of only half my measured delay? Does the printed value guarantee accuracy?

**What I learned from AI:**
I initially thought the uncertainty might just be half of the delay between my client and the server. But the server has its own delay and dispersion relative to its reference source, so my formula includes those too. For AWS, the calculation is:

```text
root dispersion + root delay / 2 + measured delay / 2
= 0.229 + 0.2215 + 8.4525
= 8.903 ms
```

I got 8.903 ms, the same value that shows up in the log. I would not treat that as a guarantee that the clock is accurate within 8.903 ms, though. It comes from a simplified calculation and the information reported by the server. It also does not tell me whether other servers agree. My client is only reporting these numbers; it is not actually adjusting the computer clock.

#### Q5. Why does it matter when I record T1 and T4?
**What I asked:** How could the debug print after T1 affect my results? Would my checks catch the operating system changing the clock during the exchange?

**What I learned from AI:**
T1 is taken inside build_ntp_request(), which happens before the packet is actually sent. I had not really considered that even a debug print between those steps adds time. For example, if that print took 10 ms, my measured delay would go up by 10 ms and the calculated offset would go up by 5 ms. We disabled that debug call, although there is still a short message before sending in the provided code. Delaying when T4 gets recorded can cause a similar issue on the receiving side.

I do have checks for T4 < T1, T3 < T2, and negative delay. Those catch some cases where the timing is clearly impossible, but they do not detect every clock adjustment. A small backward change could still leave T4 later than T1 and get through the checks, even though the measured offset would be affected. So passing validation does not automatically mean the timing was reliable.

#### Q6. Would averaging more servers fix this?
**What I asked:** Would taking the average of my three offsets improve accuracy? What else would I need to check?

**What I learned from AI:**
The average of my three offsets is -181.534 ms. I first thought averaging might make the answer more reliable, but I do not have a reason to think that number is any closer to the real offset. The requests were taken at different times, and the errors might not cancel each other out. The servers might even depend on some of the same network paths or reference sources.

If I wanted to investigate that further, I would alternate between the servers, collect more samples, and check for changes to my local clock. Then I could see whether the offsets and delays stay consistent. A low delay still would not tell me whether the outbound and return trips were equal. For this assignment I did not add averaging to the client, and I did not figure out what caused the servers to disagree.

### Design Rationale
Using four timestamps makes more sense to me now than just comparing the server transmit time with my receive time. That simple subtraction mixes together the clock difference and the time the response spent traveling. The four-timestamp method handles both directions and removes the server processing time, at least under its assumptions. It is not perfect when the two network trips are different or when the local clock changes. I would rather collect more measurements before averaging the three results I already have.

### Implementation Insight
The unequal-delay example was the part that changed how I looked at my results. I could use the formula correctly and still get 115 ms when the actual offset was 100 ms. That matters with my real tests because AWS was close to zero, Google was around -649 ms, and the pool was around +106 ms. I cannot just point to those numbers and say the client worked or one server was wrong. I would need to look at the timing of the tests, delays, and whether my clock moved between runs. For now, the offsets are estimates from the exchanges I measured.