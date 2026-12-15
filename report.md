# Report

Martin Gonzalez
CS425-001

## Task 3 - Predictions

1. **For TLS 1.3, how many round trips the handshake takes, so how the handshake time should compare with the connect time to Japan.**
TLS normally needs one round trip for a full handshake, per the textbook. I think the TLS handshake will be longer because there is additional processing and certificate info.

2. **How many different autonomous systems your packets cross from Onyx to Japan.**
I'm predicting around 15 ASes. 

3. **Which of the five badssl.com hosts in Task 4 tlscheck will fail, and which of its four checks each one will fail.**
I predict they will all fail. 

expired.badssl.com          - fail validity period check
wrong.host.badssl.com       - fail hostname check
self-signed.badssl.com      - fail trust chain check
untrusted-root.badssl.com   - fail root check
revoked.badssl.com          - fail validity check

4. **Your laptop's link has a rate: the transmit rate on Wi-Fi, or the link speed on a cable. Whether the 13 MB download from Utah to your laptop will run faster or slower than that rate, and by roughly how much.**
I predict the download rate will be slower than the laptop’s Wi-Fi or cable link rate because the end-to-end transfer is limited.

5. **Whether www.boisestate.edu hands the same certificate chain to all three vantage points.**
I think it will provide the same certificate chain to all vantage points. 

## Task 5 - Analyze

1. **Encapsulation.**
The TLS 1.3 record segment has 1,460 bytes of TCP data. 
- 1,439 bytes of file data
- 5 bytes for TLS header
- 16 bytes for authentication tag 
- TCP header is 32 bytes, with 20 base header + 12 of options
- IP header is 20 bytes

My laptop used Wi‑Fi so 802.11 has a 24 byte header, 8 byte LLC/SNAP header, and 4 byte FCS. Total: 1,548 bytes. 1,439 / 1,548 = about 93%.

Ethernet has a 14 byte Ethernet header and 4 byte FCS. Total: 1,530 bytes, 1,439 / 1,530 = about 94%. Header sizes and byte counts come from the standard, found in 3.5, 7.3 and 8.6 of textbook.

2. **Counting Trips.**
From trial 1, heres the breakdown of curl times for Utah and Japan. The minimum tlscheck connect time are Utah RTT: 60.2ms and Japan RRT: 140.7ms. Used these to calculate RTT in each step.

| Step | Utah | Utah in RTTs | Japan | Japan in RTTs |
|---|---:|---:|---:|---:|
| DNS lookup | 3.0 ms | 0.05 | 2.3 ms | 0.02 |
| TCP handshake | 70.2 ms | 1.17 | 143.3 ms | 1.02 |
| TLS handshake | 73.7 ms | 1.22 | 361.2 ms | 2.57 |
| Handshake to first byte | 64.7 ms | 1.07 | 7,384.8 ms | 52.49 |
| **Total to first byte** | **211.6 ms** | **3.52** | **7,891.6 ms** | **56.09** |

2.2 says HTTP response time is about 2 RTTs, and if TLS 1.3 adds about one RTT, we can say it's about 3 RTTs. Utah’s measured 3.52 RTTs which is greater but still in that range. Japan’s total is way higher. The wait from the end of the handshake to the first byte was about 52 RTTs.

Curl’s Japan TLS interval is 361.2 ms and tlscheck’s minimum handshake time is 325.8 ms. So Japan is about 0.25 RTT longer.

3. **Who owns your addresses.**

| Vantage point | Interface address/prefix | Public address | RIPEstat AS and name | Announced prefix |
|---|---|---|---|---|
| Laptop | 192.168.1.25/24 | 67.60.223.82 | AS11492 CABLE ONE, INC. | 67.60.223.0/24 |
| Onyx | 132.178.227.11/25 | 132.178.227.11 | AS46662 Boise State University | 132.178.0.0/16 |
| Codespace | 10.0.1.91/16 | 4.155.45.99 | AS8075 Microsoft Corporation | 4.144.0.0/12 |

The laptop and Codespace are behind NAT. They have private interface addresses and the public addresses are different. Onyx’s interface and public address are the same, so it is not behind NAT. 4.3 goes over NAT. 

Prefixes for the laptop and Codespace are the different on both. Onyx’s RIPEstat reports the broader address, and the interface address sits in that range. This is covered in 4.3 of the textbook. 

A local router knows its directly connected network. Onyx’s local network routers know the Onyx subnet. OSPF works inside a network, and BGP is between networks. This is explained in 5.3 and 5.4 of the textbook. 

