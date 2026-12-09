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