# dp Project, Part 1: Interpretation Questions

**Name:** Eric Makosch
**Drexel ID:** erm327
**Parameters** (paste the output of `./params.sh <your-id>`):

```
DREXEL_ID=erm327
DATA_DROP=8
ACK_DROP=35
SIZE_KB=88
DELAY=10
```

## Ground rules

- Answer every question in this file, below the question.
- Base every answer on **your** `evidence/` files. When a question asks for evidence, quote the exact log lines (copy them, keep the timestamps) and name the file they came from.
- An answer that does not match your evidence, or that could have been written without running your code, will not receive credit, however well written.
- Short and precise beats long and general. Most answers need a few sentences plus the quoted lines.

Useful commands:

```bash
grep 'pkt=17 ' evidence/merged-p-data.txt          # one packet's story (note the space)
grep -E 'TIMEOUT|DROP|DUP' evidence/merged-p-ack.txt
grep -v NET evidence/client-p-delay.txt            # status lines only
```

---

## P. Prediction (5 points)

**Complete and commit this section BEFORE you run `make evidence`.** Use only your parameters and your understanding of the protocol. The TA checks that this commit comes before the commit that adds `evidence/`. You are graded on your reasoning, not on whether you turn out to be right.

1. In your `p-data` run the client loses DATA packet `DATA_DROP` once. Describe, step by step, what the client and server will do from that moment until packet `DATA_DROP + 1` is sent. Will the server log a `DUP`? Why or why not?
2. In your `p-ack` run the server loses the ACK for packet `ACK_DROP` once. Same question: step by step, and will the server log a `DUP`?
3. From the client's point of view (only what the client can observe), will these two runs look different? Why?
4. Your `p-delay` run sends `SIZE_KB` KB with a random delay of 0 to `DELAY` ms on every packet in each direction. Estimate how long the transfer will take. Show your arithmetic.

*Your prediction:* 
(1) My prediction is that once DATA packet 8 drops, the client will wait about 250 ms to resend it, which will trigger a DUP log for it being sent twice. The server will still ACK, and the client mvoes to packet 9. 

(2) My prediction is that an ACK 35 drop and the client will timeout and resend DATA packet 35 which would also log a DUP since the server only sends ACK 35 after receiving DATA packet 35. I think that it will try to ACK it again, but will not re-copy the data, and then the client sends packet 36. 

(3) My prediction is that both runs will look alike on the client-side. I think the client may retry sooner in the DATA drop since it happens earlier in the exchange. 

(4) My prediction is 2.18 seconds considering that 88 KiB transfer takes 188 DATA packets with an average of 10 ms delay for each DATA/ACK trip. This equates to a prediction of 1.88 total seconds, plus another 0.3 seconds considering a delay for processing and scheduling. 

---

## 1. A timeout is not proof of loss (8 points)

Use `evidence/merged-p-data.txt` and `evidence/merged-p-ack.txt`.

a. Quote the lines around the TIMEOUT in each run (from the drop through the next ACK the client receives).

b. In one run the DATA was lost; in the other the DATA arrived and the ACK was lost. List exactly what the client's **transport code** (`send_data_packet()`) observed in each case. Are they different?

   The client's `network:` statistics line *does* differ between `client-p-data.txt` and `client-p-ack.txt`. Quote both lines, explain why they differ, and explain why `send_data_packet()` cannot use that information.

c. Give one more cause of a timeout that involves no loss at all, and point to a TIMEOUT in `evidence/merged-slowack.txt` that shows it. Explain why the client's response is the same in all three cases.

*Answer:* 

(a)
From evidence/merged-p-data.txt

```text
       0.864 ms  dp-client: NET: OUT DATA        pkt=8 bytes=508 DROP (forced)
     254.771 ms  dp-client: NET: TIMEOUT DATA        pkt=8 retransmitting
     254.814 ms  dp-client: NET: OUT DATA        pkt=8 bytes=508
     254.909 ms  dp-server: NET: IN  DATA        pkt=8 bytes=508
     254.924 ms  dp-server: NET: OUT ACK         pkt=8 bytes=28
     254.978 ms  dp-client: NET: IN  ACK         pkt=8 bytes=28
```