4. **The AS Path.**

Unknown hops are AS???, and * marks hops between ASes. 

Onyx -> Utah
| Hop | Address | AS |
|---:|---|---|
| 1 | 132.178.227.1 | 46662 |
| 2 | 10.1.2.53 | Unknown |
| 3 | 132.178.1.147 | 46662 |
| 4 | 132.178.1.98 | 46662 |
| 5 | 209.249.232.13 | 6461 * |
| 6–9 | No response | Unknown |
| 10 | 4.69.220.109 | 3356 * |
| 11 | 4.35.168.186 | 3356 |
| 12 | 166.70.1.2 | 6315 * |
| 13 | 198.60.22.13 | 6315 |
AS46662 -> AS6461 -> AS3356 -> AS6315

Onyx -> Japan
| Hop | Address | AS |
|---:|---|---|
| 1 | 132.178.227.1 | 46662 |
| 2 | 10.1.2.53 | Unknown |
| 3 | 132.178.1.147 | 46662 |
| 4 | 132.178.1.102 | 46662 |
| 5 | 74.118.19.33 | Unknown |
| 6 | 74.118.19.130 | Unknown |
| 7 | 64.57.28.206 | Unknown |
| 8 | 163.253.1.157 | Unknown |
| 9 | 163.253.2.55 (.51 and .53 also reported) | Unknown |
| 10 | 203.181.248.142 | 2907 * |
| 11 | 203.178.136.157 | 2500 * |
| 12 | 203.178.136.116 | 2500 |
| 13 | 203.178.136.242 | 2500 |
| 14 | 203.178.138.171 | 2500 |
| 15 | 150.65.7.130` | 17932 * |
AS46662 -> unknown ASes -> AS2907 -> AS2500 -> AS17932

Routers in a AS are on the same network where the intra-AS protocol OSPF helps choose routes. There are several hops inside one AS, for Utah we see it in 3-4, 10-12, and 12-13. The Japan one has 3-4 and 11-14. Total for the two was 8 identified ASes, but there was another 8 AS???. I can't tell how many of those are distinct ASes, but I think it's enough to make my guess of 15 pretty close. 

5. **Link state and distance vector by hand.**
5.2 goes over Dijkstra's algorithm and Bellman-Ford equation. 
| Link | Cost |
|---|---:|
| L–U | 60 ms |
| L–G | 208 ms |
| L–J | 141 ms |
| O–U | 42 ms |
| O–G | 146 ms |
| O–J | 132 ms |
| C–U | 42 ms |
| C–G | 150 ms |
| C–J | 107 ms |

| Step | \(N'\) | \(D(O),p(O)\) | \(D(C),p(C)\) | \(D(U),p(U)\) | \(D(G),p(G)\) | \(D(J),p(J)\) |
|---:|---|---|---|---|---|---|
| 0 | L | ∞ | ∞ | 60, L | 208, L | 141, L |
| 1 | LU | 102, U | 102, U | — | 208, L | 141, L |
| 2 | LUO | — | 102, U | — | 208, L | 141, L |
| 3 | LUOC | — | — | — | 208, L | 141, L |
| 4 | LUOCJ | — | — | — | 208, L | — |
| 5 | LUOCJG | — | — | — | — | — |

They use their routing tables for the destination IP based on actual topology and routing policy, as explained in 5.4. They don’t compare the measured connect times to these endpoints and choose a mirror.

6. **Near is not fast.**
The CDN handshake was faster from all three vantage points.

| Vantage point | example.com CDN | Utah mirror | Faster |
|---|---:|---:|---|
| Laptop | 38.2 ms | 100.6 ms | CDN |
| Onyx | 20.2 ms | 47.0 ms | CDN |
| Codespace | 11.6 ms | 46.7 ms | CDN |

example.com did not resolve to the same IP everywhere in the measurements. Laptop resolved to 104.20.23.154, Onyx and Codespace resolved to 172.66.147.243. Section 5.4’s explanation is anycast. Cloudflare can advertise the same IP address from multiple locations using BGP.

7. **Which addresses change.**
| Vantage point | Default gateway | Gateway MAC | Vendor from first 3 bytes |
|---|---|---|---|
| Laptop | `192.168.1.1` | `c8:9e:43:db:48:49` | NETGEAR |
| Onyx | `132.178.227.1` | `0c:d0:f8:cf:ec:eb` | Cisco Systems |
| Codespace | `10.0.0.1` | `12:34:56:78:9a:bc` | No vendor match |

For Japan segment:
- Source MAC: laptop 6a:88:21:36:50:5c
- Destination MAC: gateway c8:9e:43:db:48:49
- Source IP: laptop 192.168.1.25
- Destination IP: Japan server 150.65.7.130
After the first router both MAC addresses change MAC. The packet’s destination IP stays 150.65.7.130.

In 12, the second lowest bit is 1. That means the address is locally administered rather than a vendor assigned MAC, so the first three bytes don’t identify a manufacturer.

8. **Who checked your bytes.**

| Layer/check | What it covers | Where checked |
|---|---|---|
| **Link: frame check sequence (FCS/CRC)** | One link-layer frame | Each link’s receiver |
| **IP: header checksum** (IPv4) | The IP header only| At each router that checks the header |
| **TCP: checksum** | TCP header and data, including a pseudoheader with IP addresses | End-to-end, at the receiving TCP endpoint |
| **TLS: authentication tag** | The protected contents of each TLS record | End-to-end, at the receiving TLS endpoint |

3.3.2 covered the checksum, 4.3.1 covered IPv4 Datagram format, 6.2 covered error detection and correction techniques for the information gathering.

8.3 covers message integrity and since TLS authentication tag is cryptographic, Trudy can’t create a tag for modified data without the secret session key. It would catch her making changes. The rest would not catch her. 

9. **Your laptops link.**
My laptop used Wi‑Fi:
- Standard: 802.11ax
- Band: 5 GHz
- Channel and width: Channel 44, 160 MHz
- Signal / noise: −33 / −92 dBm
- SNR: −33 − (−92) = 59 dB
- Transmit rate: 2,401 Mbps
The Utah download averaged 8.18 MB/s in trial 1 and 9.03 MB/s in trial 2. That’s many times slower than the Wi‑Fi transmit rate. My prediction that the download would be slower was right.

7.3 goes over 802.11 Wi-Fi WLAN and compares it to Ethernet. Wi‑Fi shares the air. Devices wait for a clear channel, try to reduce collisions, and frames consume airtime too. Full-duplex switched Ethernet can send and receive at once, they don't need to coordinate sharing. 

10. **Is your link the bottleneck?**
| Vantage point | Utah download | Japan download |
|---|---:|---:|
| Laptop | 65.4, 72.3 (68.8 avg) | 3.8, 3.8 (3.8 avg) |
| Onyx | 170.2, 169.9 (170.0 avg) | 7.9, 6.5 (7.2 avg) |
| Codespace | 183.6, 188.7 (186.2 avg) | 19.8, 11.8 (15.8 avg) |

My laptop’s measured Wi‑Fi transmit rate was 2,401 Mbps. The Utah download averaged about 69 Mbps, and Japan averaged about 3.8 Mbps. So my laptop’s Wi‑Fi link was not the bottleneck for either download. 

3.7 covers TCP’s slow start, where TCP begins with a small congestion window and grows it as acknowledgments arrive. Japan’s longer RTT means fewer growth rounds per second, so it slowly ramps up. 

If Wi‑Fi’s transmit rate dropped during a download, frames would take more airtime. That delays acknowledgments, reduces throughput, may cause packet loss, which can reduce the TCP sending window. TCP continues the same connection, but the transfer slows down.

11. **The handshake.**
| Target | Laptop ratio (group) | Onyx ratio (group) | Codespace ratio (group) |
|---|---:|---:|---:|
| Boise State | 1.46 (X25519MLKEM768) | 1.31 (x25519) | 1.83 (x25519) |
| example.com CDN | 1.33 (X25519MLKEM768) | 1.82 (x25519) | 2.27 (x25519) |
| Utah | 1.67 (X25519MLKEM768) | 1.13 (x25519) | 1.13 (x25519) |
| California | 1.37 (x25519) | 1.56 (x25519) | 1.44 (x25519) |
| New York | 2.29 (X25519MLKEM768) | 1.07 (x25519) | 1.05 (x25519) |
| Germany | 1.25 (x25519) | 1.07 (x25519) | 1.08 (x25519) |
| Japan | 2.41 (secp256r1) | 2.08 (secp256r1) | 2.08 (secp256r1) |

Boise State took about 1 for all except Codespace. CDN was only 1 for my laptop. Utah, California, and Germany were about 1 for all vantage points. New York was 2 for my laptop. Japan was consistenly 2 on all vantage points. 

I decided to investigate the Japan target. It negotiated secp256r1 at all three vantage points. I ran OpenSSL 3’s s_client -trace from the laptop, and it shows the client’s first ClientHello offering key shares for X25519MLKEM768 and x25519. The server replies with a HelloRetryRequest selecting secp256r1 (P‑256), so the client had to send a second ClientHello with a P‑256 key share whcih added about one RTT. That mismatch costs the extra trip. The handshake process is covered in 8.6.

12. **The cipher suite.**
My laptop’s TLS connection to example.com shows TLS_AES_256_GCM_SHA384 with X25519MLKEM768. 8.6 goes over the breakdown of each piece.
- Confidentiality: AES-256 encrypts the TLS records
- Integrity: GCM is an authenticated encryption mode to detect changes to the protected records
- Authentication: The server’s certificate identifies the hostname and chains to a trusted certificate authority, proving it holds the right private key 

The group is X25519MLKEM768, protecting against an attacker recording encrypted traffic to decrypt later.

13. **Who vouches for whom.**
The three bsu checks sent the same chain to all vantage points:
www.boisestate.edu leaf certificate -> Let's Encrypt YR1 -> ISRG Root YR -> ISRG Root X1 (local)

The Utah mirror for example:
mirrors.xmission.com leaf certificate -> DigiCert Global G2 TLS RSA SHA256 2020 CA1 -> DigiCert Global Root G2 

The chain it sent ends at ISRG Root YR, which is signed by ISRG Root X1. tlscheck found that trust anchor in the machine’s local OpenSSL trust store at each vantage point. My prediction that BSU would send the same chain to all three was right. The BSU certificate is valid for 89 days and the Utah one is valid for 198 days. The shorter lifetimes is for renewels to happen more often. This way stolen or mistakenly issued ones aren't used for long. 

14. **Five ways to fail.**
| Host | Exit | Failed check | Security property it protects | OpenSSL verdict |
|---|---:|---|---|---|
| `expired.badssl.com` | 2 | Dates | Authentication | Certificate expired |
| `wrong.host.badssl.com` | 2 | Hostname | Authentication | Hostname mismatch |
| `self-signed.badssl.com` | 2 | Root/trust | Authentication | Self signed certificate
| `untrusted-root.badssl.com` | 2 | Root/trust | Authentication | Self signed certificate in chain |
| `revoked.badssl.com` | 0 | None of the four | — | Ok |

`revoked.badssl.com` passed all four checks. tlscheck would need to check certificate revocation status to catch it. 

Certificate Transparency check: The browser checks if a publicly trusted certificate was recorded in public logs. Without it an attacker could get a misissued certificate and use it without it appearing in logs.

The root check establishes whether that chain connects to an authority the machine trusts. A So a chain can have valid signatures at every link and still be untrusted, the signatures just say each certificate was signed by the next certificate’s key. 

15. **What the network still sees.**
This is from my laptop, which is behind a NAT. 
| Trial | Inside address and port to Japan server | Download size | Total time | Average rate |
|---|---|---:|---:|---:|
| 1 | `192.168.1.25:56986` -> `150.65.7.130:443` | 13,335,627 bytes | 27.97 s | 476,848 B/s |
| 2 | `192.168.1.25:56987` -> `150.65.7.130:443` | 13,335,627 bytes | 27.76 s | 480,311 B/s |

The network can see the IP addresses, ports, timing, and traffic volume. I believe it also sees the site name ftp.jaist.ac.jp. Some of this information is necessary for routers to keep forwarding traffic so it's kept visible. 

TLS 1.3 encrypts the HTTP request and response with the file contents, headers, and URL path after the hostname. Most of the handshake is encrypted along with the server certificate. This is the private information. 

## Task 6 - Catch the Agent

Throughout the coding process, copilot didn't make any mistakes. It made the program really quickly and efficiently with minimal guidance. I broke it into parts to see if I could catch it make a mistake but nothing. I used it for some of the analysis to see if it would mess up there, but everything I cross checked with the textbook and my measurements came clean. So I decided to just pick an important claim it made. 

In the session log, I had the agent take a look at my predictions. The agent said, “`revoked.badssl.com` may pass all four checks because revocation isn’t checked. So ‘they will all fail’ is likely too broad.” 

I checked this against my `tlscheck` measurements. `revoked.badssl.com` passed all four checks and exited with status 0. The other four failed, with `expired.badssl.com` failing dates, `wrong.host.badssl.com` failing hostname, and `self-signed.badssl.com` and `untrusted-root.badssl.com` failing the trusted root check. OpenSSL’s verdict matched each result, so the agent’s claim about the badssl was correct. 