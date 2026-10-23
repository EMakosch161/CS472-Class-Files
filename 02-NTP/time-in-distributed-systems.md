# Time in Distributed Systems

Eric Makosch | erm327 | 02-NTP

## Section 1: Learning Process

I used Codex to look into how the NTP client I worked on relates to distributed systems in general. Some of my prompts were “why NTP-synchronized clocks still cannot guarantee event ordering,” “How do Lamport clocks handle ordering without trusting wall-clock time?”, and “Explain CAP using a network partition between two data centers.” I also asked about eventual consistency and the Cloudflare leap-second incident. I tried to bring the answers back to my own client and the measurements I saved, instead of just collecting definitions of each topic.

One thing I had to look at more closely was the difference between the order of timestamps and whether one event actually caused another. The counterexamples helped me see why an earlier Lamport timestamp does not automatically mean one event caused the next. I also had the agent check its explanation of Cloudflare's recovery against Cloudflare's postmortem. At first, the detail about the worst-hit machines being patched within 90 minutes sounded like the issue was over by then, but the impact continued until 06:45 UTC. That was a good example of why I shouldn't rely on a short summary without checking the source.

## Section 2: When Time Goes Wrong

On January 1, 2017, Cloudflare had DNS failures related to a leap-second adjustment that moved wall-clock time backward. The resolver software was written with the assumption that subtracting two clock readings would never give a negative duration. When negative values made it into a random-selection function, some resolvers panicked and DNS requests failed. According to [Cloudflare's postmortem](https://blog.cloudflare.com/how-and-why-the-leap-second-affected-cloudflare-dns/), around 0.2% of DNS queries were affected at the peak. The worst-affected machines were patched within 90 minutes, but the impact continued until 06:45 UTC. Cloudflare addressed the issue by blocking negative samples and restarting resolvers.

What stood out to me is that the issue wasn't simply two computers having different times. The software was relying on wall-clock time always moving forward. Lamport clocks could help with event ordering, but they wouldn't tell the resolver how long a lookup took. A monotonic clock is a better fit for measuring elapsed time. The failures also affected availability, but I wouldn't call this a CAP tradeoff caused by a network partition. The service was failing because of a timing assumption in the code.

## Section 3: Physical Time vs. Logical Time

### Part A: Physical clocks

Even with NTP, I can't assume that every machine has the exact same time. Network delays are not always equal, and clocks can drift or be adjusted. Suppose machine A records 2:00:00.100 and machine B records 2:00:00.050. B's earlier timestamp doesn't necessarily mean its event happened first. Using my AWS dispersion of 8.903 ms just as an example, if both clocks really had uncertainty bounds of ±8.903 ms, their timestamps would need to be more than 17.806 ms apart to establish the order. My client's dispersion measurement isn't proof that either machine actually has that guaranteed bound.

### Part B: Lamport clocks

Lamport clocks approach the problem differently because they count events rather than measure actual time. Each process increases its counter as events happen and sends that value along with messages. When another process receives a message, it sets its counter to max(local, received) + 1. This means the receive event comes after the send event in logical order, even if the two machines' physical clocks disagree.

The part I had to keep straight was that causality only works in one direction here. If one event happened before another, its Lamport timestamp will be smaller. But just because one timestamp is smaller doesn't prove the events are causally related. These counters also don't give dates or tell me how many milliseconds passed. So NTP is still useful for things like logs, certificates, and scheduling, while Lamport clocks help with a different ordering problem.

## Section 4: CAP and Eventual Consistency

### Part A: CAP

My understanding of CAP is that consistency means operations behave as though there is one current copy of the data, including the real-time ordering of operations. Availability means requests to nonfailed nodes eventually receive a response under the system's rules. Partition tolerance deals with parts of the system losing communication with each other. When a network partition actually happens, you can't guarantee both consistency and availability. This is why the usual “pick any two” explanation can be misleading: you don't get to choose whether the network partitions.

A few examples helped me understand what that looks like. Cached DNS can keep returning answers during problems, but those answers might be stale, and expired records might not be available. DynamoDB normally allows reads that may not include the latest write, which [AWS explains in its documentation](https://docs.aws.amazon.com/amazondynamodb/latest/developerguide/HowItWorks.ReadConsistency.html). That doesn't mean every request is guaranteed to succeed. For a bank keeping balances across data centers, I would expect the system to require coordination for withdrawals, even if that means rejecting a request when it can't reach the necessary quorum. Otherwise both sides could spend the same money.

Raft and Paxos are also examples of why a shared wall clock isn't enough for agreement. They use messages and quorum rules to agree on the order of operations. Spanner uses consensus too, but it also works with bounded clock uncertainty and waits until the commit timestamp is definitely in the past. If the uncertainty stayed at a hypothetical ±8.903 ms, the full window would be about 17.806 ms, though some of that waiting could overlap other work. I'm using my AWS dispersion as a scale here, not claiming it provides Spanner's TrueTime guarantee. The [Spanner paper](https://research.google.com/archive/spanner-osdi2012.pdf) explains this design.

### Part B: Eventual consistency and clock correction

Eventual consistency means that replicas should eventually agree once updates stop, communication is restored, and conflicts are handled consistently. Until then, two copies of the same record might show different values. It doesn't require perfectly synchronized clocks, and having matching times wouldn't automatically resolve two conflicting updates anyway.

My NTP client doesn't correct the system clock; it just estimates an offset. Actual time services can adjust the clock gradually by *slewing*, or make an immediate change by *stepping*. [Chrony normally uses slewing](https://chrony-project.org/doc/4.6/chrony.conf.html#makestep), although it can be configured to step for larger errors, such as during startup. Slewing avoids a sudden jump of the sort that exposed the problem at Cloudflare. I can see a loose similarity to eventual consistency because the clock moves toward a reference, but they aren't the same thing. Clock drift and measurement error can still exist, while eventual consistency describes agreement between replicas of data.

## Section 5: My NTP Client in Context

### Part A: Measurements

The agent ran my client in WSL on my computer, with at least a minute between requests. The complete output is in ntp-test-results.txt.

| Server | Stratum | Offset (ms) | Delay (ms) | Final dispersion (ms) |
|---|---:|---:|---:|---:|
| time.aws.com | 4 | -0.753 | 16.905 | 8.903 |
| time.google.com | 1 | -649.403 | 24.085 | 12.134 |
| pool.ntp.org | 2 | 105.555 | 13.416 | 9.974 |

The half-delays for these results are 8.453, 12.043, and 6.708 ms. AWS is the only one where the absolute offset is smaller than the half-delay, so unequal travel times could account for that small result even if the clocks were synchronized. That explanation isn't enough by itself for the Google or pool results under the stable-clock assumptions. The offsets were also surprisingly different from each other, but the requests happened at different times, and I don't know whether my computer's clock changed in between. AWS looked close to synchronized during its test, but I can't use these three runs to prove the operating system stayed synchronized. I'd need repeated measurements and logs from the time service to look into that.

### Part B: What the client provides

For this project, the main reason to use physical time is to have a shared reference for things like logs, certificates, and coordination. My client helps estimate how far the local clock is from that reference. It doesn't update the clock itself, and it can't prove the order of events just from their timestamps.

- Physical clocks help with dates, schedules, and certificate checks.
- Logical clocks keep track of happened-before relationships even when wall clocks don't match.
- Distributed systems often need both types of time, plus a way for replicas to agree when necessary.
