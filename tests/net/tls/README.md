# TLS test certificates

These keys are test keys, not secrets. Do not use them outside the tests.
The CA signs the three server certificates. All certificates last ten years.
`server.pem` has `DNS:localhost` and `IP:127.0.0.1` entries.
`other.pem` has only `DNS:other.invalid`.
The host-mismatch tests use `other.pem`.
`common-name.pem` has the common name `localhost` and no alternative name.
The host check must refuse it.

To renew all certificates and keys, run this command from the repository root:

```sh
python3 tests/net/tls/renew.py
```

The command requires Python 3 and the Python package `cryptography` 42 or later.
It replaces all eight PEM files. Check their dates and run `doctest_line_tls` after renewal.

The TLS tests link BoringSSL, the TLS package of the build.
The BoringSSL package is the tag `0.20261105.0`, commit
`3dc4b63808921e914a3fb1fa61869abc3938781b`, from `./dev dep-boringssl`, under
the Apache License 2.0. `scripts/README.md` describes the producer.