From evidence/merged-p-ack.txt

```text
       3.157 ms  dp-server: NET: OUT ACK         pkt=35 bytes=28 DROP (forced)
     275.556 ms  dp-client: NET: TIMEOUT DATA        pkt=35 retransmitting
     275.620 ms  dp-client: NET: OUT DATA        pkt=35 bytes=508
     275.765 ms  dp-server: NET: IN  DATA        pkt=35 bytes=508
     275.781 ms  dp-server: NET: DUP DATA        pkt=35 already delivered, re-ACK
     275.783 ms  dp-server: NET: OUT ACK         pkt=35 bytes=28
     275.884 ms  dp-client: NET: IN  ACK         pkt=35 bytes=28
```

(b) In both runs, net_simulate() returned 0 when the client first sent the packet. Then recv_until() returned 0 since the client didn't receive the correct ACK before the deadline. Because of this, the client tried sending the same DATA packet again (8 for p-data and 35 for p-ack). The second send also returned 0, but this time the client received the matching ACK, allowing send_data_packet() to return 0. Both runs basically followed the same process.

From evidence/client-p-data.txt

```text
dp-client: network: attempted=191 dropped=1 delivered=190 delayed=0 avg-delay=0.00ms
```

From `evidence/client-p-ack.txt`

```text
dp-client: network: attempted=191 dropped=0 delivered=191 delayed=0 avg-delay=0.00ms
```

In p-data, the client simulator dropped one of its own outgoing packets. In p-ack, the server simulator dropped the ACK instead, which is why the client's drop count stayed at 0. These counters are mainly just used for diagnostics. Since net_simulate() returns 0 whether a packet is dropped or sent successfully, send_data_packet() has to rely on whether it receives the correct ACK before the deadline.

(c) An ACK can also arrive late even if no packets were dropped. In evidence/merged-slowack.txt, the server sent the ACK for DATA packet 1 with a 373 ms delay. Because of this, the client timed out before the ACK arrived and ended up receiving it at 952.822 ms.

```text
     578.856 ms  dp-server: NET: OUT ACK         pkt=1 bytes=28 delay=373ms
     807.464 ms  dp-client: NET: TIMEOUT DATA        pkt=1 retransmitting
     952.822 ms  dp-client: NET: IN  ACK         pkt=1 bytes=28
```

The client basically handles all three situations the same way. If it doesn't receive the matching ACK before the deadline, it sends the same DATA packet again. At that point, the client has no way of knowing whether the DATA packet was dropped, the ACK was dropped, or if the ACK was just delayed.

---

## 2. Duplicate detection (8 points)

Use `evidence/merged-p-ack.txt`.

a. Quote the `DUP` line and the lines just before and after it. Which packet number is it?

b. Explain, step by step, how the server knew this packet was a duplicate. Name the variable in your `dp-proto.c` that it compared against.

c. The server sent an ACK for the duplicate. What would happen to the client if it did not? What would happen to the received message if the server copied the duplicate's payload instead of discarding it? Use your actual `SIZE_KB` and `ACK_DROP` to say exactly which bytes would end up wrong.

*Answer:*

(a) The duplicate was DATA packet 35 - from evidence/merged-p-ack.txt

```text
     275.765 ms  dp-server: NET: IN  DATA        pkt=35 bytes=508
     275.781 ms  dp-server: NET: DUP DATA        pkt=35 already delivered, re-ACK
     275.783 ms  dp-server: NET: OUT ACK         pkt=35 bytes=28
```

(b)When the server first received DATA packet 35, it copied the payload and updated conn->recv_next_packet to 36. However, the first ACK was dropped, causing the client to send DATA packet 35 again. When the server received it a second time, dp_recv() compared packet.packet_number (35) to conn->recv_next_packet (36). Since 35 was less than 36, the server recognized it as a duplicate, logged DUP, and sent another ACK without copying the payload again.

