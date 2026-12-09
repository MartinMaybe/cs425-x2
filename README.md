# Running the measurements

Run the complete measurement script once from each vantage point: your laptop,
Onyx, and a Codespace. The script builds `tlscheck` and collects network,
DNS/ASN, TLS certificate/handshake, download, and route information.

## Requirements

- Bash, `make`, a C compiler, OpenSSL 3 development files, and `curl`.
- On macOS, install OpenSSL with `brew install openssl@3` if needed.
- On Linux, install the OpenSSL development package for your distribution.
- `mtr` is optional; route measurements are skipped if it is unavailable or
  cannot run without elevated privileges. The script does not use `sudo`.

## Run and submit

From the repository directory, run the matching command on each machine:

```sh
./measure.sh laptop     # your laptop
./measure.sh onyx       # Onyx
./measure.sh codespace  # Codespace
```

Each run writes all output, including errors and skipped measurements, to
`measurements-laptop.txt`, `measurements-onyx.txt`, or
`measurements-codespace.txt` in the repository directory. Submit the raw
`measurements-<vantage>.txt` file from each vantage point. Running the same
vantage again replaces its previous output file, so save a copy first if you
need to keep multiple runs.
