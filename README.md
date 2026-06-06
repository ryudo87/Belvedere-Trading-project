# Trading-project
Trading Systems Engineer Project
This repository contains a prototype micro-price service intended to run collocated at Exchange B.

Key design goals:
- consume Exchange B market data via multicast
- derive a compact, proprietary micro-price from the local order book
- filter updates to reduce microwave bandwidth
- transmit only significant micro-price changes to Exchange A over TCP
- support TCP reconnect and retransmit the latest known state after outages

## Unit Tests

A new unit test suite is available in `tests/unit_tests.cpp`.

Build the application with:

```bash
make
```

Run the application with the required arguments:

```bash
./microprice <multicast_ip> <multicast_port> <adapter_name> <tcp_host> <tcp_port>
```

Example (local test setup):

```bash
./microprice 225.0.0.1 30001 lo 127.0.0.1 12345
```

This example assumes a TCP server is listening on `127.0.0.1:12345` and that the `lo` interface is available.

## Notes and Considerations

- The application requires a reachable TCP host or IP address; invalid hostnames will fail before processing any multicast data.
- Local testing uses `lo` and `127.0.0.1`, but production usage should use a real multicast-capable network interface and a live exchange endpoint.
- This service blocks while waiting for multicast packets and will retransmit the latest known micro-price if the TCP connection is dropped.
- `exchange-a.example.com` is only a placeholder; replace it with a real host or IP address that resolves properly in your environment.
- To verify the TCP listener during testing, run a local server such as `nc -l 12345` before starting the app.
- Consider adding explicit `--help` or command-line flag parsing for better usability and input validation.
- It may be useful to document the expected multicast message format and validate the adapter/interface name with `ip link`.

Build and run the unit tests with:

```bash
make test
```