(c) If the client didn't receive another ACK for packet 35, it would keep timing out and trying to send the same packet again. If none of those attempts got an ACK, the client would eventually reach its retry limit and fail before it could send packet 36. Packet 35 starts at offset (35 - 1) * 480 = 16,320 and contains bytes 16,320–16,799. If the server treated the duplicate as new data, those same bytes would be added again at positions 16,800–17,279, which is where packet 36 should be. This would shift everything after that by 480 bytes, and the 90,112-byte buffer would end up missing the last 480 bytes of the original 88 KiB message (offsets 89,632–90,111). However, if the server just overwrote the bytes at the original position without increasing its byte count, the data would still be the same.

---

## 3. Packet number vs message offset (7 points)

Use `evidence/merged-p-data.txt`.

a. Your lost packet `DATA_DROP` was retransmitted. What were its packet number and message offset on the original transmission and on the retransmission? (The offset is not printed in the log; compute it from the packet number and explain how.)

b. Packet number and message offset both increase by a fixed step here. Explain why they are still two different ideas: what does each one identify, and who uses it? TCP uses a single byte sequence number for both jobs. Why can TCP get away with that?

c. Suppose the protocol later allowed a retransmission to carry a new packet number (QUIC does this). Which field would the receiver then have to use to detect duplicates, and why?

*Answer:*

(a) Both transmissions had the same packet number of 8 and an offset of 3,360. Since DATA packet 1 starts at offset 0 and each packet before packet 8 contains 480 bytes, the offset would be (8 - 1) × 480 = 3,360. Because the client was just resending the same packet, neither the packet number nor the offset changed. These lines from evidence/merged-p-data.txt

```text
       0.864 ms  dp-client: NET: OUT DATA        pkt=8 bytes=508 DROP (forced)
     254.771 ms  dp-client: NET: TIMEOUT DATA        pkt=8 retransmitting
     254.814 ms  dp-client: NET: OUT DATA        pkt=8 bytes=508
```

(b) The packet number is basically used to keep track of each DATA packet. The client uses it to make sure the ACK it receives is for the correct packet, and the server uses it to tell if a packet was already received. The message offset is different since it tells the server where the data should go in the message buffer. TCP does this a little differently by keeping track of individual bytes rather than packet numbers. Its sequence number tells where the first byte of a segment starts, while the ACK tells which byte should come next. Because of this, TCP can still keep track of the data even if the bytes are split up differently when retransmitted.

(c) The server would have to use the message offset and payload length to check if it already received those bytes. This is because a retransmitted packet could have a different packet number but still contain the same data starting at offset 3360.

---

## 4. FIN vs message length (5 points)

Use `evidence/merged-p-data.txt`.

a. Quote the last DATA packet of your transfer. How many payload bytes did it carry, and how do you know from the log line? Check your answer against `SIZE_KB`.

b. Every DATA packet already carries `message_length`. What does FIN tell the receiver that `message_length` does not? Think about Part 2, where one connection will carry several streams that end at different times.

*Answer:*

(a) The last DATA packet was packet 188 - from evidence/merged-p-data.txt

```text
     274.166 ms  dp-client: NET: OUT DATA        pkt=188 bytes=380
```
The 380 bytes include the 28-byte header, so the payload would be 380 - 28 = 352 bytes. Since my 88 KiB transfer is 88 × 1,024 = 90,112 bytes, the first 187 packets would contain 187 × 480 = 89,760 bytes. This leaves 90,112 - 89,760 = 352 bytes for the last packet, which is packet 188.

(b) message_length tells the receiver how many bytes it should expect for the message, while FIN tells it that the sender is done sending data. In Part 1, the receiver checks that the last fragment reaches the expected message length and has FIN set. If there are multiple streams, FIN would just mark the end of that specific stream, allowing the other streams to keep sending data over the same connection.

---

## 5. Stop-and-wait performance (10 points)

Use `evidence/client-p-delay.txt` and `evidence/merged-p-delay.txt`.

a. Report the measured transfer time and the number of DATA packets from the client's `sent` line. Compare with your Prediction.

b. Build a simple model: each DATA packet waits for one round trip, and each direction adds on average half of `DELAY` ms. What does the model predict? By how much (percent) does the measurement differ?

c. Explain the difference. Look at a few consecutive packets in the merged log: how long does one DATA/ACK exchange actually take, compared with the two `delay=` values printed for it?

d. Your `clean` test sent 1 MiB in a few seconds on localhost, where the round trip is a fraction of a millisecond. If the round-trip time were 100 ms, how long would stop-and-wait take for 1 MiB? What change to the protocol would fix this? (Part 2 does it.)

*Answer:*

(a) From evidence/client-p-delay.txt : 

```text
dp-client: sent 90112 bytes in 188 DATA packets, 1922.5 ms
```

The measured transfer took 1.9225 seconds for 188 DATA packets, which was 0.2575 seconds faster than my 2.18-second prediction.

(b) With DELAY=10, each direction has an average delay of 5 ms. Since stop-and-wait requires a round trip for every DATA packet, the expected time would be 188 × (5 + 5) = 1,880 ms. The measured time ended up being 42.5 ms longer than expected, which is about (42.5 / 1,880) × 100 = 2.26% higher than the model.

(c) I measured the time for each exchange starting from when the client sent the DATA packet to when it received the ACK. These packets are from evidence/merged-p-delay.txt. If delay= isn't shown, it means there was no simulated delay.

| Packet | Client OUT DATA (ms) | Client IN ACK (ms) | Exchange (ms) | DATA + ACK delay (ms) |
| --- | ---: | ---: | ---: | ---: |
| 1 | 8.749 | 15.160 | 6.411 | 1 + 5 = 6 |
| 2 | 15.170 | 20.506 | 5.336 | 0 + 5 = 5 |
| 3 | 20.516 | 33.147 | 12.631 | 10 + 2 = 12 |

Each exchange took a little longer than the two simulated delays because of socket calls, processing, and scheduling. Across the full trace, the printed DATA and ACK delays add up to 1773 ms, which is 107 ms below the model's average-based estimate. The measured time was 149.5 ms above the sum of the printed delays, leaving a net difference of 42.5 ms above the model.

(d) With 480 bytes of payload per packet, sending 1 MiB would take ceil(1,048,576 / 480) = 2,185 DATA packets. Since each round trip takes 100 ms, stop-and-wait would take about 2185 × 0.1 = 218.5 seconds, or around 3 minutes and 38.5 seconds. A sliding window would help speed this up by allowing the sender to send multiple DATA packets without having to wait for an ACK after every single one

---

## 6. Socket timeouts and deadlines (6 points)

a. In `merged-p-data.txt`, how long after the drop did the TIMEOUT fire? Where does that number come from in the code?

b. `SO_RCVTIMEO` makes `recvfrom()` give up after a set time. Why would a network program that waits forever for a reply be a poor design? Give one example outside this assignment and what the program should do when the timeout fires.

c. The provided `recv_until()` waits against a fixed deadline rather than calling `recvfrom()` with a fresh `SO_RCVTIMEO` each time. Describe a situation in this protocol where the fresh-timeout approach would wait much longer than 250 ms.

*Answer:*

(a) From evidence/merged-p-data.txt :

```text
       0.864 ms  dp-client: NET: OUT DATA        pkt=8 bytes=508 DROP (forced)
     254.771 ms  dp-client: NET: TIMEOUT DATA        pkt=8 retransmitting
```
The timeout happened 254.771 - 0.864 = 253.907 ms after the packet was dropped, which is pretty close to the configured timeout of 250 ms. This value comes from DP_DEFAULT_TIMEOUT_MS in dp-proto.h, which init_connection() stores in conn->timeout_ms. Then send_data_packet() uses that value to set the deadline for recv_until(). The small difference in time comes from how long it took the client to resume and log the timeout.

(b) If a server goes offline or its response gets lost, the program could end up waiting forever without a timeout. For example, if a DNS resolver is waiting for a UDP response, it can set a timeout and try another DNS server if it doesn't get a reply in time. If it still doesn't get a response after all its attempts, it can just return an error instead of getting stuck.

(c) In evidence/merged-slowack.txt, the client sent DATA packet 2 at 952.881 ms but then received old ACKs for packet 1 at 979.589 ms and 1136.143 ms. Neither of these ACKs matched packet 2, so the client kept waiting. If the client restarted the 250 ms timeout every time it received an ACK, the second old ACK would push the timeout to around 1386.143 ms. This would be over 433 ms after DATA packet 2 was sent, assuming the correct ACK never arrived. Instead, the client uses a fixed deadline, which is why DATA packet 2 timed out at 1207.667 ms.

---

## 7. Closing reliably (6 points)

Use `evidence/merged-loss50.txt` (nearly the same for everyone, since the seeds are fixed).

a. Find a CONN_ACK that was dropped. What did the client do, and which of your functions answered the client's next CONNECT? Quote the lines.

b. Find a CLOSE_ACK that was dropped. Quote the lines showing the client's retransmitted CLOSE being answered.

c. The server keeps answering for about two seconds after the client goes quiet. What would go wrong if it exited immediately after sending its first CLOSE_ACK? Can the client ever be completely sure the server received its final message? (This is a version of the Two Generals problem.) TCP faces the same problem when closing; which TCP state plays the role of dp's linger?

*Answer:*

(a) The server's first CONN_ACK for packet 0 was dropped, causing the client to time out and keep trying to send CONNECT with the same packet number of 0. The first two retries were also dropped, but eventually one of them reached the server. When this happened, dp_recv() called send_connect_ack() again, and this time the client received it. These lines can be found in evidence/merged-loss50.txt.

```text
       0.186 ms  dp-server: NET: OUT CONN_ACK    pkt=0 bytes=28 DROP
     258.034 ms  dp-client: NET: TIMEOUT CONNECT     pkt=0 retransmitting
     258.077 ms  dp-client: NET: OUT CONNECT     pkt=0 bytes=28 DROP
     514.103 ms  dp-client: NET: TIMEOUT CONNECT     pkt=0 retransmitting
     514.161 ms  dp-client: NET: OUT CONNECT     pkt=0 bytes=28 DROP
     770.113 ms  dp-client: NET: TIMEOUT CONNECT     pkt=0 retransmitting
     770.174 ms  dp-client: NET: OUT CONNECT     pkt=0 bytes=28
     770.350 ms  dp-server: NET: IN  CONNECT     pkt=0 bytes=28
     770.379 ms  dp-server: NET: OUT CONN_ACK    pkt=0 bytes=28
     770.494 ms  dp-client: NET: IN  CONN_ACK    pkt=0 bytes=28
```

(b) The server's CLOSE_ACK at 11,777.751 ms was dropped, causing the client to keep trying to send CLOSE packet 19. Eventually, one of the retries reached the server, and the client received its response. These lines are from the same trace.

```text
   11777.751 ms  dp-server: NET: OUT CLOSE_ACK   pkt=19 bytes=28 DROP
   12034.030 ms  dp-client: NET: TIMEOUT CLOSE       pkt=19 retransmitting
   12034.091 ms  dp-client: NET: OUT CLOSE       pkt=19 bytes=28 DROP
   12289.541 ms  dp-client: NET: TIMEOUT CLOSE       pkt=19 retransmitting
   12289.601 ms  dp-client: NET: OUT CLOSE       pkt=19 bytes=28 DROP
   12545.502 ms  dp-client: NET: TIMEOUT CLOSE       pkt=19 retransmitting
   12545.557 ms  dp-client: NET: OUT CLOSE       pkt=19 bytes=28
   12545.710 ms  dp-server: NET: IN  CLOSE       pkt=19 bytes=28
   12545.738 ms  dp-server: NET: OUT CLOSE_ACK   pkt=19 bytes=28
   12545.871 ms  dp-client: NET: IN  CLOSE_ACK   pkt=19 bytes=28
```

(c) If the server closed right after sending its first CLOSE_ACK and that ACK got lost, the client would keep trying to send CLOSE without getting a response. Eventually, it would reach the retry limit and fail even though the server already received the CLOSE packet. The linger period helps prevent this by keeping the server around long enough to respond to those retries. When the client receives the matching CLOSE_ACK, it knows the server received CLOSE. However, if it never gets an ACK, it has no way of knowing whether the CLOSE packet was lost or if the server's response was lost. The server also can't be completely sure that its final ACK was received. Even adding another confirmation wouldn't fully solve this since that message could also get lost, which is basically the Two Generals problem. TCP handles something similar with TIME_WAIT, where it keeps the connection endpoint around long enough to respond to a retransmitted FIN.
